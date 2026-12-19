#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "core/WindowRaise.h"

#include <windows.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QPointer>
#include <QSet>
#include <QTimer>

#include <memory>

namespace winraise {

namespace {

QString className(HWND hwnd)
{
    wchar_t buf[128] = {};
    const int n = GetClassNameW(hwnd, buf, 127);
    return QString::fromWCharArray(buf, n);
}

bool isShellClass(const QString &cls)
{
    return cls == QStringLiteral("Progman") || cls == QStringLiteral("WorkerW")
        || cls == QStringLiteral("Shell_TrayWnd")
        || cls == QStringLiteral("Shell_SecondaryTrayWnd")
        || cls == QStringLiteral("Windows.UI.Core.CoreWindow")
        || cls == QStringLiteral("TaskListThumbnailWnd")
        || cls == QStringLiteral("ForegroundStaging")
        || cls == QStringLiteral("MultitaskingViewFrame")
        || cls == QStringLiteral("SysShadow")
        || cls == QStringLiteral("IME")
        || cls == QStringLiteral("MSCTFIME UI");
}

bool isAppWindowImpl(HWND hwnd)
{
    if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd))
        return false;
    if (GetAncestor(hwnd, GA_ROOT) != hwnd)
        return false;
    if (winutil::isWindowOurs(hwnd))
        return false;
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW)
        return false;
    if (ex & WS_EX_NOACTIVATE)
        return false;
    if (GetWindow(hwnd, GW_OWNER))
        return false;
    const QString cls = className(hwnd);
    if (isShellClass(cls))
        return false;
    RECT rect{};
    if (!GetWindowRect(hwnd, &rect))
        return false;
    if (rect.right - rect.left < 40 || rect.bottom - rect.top < 40)
        return false;
    return true;
}

struct LaunchWatch {
    QSet<quintptr> before;
    QSet<quintptr> raised;
    DWORD pid = 0;
    qint64 started = 0;
    qint64 deadline = 0;
};

void watchStep(std::shared_ptr<LaunchWatch> state)
{
    if (!state || !QCoreApplication::instance())
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QList<HWND> candidates;
    EnumWindows(
        [](HWND hwnd, LPARAM lp) -> BOOL {
            auto *list = reinterpret_cast<QList<HWND> *>(lp);
            if (isAppWindowImpl(hwnd))
                list->append(hwnd);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&candidates));

    for (HWND hwnd : candidates) {
        const quintptr key = reinterpret_cast<quintptr>(hwnd);
        if (state->raised.contains(key))
            continue;
        DWORD windowPid = 0;
        GetWindowThreadProcessId(hwnd, &windowPid);
        const bool newWindow = !state->before.contains(key);
        const bool pidMatch = state->pid != 0 && windowPid == state->pid;
        if (!newWindow && !pidMatch)
            continue;
        // Give a brand-new window a beat to finish creating its frame/title.
        if (now - state->started < 60)
            continue;
        state->raised.insert(key);
        raiseWindow(hwnd);
    }

    if (now < state->deadline) {
        QTimer::singleShot(35, QCoreApplication::instance(), [state]() { watchStep(state); });
    }
}

} // namespace

QString windowTitle(HWND hwnd)
{
    wchar_t buf[512] = {};
    const int n = GetWindowTextW(hwnd, buf, 511);
    return QString::fromWCharArray(buf, n);
}

bool isAppWindow(HWND hwnd)
{
    return isAppWindowImpl(hwnd);
}

QList<HWND> snapshotAppWindows()
{
    QList<HWND> out;
    EnumWindows(
        [](HWND hwnd, LPARAM lp) -> BOOL {
            if (isAppWindowImpl(hwnd))
                reinterpret_cast<QList<HWND> *>(lp)->append(hwnd);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&out));
    return out;
}

void allowAnyForeground()
{
    AllowSetForegroundWindow(ASFW_ANY);
}

void raiseWindow(HWND hwnd)
{
    if (!hwnd || !IsWindow(hwnd))
        return;
    if (IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    if (!IsWindowVisible(hwnd))
        ShowWindow(hwnd, SW_SHOW);
    AllowSetForegroundWindow(ASFW_ANY);

    const HWND fg = GetForegroundWindow();
    if (fg == hwnd) {
        BringWindowToTop(hwnd);
        return;
    }
    const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    const DWORD targetThread = GetWindowThreadProcessId(hwnd, nullptr);
    const DWORD curThread = GetCurrentThreadId();
    const bool attachFg = fgThread && fgThread != curThread
        && AttachThreadInput(curThread, fgThread, TRUE);
    const bool attachTarget = targetThread && targetThread != curThread
        && targetThread != fgThread && AttachThreadInput(curThread, targetThread, TRUE);

    if (IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    SetActiveWindow(hwnd);
    if (GetForegroundWindow() != hwnd) {
        // Topmost round-trip is the reliable fallback when the foreground lock
        // denies SetForegroundWindow even with thread input attached.
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetForegroundWindow(hwnd);
    }
    if (GetForegroundWindow() != hwnd)
        SwitchToThisWindow(hwnd, TRUE);

    if (attachTarget)
        AttachThreadInput(curThread, targetThread, FALSE);
    if (attachFg)
        AttachThreadInput(curThread, fgThread, FALSE);
}

bool launchAndRaise(const std::function<bool(DWORD *pid)> &launcher)
{
    if (!launcher)
        return false;
    auto state = std::make_shared<LaunchWatch>();
    const QList<HWND> before = snapshotAppWindows();
    state->before.reserve(before.size());
    for (HWND hwnd : before)
        state->before.insert(reinterpret_cast<quintptr>(hwnd));
    state->started = QDateTime::currentMSecsSinceEpoch();
    state->deadline = state->started + 2800;

    allowAnyForeground();
    DWORD pid = 0;
    const bool ok = launcher(&pid);
    if (!ok)
        return false;
    state->pid = pid;
    if (!QCoreApplication::instance())
        return true;
    // Wait one beat so the new process has a chance to create its first window.
    QTimer::singleShot(40, QCoreApplication::instance(), [state]() { watchStep(state); });
    return true;
}

} // namespace winraise
