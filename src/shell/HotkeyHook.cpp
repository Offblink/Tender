#include "shell/HotkeyHook.h"

#include "core/Settings.h"
#include "core/Win32Util.h"

#include <QDateTime>
#include <QFile>
#include <QMetaObject>
#include <QTextStream>

#include <condition_variable>
#include <mutex>
#include <thread>

namespace {
constexpr ULONG_PTR kInjectedTag = 0x57494E38; // "WIN8"
constexpr UINT kMsgProcess = WM_APP + 0x41;
constexpr UINT_PTR kHookTimerId = 0x7E4D;
constexpr UINT kHookTimerMs = 250;
constexpr qint64 kPendingWatchdogMs = 3000;
constexpr qint64 kSilentWatchdogMs = 5000;

// The low-level keyboard hook runs on its own message-pumping thread so a
// busy UI thread (QML rendering, timers, WinRT queries) can neither delay
// keystrokes nor make Windows time out / drop the hook.
std::mutex g_stateMutex;
std::mutex g_injectMutex;
std::mutex g_hookMutex;
std::condition_variable g_hookCv;
std::thread g_hookThread;
bool g_hookThreadReady = false;
DWORD g_hookThreadId = 0;

bool sendTaggedKey(int vk, bool down)
{
    UINT mapped = MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC_EX);
    const bool extended = HotkeyState::isExtendedKey(vk) || ((mapped & 0xFF00) == 0xE000);
    WORD scan = static_cast<WORD>(mapped & 0xFF);
    if (scan == 0)
        scan = static_cast<WORD>(MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC));
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = 0;
    input.ki.wScan = scan;
    DWORD flags = KEYEVENTF_SCANCODE;
    if (extended)
        flags |= KEYEVENTF_EXTENDEDKEY;
    if (!down)
        flags |= KEYEVENTF_KEYUP;
    input.ki.dwFlags = flags;
    input.ki.dwExtraInfo = kInjectedTag;
    return SendInput(1, &input, sizeof(input)) == 1;
}
} // namespace

std::atomic<HotkeyHook *> HotkeyHook::s_instance{nullptr};
std::atomic<void *> HotkeyHook::s_hook{nullptr};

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
    connect(m_settings, &Settings::hotkeyClipboardChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::captureChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::voiceChanged, this, &HotkeyHook::updateEnabled);
}

HotkeyHook::~HotkeyHook()
{
    uninstall();
}

qint64 HotkeyHook::nowMs()
{
    return static_cast<qint64>(GetTickCount64());
}

void HotkeyHook::updateEnabled()
{
    // Any synthesized modifier still held must be released before changing
    // which hotkeys are active.
    QVector<HotkeyState::Inject> releases;
    QString resetAction;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        HotkeyState::Result reset = m_state.reset();
        releases = reset.inject;
        resetAction = reset.action;
        m_state.setEnabled(m_settings->hotkeyStart() == QStringLiteral("win"),
                           m_settings->hotkeyCharms() == QStringLiteral("win+c"),
                           m_settings->switcherWinTab(),
                           m_settings->switcherAltTab(),
                           m_settings->hotkeyRun() == QStringLiteral("win+r"),
                           m_settings->hotkeyTaskMgr() == QStringLiteral("win+t"),
                           m_settings->hotkeySettings() == QStringLiteral("win+s"),
                           m_settings->hotkeyNotifications() == QStringLiteral("win+n"),
                           m_settings->mediaKeysEnabled(),
                           m_settings->hotkeyExplorer() == QStringLiteral("win+e"),
                           m_settings->capturePrtsc(),
                           m_settings->voiceWinH(),
                           m_settings->hotkeyClipboard() == QStringLiteral("win+v"));
    }
    applyInjections(releases);
    if (!resetAction.isEmpty()) {
        QMetaObject::invokeMethod(
            this, [this, resetAction]() { dispatchAction(resetAction); }, Qt::QueuedConnection);
    }
}

void HotkeyHook::install()
{
    if (m_hook || g_hookThread.joinable())
        return;
    m_shuttingDown.store(false);
    m_posted.clear();
    m_posted.reserve(128);
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        m_state.reset();
    }
    {
        std::lock_guard<std::mutex> lock(g_injectMutex);
        m_pendingReleases.clear();
        for (quint64 &gen : m_vkGeneration)
            gen = 0;
        m_nextGeneration = 1;
    }
    m_lastEventMs.store(nowMs());
    s_instance.store(this);
    {
        std::lock_guard<std::mutex> lock(g_hookMutex);
        g_hookThreadReady = false;
        g_hookThreadId = 0;
    }
    g_hookThread = std::thread([this]() {
        winutil::disableCurrentThreadPowerThrottling();
        MSG msg;
        PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
        HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, &HotkeyHook::keyboardProc,
                                       GetModuleHandleW(nullptr), 0);
        s_hook.store(hook);
        {
            std::lock_guard<std::mutex> lock(g_hookMutex);
            m_hook = hook;
            g_hookThreadId = GetCurrentThreadId();
            g_hookThreadReady = true;
        }
        g_hookCv.notify_all();
        if (!hook)
            return;
        SetTimer(nullptr, kHookTimerId, kHookTimerMs, nullptr);
        while (true) {
            const BOOL got = GetMessageW(&msg, nullptr, 0, 0);
            if (got <= 0)
                break;
            // Hook callbacks run during GetMessage; drain their queued work
            // here (SendInput / probe IO / retries), never inside the callback.
            drainPosted();
            if (msg.message == kMsgProcess) {
                continue;
            }
            if (msg.message == WM_TIMER && msg.wParam == kHookTimerId) {
                flushPendingReleases();
                checkWatchdog();
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        drainPosted();
        KillTimer(nullptr, kHookTimerId);
        UnhookWindowsHookEx(hook);
        s_hook.store(nullptr);
    });
    {
        std::unique_lock<std::mutex> lock(g_hookMutex);
        g_hookCv.wait(lock, []() { return g_hookThreadReady; });
    }
    if (!m_hook) {
        s_instance.store(nullptr);
        if (g_hookThread.joinable())
            g_hookThread.join();
    }
}

void HotkeyHook::uninstall()
{
    m_shuttingDown.store(true);
    if (g_hookThread.joinable()) {
        QVector<HotkeyState::Inject> releases;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            releases = m_state.reset().inject;
        }
        applyInjections(releases);
        // Bounded final flush: retry pending key-ups for up to ~500 ms before
        // the hook thread goes away.
        for (int attempt = 0; attempt < 20; ++attempt) {
            flushPendingReleases();
            bool empty = true;
            {
                std::lock_guard<std::mutex> lock(g_injectMutex);
                empty = m_pendingReleases.isEmpty();
            }
            if (empty)
                break;
            Sleep(25);
        }
        DWORD tid = 0;
        {
            std::lock_guard<std::mutex> lock(g_hookMutex);
            tid = g_hookThreadId;
        }
        if (tid)
            PostThreadMessageW(tid, WM_QUIT, 0, 0);
        g_hookThread.join();
        s_hook.store(nullptr);
        m_hook = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_hookMutex);
            g_hookThreadId = 0;
            g_hookThreadReady = false;
        }
    }
    if (s_instance.load() == this)
        s_instance.store(nullptr);
    m_posted.clear();
    m_shuttingDown.store(false);
}

void HotkeyHook::setProbeFile(const QString &path)
{
    std::lock_guard<std::mutex> lock(g_stateMutex);
    m_probeFile = path;
}

bool HotkeyHook::sendKey(int vk, bool down)
{
    return sendTaggedKey(vk, down);
}

bool HotkeyHook::synthesizeWinArrow(bool right)
{
    const int arrow = right ? HotkeyState::KeyRight : HotkeyState::KeyLeft;
    const bool winDown = sendTaggedKey(HotkeyState::KeyLWin, true);
    const bool arrowDown = sendTaggedKey(arrow, true);
    const bool arrowUp = sendTaggedKey(arrow, false);
    const bool winUp = sendTaggedKey(HotkeyState::KeyLWin, false);
    return winDown && arrowDown && arrowUp && winUp;
}

bool HotkeyHook::synthesizeCtrlV()
{
    const bool ctrlDown = sendTaggedKey(HotkeyState::KeyLControl, true);
    const bool vDown = sendTaggedKey(HotkeyState::KeyV, true);
    const bool vUp = sendTaggedKey(HotkeyState::KeyV, false);
    const bool ctrlUp = sendTaggedKey(HotkeyState::KeyLControl, false);
    return ctrlDown && vDown && vUp && ctrlUp;
}

void HotkeyHook::applyInjections(const QVector<HotkeyState::Inject> &injects)
{
    if (injects.isEmpty())
        return;
    std::lock_guard<std::mutex> lock(g_injectMutex);
    const qint64 now = nowMs();
    auto dropPendingForVk = [this](int vk) {
        for (int i = m_pendingReleases.size() - 1; i >= 0; --i) {
            if (m_pendingReleases.at(i).vk == vk)
                m_pendingReleases.removeAt(i);
        }
    };
    for (const auto &inj : injects) {
        const bool validVk = inj.vk >= 0 && inj.vk < 256;
        if (inj.down) {
            if (sendKey(inj.vk, true)) {
                if (validVk)
                    m_vkGeneration[inj.vk] = m_nextGeneration++;
                dropPendingForVk(inj.vk);
            } else {
                // UIPI blocks SendInput while an elevated window owns the
                // foreground. Remember the failed key-down too, in order.
                const quint64 gen = m_nextGeneration++;
                if (validVk)
                    m_vkGeneration[inj.vk] = gen;
                m_pendingReleases.push_back({inj.vk, true, gen, now});
            }
        } else {
            const quint64 gen = validVk ? m_vkGeneration[inj.vk] : 0;
            if (sendKey(inj.vk, false)) {
                dropPendingForVk(inj.vk);
            } else {
                m_pendingReleases.push_back({inj.vk, false, gen, now});
            }
        }
    }
}

void HotkeyHook::flushPendingReleases()
{
    std::lock_guard<std::mutex> lock(g_injectMutex);
    if (m_pendingReleases.isEmpty())
        return;
    QVector<PendingInject> remaining;
    remaining.reserve(m_pendingReleases.size());
    for (const PendingInject &pending : m_pendingReleases) {
        const bool validVk = pending.vk >= 0 && pending.vk < 256;
        const quint64 current = validVk ? m_vkGeneration[pending.vk] : 0;
        if (pending.generation != current) {
            // Superseded by a newer injection for the same key: a stale
            // key-up must never release a freshly injected key-down, and a
            // stale key-down must never land after the combo ended.
            continue;
        }
        if (!sendKey(pending.vk, pending.down))
            remaining.push_back(pending);
    }
    m_pendingReleases = remaining;
}

void HotkeyHook::checkWatchdog()
{
    const qint64 now = nowMs();
    const qint64 last = m_lastEventMs.load(std::memory_order_relaxed);
    bool pendingOld = false;
    {
        std::lock_guard<std::mutex> lock(g_injectMutex);
        for (const PendingInject &pending : m_pendingReleases) {
            if (pending.queuedAtMs > 0 && now - pending.queuedAtMs > kPendingWatchdogMs) {
                pendingOld = true;
                break;
            }
        }
    }

    // Shift/Ctrl are passed through untouched, so their physical state (from
    // GetAsyncKeyState) tells whether our latch is stale. A key-up typed on
    // another desktop (UAC prompt, Windows lock screen, Ctrl+Alt+Del) never
    // reaches the hook; without healing, a missed Shift/Ctrl release silently
    // disables every Win combo that requires !ctrl && !shift (Win+E, Win+H,
    // Win+F, PrtSc) until the modifier is pressed and released again.
    const bool shiftPhys = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool ctrlPhys = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;

    HotkeyState::Result release;
    QString reason;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        const bool silent = last > 0 && (now - last) > kSilentWatchdogMs;
        bool resetAll = false;
        if (m_state.winInjected() && !m_state.winDown()) {
            reason = QStringLiteral("win-injected-without-win-down");
            resetAll = true;
        } else if (silent && m_state.winDown()) {
            reason = QStringLiteral("win-up-missed");
            resetAll = true;
        } else if (silent && m_state.altDown()) {
            reason = QStringLiteral("alt-up-missed");
            resetAll = true;
        } else if (pendingOld && m_state.hasLatchedKeys()) {
            reason = QStringLiteral("pending-timeout");
            resetAll = true;
        } else if (m_state.shiftDown() && !shiftPhys) {
            reason = QStringLiteral("stuck-shift");
        } else if (m_state.ctrlDown() && !ctrlPhys) {
            reason = QStringLiteral("stuck-ctrl");
        }
        if (resetAll)
            release = m_state.reset();
        else if (!reason.isEmpty())
            release = m_state.reconcileModifiers(shiftPhys, ctrlPhys);
    }
    if (!reason.isEmpty()) {
        if (!release.inject.isEmpty())
            applyInjections(release.inject);
        flushPendingReleases();
        logProbe(0, false, false, release, QStringLiteral("watchdog=") + reason);
        if (!release.action.isEmpty()) {
            const QString action = release.action;
            QMetaObject::invokeMethod(
                this, [this, action]() { dispatchAction(action); }, Qt::QueuedConnection);
        }
    }
}

void HotkeyHook::drainPosted()
{
    if (m_posted.isEmpty())
        return;
    const int count = m_posted.size();
    for (int i = 0; i < count; ++i) {
        if (m_shuttingDown.load(std::memory_order_relaxed))
            break;
        const PostedEvent event = m_posted.at(i);
        processPosted(event);
    }
    if (count > 0)
        m_posted.remove(0, count);
}

void HotkeyHook::processPosted(const PostedEvent &event)
{
    if (!event.result.inject.isEmpty())
        applyInjections(event.result.inject);
    logProbe(event.vk, event.down, event.injected, event.result);
    if (event.result.cancelMagnifier) {
        QMetaObject::invokeMethod(
            this, [this]() { emit magnifierCtrlCancel(); }, Qt::QueuedConnection);
    }
    if (!event.result.action.isEmpty()) {
        const QString action = event.result.action;
        QMetaObject::invokeMethod(
            this, [this, action]() { dispatchAction(action); }, Qt::QueuedConnection);
    }
}

void HotkeyHook::logProbe(int vk, bool down, bool injected, const HotkeyState::Result &result,
                          const QString &extra)
{
    QString probePath;
    bool winDown = false, winInjected = false, altDown = false;
    bool ctrlDown = false, shiftDown = false;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        probePath = m_probeFile;
        winDown = m_state.winDown();
        winInjected = m_state.winInjected();
        altDown = m_state.altDown();
        ctrlDown = m_state.ctrlDown();
        shiftDown = m_state.shiftDown();
    }
    if (probePath.isEmpty())
        return;
    int pendingCount = 0;
    {
        std::lock_guard<std::mutex> lock(g_injectMutex);
        pendingCount = m_pendingReleases.size();
    }
    QFile file(probePath);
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
    ts << " mods=" << (winDown ? 'W' : '-') << (altDown ? 'A' : '-')
       << (ctrlDown ? 'C' : '-') << (shiftDown ? 'S' : '-')
       << (winInjected ? 'i' : '-')
       << " pending=" << pendingCount;
    if (!extra.isEmpty())
        ts << ' ' << extra;
    ts << '\n';
}

void HotkeyHook::setWindowSnapEnabled(bool enabled)
{
    std::lock_guard<std::mutex> lock(g_stateMutex);
    m_state.setWindowSnapEnabled(enabled);
}

void HotkeyHook::setDesktopPagingEnabled(bool enabled)
{
    std::lock_guard<std::mutex> lock(g_stateMutex);
    m_state.setDesktopPagingEnabled(enabled);
}

void HotkeyHook::setDesktopActive(bool active)
{
    std::lock_guard<std::mutex> lock(g_stateMutex);
    m_state.setDesktopActive(active);
}

void HotkeyHook::setVoiceActive(bool active)
{
    std::lock_guard<std::mutex> lock(g_stateMutex);
    m_state.setVoiceActive(active);
}

void HotkeyHook::setLocked(bool locked)
{
    QVector<HotkeyState::Inject> releases;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        if (m_state.locked() == locked)
            return;
        releases = m_state.reset().inject;
        m_state.setLocked(locked);
    }
    applyInjections(releases);
}

bool HotkeyHook::winDown() const
{
    std::lock_guard<std::mutex> lock(g_stateMutex);
    return m_state.winDown();
}

bool HotkeyHook::standbyChordDown() const
{
    std::lock_guard<std::mutex> lock(g_stateMutex);
    return m_state.standbyChordDown();
}

void HotkeyHook::markWinComboConsumed()
{
    std::lock_guard<std::mutex> lock(g_stateMutex);
    m_state.markWinCombo();
}

void HotkeyHook::dispatchAction(const QString &action)
{
    if (action.startsWith(QStringLiteral("desktopPage"))) {
        emit desktopPageRequested(action);
        return;
    }
    if (action == QStringLiteral("start"))
        emit startTapped();
    else if (action == QStringLiteral("clipboard"))
        emit clipboardTapped();
    else if (action == QStringLiteral("charms"))
        emit charmsTapped();
    else if (action == QStringLiteral("settings"))
        emit settingsTapped();
    else if (action == QStringLiteral("run"))
        emit runTapped();
    else if (action == QStringLiteral("taskMgr"))
        emit taskMgrTapped();
    else if (action == QStringLiteral("feel"))
        emit feelTapped();
    else if (action == QStringLiteral("standby"))
        emit standbyTapped();
    else if (action == QStringLiteral("lockScreen"))
        emit lockScreenTapped();
    else if (action == QStringLiteral("notifications"))
        emit notificationsTapped();
    else if (action == QStringLiteral("volumeUp"))
        emit volumeUpTapped();
    else if (action == QStringLiteral("volumeDown"))
        emit volumeDownTapped();
    else if (action == QStringLiteral("mute"))
        emit muteTapped();
    else if (action == QStringLiteral("magnifierCtrlDown"))
        emit magnifierCtrlDown();
    else if (action == QStringLiteral("magnifierCtrlUp"))
        emit magnifierCtrlUp();
    else if (action == QStringLiteral("magnifierCtrlCancel"))
        emit magnifierCtrlCancel();
    else if (action == QStringLiteral("explorer"))
        emit explorerTapped();
    else if (action == QStringLiteral("showDesktop"))
        emit showDesktopTapped();
    else if (action == QStringLiteral("capture"))
        emit captureTapped(false);
    else if (action == QStringLiteral("captureWindow"))
        emit captureTapped(true);
    else if (action == QStringLiteral("voice"))
        emit voiceTapped();
    else if (action == QStringLiteral("voiceCancel"))
        emit voiceCancelTapped();
    else if (action == QStringLiteral("winSnapLeft"))
        emit windowSnapRequested(QStringLiteral("left"));
    else if (action == QStringLiteral("winSnapRight"))
        emit windowSnapRequested(QStringLiteral("right"));
    else if (action == QStringLiteral("winSnapUp"))
        emit windowSnapRequested(QStringLiteral("up"));
    else if (action == QStringLiteral("winSnapDown"))
        emit windowSnapRequested(QStringLiteral("down"));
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
    HotkeyHook *self = s_instance.load(std::memory_order_acquire);
    HHOOK hook = static_cast<HHOOK>(s_hook.load(std::memory_order_acquire));
    if (nCode < 0 || !self)
        return CallNextHookEx(hook, nCode, wParam, lParam);
    if (self->m_shuttingDown.load(std::memory_order_relaxed))
        return CallNextHookEx(hook, nCode, wParam, lParam);

    const auto *kb = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lParam);
    const int vk = static_cast<int>(kb->vkCode);
    const bool down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
    const bool injected = (kb->dwExtraInfo == kInjectedTag);

    HotkeyState::Result result;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        result = self->m_state.onKey(vk, down, injected);
    }
    if (!injected)
        self->m_lastEventMs.store(nowMs(), std::memory_order_relaxed);

    PostedEvent event;
    event.vk = vk;
    event.down = down;
    event.injected = injected;
    event.result = std::move(result);
    const bool swallow = event.result.swallow;
    if (self->m_posted.size() < 512)
        self->m_posted.push_back(std::move(event));
    // Wake our own message loop; SendInput / probe IO / signal dispatch all run
    // there, never inside this hook callback.
    PostThreadMessageW(GetCurrentThreadId(), kMsgProcess, 0, 0);

    return swallow ? 1 : CallNextHookEx(hook, nCode, wParam, lParam);
}
