#include "shell/NativeTaskbar.h"

namespace {
struct HiddenEntry {
    HWND hwnd = nullptr;
    LONG_PTR exStyle = 0;
};
QList<HiddenEntry> g_hidden;
} // namespace

QList<HWND> NativeTaskbar::taskbars()
{
    QList<HWND> result;
    EnumWindows(
        [](HWND hwnd, LPARAM lp) -> BOOL {
            auto *out = reinterpret_cast<QList<HWND> *>(lp);
            const QString cls = winutil::windowClass(hwnd);
            if (cls == QStringLiteral("Shell_TrayWnd")
                || cls == QStringLiteral("Shell_SecondaryTrayWnd")) {
                out->append(hwnd);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&result));
    return result;
}

void NativeTaskbar::hide()
{
    // Keep the taskbar window visible (but fully transparent + click-through)
    // rather than SW_HIDE: hiding unloads the XAML tray tree, while the
    // invisible window keeps UI Automation able to open the native overflow
    // panel (third-party icons + their own context menus).
    bool needsWork = false;
    for (int i = g_hidden.size() - 1; i >= 0; --i) {
        HWND hwnd = g_hidden.at(i).hwnd;
        if (!IsWindow(hwnd)) {
            g_hidden.removeAt(i);
            needsWork = true;
            continue;
        }
        const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if ((ex & (WS_EX_LAYERED | WS_EX_TRANSPARENT)) != (WS_EX_LAYERED | WS_EX_TRANSPARENT)) {
            needsWork = true;
        }
    }
    if (!needsWork && !g_hidden.isEmpty())
        return;
    for (HWND hwnd : taskbars()) {
        if (!IsWindow(hwnd))
            continue;
        bool tracked = false;
        for (const HiddenEntry &e : g_hidden) {
            if (e.hwnd == hwnd) {
                tracked = true;
                break;
            }
        }
        if (!tracked) {
            if (!IsWindowVisible(hwnd))
                ShowWindow(hwnd, SW_SHOWNA);
            const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            g_hidden.append({hwnd, ex});
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_LAYERED | WS_EX_TRANSPARENT);
        }
        SetLayeredWindowAttributes(hwnd, 0, 0, LWA_ALPHA);
    }
}

void NativeTaskbar::restore()
{
    for (const HiddenEntry &e : g_hidden) {
        if (!IsWindow(e.hwnd))
            continue;
        SetLayeredWindowAttributes(e.hwnd, 0, 255, LWA_ALPHA);
        SetWindowLongPtrW(e.hwnd, GWL_EXSTYLE, e.exStyle);
        ShowWindow(e.hwnd, SW_SHOW);
    }
    g_hidden.clear();
    for (HWND hwnd : taskbars()) {
        if (IsWindow(hwnd) && !IsWindowVisible(hwnd))
            ShowWindow(hwnd, SW_SHOW);
    }
}

int NativeTaskbar::hiddenCount()
{
    return g_hidden.size();
}
