#include "shell/HotkeyHook.h"

#include "core/Settings.h"
#include "core/Win32Util.h"

#include <QDateTime>
#include <QFile>
#include <QMetaObject>
#include <QTextStream>

namespace {
constexpr ULONG_PTR kInjectedTag = 0x57494E38; // "WIN8"
} // namespace

HotkeyHook *HotkeyHook::s_instance = nullptr;

HotkeyHook::HotkeyHook(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    updateEnabled();
    connect(m_settings, &Settings::hotkeyStartChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::hotkeyCharmsChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::hotkeyRunChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::hotkeyTaskMgrChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::switcherAltTabChanged, this, &HotkeyHook::updateEnabled);
    connect(m_settings, &Settings::switcherWinTabChanged, this, &HotkeyHook::updateEnabled);
}

HotkeyHook::~HotkeyHook()
{
    uninstall();
}

void HotkeyHook::updateEnabled()
{
    m_state.setEnabled(m_settings->hotkeyStart() == QStringLiteral("win"),
                       m_settings->hotkeyCharms() == QStringLiteral("win+c"),
                       m_settings->switcherWinTab(),
                       m_settings->switcherAltTab(),
                       m_settings->hotkeyRun() == QStringLiteral("win+r"),
                       m_settings->hotkeyTaskMgr() == QStringLiteral("ctrl+shift+esc"));
}

void HotkeyHook::install()
{
    if (m_hook)
        return;
    s_instance = this;
    m_hook = SetWindowsHookExW(WH_KEYBOARD_LL, &HotkeyHook::keyboardProc,
                               GetModuleHandleW(nullptr), 0);
    if (!m_hook)
        s_instance = nullptr;
}

void HotkeyHook::uninstall()
{
    if (m_hook) {
        UnhookWindowsHookEx(static_cast<HHOOK>(m_hook));
        m_hook = nullptr;
    }
    if (s_instance == this)
        s_instance = nullptr;
}

void HotkeyHook::setProbeFile(const QString &path)
{
    m_probeFile = path;
}

void HotkeyHook::sendKey(int vk, bool down)
{
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = static_cast<WORD>(vk);
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC));
    input.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    input.ki.dwExtraInfo = kInjectedTag;
    SendInput(1, &input, sizeof(input));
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
    else if (action == QStringLiteral("run"))
        emit runTapped();
    else if (action == QStringLiteral("taskMgr"))
        emit taskMgrTapped();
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

    const HotkeyState::Result result = self->m_state.onKey(static_cast<int>(kb->vkCode), down, injected);
    for (const auto &inj : result.inject)
        self->sendKey(inj.vk, inj.down);

    self->logProbe(static_cast<int>(kb->vkCode), down, injected, result);

    if (!result.action.isEmpty()) {
        const QString action = result.action;
        QMetaObject::invokeMethod(
            self, [self, action]() { self->dispatchAction(action); }, Qt::QueuedConnection);
    }

    return result.swallow ? 1 : CallNextHookEx(static_cast<HHOOK>(self->m_hook), nCode, wParam, lParam);
}
