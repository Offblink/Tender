#include "core/CaptureWindowList.h"

#include "core/ScreenSnapshot.h"

#include <QFileInfo>
#include <QStringList>

#include <dwmapi.h>
#include <objbase.h>
#include <windows.h>

namespace {

bool isShellClass(const QString &className)
{
    static const QStringList shellClasses = {
        QStringLiteral("Progman"),
        QStringLiteral("WorkerW"),
        QStringLiteral("Shell_TrayWnd"),
        QStringLiteral("Shell_SecondaryTrayWnd"),
    };
    return shellClasses.contains(className);
}

QString windowTitle(HWND hwnd)
{
    const int len = GetWindowTextLengthW(hwnd);
    if (len <= 0)
        return QString();
    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    const int got = GetWindowTextW(hwnd, buf.data(), len + 1);
    return QString::fromWCharArray(buf.data(), got);
}

QString windowClass(HWND hwnd)
{
    wchar_t buf[256]{};
    const int got = GetClassNameW(hwnd, buf, 256);
    return QString::fromWCharArray(buf, got);
}

QString processName(DWORD pid)
{
    if (!pid)
        return QString();
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!handle)
        return QString();
    wchar_t buf[MAX_PATH]{};
    DWORD size = MAX_PATH;
    QString result;
    if (QueryFullProcessImageNameW(handle, 0, buf, &size))
        result = QFileInfo(QString::fromWCharArray(buf, static_cast<int>(size))).fileName();
    CloseHandle(handle);
    return result;
}

bool isCloaked(HWND hwnd)
{
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))))
        return cloaked != 0;
    return false;
}

bool onCurrentVirtualDesktop(HWND hwnd)
{
    static const CLSID clsid = []() {
        CLSID id{};
        CLSIDFromString(L"{aa509086-5ca9-4c25-8f95-589d3c07b48a}", &id);
        return id;
    }();
    static const IID iid = []() {
        IID id{};
        IIDFromString(L"{a5cd92ff-29be-454c-8d04-d82879fb3f1b}", &id); // IVirtualDesktopManager
        return id;
    }();
    struct Vdm : IUnknown {
        virtual HRESULT STDMETHODCALLTYPE IsWindowOnCurrentVirtualDesktop(HWND, BOOL *) = 0;
    };
    Vdm *manager = nullptr;
    if (FAILED(CoCreateInstance(clsid, nullptr, CLSCTX_LOCAL_SERVER, iid,
                                reinterpret_cast<void **>(&manager))) || !manager)
        return true; // unavailable: skip the filter
    BOOL onCurrent = TRUE;
    const HRESULT hr = manager->IsWindowOnCurrentVirtualDesktop(hwnd, &onCurrent);
    manager->Release();
    if (FAILED(hr))
        return true;
    return onCurrent != FALSE;
}

struct EnumContext {
    QVector<CaptureWindowInfo> list;
    DWORD ownPid = GetCurrentProcessId();
    const QSet<quintptr> *excludedOwn = nullptr;
    int zorder = 0;
};

BOOL CALLBACK enumProc(HWND hwnd, LPARAM lParam)
{
    auto *ctx = reinterpret_cast<EnumContext *>(lParam);
    if (!ctx)
        return TRUE;
    const int z = ctx->zorder++;
    const bool visible = IsWindowVisible(hwnd) != FALSE;
    if (!visible)
        return TRUE;
    const bool cloaked = isCloaked(hwnd);
    const bool minimized = IsIconic(hwnd) != FALSE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    const bool own = pid == ctx->ownPid;
    // Own-process windows are skipped unless the caller supplied an explicit
    // exclusion set that leaves them out (Tender's real app windows stay
    // capturable while shell surfaces are excluded).
    const bool ownSkip = own
        && (!ctx->excludedOwn
            || ctx->excludedOwn->contains(reinterpret_cast<quintptr>(hwnd)));
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    const bool tool = (exStyle & WS_EX_TOOLWINDOW) != 0;
    const bool hasOwner = GetWindow(hwnd, GW_OWNER) != nullptr;
    const QString className = windowClass(hwnd);
    const QString title = windowTitle(hwnd);
    RECT wr{};
    GetWindowRect(hwnd, &wr);
    const int width = wr.right - wr.left;
    const int height = wr.bottom - wr.top;
    if (!CaptureWindowList::isCandidate(visible, cloaked, minimized, ownSkip, tool, width, height,
                                        className, title, hasOwner))
        return TRUE;
    if (!onCurrentVirtualDesktop(hwnd))
        return TRUE;

    QRect frame = ScreenSnapshot::windowFrameRect(reinterpret_cast<quintptr>(hwnd));
    if (!frame.isValid() || frame.isEmpty())
        frame = QRect(wr.left, wr.top, width, height);

    CaptureWindowInfo info;
    info.hwnd = reinterpret_cast<quintptr>(hwnd);
    info.process = processName(pid);
    info.title = title.isEmpty() ? (info.process.isEmpty() ? className : info.process) : title;
    info.className = className;
    info.rect = frame;
    info.zorder = z;
    info.pid = pid;
    info.dialog = hasOwner && (exStyle & WS_EX_DLGMODALFRAME);
    ctx->list.push_back(info);
    return TRUE;
}

} // namespace

bool CaptureWindowList::isCandidate(bool isVisible, bool cloaked, bool minimized, bool ownProcess,
                                    bool toolWindow, int width, int height, const QString &className,
                                    const QString &title, bool hasOwner)
{
    Q_UNUSED(hasOwner);
    if (!isVisible || cloaked || minimized || ownProcess)
        return false;
    if (width <= 0 || height <= 0)
        return false;
    if (isShellClass(className))
        return false;
    if (toolWindow && title.trimmed().isEmpty())
        return false;
    return true;
}

QVector<CaptureWindowInfo> CaptureWindowList::enumerate(const QSet<quintptr> &excludedOwnHwnds)
{
    EnumContext ctx;
    ctx.excludedOwn = excludedOwnHwnds.isEmpty() ? nullptr : &excludedOwnHwnds;
    EnumWindows(enumProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.list;
}

QVariantList CaptureWindowList::toVariantList(const QVector<CaptureWindowInfo> &list)
{
    QVariantList out;
    out.reserve(list.size());
    for (const CaptureWindowInfo &info : list) {
        QVariantMap map;
        map.insert(QStringLiteral("hwnd"), QVariant::fromValue<qulonglong>(info.hwnd));
        map.insert(QStringLiteral("title"), info.title);
        map.insert(QStringLiteral("process"), info.process);
        map.insert(QStringLiteral("className"), info.className);
        map.insert(QStringLiteral("x"), info.rect.x());
        map.insert(QStringLiteral("y"), info.rect.y());
        map.insert(QStringLiteral("w"), info.rect.width());
        map.insert(QStringLiteral("h"), info.rect.height());
        map.insert(QStringLiteral("zorder"), info.zorder);
        map.insert(QStringLiteral("pid"), info.pid);
        map.insert(QStringLiteral("dialog"), info.dialog);
        out.push_back(map);
    }
    return out;
}

int CaptureWindowList::indexAt(const QVector<CaptureWindowInfo> &list, const QPoint &physicalPoint)
{
    for (int i = 0; i < list.size(); ++i) {
        if (list.at(i).rect.contains(physicalPoint))
            return i;
    }
    return -1;
}

int CaptureWindowList::indexOfHwnd(const QVector<CaptureWindowInfo> &list, quintptr hwnd)
{
    for (int i = 0; i < list.size(); ++i) {
        if (list.at(i).hwnd == hwnd)
            return i;
    }
    return -1;
}
