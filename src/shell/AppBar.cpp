#include "shell/AppBar.h"

#include <shellapi.h>

#include <QCoreApplication>
#include <QWindow>

AppBar::AppBar(QWindow *window, QObject *parent)
    : QObject(parent)
    , m_window(window)
{
}

AppBar::~AppBar()
{
    unregister();
}

bool AppBar::registerBottom(int heightPhysicalPx)
{
    if (!m_window || heightPhysicalPx <= 0)
        return false;
    m_hwnd = reinterpret_cast<HWND>(m_window->winId());
    if (!m_hwnd)
        return false;
    m_heightPx = heightPhysicalPx;
    if (!m_callbackMsg)
        m_callbackMsg = RegisterWindowMessageW(L"11To8AppBarCallback");

    if (!m_registered) {
        APPBARDATA abd{};
        abd.cbSize = sizeof(abd);
        abd.hWnd = m_hwnd;
        abd.uCallbackMessage = m_callbackMsg;
        SHAppBarMessage(ABM_NEW, &abd);
        m_registered = true;
        if (QCoreApplication::instance())
            QCoreApplication::instance()->installNativeEventFilter(this);
    }
    reposition();
    return true;
}

void AppBar::unregister()
{
    if (!m_registered)
        return;
    if (QCoreApplication::instance())
        QCoreApplication::instance()->removeNativeEventFilter(this);
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = m_hwnd;
    SHAppBarMessage(ABM_REMOVE, &abd);
    m_registered = false;
}

void AppBar::reposition()
{
    if (!m_registered || !m_hwnd)
        return;
    HMONITOR monitor = MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!monitor || !GetMonitorInfoW(monitor, &mi))
        return;

    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = m_hwnd;
    abd.uEdge = ABE_BOTTOM;
    abd.rc.left = mi.rcMonitor.left;
    abd.rc.right = mi.rcMonitor.right;
    abd.rc.bottom = mi.rcMonitor.bottom;
    abd.rc.top = mi.rcMonitor.bottom - m_heightPx;

    SHAppBarMessage(ABM_QUERYPOS, &abd);
    abd.rc.top = abd.rc.bottom - m_heightPx;
    SHAppBarMessage(ABM_SETPOS, &abd);

    SetWindowPos(m_hwnd, HWND_TOPMOST,
                 abd.rc.left, abd.rc.top,
                 abd.rc.right - abd.rc.left, abd.rc.bottom - abd.rc.top,
                 SWP_NOACTIVATE);
}

bool AppBar::nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result)
{
    Q_UNUSED(result);
    if (!m_registered || !message)
        return false;
    if (eventType != "windows_generic_MSG" && eventType != "windows_dispatcher_MSG")
        return false;
    const MSG *msg = static_cast<const MSG *>(message);
    if (msg->message == m_callbackMsg && reinterpret_cast<HWND>(msg->hwnd) == m_hwnd) {
        if (msg->wParam == ABN_POSCHANGED)
            reposition();
    }
    return false;
}
