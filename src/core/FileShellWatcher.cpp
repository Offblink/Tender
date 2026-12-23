#include "core/FileShellWatcher.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QTimer>

#include <objbase.h>
#include <shlguid.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <exdisp.h>
#include <knownfolders.h>

namespace {

bool isRecycleBinPidl(PCIDLIST_ABSOLUTE pidl)
{
    if (!pidl)
        return false;
    PIDLIST_ABSOLUTE recycle = nullptr;
    if (SUCCEEDED(SHGetKnownFolderIDList(FOLDERID_RecycleBinFolder, 0, nullptr, &recycle))
        && recycle) {
        const bool equal = ILIsEqual(pidl, recycle) != FALSE;
        CoTaskMemFree(recycle);
        if (equal)
            return true;
    }
    PWSTR name = nullptr;
    bool matched = false;
    if (SUCCEEDED(SHGetNameFromIDList(pidl, SIGDN_DESKTOPABSOLUTEPARSING, &name)) && name) {
        const QString text = QString::fromWCharArray(name);
        matched = text.contains(QStringLiteral("{645FF040-5081-101B-9F08-00AA002F954E}"),
                                Qt::CaseInsensitive);
        CoTaskMemFree(name);
    }
    return matched;
}

QString shellPathFromPidl(PCIDLIST_ABSOLUTE pidl)
{
    if (!pidl)
        return {};
    if (isRecycleBinPidl(pidl))
        return FileShellWatcher::recycleBinPath();
    wchar_t buffer[MAX_PATH * 2] = {};
    if (SHGetPathFromIDListW(pidl, buffer))
        return QString::fromWCharArray(buffer);
    PWSTR name = nullptr;
    QString fallback;
    if (SUCCEEDED(SHGetNameFromIDList(pidl, SIGDN_DESKTOPABSOLUTEPARSING, &name)) && name) {
        const QString text = QString::fromWCharArray(name);
        if (text.startsWith(QStringLiteral("shell:"), Qt::CaseInsensitive)
            || text.startsWith(QStringLiteral("::")))
            fallback = text;
        CoTaskMemFree(name);
    }
    return fallback;
}

} // namespace

FileShellWatcher *FileShellWatcher::s_active = nullptr;

FileShellWatcher::FileShellWatcher(QObject *parent)
    : QObject(parent)
{
}

FileShellWatcher::~FileShellWatcher()
{
    stop();
}

bool FileShellWatcher::isExplorerWindowClass(const QString &className)
{
    const QString trimmed = className.trimmed();
    return trimmed.compare(QStringLiteral("CabinetWClass"), Qt::CaseInsensitive) == 0
        || trimmed.compare(QStringLiteral("ExploreWClass"), Qt::CaseInsensitive) == 0;
}

QString FileShellWatcher::recycleBinPath()
{
    return QStringLiteral("shell:RecycleBinFolder");
}

QString FileShellWatcher::normalizePathKey(const QString &path)
{
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty())
        return {};
    if (trimmed.startsWith(QStringLiteral("shell:"), Qt::CaseInsensitive)
        || trimmed.startsWith(QStringLiteral("::")))
        return trimmed.toLower();
    QString normalized = QDir::cleanPath(QDir::toNativeSeparators(trimmed)).toLower();
    while (normalized.size() > 3 && normalized.endsWith(QLatin1Char('\\')))
        normalized.chop(1);
    return normalized;
}

void FileShellWatcher::start()
{
    if (m_hook)
        return;
    m_initialWindows.clear();
    m_known.clear();
    EnumWindows(
        [](HWND hwnd, LPARAM param) -> BOOL {
            auto *self = reinterpret_cast<FileShellWatcher *>(param);
            wchar_t cls[128] = {};
            const int len = GetClassNameW(hwnd, cls, 128);
            if (len > 0
                && isExplorerWindowClass(QString::fromWCharArray(cls, len))) {
                const quintptr key = reinterpret_cast<quintptr>(hwnd);
                self->m_initialWindows.insert(key);
                self->m_known.insert(key);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(this));
    s_active = this;
    m_hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_SHOW, nullptr,
                             &FileShellWatcher::winEventProc, 0, 0,
                             WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (!m_hook && s_active == this)
        s_active = nullptr;
}

void FileShellWatcher::stop()
{
    if (m_hook) {
        UnhookWinEvent(m_hook);
        m_hook = nullptr;
    }
    if (s_active == this)
        s_active = nullptr;
    m_initialWindows.clear();
    m_known.clear();
}

void CALLBACK FileShellWatcher::winEventProc(HWINEVENTHOOK, DWORD event, HWND hwnd,
                                             LONG idObject, LONG idChild, DWORD, DWORD)
{
    FileShellWatcher *self = s_active;
    if (!self || !hwnd || idObject != OBJID_WINDOW || idChild != CHILDID_SELF)
        return;
    if (event == EVENT_OBJECT_CREATE || event == EVENT_OBJECT_SHOW)
        self->onWinEvent(hwnd);
}

void FileShellWatcher::onWinEvent(HWND hwnd)
{
    wchar_t buffer[128] = {};
    const int len = GetClassNameW(hwnd, buffer, 128);
    if (len <= 0 || !isExplorerWindowClass(QString::fromWCharArray(buffer, len)))
        return;
    const quintptr key = reinterpret_cast<quintptr>(hwnd);
    if (m_known.contains(key))
        return;
    m_known.insert(key);
    // Hide before resolving the path so the redirected Explorer window never
    // flashes on screen. If resolution/redirect fails the window is shown
    // again well within the 1s rollback budget.
    ShowWindow(hwnd, SW_HIDE);
    QTimer::singleShot(60, this, [this, hwnd]() { handleCandidate(hwnd, 0); });
}

QString FileShellWatcher::resolveExplorerWindowPath(HWND hwnd, QString *selectedOut)
{
    if (selectedOut)
        selectedOut->clear();
    if (!hwnd)
        return {};
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool shouldUninit = SUCCEEDED(comHr);
    QString result;
    IShellWindows *windows = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER,
                                   IID_PPV_ARGS(&windows)))
        && windows) {
        long count = 0;
        windows->get_Count(&count);
        for (long i = 0; i < count && result.isEmpty(); ++i) {
            VARIANT index;
            VariantInit(&index);
            index.vt = VT_I4;
            index.lVal = i;
            IDispatch *dispatch = nullptr;
            if (FAILED(windows->Item(index, &dispatch)) || !dispatch)
                continue;
            IServiceProvider *provider = nullptr;
            dispatch->QueryInterface(IID_PPV_ARGS(&provider));
            dispatch->Release();
            if (!provider)
                continue;
            IShellBrowser *browser = nullptr;
            if (FAILED(provider->QueryService(SID_STopLevelBrowser,
                                              IID_PPV_ARGS(&browser)))
                || !browser) {
                provider->Release();
                continue;
            }
            provider->Release();
            HWND windowHwnd = nullptr;
            browser->GetWindow(&windowHwnd);
            // Explorer's IShellBrowser lives on the tab content window inside
            // the top-level CabinetWClass frame; match via the root ancestor.
            if (!windowHwnd
                || (windowHwnd != hwnd && GetAncestor(windowHwnd, GA_ROOT) != hwnd)) {
                browser->Release();
                continue;
            }
            IShellView *view = nullptr;
            if (SUCCEEDED(browser->QueryActiveShellView(&view)) && view) {
                IFolderView *folderView = nullptr;
                if (SUCCEEDED(view->QueryInterface(IID_PPV_ARGS(&folderView)))
                    && folderView) {
                    IPersistFolder2 *persist = nullptr;
                    if (SUCCEEDED(folderView->GetFolder(
                            IID_IPersistFolder2,
                            reinterpret_cast<void **>(&persist)))
                        && persist) {
                        PIDLIST_ABSOLUTE pidl = nullptr;
                        if (SUCCEEDED(persist->GetCurFolder(&pidl)) && pidl) {
                            result = shellPathFromPidl(pidl);
                            if (selectedOut) {
                                IEnumIDList *selection = nullptr;
                                if (SUCCEEDED(folderView->Items(
                                        SVGIO_SELECTION, IID_IEnumIDList,
                                        reinterpret_cast<void **>(&selection)))
                                    && selection) {
                                    QString single;
                                    int count = 0;
                                    PIDLIST_RELATIVE child = nullptr;
                                    while (selection->Next(1, &child, nullptr) == S_OK
                                           && child) {
                                        ++count;
                                        if (count == 1) {
                                            PIDLIST_ABSOLUTE absolute =
                                                ILCombine(pidl, child);
                                            if (absolute) {
                                                wchar_t nameBuf[MAX_PATH * 2] = {};
                                                if (SHGetPathFromIDListW(absolute, nameBuf)) {
                                                    single = QFileInfo(QString::fromWCharArray(
                                                        nameBuf)).fileName();
                                                }
                                                CoTaskMemFree(absolute);
                                            }
                                        }
                                        CoTaskMemFree(child);
                                        child = nullptr;
                                    }
                                    selection->Release();
                                    if (count == 1)
                                        *selectedOut = single;
                                }
                            }
                            CoTaskMemFree(pidl);
                        }
                        persist->Release();
                    }
                    folderView->Release();
                }
                view->Release();
            }
            browser->Release();
            break;
        }
        windows->Release();
    }
    if (shouldUninit)
        CoUninitialize();
    return result;
}

void FileShellWatcher::suppressPath(const QString &path, int ms)
{
    const QString key = normalizePathKey(path);
    if (key.isEmpty())
        return;
    const qint64 expires = QDateTime::currentMSecsSinceEpoch() + qMax(0, ms);
    m_suppressedUntil.insert(key, expires);
    // "explorer /select,<file>" opens the parent folder; suppress it as well.
    if (!key.startsWith(QStringLiteral("shell:")) && !key.startsWith(QStringLiteral("::"))) {
        const QFileInfo info(QDir::fromNativeSeparators(key));
        if (info.isFile() || (!info.isDir() && info.suffix().length() > 0)) {
            const QString parent = normalizePathKey(info.absolutePath());
            if (!parent.isEmpty())
                m_suppressedUntil.insert(parent, expires);
        }
    }
}

bool FileShellWatcher::isSuppressed(const QString &path) const
{
    const QString key = normalizePathKey(path);
    if (key.isEmpty())
        return false;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    auto *self = const_cast<FileShellWatcher *>(this);
    for (auto it = self->m_suppressedUntil.begin(); it != self->m_suppressedUntil.end();) {
        if (it.value() <= now)
            it = self->m_suppressedUntil.erase(it);
        else
            ++it;
    }
    return m_suppressedUntil.contains(key) && m_suppressedUntil.value(key) > now;
}

void FileShellWatcher::closeNewExplorerWindows()
{
    EnumWindows(
        [](HWND hwnd, LPARAM param) -> BOOL {
            auto *self = reinterpret_cast<FileShellWatcher *>(param);
            wchar_t cls[128] = {};
            const int len = GetClassNameW(hwnd, cls, 128);
            if (len <= 0
                || !isExplorerWindowClass(QString::fromWCharArray(cls, len)))
                return TRUE;
            if (self->m_initialWindows.contains(reinterpret_cast<quintptr>(hwnd)))
                return TRUE;
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(this));
}

void FileShellWatcher::handleCandidate(HWND hwnd, int attempt)
{
    if (!hwnd || !IsWindow(hwnd))
        return;
    QString select;
    const QString path = resolveExplorerWindowPath(hwnd, &select);
    if (path.isEmpty()) {
        if (attempt < 10) {
            QTimer::singleShot(80, this,
                               [this, hwnd, attempt]() { handleCandidate(hwnd, attempt + 1); });
            return;
        }
        if (IsWindow(hwnd))
            ShowWindow(hwnd, SW_SHOW);
        emit redirectFailed(reinterpret_cast<quintptr>(hwnd),
                            QStringLiteral("无法解析资源管理器窗口路径"));
        return;
    }
    if (isSuppressed(path)) {
        if (IsWindow(hwnd))
            ShowWindow(hwnd, SW_SHOW);
        return;
    }
    const bool accepted = m_handler && m_handler(path, select);
    if (!accepted) {
        if (IsWindow(hwnd))
            ShowWindow(hwnd, SW_SHOW);
        emit redirectFailed(reinterpret_cast<quintptr>(hwnd),
                            QStringLiteral("Tender 未接受重定向"));
        return;
    }
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
    QTimer::singleShot(500, this, [hwnd]() {
        if (IsWindow(hwnd))
            PostMessageW(hwnd, WM_SYSCOMMAND, SC_CLOSE, 0);
    });
    emit redirected(path, reinterpret_cast<quintptr>(hwnd));
}
