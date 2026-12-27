#include "shell/ShellControllerSupport.h"

#include <dwmapi.h>
#include <shellapi.h>

#include <QPointF>
#include <QWindow>

namespace tendershell {

bool shellLaunchPath(const QString &file, const QString &params, DWORD *pidOut)
{
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = L"open";
    const std::wstring wfile = file.toStdWString();
    const std::wstring wparams = params.toStdWString();
    sei.lpFile = wfile.c_str();
    sei.lpParameters = params.isEmpty() ? nullptr : wparams.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei))
        return false;
    if (sei.hProcess) {
        if (pidOut)
            *pidOut = GetProcessId(sei.hProcess);
        CloseHandle(sei.hProcess);
    }
    return true;
}

void forceForeground(QWindow *window)
{
    if (!window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    else
        ShowWindow(hwnd, SW_SHOW);
    const HWND fg = GetForegroundWindow();
    const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    const DWORD curThread = GetCurrentThreadId();
    const bool attached = fgThread && fgThread != curThread
        && AttachThreadInput(curThread, fgThread, TRUE);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    if (GetForegroundWindow() != hwnd)
        SwitchToThisWindow(hwnd, TRUE);
    if (attached)
        AttachThreadInput(curThread, fgThread, FALSE);
    // Background processes are often denied SetForegroundWindow (Win+E/Win+R
    // arrive through the keyboard hook). For normal windows, a brief topmost
    // round-trip reliably raises them above the current foreground window;
    // topmost Tender windows (Start/taskbar) must keep their WS_EX_TOPMOST.
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (!(exStyle & WS_EX_TOPMOST)) {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetForegroundWindow(hwnd);
    }
    window->requestActivate();
}

QEasingCurve metroCurve()
{
    QEasingCurve curve(QEasingCurve::BezierSpline);
    curve.addCubicBezierSegment(QPointF(0.1, 0.9), QPointF(0.2, 1.0), QPointF(1.0, 1.0));
    return curve;
}

bool enableShutdownPrivilege()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return false;
    LUID luid{};
    bool ok = false;
    if (LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &luid)) {
        TOKEN_PRIVILEGES tp{};
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Luid = luid;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        ok = AdjustTokenPrivileges(token, FALSE, &tp, sizeof(tp), nullptr, nullptr) != FALSE
            && GetLastError() == ERROR_SUCCESS;
    }
    CloseHandle(token);
    return ok;
}

bool isFullscreenOnMonitor(HWND window, HMONITOR monitor)
{
    if (!window || !IsWindow(window) || !IsWindowVisible(window) || IsIconic(window))
        return false;
    if (winutil::isWindowOurs(window))
        return false;
    const QString cls = winutil::windowClass(window);
    if (cls == QStringLiteral("Progman") || cls == QStringLiteral("WorkerW")
        || cls == QStringLiteral("Shell_TrayWnd")
        || cls == QStringLiteral("Shell_SecondaryTrayWnd")
        || cls == QStringLiteral("TopLevelWindowForOverflowXamlIsland"))
        return false;
    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))
        && cloaked)
        return false;
    // 注意：Chromium/Edge 的 HTML5 视频全屏会同时置 WS_MAXIMIZE（IsZoomed 为真），
    // 所以不能仅凭 IsZoomed 排除；普通最大化窗口的工作区不覆盖任务栏，下面的 covers 判定会挡住它。
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!monitor || !GetMonitorInfoW(monitor, &mi))
        return false;
    RECT bounds{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds)))
        || bounds.right <= bounds.left || bounds.bottom <= bounds.top) {
        if (!GetWindowRect(window, &bounds))
            return false;
    }
    constexpr int tolerance = 2;
    const RECT &screen = mi.rcMonitor;
    const bool covers = bounds.left <= screen.left + tolerance
        && bounds.top <= screen.top + tolerance
        && bounds.right >= screen.right - tolerance
        && bounds.bottom >= screen.bottom - tolerance;
    if (!covers)
        return false;
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    return (style & WS_POPUP) != 0 || (style & WS_CAPTION) != WS_CAPTION;
}

QPoint clampWindowPos(const QPoint &pos, const QRect &avail, int w, int h)
{
    const int maxX = qMax(avail.x(), avail.x() + avail.width() - w);
    const int maxY = qMax(avail.y(), avail.y() + avail.height() - h);
    return QPoint(qBound(avail.x(), pos.x(), maxX),
                  qBound(avail.y(), pos.y(), maxY));
}

} // namespace tendershell
