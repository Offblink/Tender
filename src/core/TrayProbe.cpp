#include "core/TrayProbe.h"

#include "core/FolderAssociation.h"

#include <UIAutomation.h>
#include <windows.h>

#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QSet>
#include <QThread>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <thread>

namespace {

class ComScope
{
public:
    ComScope()
    {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        m_uninit = SUCCEEDED(hr);
    }
    ~ComScope()
    {
        if (m_uninit)
            CoUninitialize();
    }

private:
    bool m_uninit = false;
};

void trayDebugLog(const QString &message)
{
    const QByteArray path = qgetenv("TENDER_TRAY_LOG");
    if (path.isEmpty())
        return;
    QFile file(QString::fromLocal8Bit(path));
    if (!file.open(QIODevice::Append | QIODevice::Text))
        return;
    file.write(QByteArray::number(QDateTime::currentMSecsSinceEpoch()));
    file.write(" ", 1);
    file.write(message.toUtf8());
    file.write("\n", 1);
}

QString bstrText(BSTR value)
{
    if (!value)
        return {};
    const QString out = QString::fromWCharArray(value, SysStringLen(value));
    SysFreeString(value);
    return out;
}

IUIAutomation *createUia()
{
    IUIAutomation *uia = nullptr;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&uia)))
        || !uia)
        return nullptr;
    return uia;
}

IUIAutomationElement *elementFromWindow(IUIAutomation *uia, HWND hwnd)
{
    if (!uia || !hwnd || !IsWindow(hwnd))
        return nullptr;
    IUIAutomationElement *el = nullptr;
    if (FAILED(uia->ElementFromHandle(hwnd, &el)))
        return nullptr;
    return el;
}

bool elementInvokable(IUIAutomationElement *el)
{
    if (!el)
        return false;
    IUIAutomationInvokePattern *invoke = nullptr;
    const bool ok = SUCCEEDED(el->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke)))
        && invoke;
    if (invoke)
        invoke->Release();
    return ok;
}

bool invokeElement(IUIAutomationElement *el)
{
    if (!el)
        return false;
    IUIAutomationInvokePattern *invoke = nullptr;
    if (FAILED(el->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke))) || !invoke)
        return false;
    const HRESULT hr = invoke->Invoke();
    invoke->Release();
    return SUCCEEDED(hr);
}

QVariantMap itemFromElement(IUIAutomationElement *el, bool resident)
{
    QVariantMap map;
    const QString name = bstrText([&el]() {
        BSTR raw = nullptr;
        el->get_CurrentName(&raw);
        return raw;
    }());
    const QString aid = bstrText([&el]() {
        BSTR raw = nullptr;
        el->get_CurrentAutomationId(&raw);
        return raw;
    }());
    const QString cls = bstrText([&el]() {
        BSTR raw = nullptr;
        el->get_CurrentClassName(&raw);
        return raw;
    }());
    CONTROLTYPEID controlType = 0;
    el->get_CurrentControlType(&controlType);
    RECT rect{};
    el->get_CurrentBoundingRectangle(&rect);
    BOOL enabled = FALSE;
    el->get_CurrentIsEnabled(&enabled);
    BOOL offscreen = FALSE;
    el->get_CurrentIsOffscreen(&offscreen);
    map.insert(QStringLiteral("name"), name);
    map.insert(QStringLiteral("label"), TrayProbe::displayLabel(name));
    map.insert(QStringLiteral("automationId"), aid);
    map.insert(QStringLiteral("className"), cls);
    map.insert(QStringLiteral("controlType"), int(controlType));
    map.insert(QStringLiteral("x"), int(rect.left));
    map.insert(QStringLiteral("y"), int(rect.top));
    map.insert(QStringLiteral("w"), int(rect.right - rect.left));
    map.insert(QStringLiteral("h"), int(rect.bottom - rect.top));
    map.insert(QStringLiteral("invokable"), elementInvokable(el));
    map.insert(QStringLiteral("enabled"), enabled != FALSE);
    map.insert(QStringLiteral("offscreen"), offscreen != FALSE);
    map.insert(QStringLiteral("resident"), resident);
    return map;
}

bool isTrayItemElement(IUIAutomationElement *el)
{
    if (!el)
        return false;
    const QString aid = bstrText([&el]() {
        BSTR raw = nullptr;
        el->get_CurrentAutomationId(&raw);
        return raw;
    }());
    if (aid == QStringLiteral("SystemTrayIcon") || aid == QStringLiteral("NotifyItemIcon"))
        return true;
    const QString cls = bstrText([&el]() {
        BSTR raw = nullptr;
        el->get_CurrentClassName(&raw);
        return raw;
    }());
    return cls.startsWith(QStringLiteral("SystemTray."));
}

/// Depth-first walk with the control view walker. `visit` returns true to stop.
void walkTree(IUIAutomation *uia, IUIAutomationElement *root, int maxDepth,
              const std::function<bool(IUIAutomationElement *, int)> &visit)
{
    if (!uia || !root)
        return;
    IUIAutomationTreeWalker *walker = nullptr;
    if (FAILED(uia->get_ControlViewWalker(&walker)) || !walker)
        return;
    std::function<bool(IUIAutomationElement *, int)> step =
        [&](IUIAutomationElement *el, int depth) -> bool {
        if (!el || depth > maxDepth)
            return false;
        if (visit(el, depth))
            return true;
        IUIAutomationElement *child = nullptr;
        if (SUCCEEDED(walker->GetFirstChildElement(el, &child)) && child) {
            int count = 0;
            while (child && count < 200) {
                const bool stop = step(child, depth + 1);
                if (stop) {
                    child->Release();
                    return true;
                }
                IUIAutomationElement *next = nullptr;
                if (SUCCEEDED(walker->GetNextSiblingElement(child, &next)) && next) {
                    child->Release();
                    child = next;
                } else {
                    child->Release();
                    child = nullptr;
                }
                ++count;
            }
        }
        return false;
    };
    step(root, 0);
    walker->Release();
}

QVariantList collectItemsInWindow(IUIAutomation *uia, HWND hwnd, bool resident)
{
    QVariantList items;
    IUIAutomationElement *root = elementFromWindow(uia, hwnd);
    if (!root)
        return items;
    walkTree(uia, root, 8, [&](IUIAutomationElement *el, int) {
        if (!isTrayItemElement(el))
            return false;
        const QVariantMap item = itemFromElement(el, resident);
        const QString name = item.value(QStringLiteral("name")).toString();
        if (name.isEmpty())
            return false;
        items.append(item);
        return false;
    });
    root->Release();
    return TrayProbe::dedupeItems(items);
}

HWND overflowWindow()
{
    return FindWindowW(L"TopLevelWindowForOverflowXamlIsland", nullptr);
}

bool overflowVisible()
{
    const HWND w = overflowWindow();
    return w && IsWindowVisible(w);
}

IUIAutomationElement *findChevron(IUIAutomation *uia, IUIAutomationElement **trayRootOut)
{
    const HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!tray)
        return nullptr;
    IUIAutomationElement *root = elementFromWindow(uia, tray);
    if (!root)
        return nullptr;
    IUIAutomationElement *found = nullptr;
    walkTree(uia, root, 8, [&](IUIAutomationElement *el, int) {
        if (found)
            return true;
        const QString aid = bstrText([&el]() {
            BSTR raw = nullptr;
            el->get_CurrentAutomationId(&raw);
            return raw;
        }());
        if (aid != QStringLiteral("SystemTrayIcon"))
            return false;
        if (!elementInvokable(el))
            return false;
        RECT rect{};
        el->get_CurrentBoundingRectangle(&rect);
        const int w = int(rect.right - rect.left);
        // The hidden-icons chevron is the first narrow SystemTrayIcon button
        // in the tray tree (Win11 build 26xxx: "SystemTray.NormalButton").
        if (w > 0 && w < 72) {
            found = el;
            found->AddRef();
            return true;
        }
        return false;
    });
    if (trayRootOut)
        *trayRootOut = root;
    else
        root->Release();
    return found;
}

bool openOverflowIsland(IUIAutomation *uia, bool *alreadyOpen = nullptr, bool settle = true)
{
    const bool wasVisible = overflowVisible();
    if (alreadyOpen)
        *alreadyOpen = wasVisible;
    if (wasVisible)
        return true;
    IUIAutomationElement *root = nullptr;
    IUIAutomationElement *chevron = findChevron(uia, &root);
    if (root)
        root->Release();
    if (!chevron)
        return false;
    const bool invoked = invokeElement(chevron);
    chevron->Release();
    if (!invoked)
        return false;
    for (int i = 0; i < 40; ++i) {
        if (overflowVisible())
            break;
        QThread::msleep(30);
    }
    if (overflowVisible() && settle)
        QThread::msleep(140); // let the XAML island settle its item bounds
    return overflowVisible();
}

void hideOverflowIsland(IUIAutomation *uia, bool invokeToggle)
{
    const HWND ov = overflowWindow();
    if (!ov || !IsWindowVisible(ov))
        return;
    if (invokeToggle) {
        IUIAutomationElement *root = nullptr;
        IUIAutomationElement *chevron = findChevron(uia, &root);
        if (root)
            root->Release();
        if (chevron) {
            invokeElement(chevron);
            chevron->Release();
            QThread::msleep(120);
        }
    }
    if (IsWindowVisible(ov))
        ShowWindow(ov, SW_HIDE);
}

bool sendMouseClickAt(int x, int y, bool rightButton)
{
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw <= 1 || vh <= 1)
        return false;
    INPUT inputs[3]{};
    auto fillMove = [&](INPUT &in) {
        in.type = INPUT_MOUSE;
        in.mi.dx = LONG(MulDiv(x - vx, 65535, vw - 1));
        in.mi.dy = LONG(MulDiv(y - vy, 65535, vh - 1));
        in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    };
    fillMove(inputs[0]);
    inputs[1].type = INPUT_MOUSE;
    inputs[1].mi.dwFlags = rightButton ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN;
    inputs[2].type = INPUT_MOUSE;
    inputs[2].mi.dwFlags = rightButton ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP;
    const UINT sent = SendInput(3, inputs, sizeof(INPUT));
    return sent == 3;
}

IUIAutomationElement *findOverflowItem(IUIAutomation *uia, const QString &name)
{
    const HWND ov = overflowWindow();
    if (!ov)
        return nullptr;
    IUIAutomationElement *root = elementFromWindow(uia, ov);
    if (!root)
        return nullptr;
    IUIAutomationElement *found = nullptr;
    walkTree(uia, root, 8, [&](IUIAutomationElement *el, int) {
        if (found)
            return true;
        if (!isTrayItemElement(el))
            return false;
        const QString raw = bstrText([&el]() {
            BSTR b = nullptr;
            el->get_CurrentName(&b);
            return b;
        }());
        if (raw == name || TrayProbe::displayLabel(raw) == name) {
            found = el;
            found->AddRef();
            return true;
        }
        return false;
    });
    root->Release();
    return found;
}

struct OverflowCacheState {
    HWND trayHwnd = nullptr;
    DWORD trayPid = 0;
    IUIAutomationElement *chevron = nullptr;
};

void releaseOverflowCache(OverflowCacheState &cache)
{
    if (cache.chevron) {
        cache.chevron->Release();
        cache.chevron = nullptr;
    }
    cache.trayHwnd = nullptr;
    cache.trayPid = 0;
}

bool overflowCacheValid(const OverflowCacheState &cache)
{
    if (!cache.chevron || !cache.trayHwnd || !IsWindow(cache.trayHwnd))
        return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(cache.trayHwnd, &pid);
    if (pid == 0 || pid != cache.trayPid)
        return false;
    RECT tr{};
    if (!GetWindowRect(cache.trayHwnd, &tr))
        return false;
    RECT r{};
    if (FAILED(cache.chevron->get_CurrentBoundingRectangle(&r)))
        return false;
    if (r.right <= r.left || r.bottom <= r.top)
        return false;
    const int w = int(r.right - r.left);
    if (w <= 0 || w >= 72)
        return false;
    const LONG cx = (r.left + r.right) / 2;
    const LONG cy = (r.top + r.bottom) / 2;
    if (cx < tr.left || cx > tr.right || cy < tr.top || cy > tr.bottom)
        return false;
    return elementInvokable(cache.chevron);
}

bool ensureCachedChevron(IUIAutomation *uia, OverflowCacheState &cache, bool force)
{
    if (!force && overflowCacheValid(cache))
        return true;
    releaseOverflowCache(cache);
    if (!uia)
        return false;
    const HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!tray)
        return false;
    IUIAutomationElement *root = nullptr;
    IUIAutomationElement *chevron = findChevron(uia, &root);
    if (root)
        root->Release();
    if (!chevron)
        return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(tray, &pid);
    cache.trayHwnd = tray;
    cache.trayPid = pid;
    cache.chevron = chevron;
    return true;
}

void pollOverflowVisible(bool wantVisible, int attempts, int intervalMs)
{
    for (int i = 0; i < attempts; ++i) {
        if (overflowVisible() == wantVisible)
            return;
        QThread::msleep(intervalMs);
    }
}

void toggleOverflowWithCache(IUIAutomation *uia, OverflowCacheState &cache, bool settle,
                             bool *okOut, QString *error)
{
    *okOut = false;
    error->clear();
    if (overflowVisible()) {
        trayDebugLog(QStringLiteral("close start"));
        bool invoked = false;
        if (ensureCachedChevron(uia, cache, false)) {
            const qint64 t0 = GetTickCount64();
            invoked = invokeElement(cache.chevron);
            trayDebugLog(QStringLiteral("close cache invoke=%1 dur=%2ms")
                             .arg(invoked).arg(GetTickCount64() - t0));
            if (!invoked) {
                invoked = ensureCachedChevron(uia, cache, true) && invokeElement(cache.chevron);
                trayDebugLog(QStringLiteral("close refind invoke=%1").arg(invoked));
            }
        } else {
            trayDebugLog(QStringLiteral("close no chevron"));
        }
        if (invoked) {
            const qint64 t0 = GetTickCount64();
            pollOverflowVisible(false, 120, 12);
            trayDebugLog(QStringLiteral("close poll %1ms visible=%2")
                             .arg(GetTickCount64() - t0).arg(overflowVisible()));
        }
        const HWND ov = overflowWindow();
        if (ov && IsWindowVisible(ov)) {
            ShowWindow(ov, SW_HIDE);
            trayDebugLog(QStringLiteral("close ShowWindow hide fallback"));
        }
        *okOut = true;
        return;
    }
    bool invoked = false;
    if (ensureCachedChevron(uia, cache, false)) {
        const qint64 t0 = GetTickCount64();
        invoked = invokeElement(cache.chevron);
        trayDebugLog(QStringLiteral("open cache invoke=%1 dur=%2ms")
                         .arg(invoked).arg(GetTickCount64() - t0));
        if (!invoked) {
            invoked = ensureCachedChevron(uia, cache, true) && invokeElement(cache.chevron);
            trayDebugLog(QStringLiteral("open refind invoke=%1").arg(invoked));
        }
    } else {
        trayDebugLog(QStringLiteral("open no chevron"));
    }
    if (invoked) {
        qint64 t0 = GetTickCount64();
        // Explorer's XAML overflow island can take well over a second to
        // surface; an earlier 720ms poll made us fall through to
        // ShowWindow(SW_SHOW), which shows an empty ghost island and races
        // explorer's own open. Wait long enough before deciding.
        pollOverflowVisible(true, 150, 12);
        bool vis = overflowVisible();
        trayDebugLog(QStringLiteral("open poll %1ms visible=%2")
                         .arg(GetTickCount64() - t0).arg(vis));
        if (!vis) {
            // The cached UIA element can silently no-op after explorer
            // rebuilds the tray tree: re-find the chevron fresh and retry.
            if (ensureCachedChevron(uia, cache, true)) {
                t0 = GetTickCount64();
                const bool invoked2 = invokeElement(cache.chevron);
                trayDebugLog(QStringLiteral("open retry invoke=%1 dur=%2ms")
                                 .arg(invoked2).arg(GetTickCount64() - t0));
                if (invoked2) {
                    pollOverflowVisible(true, 180, 12);
                    vis = overflowVisible();
                    trayDebugLog(QStringLiteral("open retry poll %1ms visible=%2")
                                     .arg(GetTickCount64() - t0).arg(vis));
                }
            }
        }
        if (vis) {
            if (settle)
                QThread::msleep(140);
            *okOut = true;
            return;
        }
        // Never ShowWindow here: explorer is mid-open or refused; forcing the
        // window visible yields the blank zombie island users see as "点不开".
        *error = QStringLiteral("native overflow did not become visible");
        return;
    }
    const HWND ov = overflowWindow();
    if (ov) {
        ShowWindow(ov, SW_SHOW);
        trayDebugLog(QStringLiteral("open ShowWindow fallback (no UIA invoke)"));
        *okOut = true;
        return;
    }
    *error = uia ? QStringLiteral("cannot open native overflow")
                 : QStringLiteral("uia unavailable");
}

class OverflowWorkerService
{
public:
    static OverflowWorkerService &instance()
    {
        static OverflowWorkerService service;
        return service;
    }

    ~OverflowWorkerService() { stop(); }

    void runAsync(bool settle, std::function<void(bool, const QString &)> done)
    {
        startThread();
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_quit)
                return;
            m_queue.push_back(Request{settle, std::move(done), nullptr});
        }
        m_cv.notify_one();
    }

    bool runSync(bool settle, QString *error)
    {
        startThread();
        std::promise<QPair<bool, QString>> promise;
        auto future = promise.get_future();
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_quit) {
                if (error)
                    *error = QStringLiteral("worker stopped");
                return false;
            }
            m_queue.push_back(Request{settle, nullptr, &promise});
        }
        m_cv.notify_one();
        const auto result = future.get();
        if (error)
            *error = result.second;
        return result.first;
    }

    void stop()
    {
        std::thread toJoin;
        std::deque<Request> dropped;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_threadStarted) {
                m_quit = true;
                dropped.swap(m_queue);
                toJoin = std::move(m_thread);
                m_threadStarted = false;
            } else {
                dropped.swap(m_queue);
            }
        }
        for (auto &req : dropped) {
            if (req.promise)
                req.promise->set_value(qMakePair(false, QStringLiteral("worker stopped")));
        }
        m_cv.notify_all();
        if (toJoin.joinable())
            toJoin.join();
    }

private:
    struct Request {
        bool settle = true;
        std::function<void(bool, const QString &)> done;
        std::promise<QPair<bool, QString>> *promise = nullptr;
    };

    void startThread()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_threadStarted)
            return;
        m_quit = false;
        m_threadStarted = true;
        m_thread = std::thread([this]() { threadMain(); });
    }

    void threadMain()
    {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        IUIAutomation *uia = createUia();
        OverflowCacheState cache;
        for (;;) {
            Request req;
            {
                std::unique_lock<std::mutex> lock(m_mutex);
                m_cv.wait(lock, [this]() { return m_quit || !m_queue.empty(); });
                if (m_quit && m_queue.empty())
                    break;
                req = std::move(m_queue.front());
                m_queue.pop_front();
            }
            bool ok = false;
            QString err;
            if (!uia) {
                err = QStringLiteral("uia unavailable");
            } else {
                toggleOverflowWithCache(uia, cache, req.settle, &ok, &err);
            }
            if (req.promise) {
                req.promise->set_value(qMakePair(ok, err));
            } else if (req.done) {
                auto done = std::move(req.done);
                if (QCoreApplication *app = QCoreApplication::instance()) {
                    QMetaObject::invokeMethod(
                        app, [done, ok, err]() { done(ok, err); }, Qt::QueuedConnection);
                } else {
                    done(ok, err);
                }
            }
        }
        releaseOverflowCache(cache);
        if (uia)
            uia->Release();
        CoUninitialize();
    }

    std::mutex m_mutex;
    std::condition_variable m_cv;
    std::deque<Request> m_queue;
    std::thread m_thread;
    bool m_threadStarted = false;
    bool m_quit = false;
};

} // namespace

namespace TrayProbe {

QVariantList dedupeItems(const QVariantList &items)
{
    QVariantList out;
    QSet<QString> seen;
    for (const QVariant &v : items) {
        const QVariantMap m = v.toMap();
        const QString name = m.value(QStringLiteral("name")).toString();
        if (name.trimmed().isEmpty())
            continue;
        const QString key = name + QLatin1Char('|')
            + m.value(QStringLiteral("automationId")).toString() + QLatin1Char('|')
            + m.value(QStringLiteral("className")).toString() + QLatin1Char('|')
            + QString::number(m.value(QStringLiteral("x")).toInt()) + QLatin1Char(',')
            + QString::number(m.value(QStringLiteral("y")).toInt());
        if (seen.contains(key))
            continue;
        seen.insert(key);
        out.append(m);
    }
    return out;
}

QString displayLabel(const QString &rawName)
{
    QString first = rawName;
    const int nl = first.indexOf(QLatin1Char('\n'));
    if (nl >= 0)
        first = first.left(nl);
    first = first.trimmed();
    if (first.isEmpty())
        return QStringLiteral("托盘项");
    return first;
}

QString capabilityFor(const QVariantList &resident, const QVariantList &overflow)
{
    bool any = false;
    bool invokable = false;
    for (const QVariantList *list : {&resident, &overflow}) {
        for (const QVariant &v : *list) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("name")).toString().trimmed().isEmpty())
                continue;
            any = true;
            if (m.value(QStringLiteral("invokable")).toBool())
                invokable = true;
        }
    }
    if (!any)
        return QStringLiteral("native-fallback");
    return invokable ? QStringLiteral("ok") : QStringLiteral("degraded");
}

QString signature(const QString &tenderVersion, const QString &windowsBuild,
                  const QVariantList &resident)
{
    QStringList shapes;
    for (const QVariant &v : resident) {
        const QVariantMap m = v.toMap();
        shapes.append(m.value(QStringLiteral("automationId")).toString() + QLatin1Char(':')
                     + m.value(QStringLiteral("className")).toString() + QLatin1Char(':')
                     + (m.value(QStringLiteral("invokable")).toBool() ? QStringLiteral("1")
                                                                      : QStringLiteral("0")));
    }
    std::sort(shapes.begin(), shapes.end());
    const QString payload = tenderVersion + QLatin1Char('|') + windowsBuild + QLatin1Char('|')
        + shapes.join(QLatin1Char(';'));
    return QString::fromLatin1(
        QCryptographicHash::hash(payload.toUtf8(), QCryptographicHash::Md5).toHex());
}

QVariantList collectResidentItems()
{
    ComScope com;
    IUIAutomation *uia = createUia();
    if (!uia)
        return {};
    const HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    QVariantList items = collectItemsInWindow(uia, tray, true);
    uia->Release();
    return items;
}

QVariantList collectOverflowItems(bool *ok, QString *error)
{
    ComScope com;
    if (ok)
        *ok = false;
    if (error)
        error->clear();
    IUIAutomation *uia = createUia();
    if (!uia) {
        if (error)
            *error = QStringLiteral("uia unavailable");
        return {};
    }
    bool alreadyOpen = false;
    if (!openOverflowIsland(uia, &alreadyOpen)) {
        if (error)
            *error = QStringLiteral("overflow island did not open");
        uia->Release();
        return {};
    }
    const HWND ov = overflowWindow();
    QVariantList items;
    for (int attempt = 0; attempt < 20; ++attempt) {
        items = collectItemsInWindow(uia, ov, false);
        if (!items.isEmpty()) {
            bool allSettled = true;
            for (const QVariant &v : items) {
                const QVariantMap m = v.toMap();
                if (m.value(QStringLiteral("w")).toInt() <= 0
                    || m.value(QStringLiteral("h")).toInt() <= 0) {
                    allSettled = false;
                    break;
                }
            }
            if (allSettled)
                break;
        }
        QThread::msleep(60);
    }
    // Close what we opened so the user never sees the native island flash
    // longer than the probe needs; if it was already open, leave it be.
    if (!alreadyOpen)
        hideOverflowIsland(uia, true);
    uia->Release();
    if (ok)
        *ok = !items.isEmpty();
    if (error && items.isEmpty())
        *error = QStringLiteral("no overflow items exposed");
    return items;
}

QVariantMap probe(bool includeOverflow, bool *ok, QString *error)
{
    const QString tenderVersion = QCoreApplication::applicationVersion();
    const QString build = FolderAssociation::windowsBuildString();
    const QVariantList resident = collectResidentItems();
    QVariantList overflow;
    QString overflowError;
    if (includeOverflow)
        overflow = collectOverflowItems(nullptr, &overflowError);
    const QString cap = capabilityFor(resident, overflow);
    QVariantMap root;
    root.insert(QStringLiteral("ok"), cap == QStringLiteral("ok"));
    root.insert(QStringLiteral("capability"), cap);
    root.insert(QStringLiteral("tenderVersion"), tenderVersion);
    root.insert(QStringLiteral("windowsBuild"), build);
    root.insert(QStringLiteral("signature"), signature(tenderVersion, build, resident));
    root.insert(QStringLiteral("resident"), resident);
    root.insert(QStringLiteral("overflow"), overflow);
    root.insert(QStringLiteral("residentCount"), resident.size());
    root.insert(QStringLiteral("overflowCount"), overflow.size());
    root.insert(QStringLiteral("error"), overflowError);
    if (ok)
        *ok = cap == QStringLiteral("ok");
    if (error)
        *error = overflowError;
    return root;
}

bool invokeOverflowItem(const QString &name, QString *error)
{
    ComScope com;
    if (error)
        error->clear();
    IUIAutomation *uia = createUia();
    if (!uia) {
        if (error)
            *error = QStringLiteral("uia unavailable");
        return false;
    }
    bool alreadyOpen = false;
    if (!openOverflowIsland(uia, &alreadyOpen)) {
        if (error)
            *error = QStringLiteral("overflow island did not open");
        uia->Release();
        return false;
    }
    IUIAutomationElement *el = nullptr;
    // The XAML island can take a moment to populate its item peers.
    for (int attempt = 0; attempt < 20 && !el; ++attempt) {
        el = findOverflowItem(uia, name);
        if (!el)
            QThread::msleep(40);
    }
    bool ok = false;
    if (!el) {
        if (error)
            *error = QStringLiteral("tray item not found: ") + name;
    } else {
        ok = invokeElement(el);
        el->Release();
        if (!ok && error)
            *error = QStringLiteral("invoke failed: ") + name;
        QThread::msleep(180);
        // Most tray icons close the overflow after being invoked; only toggle
        // it closed ourselves when it is still open.
        if (!alreadyOpen && overflowVisible())
            hideOverflowIsland(uia, true);
    }
    if (!ok && !alreadyOpen)
        hideOverflowIsland(uia, true);
    uia->Release();
    return ok;
}

bool leftClickOverflowItem(const QString &name, QString *error)
{
    ComScope com;
    if (error)
        error->clear();
    IUIAutomation *uia = createUia();
    if (!uia) {
        if (error)
            *error = QStringLiteral("uia unavailable");
        return false;
    }
    bool alreadyOpen = false;
    if (!openOverflowIsland(uia, &alreadyOpen)) {
        if (error)
            *error = QStringLiteral("overflow island did not open");
        uia->Release();
        return false;
    }
    IUIAutomationElement *el = nullptr;
    for (int attempt = 0; attempt < 20 && !el; ++attempt) {
        el = findOverflowItem(uia, name);
        if (!el)
            QThread::msleep(40);
    }
    bool ok = false;
    if (!el) {
        if (error)
            *error = QStringLiteral("tray item not found: ") + name;
    } else {
        RECT rect{};
        for (int attempt = 0; attempt < 25; ++attempt) {
            el->get_CurrentBoundingRectangle(&rect);
            if (rect.right > rect.left && rect.bottom > rect.top)
                break;
            QThread::msleep(40);
        }
        el->Release();
        const int cx = rect.left + (rect.right - rect.left) / 2;
        const int cy = rect.top + (rect.bottom - rect.top) / 2;
        if (rect.right > rect.left && rect.bottom > rect.top && sendMouseClickAt(cx, cy, false))
            ok = true;
        else if (error)
            *error = QStringLiteral("tray item bounds unavailable");
    }
    if (!ok && !alreadyOpen && overflowVisible())
        hideOverflowIsland(uia, true);
    uia->Release();
    return ok;
}

bool contextOverflowItem(const QString &name, QString *error)
{
    ComScope com;
    if (error)
        error->clear();
    IUIAutomation *uia = createUia();
    if (!uia) {
        if (error)
            *error = QStringLiteral("uia unavailable");
        return false;
    }
    bool alreadyOpen = false;
    if (!openOverflowIsland(uia, &alreadyOpen)) {
        if (error)
            *error = QStringLiteral("overflow island did not open");
        uia->Release();
        return false;
    }
    IUIAutomationElement *el = nullptr;
    for (int attempt = 0; attempt < 20 && !el; ++attempt) {
        el = findOverflowItem(uia, name);
        if (!el)
            QThread::msleep(40);
    }
    bool ok = false;
    if (!el) {
        if (error)
            *error = QStringLiteral("tray item not found: ") + name;
    } else {
        RECT rect{};
        for (int attempt = 0; attempt < 25; ++attempt) {
            el->get_CurrentBoundingRectangle(&rect);
            if (rect.right > rect.left && rect.bottom > rect.top)
                break;
            QThread::msleep(40);
        }
        el->Release();
        const int cx = rect.left + (rect.right - rect.left) / 2;
        const int cy = rect.top + (rect.bottom - rect.top) / 2;
        if (rect.right > rect.left && rect.bottom > rect.top && sendMouseClickAt(cx, cy, true)) {
            ok = true;
        } else if (error) {
            *error = QStringLiteral("tray item bounds unavailable");
        }
    }
    // On failure leave the native island open as the documented fallback.
    uia->Release();
    return ok;
}

bool toggleNativeOverflow(QString *error, bool settle)
{
    return OverflowWorkerService::instance().runSync(settle, error);
}

void toggleNativeOverflowAsync(std::function<void(bool, const QString &)> done, bool settle)
{
    OverflowWorkerService::instance().runAsync(settle, std::move(done));
}

void shutdownOverflowWorker()
{
    OverflowWorkerService::instance().stop();
}

bool probeToFile(const QString &file, const QString &tenderVersion)
{
    bool ok = false;
    QString error;
    QVariantMap root = probe(true, &ok, &error);
    root.insert(QStringLiteral("tenderVersion"), tenderVersion);
    QFile out(file);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;
    out.write(QJsonDocument::fromVariant(root).toJson(QJsonDocument::Indented));
    return ok;
}

} // namespace TrayProbe
