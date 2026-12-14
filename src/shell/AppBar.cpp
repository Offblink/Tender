#include "shell/AppBar.h"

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

    if (!m_registered) {
        RECT saved{};
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &saved, 0)) {
            m_savedWork = saved;
            m_hasSavedWork = true;
        }
        m_registered = true;
    }
    reposition();
    return true;
}

void AppBar::unregister()
{
    if (!m_registered)
        return;
    m_registered = false;
    if (m_hasSavedWork) {
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &m_savedWork, 0);
        m_hasSavedWork = false;
    }
    m_hwnd = nullptr;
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

    // Flush with the physical monitor bottom, even though the hidden native
    // taskbar still owns a stale 72px work-area reservation.
    const RECT target{mi.rcMonitor.left,
                      mi.rcMonitor.bottom - m_heightPx,
                      mi.rcMonitor.right,
                      mi.rcMonitor.bottom};
    SetWindowPos(m_hwnd, HWND_TOPMOST,
                 target.left, target.top,
                 target.right - target.left, target.bottom - target.top,
                 SWP_NOACTIVATE);

    // Reserve the work area above the bar. Do not pass SPIF_SENDCHANGE: the
    // hidden shell taskbar listens to WM_SETTINGCHANGE and re-asserts its old
    // work area, which would push maximized windows back under our bar.
    RECT work = mi.rcMonitor;
    work.bottom = target.top;
    SystemParametersInfoW(SPI_SETWORKAREA, 0, &work, 0);
}
