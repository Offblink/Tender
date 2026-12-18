#include "shell/HotkeyHook.h"

#include "core/Settings.h"
#include "core/Win32Util.h"

#include <QDateTime>
#include <QFile>
#include <QMetaObject>
#include <QTextStream>
#include <QTimer>

#include <condition_variable>
#include <mutex>
#include <thread>

namespace {
constexpr ULONG_PTR kInjectedTag = 0x57494E38; // "WIN8"

// The low-level keyboard hook runs on its own message-pumping thread so a
// busy UI thread (QML rendering, timers, WinRT queries) can neither delay
// keystrokes nor make Windows time out / drop the hook.
std::mutex g_stateMutex;
std::mutex g_pendingMutex;
std::mutex g_hookMutex;
std::condition_variable g_hookCv;
std::thread g_hookThread;
bool g_hookThreadReady = false;
DWORD g_hookThreadId = 0;
} // namespace

HotkeyHook *HotkeyHook::s_instance = nullptr;

HotkeyHook::HotkeyHook(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    updateEnabled();
    connect(m_settings, &Settings::hotkeyStartChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::hotkeyCharmsChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::hotkeySettingsChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::hotkeyNotificationsChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::hotkeyRunChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::hotkeyTaskMgrChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::switcherAltTabChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::switcherWinTabChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::mediaKeysEnabledChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::hotkeyExplorerChanged, this, &HotkeyHook::updateEnabled);

    m_retryTimer = new QTimer(this);
    m_retryTimer->setInterval(500);
    connect(m_retryTimer, &QTimer::timeout, this, [this]() {
        flushPendingReleases();
        bool empty = false;
        {
            std::lock_guard<std::mutex> lock(g_pendingMutex);
            empty = m_pendingReleases.isEmpty();
        }
        if (empty)
            m_retryTimer->stop();
    });
}

HotkeyHook::~HotkeyHook()
{
    uninstall();
}

void HotkeyHook::updateEnabled()
{
    // Any synthesized modifier still held must be released before changing
    // which hotkeys are active.
    QVector<HotkeyState::Inject> releases;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        releases = m_state.reset().inject;
        m_state.setEnabled(m_settings->hotkeyStart() == QStringLiteral("win"),
                           m_settings->hotkeyCharms() == QStringLiteral("win+c"),
                           m_settings->switcherWinTab(),
                           m_settings->switcherAltTab(),
                           m_settings->hotkeyRun() == QStringLiteral("win+r"),
                           m_settings->hotkeyTaskMgr() == QStringLiteral("win+t"),
                           m_settings->hotkeySettings() == QStringLiteral("win+s"),
                           m_settings->hotkeyNotifications() == QStringLiteral("win+n"),
                           m_settings->mediaKeysEnabled(),
                           m_settings->hotkeyExplorer() == QStringLiteral("win+e"));
    }
    applyInjections(releases);
}

void HotkeyHook::install()
{
    if (m_hook || g_hookThread.joinable())
        return;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        m_state.reset();
    }
    s_instance = this;
    {
        std::lock_guard<std::mutex> lock(g_hookMutex);
        g_hookThreadReady = false;
        g_hookThreadId = 0;
    }
    g_hookThread = std::thread([this]() {
        MSG msg;
        PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
        HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, &HotkeyHook::keyboardProc,
                                       GetModuleHandleW(nullptr), 0);
        {
            std::lock_guard<std::mutex> lock(g_hookMutex);
            m_hook = hook;
            g_hookThreadId = GetCurrentThreadId();
            g_hookThreadReady = true;
        }
        g_hookCv.notify_all();
        if (!hook)
            return;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        UnhookWindowsHookEx(hook);
    });
    {
        std::unique_lock<std::mutex> lock(g_hookMutex);
        g_hookCv.wait(lock, []() { return g_hookThreadReady; });
    }
    if (!m_hook) {
        s_instance = nullptr;
        if (g_hookThread.joinable())
            g_hookThread.join();
    }
}

void HotkeyHook::uninstall()
{
    if (g_hookThread.joinable()) {
        QVector<HotkeyState::Inject> releases;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            releases = m_state.reset().inject;
        }
        applyInjections(releases);
        flushPendingReleases();
        DWORD tid = 0;
        {
            std::lock_guard<std::mutex> lock(g_hookMutex);
            tid = g_hookThreadId;
        }
        if (tid)
            PostThreadMessageW(tid, WM_QUIT, 0, 0);
        g_hookThread.join();
        m_hook = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_hookMutex);
            g_hookThreadId = 0;
            g_hookThreadReady = false;
        }
    }
    if (m_retryTimer)
        m_retryTimer->stop();
    if (s_instance == this)
        s_instance = nullptr;
}

void HotkeyHook::setProbeFile(const QString &path)
{
    m_probeFile = path;
}

bool HotkeyHook::sendKey(int vk, bool down)
{
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = static_cast<WORD>(vk);
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC));
    input.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    input.ki.dwExtraInfo = kInjectedTag;
    return SendInput(1, &input, sizeof(input)) == 1;
}

void HotkeyHook::applyInjections(const QVector<HotkeyState::Inject> &injects)
{
    bool queuedRelease = false;
    for (const auto &inj : injects) {
        if (!sendKey(inj.vk, inj.down) && !inj.down) {
            // UIPI blocks SendInput while an elevated window owns the
            // foreground. Remember failed key-ups so a synthesized modifier
            // is never left stuck down; retry shortly until it succeeds.
            std::lock_guard<std::mutex> lock(g_pendingMutex);
            bool queued = false;
            for (const auto &pending : m_pendingReleases) {
                if (pending.vk == inj.vk) {
                    queued = true;
                    break;
                }
            }
            if (!queued)
                m_pendingReleases.push_back(inj);
            queuedRelease = true;
        }
    }
    if (queuedRelease) {
        // m_retryTimer lives on the UI thread.
        QMetaObject::invokeMethod(this, [this]() {
            bool hasPending = false;
            {
                std::lock_guard<std::mutex> lock(g_pendingMutex);
                hasPending = !m_pendingReleases.isEmpty();
            }
            if (hasPending && m_retryTimer && !m_retryTimer->isActive())
                m_retryTimer->start();
        }, Qt::QueuedConnection);
    }
}

void HotkeyHook::flushPendingReleases()
{
    std::lock_guard<std::mutex> lock(g_pendingMutex);
    if (m_pendingReleases.isEmpty())
        return;
    QVector<HotkeyState::Inject> remaining;
    for (const auto &inj : m_pendingReleases) {
        if (!sendKey(inj.vk, false))
            remaining.push_back(inj);
    }
    m_pendingReleases = remaining;
}

void HotkeyHook::logProbe(int vk, bool down, bool injected, const HotkeyState::Result &result)
{
    if (m_probeFile.isEmpty())
        return;
    QFile file(m_probeFile);
    if (!file.open(QIODevice::Append | QIODevice::Text))
        return;
    QTextStream ts(&file);
    ts << QDateTime::currentDateTime().toString(Qt::ISODateWithMs) << ' '
       << "vk=0x" << QString::number(vk, 16) << ' '
       << "down=" << (down ? 1 : 0) << ' '
       << "inj=" << (injected ? 1 : 0) << ' '
       << "swallow=" << (result.swallow ? 1 : 0) << ' '
       << "action=" << (result.action.isEmpty() ? QStringLiteral("-") : result.action);
    if (!result.inject.isEmpty()) {
        ts << " inject=";
        for (const auto &inj : result.inject) {
            ts << (inj.down ? "+" : "-") << QString::number(inj.vk, 16) << ';';
        }
    }
    ts << '\n';
}

void HotkeyHook::dispatchAction(const QString &action)
{
    if (action == QStringLiteral("start"))
        emit startTapped();
    else if (action == QStringLiteral("charms"))
        emit charmsTapped();
    else if (action == QStringLiteral("settings"))
        emit settingsTapped();
    else if (action == QStringLiteral("run"))
        emit runTapped();
    else if (action == QStringLiteral("taskMgr"))
        emit taskMgrTapped();
    else if (action == QStringLiteral("notifications"))
        emit notificationsTapped();
    else if (action == QStringLiteral("volumeUp"))
        emit volumeUpTapped();
    else if (action == QStringLiteral("volumeDown"))
        emit volumeDownTapped();
    else if (action == QStringLiteral("mute"))
        emit muteTapped();
    else if (action == QStringLiteral("explorer"))
        emit explorerTapped();
    else if (action == QStringLiteral("winTabShow"))
        emit winTabShow();
    else if (action == QStringLiteral("altTabShowFwd"))
        emit altTabShow(false);
    else if (action == QStringLiteral("altTabShowBack"))
        emit altTabShow(true);
    else if (action == QStringLiteral("altTabNext"))
        emit altTabStep(1);
    else if (action == QStringLiteral("altTabPrev"))
        emit altTabStep(-1);
    else if (action == QStringLiteral("altTabCommit"))
        emit altTabCommit();
    else if (action == QStringLiteral("altTabCancel"))
        emit altTabCancel();
}

LRESULT CALLBACK HotkeyHook::keyboardProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    HotkeyHook *self = s_instance;
    if (nCode < 0 || !self)
        return CallNextHookEx(nullptr, nCode, wParam, lParam);

    const auto *kb = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lParam);
    const bool down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
    const bool injected = (kb->dwExtraInfo == kInjectedTag);

    if (!injected)
        self->flushPendingReleases();

    HotkeyState::Result result;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        result = self->m_state.onKey(static_cast<int>(kb->vkCode), down, injected);
    }
    self->applyInjections(result.inject);

    self->logProbe(static_cast<int>(kb->vkCode), down, injected, result);

    if (!result.action.isEmpty()) {
        const QString action = result.action;
        QMetaObject::invokeMethod(
            self, [self, action]() { self->dispatchAction(action); }, Qt::QueuedConnection);
    }

    return result.swallow ? 1 : CallNextHookEx(static_cast<HHOOK>(self->m_hook), nCode, wParam, lParam);
}
