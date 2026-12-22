#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "core/DesktopShellHost.h"

#include <QCoreApplication>
#include <QWindow>

#include <windows.h>

namespace {

HWND defViewUnder(HWND parent)
{
    if (!parent)
        return nullptr;
    return FindWindowExW(parent, nullptr, L"SHELLDLL_DefView", nullptr);
}

HWND locateDefView(HWND *parentOut)
{
    HWND progman = FindWindowW(L"Progman", nullptr);
    HWND def = defViewUnder(progman);
    if (!def) {
        // Win10/11 raised-desktop builds can host DefView under a top-level
        // WorkerW instead of Progman.
        struct Context {
            HWND found = nullptr;
        } ctx;
        EnumWindows(
            [](HWND hwnd, LPARAM lp) -> BOOL {
                wchar_t cls[64] = {};
                GetClassNameW(hwnd, cls, 63);
                if (wcscmp(cls, L"WorkerW") == 0 || wcscmp(cls, L"Progman") == 0) {
                    HWND d = FindWindowExW(hwnd, nullptr, L"SHELLDLL_DefView", nullptr);
                    if (d) {
                        reinterpret_cast<Context *>(lp)->found = d;
                        return FALSE;
                    }
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&ctx));
        def = ctx.found;
    }
    if (!def)
        def = FindWindowW(L"SHELLDLL_DefView", nullptr);
    if (parentOut)
        *parentOut = def ? GetParent(def) : nullptr;
    return def;
}

QString windowClassOf(HWND hwnd)
{
    if (!hwnd)
        return {};
    wchar_t cls[128] = {};
    GetClassNameW(hwnd, cls, 127);
    return QString::fromWCharArray(cls);
}

} // namespace

DesktopShellHost::DesktopShellHost(QObject *parent)
    : QObject(parent)
{
    m_guardTimer.setInterval(1000);
    connect(&m_guardTimer, &QTimer::timeout, this, &DesktopShellHost::guardTick);
    if (QCoreApplication *app = QCoreApplication::instance())
        app->installNativeEventFilter(this);
}

DesktopShellHost::~DesktopShellHost()
{
    if (QCoreApplication *app = QCoreApplication::instance())
        app->removeNativeEventFilter(this);
    deactivate();
}

bool DesktopShellHost::nativeEventFilter(const QByteArray &eventType, void *message,
                                         qintptr *result)
{
    Q_UNUSED(result);
    if (!m_layerHwnd)
        return false;
    if (eventType != "windows_generic_MSG" && eventType != "windows_dispatcher_MSG")
        return false;
    MSG *msg = static_cast<MSG *>(message);
    if (!msg)
        return false;
    HWND hwnd = reinterpret_cast<HWND>(m_layerHwnd);
    if (!hwnd || msg->hwnd != hwnd)
        return false;
    switch (msg->message) {
    case WM_WINDOWPOSCHANGING: {
        // Any attempt to raise/activate the icon layer is rewritten to
        // HWND_BOTTOM before Windows applies it: the layer never spends a
        // single composited frame above normal windows.
        WINDOWPOS *wp = reinterpret_cast<WINDOWPOS *>(msg->lParam);
        if (wp && !(wp->flags & SWP_NOZORDER) && wp->hwndInsertAfter != HWND_BOTTOM)
            wp->hwndInsertAfter = HWND_BOTTOM;
        break;
    }
    case WM_WINDOWPOSCHANGED:
    case WM_ACTIVATE:
    case WM_NCACTIVATE:
        if (!m_reapplying) {
            HWND progman = FindWindowW(L"Progman", nullptr);
            if (progman && GetWindow(hwnd, GW_HWNDNEXT) != progman)
                reapplyLayer();
        }
        break;
    default:
        break;
    }
    return false;
}

DesktopShellHost::DefViewInfo DesktopShellHost::findDefView()
{
    DefViewInfo info;
    HWND parent = nullptr;
    HWND def = locateDefView(&parent);
    if (!def)
        return info;
    info.found = true;
    info.hwnd = def;
    info.parent = parent;
    info.visible = IsWindowVisible(def) != FALSE;
    return info;
}

bool DesktopShellHost::isDefViewHidden()
{
    const DefViewInfo info = findDefView();
    return info.found && !info.visible;
}

bool DesktopShellHost::hideDefView()
{
    const DefViewInfo info = findDefView();
    if (!info.found)
        return false;
    HWND def = static_cast<HWND>(info.hwnd);
    if (IsWindowVisible(def))
        ShowWindow(def, SW_HIDE);
    return !IsWindowVisible(def);
}

bool DesktopShellHost::restoreDefView()
{
    const DefViewInfo info = findDefView();
    if (!info.found)
        return false;
    HWND def = static_cast<HWND>(info.hwnd);
    if (!IsWindowVisible(def))
        ShowWindow(def, SW_SHOW);
    return IsWindowVisible(def) != FALSE;
}

QJsonObject DesktopShellHost::probeJson()
{
    QJsonObject root;
    const DefViewInfo info = findDefView();
    root.insert(QStringLiteral("found"), info.found);
    root.insert(QStringLiteral("visible"), info.found ? info.visible : false);
    root.insert(QStringLiteral("hidden"), info.found && !info.visible);
    root.insert(QStringLiteral("parentClass"),
                info.found ? windowClassOf(static_cast<HWND>(info.parent)) : QString());
    root.insert(QStringLiteral("progmanFound"), FindWindowW(L"Progman", nullptr) != nullptr);
    return root;
}

void DesktopShellHost::setLayerWindow(QWindow *window)
{
    m_layerWindow = window;
    m_layerHwnd = nullptr;
    if (window) {
        // winId() creates the native window if needed.
        m_layerHwnd = reinterpret_cast<void *>(window->winId());
        HWND hwnd = reinterpret_cast<HWND>(m_layerHwnd);
        HWND progman = FindWindowW(L"Progman", nullptr);
        if (hwnd && progman) {
            if (GetWindowLongPtrW(hwnd, GWLP_HWNDPARENT) != reinterpret_cast<LONG_PTR>(progman))
                SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(progman));
            const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            if (!(ex & WS_EX_TOOLWINDOW))
                SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_TOOLWINDOW);
        }
    }
}

void DesktopShellHost::detachLayer()
{
    m_layerWindow = nullptr;
    m_layerHwnd = nullptr;
}

bool DesktopShellHost::activate(QString *error)
{
    const DefViewInfo info = findDefView();
    if (!info.found || !info.hwnd) {
        if (error)
            *error = QStringLiteral("桌面图标层不可用（找不到 SHELLDLL_DefView）");
        return false;
    }
    HWND def = static_cast<HWND>(info.hwnd);
    if (IsWindowVisible(def)) {
        ShowWindow(def, SW_HIDE);
        if (IsWindowVisible(def)) {
            if (error)
                *error = QStringLiteral("无法隐藏原生桌面图标");
            return false;
        }
    }
    m_active = true;
    if (m_layerWindow)
        m_layerHwnd = reinterpret_cast<void *>(m_layerWindow->winId());
    reapplyLayer();
    if (!m_guardTimer.isActive())
        m_guardTimer.start();
    return true;
}

void DesktopShellHost::deactivate()
{
    m_guardTimer.stop();
    const bool wasActive = m_active;
    m_active = false;
    if (wasActive || isDefViewHidden())
        restoreDefView();
}

void DesktopShellHost::reapplyLayer()
{
    if (!m_layerWindow)
        return;
    HWND hwnd = reinterpret_cast<HWND>(m_layerHwnd);
    if (!hwnd && m_layerWindow) {
        m_layerHwnd = reinterpret_cast<void *>(m_layerWindow->winId());
        hwnd = reinterpret_cast<HWND>(m_layerHwnd);
    }
    if (!hwnd || !IsWindow(hwnd))
        return;
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (progman && GetWindowLongPtrW(hwnd, GWLP_HWNDPARENT) != reinterpret_cast<LONG_PTR>(progman))
        SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(progman));
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (!(ex & WS_EX_TOOLWINDOW))
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_TOOLWINDOW);
    if (IsIconic(hwnd) || !IsWindowVisible(hwnd))
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    // Owned windows always stay above their owner (Progman), so HWND_BOTTOM
    // parks the layer right above the wallpaper and below every normal window.
    if (GetWindow(hwnd, GW_HWNDNEXT) != progman) {
        m_reapplying = true;
        SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        m_reapplying = false;
    }
}

void DesktopShellHost::guardTick()
{
    if (!m_active)
        return;
    const DefViewInfo info = findDefView();
    if (info.found && info.visible) {
        HWND def = static_cast<HWND>(info.hwnd);
        ShowWindow(def, SW_HIDE);
    }
    reapplyLayer();
}
