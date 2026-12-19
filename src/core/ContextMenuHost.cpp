#include "core/ContextMenuHost.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <knownfolders.h>

#include <QByteArray>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <cstdio>
#include <string>

#ifndef CMF_EXPLORE
#define CMF_EXPLORE 0x00000004
#endif
#ifndef CMF_NORMAL
#define CMF_NORMAL 0x00000000
#endif

namespace {

bool isRecycleLike(const QString &path)
{
    const QString lower = path.toLower();
    return lower.contains(QStringLiteral("$recycle.bin"))
        || lower.contains(QStringLiteral("645ff040-5081-101b-9f08-00aa002f954e"));
}

IShellItem *findRecycleShellItem(const QString &path)
{
    IShellItem *folder = nullptr;
    HRESULT hr = SHGetKnownFolderItem(FOLDERID_RecycleBinFolder, KF_FLAG_DEFAULT, nullptr,
                                      IID_PPV_ARGS(&folder));
    if (FAILED(hr) || !folder)
        return nullptr;
    IEnumShellItems *enumerator = nullptr;
    hr = folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&enumerator));
    if (FAILED(hr) || !enumerator) {
        folder->Release();
        return nullptr;
    }
    const QString target = QDir::toNativeSeparators(path.trimmed());
    IShellItem *found = nullptr;
    IShellItem *item = nullptr;
    while (enumerator->Next(1, &item, nullptr) == S_OK) {
        if (found) {
            item->Release();
            continue;
        }
        PWSTR raw = nullptr;
        QString candidate;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &raw)) && raw)
            candidate = QString::fromWCharArray(raw);
        if (raw) {
            CoTaskMemFree(raw);
            raw = nullptr;
        }
        if (candidate.compare(target, Qt::CaseInsensitive) != 0) {
            candidate.clear();
            if (SUCCEEDED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &raw)) && raw)
                candidate = QString::fromWCharArray(raw);
            if (raw) {
                CoTaskMemFree(raw);
                raw = nullptr;
            }
        }
        if (candidate.compare(target, Qt::CaseInsensitive) == 0) {
            found = item;
            item = nullptr;
        } else {
            item->Release();
        }
    }
    enumerator->Release();
    folder->Release();
    return found;
}

PIDLIST_ABSOLUTE pidlForItem(const QString &path)
{
    if (isRecycleLike(path)) {
        IShellItem *item = findRecycleShellItem(path);
        if (!item)
            return nullptr;
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (FAILED(SHGetIDListFromObject(item, &pidl)))
            pidl = nullptr;
        item->Release();
        return pidl;
    }
    const std::wstring w = QDir::toNativeSeparators(path).toStdWString();
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(w.c_str(), nullptr, &pidl, 0, nullptr)))
        return nullptr;
    return pidl;
}

PIDLIST_ABSOLUTE pidlForFolder(const QString &folder)
{
    if (folder.isEmpty()) {
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (SUCCEEDED(SHGetKnownFolderIDList(FOLDERID_Desktop, KF_FLAG_DEFAULT, nullptr, &pidl)))
            return pidl;
        return nullptr;
    }
    if (folder.compare(QStringLiteral("shell:RecycleBinFolder"), Qt::CaseInsensitive) == 0
        || isRecycleLike(folder)) {
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (SUCCEEDED(SHGetKnownFolderIDList(FOLDERID_RecycleBinFolder, KF_FLAG_DEFAULT, nullptr,
                                             &pidl)))
            return pidl;
        return nullptr;
    }
    return pidlForItem(folder);
}

struct MenuBuild {
    IContextMenu *icm = nullptr;
    HWND hwnd = nullptr;
    QString error;

    ~MenuBuild()
    {
        if (icm)
            icm->Release();
        if (hwnd)
            DestroyWindow(hwnd);
    }
};

LRESULT CALLBACK hostWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_INITMENUPOPUP || msg == WM_DRAWITEM || msg == WM_MEASUREITEM
        || msg == WM_MENUCHAR) {
        auto *icm = reinterpret_cast<IContextMenu *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (icm) {
            LRESULT res = 0;
            IContextMenu3 *m3 = nullptr;
            if (SUCCEEDED(icm->QueryInterface(IID_PPV_ARGS(&m3))) && m3) {
                const HRESULT hr = m3->HandleMenuMsg2(msg, wp, lp, &res);
                m3->Release();
                if (SUCCEEDED(hr))
                    return res;
            }
            IContextMenu2 *m2 = nullptr;
            if (SUCCEEDED(icm->QueryInterface(IID_PPV_ARGS(&m2))) && m2) {
                const HRESULT hr = m2->HandleMenuMsg(msg, wp, lp);
                m2->Release();
                if (SUCCEEDED(hr))
                    return 0;
            }
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

HWND createHostWindow(IContextMenu *icm, bool showOffscreen)
{
    static const wchar_t *cls = L"TenderContextMenuHostWindow";
    static bool registered = false;
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = hostWndProc;
        wc.hInstance = hinst;
        wc.lpszClassName = cls;
        RegisterClassExW(&wc);
        registered = true;
    }
    HWND hwnd = CreateWindowExW(0, cls, L"", WS_POPUP, -32000, -32000, 1, 1, nullptr, nullptr,
                                hinst, nullptr);
    if (!hwnd)
        return nullptr;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(icm));
    if (showOffscreen)
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    return hwnd;
}

bool buildIContextMenu(const QJsonObject &request, MenuBuild *build)
{
    const bool background = request.value(QStringLiteral("background")).toBool(false);
    const QString folder = request.value(QStringLiteral("folder")).toString();
    QStringList paths;
    const QJsonArray pathArray = request.value(QStringLiteral("paths")).toArray();
    for (const QJsonValue &v : pathArray) {
        const QString p = v.toString();
        if (!p.isEmpty())
            paths.append(p);
    }

    if (background) {
        PIDLIST_ABSOLUTE folderPidl = pidlForFolder(folder);
        if (!folderPidl) {
            build->error = QStringLiteral("cannot resolve folder: ") + folder;
            return false;
        }
        IShellFolder *parent = nullptr;
        PCUITEMID_CHILD child = nullptr;
        HRESULT hr = SHBindToParent(folderPidl, IID_IShellFolder,
                                    reinterpret_cast<void **>(&parent), &child);
        IShellFolder *viewFolder = nullptr;
        if (SUCCEEDED(hr) && parent) {
            if (child) {
                hr = parent->BindToObject(child, nullptr, IID_IShellFolder,
                                          reinterpret_cast<void **>(&viewFolder));
                parent->Release();
            } else {
                viewFolder = parent; // desktop root
            }
        }
        if (!SUCCEEDED(hr) || !viewFolder) {
            if (viewFolder)
                viewFolder->Release();
            CoTaskMemFree(folderPidl);
            build->error = QStringLiteral("cannot bind folder shell folder");
            return false;
        }
        build->hwnd = createHostWindow(nullptr, false);
        hr = viewFolder->CreateViewObject(build->hwnd, IID_PPV_ARGS(&build->icm));
        viewFolder->Release();
        CoTaskMemFree(folderPidl);
        if (FAILED(hr) || !build->icm) {
            build->error = QStringLiteral("CreateViewObject failed");
            return false;
        }
        SetWindowLongPtrW(build->hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(build->icm));
        return true;
    }

    QVector<PIDLIST_ABSOLUTE> pidls;
    for (const QString &p : paths) {
        if (PIDLIST_ABSOLUTE pidl = pidlForItem(p))
            pidls.append(pidl);
    }
    if (pidls.isEmpty()) {
        build->error = QStringLiteral("no valid paths");
        return false;
    }

    IShellFolder *parentFolder = nullptr;
    PCUITEMID_CHILD firstChild = nullptr;
    HRESULT hr = SHBindToParent(pidls.first(), IID_IShellFolder,
                                reinterpret_cast<void **>(&parentFolder), &firstChild);
    if (FAILED(hr) || !parentFolder || !firstChild) {
        for (PIDLIST_ABSOLUTE p : pidls)
            CoTaskMemFree(p);
        if (parentFolder)
            parentFolder->Release();
        build->error = QStringLiteral("SHBindToParent failed");
        return false;
    }

    PIDLIST_ABSOLUTE firstParentPidl = nullptr;
    SHGetIDListFromObject(parentFolder, &firstParentPidl);

    QVector<PCUITEMID_CHILD> children;
    children.append(firstChild);
    for (int i = 1; i < pidls.size(); ++i) {
        IShellFolder *pf = nullptr;
        PCUITEMID_CHILD child = nullptr;
        if (FAILED(SHBindToParent(pidls.at(i), IID_IShellFolder,
                                  reinterpret_cast<void **>(&pf), &child))
            || !pf || !child) {
            if (pf)
                pf->Release();
            continue;
        }
        bool sameParent = false;
        if (firstParentPidl) {
            PIDLIST_ABSOLUTE pp = nullptr;
            if (SUCCEEDED(SHGetIDListFromObject(pf, &pp)) && pp)
                sameParent = ILIsEqual(pp, firstParentPidl);
            if (pp)
                CoTaskMemFree(pp);
        }
        pf->Release();
        if (sameParent)
            children.append(child);
    }
    if (firstParentPidl)
        CoTaskMemFree(firstParentPidl);

    build->hwnd = createHostWindow(nullptr, false);
    hr = parentFolder->GetUIObjectOf(build->hwnd, UINT(children.size()),
                                     const_cast<PCUITEMID_CHILD *>(children.constData()),
                                     IID_IContextMenu, nullptr,
                                     reinterpret_cast<void **>(&build->icm));
    parentFolder->Release();
    for (PIDLIST_ABSOLUTE p : pidls)
        CoTaskMemFree(p);
    if (FAILED(hr) || !build->icm) {
        build->error = QStringLiteral("GetUIObjectOf(IContextMenu) failed");
        return false;
    }
    SetWindowLongPtrW(build->hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(build->icm));
    return true;
}

bool handleInitPopup(IContextMenu *icm, HMENU menu, int position)
{
    if (!icm || !menu)
        return false;
    IContextMenu3 *m3 = nullptr;
    if (SUCCEEDED(icm->QueryInterface(IID_PPV_ARGS(&m3))) && m3) {
        LRESULT res = 0;
        const HRESULT hr = m3->HandleMenuMsg2(WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(menu),
                                              MAKELPARAM(position, 0), &res);
        m3->Release();
        if (SUCCEEDED(hr))
            return true;
    }
    IContextMenu2 *m2 = nullptr;
    if (SUCCEEDED(icm->QueryInterface(IID_PPV_ARGS(&m2))) && m2) {
        const HRESULT hr = m2->HandleMenuMsg(WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(menu),
                                             MAKELPARAM(position, 0));
        m2->Release();
        if (SUCCEEDED(hr))
            return true;
    }
    return false;
}

QString commandVerb(IContextMenu *icm, UINT offset)
{
    if (!icm)
        return {};
    wchar_t wide[256] = {};
    if (SUCCEEDED(icm->GetCommandString(offset, GCS_VERBW, nullptr,
                                        reinterpret_cast<LPSTR>(wide), 256))) {
        const QString verb = QString::fromWCharArray(wide).trimmed();
        if (!verb.isEmpty())
            return verb;
    }
    char narrow[256] = {};
    if (SUCCEEDED(icm->GetCommandString(offset, GCS_VERBA, nullptr, narrow, 256))) {
        const QString verb = QString::fromLocal8Bit(narrow).trimmed();
        if (!verb.isEmpty())
            return verb;
    }
    return {};
}

void cleanMenuLabel(const QString &raw, QString *label, QString *shortcut)
{
    QString s = raw;
    const int tab = s.indexOf(QLatin1Char('\t'));
    if (tab >= 0) {
        const QString sc = s.mid(tab + 1).trimmed();
        if (shortcut)
            *shortcut = sc;
        s = s.left(tab);
    }
    s.replace(QStringLiteral("&&"), QStringLiteral("\x01"));
    s.remove(QLatin1Char('&'));
    s.replace(QStringLiteral("\x01"), QStringLiteral("&"));
    s = s.trimmed();
    static const QRegularExpression accel(QStringLiteral("\\([A-Za-z]\\)$"));
    s.remove(accel);
    if (label)
        *label = s.trimmed();
}

QJsonObject separatorItem()
{
    QJsonObject o;
    o.insert(QStringLiteral("id"), QString());
    o.insert(QStringLiteral("label"), QString());
    o.insert(QStringLiteral("shortcut"), QString());
    o.insert(QStringLiteral("enabled"), false);
    o.insert(QStringLiteral("checked"), false);
    o.insert(QStringLiteral("separator"), true);
    o.insert(QStringLiteral("submenu"), QJsonArray());
    return o;
}

QJsonArray enumerateHMenu(HMENU hmenu, IContextMenu *icm, UINT firstId, bool *ownerDraw, int depth)
{
    QJsonArray items;
    if (!hmenu || depth > 4)
        return items;
    const int count = GetMenuItemCount(hmenu);
    for (int i = 0; i < count; ++i) {
        MENUITEMINFOW mii{};
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_SUBMENU | MIIM_STRING;
        wchar_t labelBuf[512] = {};
        mii.dwTypeData = labelBuf;
        mii.cch = 511;
        if (!GetMenuItemInfoW(hmenu, UINT(i), TRUE, &mii))
            continue;
        const UINT type = mii.fType;
        if (type & MFT_SEPARATOR) {
            items.append(separatorItem());
            continue;
        }
        const bool isOwnerDraw = (type & MFT_OWNERDRAW) != 0;
        if (isOwnerDraw && ownerDraw)
            *ownerDraw = true;

        QString label;
        QString shortcut;
        cleanMenuLabel(QString::fromWCharArray(labelBuf), &label, &shortcut);
        const bool enabled = (mii.fState & (MFS_DISABLED | MFS_GRAYED)) == 0;
        const bool checked = (mii.fState & MFS_CHECKED) != 0;

        if (mii.hSubMenu) {
            handleInitPopup(icm, mii.hSubMenu, i);
            const QJsonArray sub = enumerateHMenu(mii.hSubMenu, icm, firstId, ownerDraw, depth + 1);
            if (sub.isEmpty() && label.isEmpty())
                continue;
            QJsonObject o;
            o.insert(QStringLiteral("id"), QString());
            o.insert(QStringLiteral("label"), label);
            o.insert(QStringLiteral("shortcut"), shortcut);
            o.insert(QStringLiteral("enabled"), enabled);
            o.insert(QStringLiteral("checked"), checked);
            o.insert(QStringLiteral("separator"), false);
            o.insert(QStringLiteral("submenu"), sub);
            items.append(o);
            continue;
        }

        if (isOwnerDraw && label.isEmpty()) {
            if (ownerDraw)
                *ownerDraw = true;
            continue;
        }
        if (label.isEmpty())
            continue;

        const UINT cmdId = mii.wID;
        const UINT offset = cmdId >= firstId ? cmdId - firstId : 0;
        const QString verb = commandVerb(icm, offset);
        // Properties is deliberately excluded (Tender has no Shell property
        // dialog; M-P was cancelled).
        if (verb.compare(QStringLiteral("properties"), Qt::CaseInsensitive) == 0)
            continue;
        if (label == QStringLiteral("属性") || label.startsWith(QStringLiteral("属性(")))
            continue;

        const QString id = verb.isEmpty()
            ? QStringLiteral("cmd:%1").arg(offset)
            : QStringLiteral("verb:") + verb;
        QJsonObject o;
        o.insert(QStringLiteral("id"), id);
        o.insert(QStringLiteral("label"), label);
        o.insert(QStringLiteral("shortcut"), shortcut);
        o.insert(QStringLiteral("enabled"), enabled);
        o.insert(QStringLiteral("checked"), checked);
        o.insert(QStringLiteral("separator"), false);
        o.insert(QStringLiteral("submenu"), QJsonArray());
        items.append(o);
    }
    return items;
}

HRESULT queryMenu(IContextMenu *icm, HMENU hmenu)
{
    if (!icm || !hmenu)
        return E_FAIL;
    return icm->QueryContextMenu(hmenu, 0, 1, 0x7FFF, CMF_NORMAL | CMF_EXPLORE);
}

bool invokeCommand(IContextMenu *icm, HWND hwnd, const QString &id, POINT pt, QString *error)
{
    HMENU hmenu = CreatePopupMenu();
    if (!hmenu) {
        if (error)
            *error = QStringLiteral("CreatePopupMenu failed");
        return false;
    }
    queryMenu(icm, hmenu);

    CMINVOKECOMMANDINFOEX info{};
    info.cbSize = sizeof(info);
    info.fMask = CMIC_MASK_UNICODE;
    info.hwnd = hwnd;
    info.nShow = SW_SHOWNORMAL;
    info.ptInvoke = pt;

    QByteArray verbAnsi;
    std::wstring verbWide;
    if (id.startsWith(QStringLiteral("verb:"))) {
        const QString verb = id.mid(5);
        verbAnsi = verb.toLocal8Bit();
        verbWide = verb.toStdWString();
        info.lpVerb = verbAnsi.constData();
        info.lpVerbW = verbWide.c_str();
    } else if (id.startsWith(QStringLiteral("cmd:"))) {
        bool ok = false;
        const int offset = id.mid(4).toInt(&ok);
        if (!ok) {
            DestroyMenu(hmenu);
            if (error)
                *error = QStringLiteral("bad command id");
            return false;
        }
        info.lpVerb = MAKEINTRESOURCEA(offset);
        info.lpVerbW = MAKEINTRESOURCEW(offset);
    } else {
        DestroyMenu(hmenu);
        if (error)
            *error = QStringLiteral("unknown id");
        return false;
    }
    const HRESULT hr = icm->InvokeCommand(reinterpret_cast<LPCMINVOKECOMMANDINFO>(&info));
    DestroyMenu(hmenu);
    if (FAILED(hr)) {
        if (error)
            *error = QStringLiteral("InvokeCommand failed: 0x%1").arg(quint32(hr), 8, 16, QLatin1Char('0'));
        return false;
    }
    return true;
}

bool popupNative(IContextMenu *icm, HWND hwnd, POINT pt, QString *error)
{
    HMENU hmenu = CreatePopupMenu();
    if (!hmenu) {
        if (error)
            *error = QStringLiteral("CreatePopupMenu failed");
        return false;
    }
    const HRESULT qhr = queryMenu(icm, hmenu);
    if (FAILED(qhr)) {
        DestroyMenu(hmenu);
        if (error)
            *error = QStringLiteral("QueryContextMenu failed");
        return false;
    }
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    SetForegroundWindow(hwnd);
    const int cmd = TrackPopupMenuEx(hmenu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN,
                                     pt.x, pt.y, hwnd, nullptr);
    if (cmd > 0) {
        const int offset = cmd - 1;
        if (!invokeCommand(icm, hwnd, QStringLiteral("cmd:%1").arg(offset), pt, error)) {
            PostMessageW(hwnd, WM_NULL, 0, 0);
            DestroyMenu(hmenu);
            return false;
        }
    }
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(hmenu);
    return true;
}

} // namespace

namespace ContextMenuHost {

QJsonObject handleRequest(const QJsonObject &request)
{
    QJsonObject response;
    response.insert(QStringLiteral("ok"), false);
    response.insert(QStringLiteral("error"), QString());
    response.insert(QStringLiteral("needFallback"), false);
    response.insert(QStringLiteral("items"), QJsonArray());

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool needUninit = SUCCEEDED(comHr);

    MenuBuild build;
    if (!buildIContextMenu(request, &build)) {
        response.insert(QStringLiteral("error"), build.error);
        if (needUninit)
            CoUninitialize();
        return response;
    }

    const QString mode = request.value(QStringLiteral("mode")).toString(QStringLiteral("enumerate"));
    if (mode == QStringLiteral("enumerate")) {
        HMENU hmenu = CreatePopupMenu();
        if (!hmenu) {
            response.insert(QStringLiteral("error"), QStringLiteral("CreatePopupMenu failed"));
        } else {
            const HRESULT hr = queryMenu(build.icm, hmenu);
            if (FAILED(hr)) {
                response.insert(QStringLiteral("error"), QStringLiteral("QueryContextMenu failed"));
            } else {
                handleInitPopup(build.icm, hmenu, 0);
                bool ownerDraw = false;
                const QJsonArray items = enumerateHMenu(hmenu, build.icm, 1, &ownerDraw, 0);
                response.insert(QStringLiteral("ok"), true);
                response.insert(QStringLiteral("needFallback"), ownerDraw);
                response.insert(QStringLiteral("items"), items);
            }
            DestroyMenu(hmenu);
        }
    } else if (mode == QStringLiteral("invoke")) {
        POINT pt{};
        if (!GetCursorPos(&pt)) {
            pt.x = request.value(QStringLiteral("x")).toInt(0);
            pt.y = request.value(QStringLiteral("y")).toInt(0);
        }
        QString err;
        const bool ok = invokeCommand(build.icm, build.hwnd,
                                      request.value(QStringLiteral("id")).toString(), pt, &err);
        response.insert(QStringLiteral("ok"), ok);
        response.insert(QStringLiteral("error"), err);
    } else if (mode == QStringLiteral("popup")) {
        POINT pt{};
        const int rx = request.value(QStringLiteral("x")).toInt(-1);
        const int ry = request.value(QStringLiteral("y")).toInt(-1);
        if (rx >= 0 && ry >= 0) {
            pt.x = rx;
            pt.y = ry;
        } else if (!GetCursorPos(&pt)) {
            pt.x = 0;
            pt.y = 0;
        }
        QString err;
        const bool ok = popupNative(build.icm, build.hwnd, pt, &err);
        response.insert(QStringLiteral("ok"), ok);
        response.insert(QStringLiteral("error"), err);
    } else {
        response.insert(QStringLiteral("error"), QStringLiteral("unknown mode"));
    }

    if (needUninit)
        CoUninitialize();
    return response;
}

int runCli()
{
    QByteArray input;
    char buf[4096];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), stdin)) > 0)
        input.append(buf, int(n));

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(input, &parseError);
    QJsonObject response;
    if (!doc.isObject()) {
        response.insert(QStringLiteral("ok"), false);
        response.insert(QStringLiteral("error"), QStringLiteral("bad request: ") + parseError.errorString());
        response.insert(QStringLiteral("needFallback"), true);
        response.insert(QStringLiteral("items"), QJsonArray());
        response.insert(QStringLiteral("_enumerate"), true);
    } else {
        const QJsonObject request = doc.object();
        response = handleRequest(request);
        response.insert(QStringLiteral("_enumerate"),
                        request.value(QStringLiteral("mode")).toString(QStringLiteral("enumerate"))
                            == QStringLiteral("enumerate"));
    }

    auto writeLine = [](const QByteArray &line) {
        std::fwrite(line.constData(), 1, size_t(line.size()), stdout);
        std::fputc('\n', stdout);
        std::fflush(stdout);
    };

    const bool enumerate = response.value(QStringLiteral("_enumerate")).toBool(true);
    if (enumerate) {
        const QJsonArray items = response.value(QStringLiteral("items")).toArray();
        for (const QJsonValue &v : items) {
            QJsonObject line = v.toObject();
            line.insert(QStringLiteral("type"), QStringLiteral("item"));
            writeLine(QJsonDocument(line).toJson(QJsonDocument::Compact));
        }
    }
    QJsonObject done;
    done.insert(QStringLiteral("type"), QStringLiteral("done"));
    done.insert(QStringLiteral("ok"), response.value(QStringLiteral("ok")).toBool(false));
    done.insert(QStringLiteral("needFallback"), response.value(QStringLiteral("needFallback")).toBool(false));
    done.insert(QStringLiteral("error"), response.value(QStringLiteral("error")).toString());
    writeLine(QJsonDocument(done).toJson(QJsonDocument::Compact));
    return 0;
}

} // namespace ContextMenuHost
