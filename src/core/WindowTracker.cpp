#include "core/WindowTracker.h"

#include "core/IconProvider.h"
#include "core/WindowFilter.h"
#include "core/WindowRaise.h"

#include <dwmapi.h>

#include <QFileInfo>
#include <QMetaObject>
#include <QSet>
#include <QVariantMap>

#include <chrono>

namespace {

qint64 nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

constexpr wchar_t kShellHookClass[] = L"TenderShellHookWindow";

// EnumWindows-based refresh runs twice a second; cache each process's image
// path so it does not OpenProcess + QueryFullProcessImageName for every
// visible window on every tick.
QString cachedProcessPath(DWORD pid)
{
    static QHash<DWORD, QString> cache;
    const auto it = cache.constFind(pid);
    if (it != cache.constEnd())
        return it.value();
    const QString path = winutil::processPath(pid);
    if (!path.isEmpty()) {
        if (cache.size() > 256)
            cache.clear();
        cache.insert(pid, path);
    }
    return path;
}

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

WindowTracker *WindowTracker::s_eventTarget = nullptr;

WindowTracker::WindowTracker(IconStore *icons, QObject *parent)
    : QObject(parent)
    , m_icons(icons)
{
    // Fallback poll only: window create/destroy/activation arrive through
    // RegisterShellHookWindow and EVENT_SYSTEM_FOREGROUND and trigger a
    // debounced refresh, so the idle wakeup rate can be 1 Hz instead of 2 Hz.
    // Title-only changes (HSHELL_REDRAW) ride the 1 Hz fallback so an app that
    // updates its title frequently cannot keep the taskbar re-rendering.
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &WindowTracker::refreshNow);
    m_eventRefreshTimer.setSingleShot(true);
    m_eventRefreshTimer.setInterval(70);
    connect(&m_eventRefreshTimer, &QTimer::timeout, this, &WindowTracker::refreshNow);
    m_attentionTimer.setSingleShot(true);
    connect(&m_attentionTimer, &QTimer::timeout, this, &WindowTracker::onAttentionTimeout);
}

WindowTracker::~WindowTracker()
{
    if (s_eventTarget == this)
        s_eventTarget = nullptr;
    m_eventRefreshTimer.stop();
    if (m_eventHook)
        UnhookWinEvent(reinterpret_cast<HWINEVENTHOOK>(m_eventHook));
    if (m_shellHookHwnd) {
        DeregisterShellHookWindow(m_shellHookHwnd);
        DestroyWindow(m_shellHookHwnd);
        m_shellHookHwnd = nullptr;
    }
}

QString WindowTracker::iconKeyForExe(const QString &exe) const
{
    if (exe.isEmpty())
        return {};
    const QString cacheKey = exe.toLower();
    const auto it = m_iconKeys.constFind(cacheKey);
    if (it != m_iconKeys.constEnd())
        return it.value();
    const QString key = QStringLiteral("w2_%1").arg(qHash(cacheKey), 0, 16);
    const QImage image = winutil::exeIcon(exe, 256);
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
            if (pid == GetCurrentProcessId()) {
                const auto ownIt = c->self->m_ownWindows.constFind(hwnd);
                if (ownIt == c->self->m_ownWindows.constEnd())
                    return TRUE;
                if (!IsWindowVisible(hwnd))
                    return TRUE;
                Item own;
                own.hwnd = hwnd;
                own.title = ownIt->title;
                own.iconKey = ownIt->iconKey;
                own.active = (GetAncestor(c->foreground, GA_ROOT) == hwnd);
                own.minimized = IsIconic(hwnd) != FALSE;
                c->items.push_back(own);
                return TRUE;
            }

            // Cheap filters first: most top-level windows are invisible,
            // cloaked, tool windows or owned and must not pay for text/class
            // reads on every tick.
            const bool visible = IsWindowVisible(hwnd) != FALSE;
            if (!visible)
                return TRUE;
            DWORD cloaked = 0;
            DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
            if (cloaked)
                return TRUE;
            const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            const bool toolWindow = (exStyle & WS_EX_TOOLWINDOW) != 0;
            const bool appWindow = (exStyle & WS_EX_APPWINDOW) != 0;
            if (toolWindow && !appWindow)
                return TRUE;
            const bool hasOwner = GetWindow(hwnd, GW_OWNER) != nullptr;
            if (hasOwner && !appWindow)
                return TRUE;

            wchar_t titleBuf[512]{};
            GetWindowTextW(hwnd, titleBuf, static_cast<int>(std::size(titleBuf)));
            const QString title = QString::fromWCharArray(titleBuf);
            if (title.trimmed().isEmpty())
                return TRUE;

            RECT rc{};
            GetWindowRect(hwnd, &rc);

            WindowCandidate cand;
            cand.className = winutil::windowClass(hwnd);
            cand.title = title;
            cand.visible = true;
            cand.cloaked = false;
            cand.toolWindow = toolWindow;
            cand.appWindow = appWindow;
            cand.ownProcess = false;
            cand.hasOwner = hasOwner;
            cand.width = rc.right - rc.left;
            cand.height = rc.bottom - rc.top;
            if (!isCandidateWindow(cand))
                return TRUE;

            const QString exe = cachedProcessPath(pid);
            QString iconExe = exe;

            // UWP apps are hosted by ApplicationFrameHost.exe; resolve the
            // real app process through the CoreWindow child.
            if (QFileInfo(exe).fileName().compare(QStringLiteral("ApplicationFrameHost.exe"),
                                                  Qt::CaseInsensitive) == 0) {
                ChildSearch search;
                EnumChildWindows(hwnd, childEnumProc, reinterpret_cast<LPARAM>(&search));
                if (!search.found)
                    return TRUE;
                const QString realExe = cachedProcessPath(search.pid);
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

    QSet<quintptr> alive;
    for (HWND hwnd : current)
        alive.insert(reinterpret_cast<quintptr>(hwnd));
    // Activating a window ends any flash attention, matching the native taskbar.
    for (const Item &item : m_zOrder) {
        if (item.active)
            m_attention.clear(reinterpret_cast<quintptr>(item.hwnd));
    }
    m_attention.prune(alive);
    scheduleAttentionTimer();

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
        const AttentionState attention = m_attention.state(reinterpret_cast<quintptr>(item.hwnd));
        map.insert(QStringLiteral("attention"),
                   attention == AttentionState::Flashing
                       ? QStringLiteral("flashing")
                       : (attention == AttentionState::Highlighted
                              ? QStringLiteral("highlighted")
                              : QString()));
        next.push_back(map);
    }

    if (next != m_windows) {
        m_windows = next;
        emit windowsChanged();
    }
    HWND activeHwnd = nullptr;
    for (const Item &item : m_zOrder) {
        if (item.active) {
            activeHwnd = item.hwnd;
            break;
        }
    }
    if (activeHwnd != m_activeHwnd) {
        m_activeHwnd = activeHwnd;
        emit foregroundChanged();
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

void WindowTracker::registerOwnWindow(HWND hwnd, const QString &title, const QString &iconKey)
{
    if (!hwnd)
        return;
    OwnWindow info;
    info.title = title;
    info.iconKey = iconKey;
    bool changed = false;
    const auto it = m_ownWindows.find(hwnd);
    if (it == m_ownWindows.end()) {
        m_ownWindows.insert(hwnd, info);
        changed = true;
    } else if (it->title != title || it->iconKey != iconKey) {
        *it = info;
        changed = true;
    }
    if (changed && !m_suspended)
        refresh();
}

void WindowTracker::unregisterOwnWindow(HWND hwnd)
{
    if (!hwnd)
        return;
    if (m_ownWindows.remove(hwnd) > 0 && !m_suspended)
        refresh();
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

void CALLBACK WindowTracker::winEventProc(HWINEVENTHOOK, DWORD event, HWND, LONG, LONG, DWORD,
                                          DWORD)
{
    if (event != EVENT_SYSTEM_FOREGROUND)
        return;
    WindowTracker *self = s_eventTarget;
    if (!self)
        return;
    QMetaObject::invokeMethod(
        self, [self]() { self->scheduleEventRefresh(); }, Qt::QueuedConnection);
}

void WindowTracker::scheduleEventRefresh()
{
    if (!m_suspended)
        m_eventRefreshTimer.start();
}

void WindowTracker::startWatching()
{
    createShellHookWindow();
    m_timer.start();
    refresh();

    s_eventTarget = this;
    m_eventHook = SetWinEventHook(
        EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
        &WindowTracker::winEventProc, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
}

void WindowTracker::createShellHookWindow()
{
    if (m_shellHookHwnd)
        return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &WindowTracker::shellHookWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kShellHookClass;
    RegisterClassExW(&wc);
    m_shellHookHwnd = CreateWindowExW(0, kShellHookClass, L"Tender Shell Hook", WS_OVERLAPPED,
                                      0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);
    if (!m_shellHookHwnd)
        return;
    SetWindowLongPtrW(m_shellHookHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    m_shellHookMessage = RegisterWindowMessageW(L"SHELLHOOK");
    if (!RegisterShellHookWindow(m_shellHookHwnd)) {
        DestroyWindow(m_shellHookHwnd);
        m_shellHookHwnd = nullptr;
    }
}

LRESULT CALLBACK WindowTracker::shellHookWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    auto *self = reinterpret_cast<WindowTracker *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self && msg == self->m_shellHookMessage) {
        self->handleShellHook(static_cast<quintptr>(wParam), reinterpret_cast<HWND>(lParam));
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void WindowTracker::handleShellHook(quintptr eventCode, HWND hwnd)
{
    if (!hwnd)
        return;
    const quintptr key = reinterpret_cast<quintptr>(hwnd);
    if (eventCode == HSHELL_FLASH) {
        const bool changed = m_attention.onFlash(key, nowMs());
        scheduleAttentionTimer();
        if (changed)
            refreshNow();
    } else if (eventCode == HSHELL_REDRAW) {
        if (m_attention.activeFor(key)) {
            m_attention.onRedraw(key, nowMs());
            scheduleAttentionTimer();
        }
    } else if (eventCode == HSHELL_WINDOWACTIVATED || eventCode == HSHELL_WINDOWDESTROYED) {
        if (m_attention.clear(key)) {
            scheduleAttentionTimer();
            refreshNow();
        }
        scheduleEventRefresh();
    } else if (eventCode == HSHELL_WINDOWCREATED || eventCode == HSHELL_WINDOWREPLACED) {
        scheduleEventRefresh();
    }
}

void WindowTracker::scheduleAttentionTimer()
{
    const auto deadline = m_attention.nextDeadline();
    if (!deadline) {
        m_attentionTimer.stop();
        return;
    }
    const qint64 delay = qMax<qint64>(0, *deadline - nowMs()) + 10;
    m_attentionTimer.start(static_cast<int>(qMin<qint64>(delay, 60000)));
}

void WindowTracker::onAttentionTimeout()
{
    const QList<quintptr> changed = m_attention.tick(nowMs());
    scheduleAttentionTimer();
    if (!changed.isEmpty())
        refreshNow();
}

void WindowTracker::activateWindow(HWND hwnd)
{
    // Robust activation: restores minimized windows, works around the Windows
    // foreground lock (AllowSetForegroundWindow + AttachThreadInput + topmost
    // round-trip) so "activating a window" always puts it on top.
    winraise::raiseWindow(hwnd);
}

void WindowTracker::minimizeWindow(HWND hwnd)
{
    if (!hwnd || !IsWindow(hwnd))
        return;
    // Use the same WM_SYSCOMMAND path as the native taskbar instead of
    // ShowWindow(SW_MINIMIZE): apps that animate minimize (e.g. Breezer's
    // WindowShell fade) intercept SC_MINIMIZE, and DefWindowProc minimizes
    // every other window as usual.
    if (!PostMessageW(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0))
        ShowWindow(hwnd, SW_MINIMIZE);
}
