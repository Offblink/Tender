#include "core/TrayProbe.h"

#include "core/FolderAssociation.h"

#include <UIAutomation.h>
#include <windows.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QSet>
#include <QThread>

#include <algorithm>
#include <functional>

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

bool openOverflowIsland(IUIAutomation *uia, bool *alreadyOpen = nullptr)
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
    if (overflowVisible())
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
    const QString tenderVersion = QStringLiteral("0.2.0");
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

bool toggleNativeOverflow(QString *error)
{
    ComScope com;
    if (error)
        error->clear();
    const HWND existing = overflowWindow();
    if (existing && IsWindowVisible(existing)) {
        ShowWindow(existing, SW_HIDE);
        return true;
    }
    IUIAutomation *uia = createUia();
    bool opened = false;
    if (uia) {
        bool alreadyOpen = false;
        opened = openOverflowIsland(uia, &alreadyOpen);
        uia->Release();
    }
    if (opened)
        return true;
    // UIA unavailable/failed: if a hidden island window already exists, show it.
    const HWND ov = overflowWindow();
    if (ov) {
        ShowWindow(ov, SW_SHOW);
        return true;
    }
    if (error)
        *error = uia ? QStringLiteral("cannot open native overflow")
                     : QStringLiteral("uia unavailable");
    return false;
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
