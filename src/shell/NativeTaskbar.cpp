#include "shell/NativeTaskbar.h"

namespace {
int g_hiddenCount = 0;
}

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
    int count = 0;
    for (HWND hwnd : taskbars()) {
        if (IsWindowVisible(hwnd)) {
            ShowWindow(hwnd, SW_HIDE);
            ++count;
        }
    }
    g_hiddenCount = count;
}

void NativeTaskbar::restore()
{
    for (HWND hwnd : taskbars()) {
        if (!IsWindowVisible(hwnd))
            ShowWindow(hwnd, SW_SHOW);
    }
    g_hiddenCount = 0;
}

int NativeTaskbar::hiddenCount()
{
    return g_hiddenCount;
}
