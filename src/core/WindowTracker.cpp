#include "core/WindowTracker.h"

#include "core/IconProvider.h"
#include "core/WindowFilter.h"

#include <dwmapi.h>

#include <QFileInfo>
#include <QVariantMap>

namespace {

struct ChildSearch {
    DWORD pid = 0;
    bool found = false;
};

BOOL CALLBACK childEnumProc(HWND hwnd, LPARAM lp)
{
    auto *ctx = reinterpret_cast<ChildSearch *>(lp);
    if (winutil::windowClass(hwnd) == QStringLiteral("Windows.UI.Core.CoreWindow")) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != 0) {
            ctx->pid = pid;
            ctx->found = true;
            return FALSE;
        }
    }
    return TRUE;
}

} // namespace

WindowTracker::WindowTracker(IconStore *icons, QObject *parent)
    : QObject(parent)
    , m_icons(icons)
{
    m_timer.setInterval(500);
    connect(&m_timer, &QTimer::timeout, this, &WindowTracker::refreshNow);
}

WindowTracker::~WindowTracker()
{
    if (m_eventHook)
        UnhookWinEvent(reinterpret_cast<HWINEVENTHOOK>(m_eventHook));
}

QString WindowTracker::iconKeyForExe(const QString &exe) const
{
    if (exe.isEmpty())
        return {};
    const QString cacheKey = exe.toLower();
    const auto it = m_iconKeys.constFind(cacheKey);
    if (it != m_iconKeys.constEnd())
        return it.value();
    const QString key = QStringLiteral("w%1").arg(qHash(cacheKey), 0, 16);
    const QImage image = winutil::exeIcon(exe, 32);
    if (!image.isNull())
        m_icons->setImage(key, image);
    m_iconKeys.insert(cacheKey, key);
    return key;
}

QList<WindowTracker::Item> WindowTracker::enumerate() const
{
    struct Ctx {
        const WindowTracker *self;
        QList<Item> items;
        HWND foreground = nullptr;
    } ctx;
    ctx.self = this;
    ctx.foreground = GetForegroundWindow();

    EnumWindows(
        [](HWND hwnd, LPARAM lp) -> BOOL {
            auto *c = reinterpret_cast<Ctx *>(lp);

            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            if (pid == GetCurrentProcessId())
                return TRUE;

            wchar_t titleBuf[512]{};
            GetWindowTextW(hwnd, titleBuf, static_cast<int>(std::size(titleBuf)));
            const QString title = QString::fromWCharArray(titleBuf);

            RECT rc{};
            GetWindowRect(hwnd, &rc);

            const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            DWORD cloaked = 0;
            DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));

            WindowCandidate cand;
            cand.className = winutil::windowClass(hwnd);
            cand.title = title;
            cand.visible = IsWindowVisible(hwnd) != FALSE;
            cand.cloaked = cloaked != 0;
            cand.toolWindow = (exStyle & WS_EX_TOOLWINDOW) != 0;
            cand.appWindow = (exStyle & WS_EX_APPWINDOW) != 0;
            cand.ownProcess = false;
            cand.hasOwner = GetWindow(hwnd, GW_OWNER) != nullptr;
            cand.width = rc.right - rc.left;
            cand.height = rc.bottom - rc.top;
            if (!isCandidateWindow(cand))
                return TRUE;

            const QString exe = winutil::processPath(pid);
            QString iconExe = exe;

            // UWP apps are hosted by ApplicationFrameHost.exe; resolve the
            // real app process through the CoreWindow child.
            if (QFileInfo(exe).fileName().compare(QStringLiteral("ApplicationFrameHost.exe"),
                                                  Qt::CaseInsensitive) == 0) {
                ChildSearch search;
                EnumChildWindows(hwnd, childEnumProc, reinterpret_cast<LPARAM>(&search));
                if (!search.found)
                    return TRUE;
                const QString realExe = winutil::processPath(search.pid);
                if (QFileInfo(realExe).fileName().compare(
                        QStringLiteral("ApplicationFrameHost.exe"), Qt::CaseInsensitive) != 0)
                    iconExe = realExe;
            }

            Item item;
            item.hwnd = hwnd;
            item.title = title.trimmed();
            item.iconKey = c->self->iconKeyForExe(iconExe);
            item.active = (GetAncestor(c->foreground, GA_ROOT) == hwnd);
            item.minimized = IsIconic(hwnd) != FALSE;
            c->items.push_back(item);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));

    return ctx.items;
}

QVariantList WindowTracker::refresh()
{
    m_zOrder = enumerate();

    // Current hwnd set
    QSet<HWND> current;
    for (const Item &item : m_zOrder)
        current.insert(item.hwnd);

    // Update stable taskbar order.
    for (int i = m_order.size() - 1; i >= 0; --i) {
        if (!current.contains(m_order.at(i)))
            m_order.removeAt(i);
    }
    for (const Item &item : m_zOrder) {
        if (!m_order.contains(item.hwnd))
            m_order.append(item.hwnd);
    }

    QHash<HWND, Item> byHwnd;
    for (const Item &item : m_zOrder)
        byHwnd.insert(item.hwnd, item);

    QVariantList next;
    for (HWND hwnd : m_order) {
        const auto it = byHwnd.constFind(hwnd);
        if (it == byHwnd.constEnd())
            continue;
        const Item &item = it.value();
        QVariantMap map;
        map.insert(QStringLiteral("hwnd"), winutil::hwndToString(item.hwnd));
        map.insert(QStringLiteral("title"), item.title);
        map.insert(QStringLiteral("iconKey"), item.iconKey);
        map.insert(QStringLiteral("active"), item.active);
        map.insert(QStringLiteral("minimized"), item.minimized);
        next.push_back(map);
    }

    if (next != m_windows) {
        m_windows = next;
        emit windowsChanged();
    }
    return m_windows;
}

QVariantList WindowTracker::snapshotForSwitcher()
{
    if (m_zOrder.isEmpty())
        refresh();
    else
        refresh();

    QVariantList out;
    auto push = [&out](const Item &item) {
        QVariantMap map;
        map.insert(QStringLiteral("hwnd"), winutil::hwndToString(item.hwnd));
        map.insert(QStringLiteral("title"), item.title);
        map.insert(QStringLiteral("iconKey"), item.iconKey);
        out.push_back(map);
    };
    // Active window first, then remaining in z-order.
    for (const Item &item : m_zOrder) {
        if (item.active)
            push(item);
    }
    for (const Item &item : m_zOrder) {
        if (!item.active)
            push(item);
    }
    return out;
}

void WindowTracker::refreshNow()
{
    if (!m_suspended)
        refresh();
}

void WindowTracker::setSuspended(bool suspended)
{
    m_suspended = suspended;
}

void WindowTracker::moveWindow(const QString &hwndStr, int toIndex)
{
    const HWND hwnd = winutil::stringToHwnd(hwndStr);
    if (!hwnd)
        return;
    refresh();
    const int from = m_order.indexOf(hwnd);
    if (from < 0)
        return;
    toIndex = qBound(0, toIndex, m_order.size() - 1);
    if (from == toIndex)
        return;
    m_order.move(from, toIndex);
    refresh();
}

void WindowTracker::startWatching()
{
    m_timer.start();
    refresh();

    m_eventHook = SetWinEventHook(
        EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
        [](HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
            // Posted to the thread message queue by WinEvent; refresh via timer is fine.
        },
        0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    // A lightweight foreground watcher is not a QObject slot; rely on the
    // 500ms timer for background updates, plus immediate refreshes from
    // controller actions (show/hide switcher, taskbar clicks).
}

void WindowTracker::activateWindow(HWND hwnd)
{
    if (!hwnd || !IsWindow(hwnd))
        return;
    if (IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    if (GetForegroundWindow() == hwnd)
        return;
    const HWND fg = GetForegroundWindow();
    const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    const DWORD curThread = GetCurrentThreadId();
    const bool attached = fgThread && fgThread != curThread
        && AttachThreadInput(curThread, fgThread, TRUE);
    if (!SetForegroundWindow(hwnd)) {
        BringWindowToTop(hwnd);
        SetActiveWindow(hwnd);
    }
    if (attached)
        AttachThreadInput(curThread, fgThread, FALSE);
}

void WindowTracker::minimizeWindow(HWND hwnd)
{
    if (hwnd && IsWindow(hwnd))
        ShowWindow(hwnd, SW_MINIMIZE);
}
