#include "core/FileTransferService.h"

#include "core/FileManagerService.h"
#include "core/Settings.h"
#include "core/UnlockService.h"
#include "core/Win32Util.h"

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <knownfolders.h>
#include <propkey.h>
#include <propsys.h>

#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QRunnable>
#include <QTimer>
#include <QWaitCondition>

#include <functional>
#include <string>

#ifndef FOFX_RECYCLEONDELETE
#define FOFX_RECYCLEONDELETE 0x00080000
#endif

namespace {

// Win32 FS APIs are MAX_PATH-limited unless the exe manifest opts into
// longPathAware (Tender's does not) or the path carries the \\?\ prefix.
// Always hand native APIs the extended-length form so copying/deleting deep
// node_modules trees cannot fail with ERROR_PATH_NOT_FOUND at ~260 chars.
std::wstring extendedWinPath(const QString &path)
{
    const QString native = QDir::toNativeSeparators(path);
    if (native.startsWith(QStringLiteral("\\\\?\\")))
        return native.toStdWString();
    if (native.startsWith(QStringLiteral("\\\\")))
        return (QStringLiteral("\\\\?\\UNC\\") + native.mid(2)).toStdWString();
    if (native.size() >= 2 && native.at(0).isLetter() && native.at(1) == QLatin1Char(':'))
        return (QStringLiteral("\\\\?\\") + native).toStdWString();
    return native.toStdWString();
}

QString nativeJoinPath(const QString &dir, const QString &name)
{
    QString base = QDir::toNativeSeparators(dir);
    if (!base.endsWith(QLatin1Char('\\')))
        base += QLatin1Char('\\');
    return base + name;
}

QStringList listDirectoryChildren(const QString &dir)
{
    QStringList out;
    if (dir.isEmpty())
        return out;
    QString base = QDir::toNativeSeparators(dir);
    while (base.size() > 3 && base.endsWith(QLatin1Char('\\')))
        base.chop(1);
    std::wstring pattern = extendedWinPath(base);
    if (!pattern.empty() && pattern.back() != L'\\')
        pattern.push_back(L'\\');
    pattern.push_back(L'*');
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return out;
    do {
        const QString name = QString::fromWCharArray(fd.cFileName);
        if (name == QStringLiteral(".") || name == QStringLiteral(".."))
            continue;
        out.append(nativeJoinPath(base, name));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return out;
}

DWORD attrsOf(const QString &path)
{
    if (path.isEmpty())
        return INVALID_FILE_ATTRIBUTES;
    const std::wstring w = extendedWinPath(path);
    return GetFileAttributesW(w.c_str());
}

bool isDirAttrs(DWORD attrs)
{
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

qint64 fileSizeOf(const QString &path)
{
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    const std::wstring w = extendedWinPath(path);
    if (!GetFileAttributesExW(w.c_str(), GetFileExInfoStandard, &fad))
        return 0;
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        return 0;
    return (qint64(fad.nFileSizeHigh) << 32) | qint64(fad.nFileSizeLow);
}

qint64 computePathSize(const QString &path, const std::function<void(qint64, int)> &tick = {})
{
    qint64 total = 0;
    int items = 0;
    QStringList stack;
    stack.append(path);
    while (!stack.isEmpty()) {
        const QString cur = stack.takeLast();
        const DWORD a = attrsOf(cur);
        if (a == INVALID_FILE_ATTRIBUTES)
            continue;
        if (isDirAttrs(a)) {
            // Never follow junctions/symlinks: size totals would loop forever.
            if (a & FILE_ATTRIBUTE_REPARSE_POINT)
                continue;
            const QStringList children = listDirectoryChildren(cur);
            for (const QString &child : children)
                stack.append(child);
        } else {
            total += fileSizeOf(cur);
            ++items;
            if (tick && (items & 0xFF) == 0)
                tick(total, items);
        }
    }
    if (tick)
        tick(total, items);
    return total;
}

bool sameVolume(const QString &a, const QString &b)
{
    wchar_t va[MAX_PATH * 2]{};
    wchar_t vb[MAX_PATH * 2]{};
    const std::wstring wa = QDir::toNativeSeparators(a).toStdWString();
    const std::wstring wb = QDir::toNativeSeparators(b).toStdWString();
    const BOOL okA = GetVolumePathNameW(wa.c_str(), va, static_cast<DWORD>(std::size(va)));
    const BOOL okB = GetVolumePathNameW(wb.c_str(), vb, static_cast<DWORD>(std::size(vb)));
    if (okA && okB)
        return QString::fromWCharArray(va).compare(QString::fromWCharArray(vb),
                                                   Qt::CaseInsensitive) == 0;
    return QDir::toNativeSeparators(a).left(2).compare(
               QDir::toNativeSeparators(b).left(2), Qt::CaseInsensitive) == 0;
}

int win32ErrorFromHresult(HRESULT hr)
{
    if (!FAILED(hr))
        return 0;
    if (HRESULT_FACILITY(hr) == FACILITY_WIN32)
        return HRESULT_CODE(hr);
    const int low = int(hr & 0xFFFF);
    if (low > 0 && low < 16000)
        return low;
    return int(hr);
}

QString win32Message(int code)
{
    if (code == 0)
        return {};
    wchar_t buf[512]{};
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                   nullptr, DWORD(code), 0, buf,
                                   static_cast<DWORD>(std::size(buf)), nullptr);
    QString text = n > 0 ? QString::fromWCharArray(buf, int(n)).trimmed() : QString();
    if (text.isEmpty())
        text = QStringLiteral("错误代码 %1").arg(code);
    return text;
}

void copyFileMeta(const QString &src, const QString &dst)
{
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    const std::wstring ws = extendedWinPath(src);
    const std::wstring wd = extendedWinPath(dst);
    if (!GetFileAttributesExW(ws.c_str(), GetFileExInfoStandard, &fad))
        return;
    HANDLE h = CreateFileW(wd.c_str(), FILE_WRITE_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        SetFileTime(h, &fad.ftCreationTime, &fad.ftLastAccessTime, &fad.ftLastWriteTime);
        CloseHandle(h);
    }
    const DWORD attrs = fad.dwFileAttributes & ~DWORD(FILE_ATTRIBUTE_DIRECTORY);
    if (attrs != 0)
        SetFileAttributesW(wd.c_str(), attrs);
}

bool deleteSimpleRecursive(const QString &path, int *errOut)
{
    if (errOut)
        *errOut = 0;
    const DWORD a = attrsOf(path);
    if (a == INVALID_FILE_ATTRIBUTES)
        return true; // already gone
    std::wstring w = extendedWinPath(path);
    if (isDirAttrs(a)) {
        const QStringList children = listDirectoryChildren(path);
        for (const QString &child : children) {
            if (!deleteSimpleRecursive(child, errOut))
                return false;
        }
        if (RemoveDirectoryW(w.c_str()))
            return true;
        int e = int(GetLastError());
        if (e == ERROR_ACCESS_DENIED && (a & FILE_ATTRIBUTE_READONLY)) {
            SetFileAttributesW(w.c_str(), a & ~DWORD(FILE_ATTRIBUTE_READONLY));
            if (RemoveDirectoryW(w.c_str()))
                return true;
            e = int(GetLastError());
        }
        if (errOut)
            *errOut = e;
        return false;
    }
    if (DeleteFileW(w.c_str()))
        return true;
    int e = int(GetLastError());
    if (e == ERROR_ACCESS_DENIED && (a & FILE_ATTRIBUTE_READONLY)) {
        SetFileAttributesW(w.c_str(), a & ~DWORD(FILE_ATTRIBUTE_READONLY));
        if (DeleteFileW(w.c_str()))
            return true;
        e = int(GetLastError());
    }
    if (errOut)
        *errOut = e;
    return false;
}

bool deleteRecursiveProgress(const QString &path, std::atomic<bool> *cancel,
                             std::atomic<qint64> *bytesDone, int *errOut,
                             const std::function<void()> &tick)
{
    if (errOut)
        *errOut = 0;
    if (cancel && cancel->load()) {
        if (errOut)
            *errOut = ERROR_REQUEST_ABORTED;
        return false;
    }
    const DWORD a = attrsOf(path);
    if (a == INVALID_FILE_ATTRIBUTES)
        return true; // already gone (retry after partial delete)
    std::wstring w = extendedWinPath(path);
    if (isDirAttrs(a)) {
        const QStringList children = listDirectoryChildren(path);
        for (const QString &child : children) {
            if (!deleteRecursiveProgress(child, cancel, bytesDone, errOut, tick))
                return false;
        }
        if (RemoveDirectoryW(w.c_str()))
            return true;
        int e = int(GetLastError());
        if (e == ERROR_ACCESS_DENIED && (a & FILE_ATTRIBUTE_READONLY)) {
            SetFileAttributesW(w.c_str(), a & ~DWORD(FILE_ATTRIBUTE_READONLY));
            if (RemoveDirectoryW(w.c_str()))
                return true;
            e = int(GetLastError());
        }
        if (errOut)
            *errOut = e;
        return false;
    }
    const qint64 size = fileSizeOf(path);
    if (DeleteFileW(w.c_str())) {
        if (bytesDone)
            bytesDone->fetch_add(size);
        if (tick)
            tick();
        return true;
    }
    int e = int(GetLastError());
    if (e == ERROR_ACCESS_DENIED && (a & FILE_ATTRIBUTE_READONLY)) {
        SetFileAttributesW(w.c_str(), a & ~DWORD(FILE_ATTRIBUTE_READONLY));
        if (DeleteFileW(w.c_str())) {
            if (bytesDone)
                bytesDone->fetch_add(size);
            if (tick)
                tick();
            return true;
        }
        e = int(GetLastError());
    }
    if (errOut)
        *errOut = e;
    return false;
}

int probeDeleteAccess(const QString &path)
{
    const std::wstring w = QDir::toNativeSeparators(path).toStdWString();
    HANDLE h = CreateFileW(w.c_str(), DELETE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return int(GetLastError());
    CloseHandle(h);
    return 0;
}

// Recycle-bin items are enumerated as $R filesystem paths by the file window.
// Shell verbs and IFileOperation need the real recycle-bin IShellItem, which
// can only be obtained by enumerating the Recycle Bin folder (the synthetic
// parsing name "::{645FF040-...}\$R..." does not parse).

QString cleanRecycleDisplayName(QString name)
{
    while (name.endsWith(QLatin1Char('\\')) || name.endsWith(QLatin1Char('/')))
        name.chop(1);
    name.replace(QLatin1Char('/'), QLatin1Char('\\'));
    const int sep = name.lastIndexOf(QLatin1Char('\\'));
    if (sep >= 0 && sep < name.size() - 1)
        name = name.mid(sep + 1);
    return name;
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

QString recycleOriginalPathFor(const QString &path)
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool needUninit = SUCCEEDED(comHr);
    QString original;
    IShellItem *item = findRecycleShellItem(path);
    if (item) {
        PROPERTYKEY prop{};
        QString from;
        QString name;
        if (SUCCEEDED(PSGetPropertyKeyFromName(L"System.Recycle.DeletedFrom", &prop))) {
            IShellItem2 *item2 = nullptr;
            if (SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&item2))) && item2) {
                PWSTR raw = nullptr;
                if (SUCCEEDED(item2->GetString(prop, &raw)) && raw)
                    from = QString::fromWCharArray(raw);
                if (raw)
                    CoTaskMemFree(raw);
                item2->Release();
            }
        }
        PWSTR rawName = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &rawName)) && rawName)
            name = cleanRecycleDisplayName(QString::fromWCharArray(rawName));
        if (rawName)
            CoTaskMemFree(rawName);
        if (!from.isEmpty() && !name.isEmpty())
            original = QDir::toNativeSeparators(QDir(from).filePath(name));
        item->Release();
    }
    if (needUninit)
        CoUninitialize();
    return original;
}

int shellDeletePermanentOne(const QString &path)
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool needUninit = SUCCEEDED(comHr);
    int code = 0;
    IShellItem *item = findRecycleShellItem(path);
    if (!item) {
        code = int(ERROR_FILE_NOT_FOUND);
    } else {
        IFileOperation *op = nullptr;
        HRESULT hr = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL,
                                      IID_PPV_ARGS(&op));
        if (FAILED(hr) || !op) {
            code = win32ErrorFromHresult(hr);
        } else {
            op->SetOperationFlags(FOF_SILENT | FOF_NOERRORUI | FOF_NOCONFIRMATION
                                  | FOF_NOCONFIRMMKDIR);
            hr = op->DeleteItem(item, nullptr);
            if (SUCCEEDED(hr))
                hr = op->PerformOperations();
            BOOL aborted = FALSE;
            op->GetAnyOperationsAborted(&aborted);
            op->Release();
            if (FAILED(hr) || aborted) {
                code = win32ErrorFromHresult(hr);
                if (code == 0)
                    code = int(ERROR_GEN_FAILURE);
            }
        }
        item->Release();
    }
    if (needUninit)
        CoUninitialize();
    return code;
}

int shellRestoreOne(const QString &path)
{
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool needUninit = SUCCEEDED(comHr);
    int code = 0;
    IShellItem *item = findRecycleShellItem(path);
    if (!item) {
        code = int(ERROR_FILE_NOT_FOUND);
    } else {
        PIDLIST_ABSOLUTE pidl = nullptr;
        HRESULT hr = SHGetIDListFromObject(item, &pidl);
        if (FAILED(hr) || !pidl) {
            code = win32ErrorFromHresult(hr);
            if (code == 0)
                code = int(ERROR_PATH_NOT_FOUND);
        } else {
            IShellFolder *parentFolder = nullptr;
            PCUITEMID_CHILD child = nullptr;
            hr = SHBindToParent(pidl, IID_IShellFolder,
                                reinterpret_cast<void **>(&parentFolder), &child);
            IContextMenu *menu = nullptr;
            if (SUCCEEDED(hr) && parentFolder) {
                hr = parentFolder->GetUIObjectOf(nullptr, 1, &child, IID_IContextMenu, nullptr,
                                                 reinterpret_cast<void **>(&menu));
            }
            if (SUCCEEDED(hr) && menu) {
                CMINVOKECOMMANDINFOEX info{};
                info.cbSize = sizeof(info);
                info.fMask = CMIC_MASK_UNICODE;
                info.lpVerb = "undelete";
                info.lpVerbW = L"undelete";
                info.nShow = SW_SHOWNORMAL;
                hr = menu->InvokeCommand(reinterpret_cast<LPCMINVOKECOMMANDINFO>(&info));
                menu->Release();
            }
            if (parentFolder)
                parentFolder->Release();
            CoTaskMemFree(pidl);
            if (FAILED(hr)) {
                code = win32ErrorFromHresult(hr);
                if (code == 0)
                    code = int(ERROR_GEN_FAILURE);
            }
        }
        item->Release();
    }
    if (needUninit)
        CoUninitialize();
    return code;
}

// Locate the recycle-bin item created for a source path (used to roll back a
// delete that was cancelled while the shell was still recycling it).
QString recycleItemForSource(const QString &src)
{
    QString scanError;
    const QVector<FileEntry> entries =
        FileManagerService::scanDirectoryEntries(QStringLiteral("shell:RecycleBinFolder"), true,
                                                 &scanError);
    const QString key =
        QDir::fromNativeSeparators(FileManagerService::normalizeInputPath(src)).toLower();
    const QString nameKey = QFileInfo(src).fileName().toLower();
    QString bestFull;
    qint64 bestFullTime = -1;
    QString bestName;
    qint64 bestNameTime = -1;
    for (const FileEntry &e : entries) {
        const qint64 t = e.deletedAt != 0 ? e.deletedAt : e.modified;
        if (!e.originalPath.isEmpty()) {
            QString orig =
                QDir::fromNativeSeparators(FileManagerService::normalizeInputPath(e.originalPath))
                    .toLower();
            while (orig.endsWith(QLatin1Char('/')))
                orig.chop(1);
            const QString full = orig + QLatin1Char('/') + e.name.toLower();
            if (full == key) {
                if (t >= bestFullTime) {
                    bestFullTime = t;
                    bestFull = e.path;
                }
                continue;
            }
        }
        if (e.name.toLower() == nameKey && t >= bestNameTime) {
            bestNameTime = t;
            bestName = e.path;
        }
    }
    return !bestFull.isEmpty() ? bestFull : bestName;
}

int recycleDeleteOne(const QString &path)
{
    const int pre = probeDeleteAccess(path);
    if (pre != 0)
        return pre;
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool needUninit = SUCCEEDED(comHr);
    IFileOperation *op = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&op));
    int code = 0;
    if (FAILED(hr) || !op) {
        code = win32ErrorFromHresult(hr);
        if (needUninit)
            CoUninitialize();
        return code == 0 ? int(ERROR_GEN_FAILURE) : code;
    }
    op->SetOperationFlags(FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE | FOF_SILENT | FOF_NOERRORUI
                          | FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR);
    const std::wstring w = QDir::toNativeSeparators(path).toStdWString();
    IShellItem *item = nullptr;
    hr = SHCreateItemFromParsingName(w.c_str(), nullptr, IID_PPV_ARGS(&item));
    if (SUCCEEDED(hr) && item) {
        hr = op->DeleteItem(item, nullptr);
        item->Release();
    }
    if (SUCCEEDED(hr))
        hr = op->PerformOperations();
    BOOL aborted = FALSE;
    op->GetAnyOperationsAborted(&aborted);
    op->Release();
    if (needUninit)
        CoUninitialize();
    if (SUCCEEDED(hr) && !aborted)
        code = attrsOf(path) != INVALID_FILE_ATTRIBUTES ? int(ERROR_SHARING_VIOLATION) : 0;
    else {
        code = win32ErrorFromHresult(hr);
        if (code == 0)
            code = attrsOf(path) != INVALID_FILE_ATTRIBUTES ? int(ERROR_SHARING_VIOLATION) : 0;
    }
    return code;
}

struct CopyProgressCtx {
    FileTransferService *svc = nullptr;
    void *execRaw = nullptr;
    int taskId = 0;
    qint64 baseDone = 0;
    qint64 lastPostMs = 0;
    int itemsDone = 0;
    std::atomic<bool> *cancel = nullptr;
};

int copyFileStreaming(const QString &src, const QString &dst, CopyProgressCtx *ctx,
                      PCOPYFILE2_PROGRESS_ROUTINE proc)
{
    COPYFILE2_EXTENDED_PARAMETERS params{};
    params.dwSize = sizeof(params);
    params.pProgressRoutine = proc;
    params.pvCallbackContext = ctx;
    const std::wstring s = extendedWinPath(src);
    const std::wstring d = extendedWinPath(dst);
    const HRESULT hr = CopyFile2(s.c_str(), d.c_str(), &params);
    if (SUCCEEDED(hr))
        return 0;
    return win32ErrorFromHresult(hr);
}

class FunctionRunnable : public QRunnable
{
public:
    explicit FunctionRunnable(std::function<void()> fn)
        : m_fn(std::move(fn))
    {
    }
    void run() override
    {
        if (m_fn)
            m_fn();
    }

private:
    std::function<void()> m_fn;
};

} // namespace

bool FileTransferService::isRecycleItemPath(const QString &path)
{
    const QString p = path.trimmed();
    if (p.startsWith(QStringLiteral("::")))
        return p.contains(QStringLiteral("645FF040-5081-101B-9F08-00AA002F954E"),
                          Qt::CaseInsensitive);
    const QString normalized = QDir::fromNativeSeparators(p);
    return normalized.contains(QStringLiteral("/$Recycle.Bin/"), Qt::CaseInsensitive);
}

struct FileTransferService::ExecutionState {
    QMutex mutex;
    QWaitCondition cond;
    std::atomic<bool> cancel{false};
    std::atomic<qint64> bytesDone{0};
    std::atomic<qint64> bytesTotal{0};
    std::atomic<int> itemsDone{0};
    std::atomic<int> itemsTotal{0};
    std::atomic<int> taskId{0};
    bool promptActive = false;
    QString promptType;
    QString promptPath;
    QString promptTarget;
    QString promptMessage;
    int promptErrorCode = 0;
    QString promptHint;
    bool answered = false;
    QString answer;
    QString applyAllConflictPolicy;
    bool skipAllErrors = false;
    bool probeMode = false;
    QString probeConflict;
    QString probeError;
    QString probeUnlock;
};

FileTransferService::FileTransferService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    m_lightPool.setMaxThreadCount(1);
    m_heavyPool.setMaxThreadCount(1);
}

FileTransferService::~FileTransferService()
{
    m_destroying.store(true);
    for (const auto &exec : m_active) {
        if (!exec)
            continue;
        QMutexLocker locker(&exec->mutex);
        exec->cancel.store(true);
        exec->cond.wakeAll();
    }
    m_active.clear();
    m_lightPool.waitForDone();
    m_heavyPool.waitForDone();
}

bool FileTransferService::isBusyError(int code)
{
    return code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION
        || code == ERROR_ACCESS_DENIED;
}

bool FileTransferService::isNameConflictError(int code)
{
    return code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS;
}

QString FileTransferService::unlockHintFor(const QString &kind, int errorCode)
{
    if (!isBusyError(errorCode))
        return {};
    if (kind == QStringLiteral("move"))
        return QStringLiteral("move");
    if (kind == QStringLiteral("delete"))
        return QStringLiteral("delete");
    if (kind == QStringLiteral("rename"))
        return QStringLiteral("rename");
    return {};
}

QString FileTransferService::classifyConflict(const QString &kind, int errorCode)
{
    if (isBusyError(errorCode)) {
        const QString hint = unlockHintFor(kind, errorCode);
        if (!hint.isEmpty())
            return QStringLiteral("unlock:") + hint;
        return QStringLiteral("error");
    }
    if (isNameConflictError(errorCode)) {
        if (kind == QStringLiteral("copy") || kind == QStringLiteral("move")
            || kind == QStringLiteral("rename"))
            return QStringLiteral("conflict");
        return QStringLiteral("error");
    }
    return QStringLiteral("error");
}

QString FileTransferService::keepBothName(const QString &dir, const QString &name)
{
    auto exists = [&dir](const QString &n) {
        return attrsOf(QDir::toNativeSeparators(QDir(dir).filePath(n))) != INVALID_FILE_ATTRIBUTES;
    };
    if (!exists(name))
        return name;
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    QString base = dot > 0 ? name.left(dot) : name;
    const QString ext = dot > 0 ? name.mid(dot) : QString();
    int start = 2;
    static const QRegularExpression suffixRe(QStringLiteral("^(.*) \\((\\d+)\\)$"));
    const QRegularExpressionMatch m = suffixRe.match(base);
    if (m.hasMatch()) {
        base = m.captured(1);
        start = m.captured(2).toInt() + 1;
        if (start < 2)
            start = 2;
    }
    for (int n = start; n < 100000; ++n) {
        const QString candidate = QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(ext);
        if (!exists(candidate))
            return candidate;
    }
    return QStringLiteral("%1 (%2)%3")
        .arg(base)
        .arg(QDateTime::currentMSecsSinceEpoch())
        .arg(ext);
}

QString FileTransferService::duplicateName(const QString &dir, const QString &name, bool isDir)
{
    auto exists = [&dir](const QString &n) {
        return attrsOf(QDir::toNativeSeparators(QDir(dir).filePath(n)))
            != INVALID_FILE_ATTRIBUTES;
    };
    QString stem = name;
    QString ext;
    if (!isDir) {
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        if (dot > 0) {
            stem = name.left(dot);
            ext = name.mid(dot);
        }
    }
    const QString copyStem = stem + QStringLiteral(" - 副本");
    const QString first = copyStem + ext;
    if (!exists(first))
        return first;
    for (int n = 2; n < 100000; ++n) {
        const QString candidate = QStringLiteral("%1 (%2)%3").arg(copyStem).arg(n).arg(ext);
        if (!exists(candidate))
            return candidate;
    }
    return QStringLiteral("%1 (%2)%3")
        .arg(copyStem)
        .arg(QDateTime::currentMSecsSinceEpoch())
        .arg(ext);
}

bool FileTransferService::isDescendantOrSelf(const QString &candidate, const QString &ancestor)
{
    if (candidate.isEmpty() || ancestor.isEmpty())
        return false;
    auto normalize = [](const QString &p) {
        QString n = QDir::cleanPath(QDir::fromNativeSeparators(p));
        while (n.size() > 3 && n.endsWith(QLatin1Char('/')))
            n.chop(1);
        return n;
    };
    const QString c = normalize(candidate);
    const QString a = normalize(ancestor);
    if (c.compare(a, Qt::CaseInsensitive) == 0)
        return true;
    QString prefix = a;
    if (!prefix.endsWith(QLatin1Char('/')))
        prefix += QLatin1Char('/');
    return c.startsWith(prefix, Qt::CaseInsensitive);
}

QString FileTransferService::formatSpeed(double bytesPerSec)
{
    if (bytesPerSec <= 0.0)
        return {};
    if (bytesPerSec < 1024.0)
        return QStringLiteral("%1 B/s").arg(qRound(bytesPerSec));
    const double kb = bytesPerSec / 1024.0;
    if (kb < 1024.0)
        return QStringLiteral("%1 KB/s").arg(kb, 0, 'f', 1);
    const double mb = kb / 1024.0;
    if (mb < 1024.0)
        return QStringLiteral("%1 MB/s").arg(mb, 0, 'f', 1);
    return QStringLiteral("%1 GB/s").arg(mb / 1024.0, 0, 'f', 2);
}

QString FileTransferService::formatEta(qint64 ms)
{
    if (ms < 0)
        return {};
    if (ms < 1000)
        return QStringLiteral("<1 秒");
    const qint64 sec = ms / 1000;
    if (sec < 60)
        return QStringLiteral("%1 秒").arg(sec);
    if (sec < 3600)
        return QStringLiteral("%1 分 %2 秒").arg(sec / 60).arg(sec % 60);
    return QStringLiteral("%1 小时 %2 分").arg(sec / 3600).arg((sec % 3600) / 60);
}

QString FileTransferService::actionLabel(const QString &kind)
{
    if (kind == QStringLiteral("copy"))
        return QStringLiteral("复制");
    if (kind == QStringLiteral("move"))
        return QStringLiteral("移动");
    if (kind == QStringLiteral("delete"))
        return QStringLiteral("删除");
    if (kind == QStringLiteral("rename"))
        return QStringLiteral("重命名");
    if (kind == QStringLiteral("newFolder"))
        return QStringLiteral("新建文件夹");
    if (kind == QStringLiteral("emptyRecycle"))
        return QStringLiteral("清空回收站");
    if (kind == QStringLiteral("restore"))
        return QStringLiteral("还原");
    return kind;
}

QVariantMap FileTransferService::classifyCase(const QVariantMap &c)
{
    const QString kind = c.value(QStringLiteral("kind")).toString();
    bool codeOk = false;
    int code = c.value(QStringLiteral("errorCode")).toInt(&codeOk);
    if (!codeOk)
        code = c.value(QStringLiteral("code")).toInt();
    const QString decision = classifyConflict(kind, code);
    QString dialog;
    QString hint = unlockHintFor(kind, code);
    bool retry = false;
    QVariantList options;
    if (decision.startsWith(QStringLiteral("unlock:"))) {
        dialog = QStringLiteral("unlock");
        hint = decision.mid(7);
        retry = true;
        options = QVariantList{QStringLiteral("retry-after-unlock")};
    } else if (decision == QStringLiteral("conflict")) {
        dialog = QStringLiteral("conflictDialog");
        retry = true;
        if (kind == QStringLiteral("rename"))
            options = QVariantList{QStringLiteral("replace"), QStringLiteral("cancel")};
        else
            options = QVariantList{QStringLiteral("replace"), QStringLiteral("keepBoth"),
                                   QStringLiteral("skip"), QStringLiteral("allKeepBoth")};
    } else {
        dialog = QStringLiteral("errorDialog");
        retry = false;
        options = QVariantList{QStringLiteral("retry"), QStringLiteral("skip"),
                               QStringLiteral("skipAll"), QStringLiteral("cancel")};
    }
    QVariantMap out;
    out.insert(QStringLiteral("kind"), kind);
    out.insert(QStringLiteral("errorCode"), code);
    out.insert(QStringLiteral("decision"), decision);
    out.insert(QStringLiteral("dialog"), dialog);
    out.insert(QStringLiteral("unlockHint"), hint);
    out.insert(QStringLiteral("retry"), retry);
    out.insert(QStringLiteral("options"), options);
    if (c.contains(QStringLiteral("path")))
        out.insert(QStringLiteral("path"), c.value(QStringLiteral("path")));
    if (c.contains(QStringLiteral("target")))
        out.insert(QStringLiteral("target"), c.value(QStringLiteral("target")));
    const QString dir = c.value(QStringLiteral("dir")).toString();
    const QString name = c.value(QStringLiteral("name")).toString();
    if (!dir.isEmpty() && !name.isEmpty())
        out.insert(QStringLiteral("keepBothName"), keepBothName(dir, name));
    return out;
}

bool FileTransferService::probeConflictToFile(const QString &specFile, const QString &outFile)
{
    QFile in(specFile);
    if (!in.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(in.readAll());
    if (!doc.isObject() && !doc.isArray())
        return false;
    QJsonArray cases;
    if (doc.isObject()) {
        const QJsonObject root = doc.object();
        if (root.contains(QStringLiteral("cases")))
            cases = root.value(QStringLiteral("cases")).toArray();
        else
            cases.append(root);
    } else {
        cases = doc.array();
    }
    QJsonArray results;
    for (const QJsonValue &v : cases) {
        const QVariantMap c = v.toObject().toVariantMap();
        results.append(QJsonObject::fromVariantMap(classifyCase(c)));
    }
    QJsonObject out;
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("results"), results);
    const QString path = outFile.isEmpty() ? specFile + QStringLiteral(".out.json") : outFile;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;
    f.write(QJsonDocument(out).toJson(QJsonDocument::Indented));
    return true;
}

bool FileTransferService::probeTransferToFile(const QString &specFile)
{
    QFile in(specFile);
    if (!in.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(in.readAll());
    if (!doc.isObject())
        return false;
    const QJsonObject root = doc.object();
    const QString outPath = root.value(QStringLiteral("out")).toString(specFile
                                                                         + QStringLiteral(".out.json"));
    const QJsonArray ops = root.value(QStringLiteral("ops")).toArray();
    const QString defConflict = root.value(QStringLiteral("conflict")).toString("keepBoth");
    const QString defError = root.value(QStringLiteral("error")).toString("skip");
    const QString defUnlock = root.value(QStringLiteral("unlock")).toString("fail");

    FileTransferService svc;
    int queuedCount = 0;
    int completed = 0;
    QEventLoop loop;
    QObject::connect(&svc, &FileTransferService::taskFinished, &loop,
                     [&](int, bool, const QStringList &) {
                         ++completed;
                         if (completed >= queuedCount)
                             loop.quit();
                     });
    for (const QJsonValue &v : ops) {
        const QJsonObject op = v.toObject();
        QVariantMap probeOpts;
        probeOpts.insert(QStringLiteral("conflict"),
                         op.value(QStringLiteral("conflict")).toString(defConflict));
        probeOpts.insert(QStringLiteral("error"),
                         op.value(QStringLiteral("error")).toString(defError));
        probeOpts.insert(QStringLiteral("unlock"),
                         op.value(QStringLiteral("unlock")).toString(defUnlock));
        QStringList sources;
        for (const QJsonValue &sv : op.value(QStringLiteral("sources")).toArray())
            sources.append(FileManagerService::normalizeInputPath(sv.toString()));
        const QString kind = op.value(QStringLiteral("kind")).toString();
        const QString destRaw = op.value(QStringLiteral("destDir")).toString();
        const QString destAlt = op.value(QStringLiteral("dest")).toString();
        const QString destDir =
            FileManagerService::normalizeInputPath(destRaw.isEmpty() ? destAlt : destRaw);
        const QString newName = op.value(QStringLiteral("newName")).toString();
        const bool permanent = op.value(QStringLiteral("permanent")).toBool(false);
        const int id = svc.enqueueTask(kind, sources, destDir, newName, permanent, QStringList(),
                                       false, probeOpts);
        const int idx = svc.indexOfTask(id);
        if (idx >= 0 && svc.m_tasks.at(idx).toMap().value(QStringLiteral("state")).toString()
                != QStringLiteral("failed")) {
            ++queuedCount;
        }
    }
    if (queuedCount > 0) {
        QTimer timer;
        timer.setSingleShot(true);
        timer.start(60000);
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        loop.exec();
    }

    QJsonArray resultOps;
    for (const QVariant &v : svc.m_tasks) {
        const QVariantMap t = v.toMap();
        QJsonObject o = QJsonObject::fromVariantMap(t);
        const QStringList sources = t.value(QStringLiteral("sources")).toStringList();
        QJsonArray srcExists;
        for (const QString &s : sources)
            srcExists.append(attrsOf(s) != INVALID_FILE_ATTRIBUTES);
        o.insert(QStringLiteral("sourceExists"), srcExists);
        const QStringList produced = t.value(QStringLiteral("producedNames")).toStringList();
        const QString destDir = t.value(QStringLiteral("destDir")).toString();
        const QString kind = t.value(QStringLiteral("kind")).toString();
        QJsonArray producedPaths;
        for (const QString &name : produced) {
            QString p;
            if (kind == QStringLiteral("rename"))
                p = QDir::toNativeSeparators(QDir(QFileInfo(sources.value(0)).absolutePath())
                                                 .filePath(name));
            else if (kind == QStringLiteral("newFolder"))
                p = QDir::toNativeSeparators(QDir(sources.value(0)).filePath(name));
            else
                p = QDir::toNativeSeparators(QDir(destDir).filePath(name));
            QJsonObject po;
            po.insert(QStringLiteral("path"), p);
            po.insert(QStringLiteral("exists"), attrsOf(p) != INVALID_FILE_ATTRIBUTES);
            producedPaths.append(po);
        }
        o.insert(QStringLiteral("producedPaths"), producedPaths);
        if (!destDir.isEmpty() && isDirAttrs(attrsOf(destDir))) {
            QStringList names;
            const QFileInfoList entries = QDir(destDir).entryInfoList(
                QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
            for (const QFileInfo &fi : entries)
                names.append(fi.fileName());
            o.insert(QStringLiteral("destEntries"), QJsonArray::fromStringList(names));
        }
        resultOps.append(o);
    }
    QJsonObject out;
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("ops"), resultOps);
    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;
    f.write(QJsonDocument(out).toJson(QJsonDocument::Indented));
    return true;
}

// ---------------- queue / state ----------------

int FileTransferService::indexOfTask(int id) const
{
    for (int i = 0; i < m_tasks.size(); ++i) {
        if (m_tasks.at(i).toMap().value(QStringLiteral("id")).toInt() == id)
            return i;
    }
    return -1;
}

bool FileTransferService::isLightKind(const QString &kind)
{
    return kind == QStringLiteral("rename") || kind == QStringLiteral("newFolder");
}

void FileTransferService::decorateTask(QVariantMap &task) const
{
    const QString kind = task.value(QStringLiteral("kind")).toString();
    const QString state = task.value(QStringLiteral("state")).toString();
    const bool light = isLightKind(kind);
    task.insert(QStringLiteral("light"), light);
    bool canPin = false;
    bool canMoveUp = false;
    bool canMoveDown = false;
    if (!light && state == QStringLiteral("queued")) {
        int pos = -1;
        int count = 0;
        const int id = task.value(QStringLiteral("id")).toInt();
        for (const QVariant &v : m_tasks) {
            const QVariantMap tm = v.toMap();
            if (tm.value(QStringLiteral("state")).toString() != QStringLiteral("queued"))
                continue;
            if (isLightKind(tm.value(QStringLiteral("kind")).toString()))
                continue;
            if (tm.value(QStringLiteral("id")).toInt() == id)
                pos = count;
            ++count;
        }
        if (pos >= 0) {
            canPin = pos > 0;
            canMoveUp = pos > 0;
            canMoveDown = pos < count - 1;
        }
    }
    task.insert(QStringLiteral("canPin"), canPin);
    task.insert(QStringLiteral("canMoveUp"), canMoveUp);
    task.insert(QStringLiteral("canMoveDown"), canMoveDown);
    const qint64 done = task.value(QStringLiteral("bytesDone")).toLongLong();
    const qint64 total = task.value(QStringLiteral("bytesTotal")).toLongLong();
    double percent = total > 0 ? double(done) / double(total) : -1.0;
    if (state == QStringLiteral("done"))
        percent = 1.0;
    task.insert(QStringLiteral("percent"),
                percent < 0.0 ? -1.0 : qBound(0.0, percent, 1.0));
    task.insert(QStringLiteral("kindLabel"), actionLabel(kind));
    task.insert(QStringLiteral("speedText"),
                formatSpeed(task.value(QStringLiteral("speedBps")).toDouble()));
    task.insert(QStringLiteral("etaText"),
                formatEta(task.value(QStringLiteral("etaMs")).toLongLong()));
    QString stateText;
    if (state == QStringLiteral("queued"))
        stateText = QStringLiteral("等待中");
    else if (state == QStringLiteral("running")) {
        const QString msg = task.value(QStringLiteral("message")).toString();
        stateText = msg.isEmpty() ? QStringLiteral("正在处理…") : msg;
    }
    else if (state == QStringLiteral("waitingUnlock"))
        stateText = QStringLiteral("等待解锁");
    else if (state == QStringLiteral("waitingConflict"))
        stateText = QStringLiteral("等待选择");
    else if (state == QStringLiteral("waitingError"))
        stateText = QStringLiteral("需要处理");
    else if (state == QStringLiteral("done"))
        stateText = QStringLiteral("已完成");
    else if (state == QStringLiteral("failed"))
        stateText = task.value(QStringLiteral("error")).toString().isEmpty()
            ? QStringLiteral("失败")
            : task.value(QStringLiteral("error")).toString();
    else if (state == QStringLiteral("cancelled"))
        stateText = QStringLiteral("已取消");
    else if (state == QStringLiteral("skipped"))
        stateText = QStringLiteral("已跳过");
    if (task.value(QStringLiteral("cancelRequested")).toBool()
        && (state == QStringLiteral("running") || state == QStringLiteral("waitingUnlock")
            || state == QStringLiteral("waitingConflict") || state == QStringLiteral("waitingError")))
        stateText = QStringLiteral("正在取消…");
    task.insert(QStringLiteral("stateText"), stateText);
    const QStringList sources = task.value(QStringLiteral("sources")).toStringList();
    QString nameText;
    if (kind == QStringLiteral("emptyRecycle"))
        nameText = QStringLiteral("回收站");
    else if (kind == QStringLiteral("newFolder"))
        nameText = task.value(QStringLiteral("newName")).toString();
    else if (!sources.isEmpty()) {
        nameText = QFileInfo(sources.first()).fileName();
        if (sources.size() > 1)
            nameText += QStringLiteral(" 等 %1 项").arg(sources.size());
    }
    task.insert(QStringLiteral("nameText"), nameText);
    QString destText = task.value(QStringLiteral("destDir")).toString();
    if (kind == QStringLiteral("rename"))
        destText = task.value(QStringLiteral("newName")).toString();
    else if (!destText.isEmpty() && task.value(QStringLiteral("newName")).toString().isEmpty()
             && sources.size() == 1) {
        destText = QDir::toNativeSeparators(QDir(destText).filePath(
            QFileInfo(sources.first()).fileName()));
    }
    task.insert(QStringLiteral("destText"), destText);
    task.insert(QStringLiteral("bytesDoneText"), FileListModel::formatSize(done));
    task.insert(QStringLiteral("bytesTotalText"),
                total > 0 ? FileListModel::formatSize(total) : QString());
}

void FileTransferService::notifyTasksChanged()
{
    for (int i = 0; i < m_tasks.size(); ++i) {
        QVariantMap t = m_tasks.at(i).toMap();
        decorateTask(t);
        m_tasks[i] = t;
    }
    emit tasksChanged();
}

void FileTransferService::setKeepFinished(bool keep)
{
    if (m_keepFinished == keep)
        return;
    m_keepFinished = keep;
    if (keep)
        ++m_completionGeneration;
}

QString FileTransferService::batchResultSummary(const QVariantList &tasks)
{
    int done = 0;
    int failed = 0;
    int cancelled = 0;
    for (const QVariant &v : tasks) {
        const QString s = v.toMap().value(QStringLiteral("state")).toString();
        if (s == QStringLiteral("done"))
            ++done;
        else if (s == QStringLiteral("failed"))
            ++failed;
        else if (s == QStringLiteral("cancelled") || s == QStringLiteral("skipped"))
            ++cancelled;
    }
    return QStringLiteral("完成 %1 · 失败 %2 · 已取消 %3").arg(done).arg(failed).arg(cancelled);
}

// Failed/cancelled tasks are discarded (cancelled = abandoned). When the
// queue goes idle, briefly show the remaining done tasks and then clear and
// close the transfer window. While keepFinished is enabled (transfer window
// closed with running work), results are retained for the completion notice.
void FileTransferService::maybeCloseWhenIdle()
{
    if (!m_active.isEmpty() || busy())
        return;
    if (m_keepFinished)
        return;
    for (const QVariant &v : m_tasks) {
        const QVariantMap tm = v.toMap();
        if (tm.value(QStringLiteral("probeMode")).toBool())
            return;
        if (tm.value(QStringLiteral("state")).toString() != QStringLiteral("done"))
            return;
    }
    const int gen = ++m_completionGeneration;
    QTimer::singleShot(500, this, [this, gen]() {
        if (gen != m_completionGeneration || !m_active.isEmpty() || busy())
            return;
        for (const QVariant &v : m_tasks) {
            if (v.toMap().value(QStringLiteral("state")).toString()
                != QStringLiteral("done"))
                return;
        }
        m_tasks.clear();
        m_conflictInfo.clear();
        m_errorInfo.clear();
        notifyTasksChanged();
        emit closeWindowRequested();
    });
}

bool FileTransferService::busy() const
{
    for (const QVariant &v : m_tasks) {
        const QString s = v.toMap().value(QStringLiteral("state")).toString();
        if (s == QStringLiteral("queued") || s == QStringLiteral("running")
            || s == QStringLiteral("waitingUnlock") || s == QStringLiteral("waitingConflict")
            || s == QStringLiteral("waitingError"))
            return true;
    }
    return false;
}

QString FileTransferService::summaryText() const
{
    if (m_tasks.isEmpty())
        return QStringLiteral("暂无传输任务");
    int running = 0;
    int queued = 0;
    int done = 0;
    int failed = 0;
    for (const QVariant &v : m_tasks) {
        const QString s = v.toMap().value(QStringLiteral("state")).toString();
        if (s == QStringLiteral("running") || s == QStringLiteral("waitingUnlock")
            || s == QStringLiteral("waitingConflict") || s == QStringLiteral("waitingError"))
            ++running;
        else if (s == QStringLiteral("queued"))
            ++queued;
        else if (s == QStringLiteral("done"))
            ++done;
        else if (s == QStringLiteral("failed"))
            ++failed;
    }
    QStringList parts;
    if (running > 0)
        parts.append(QStringLiteral("进行中 %1").arg(running));
    if (queued > 0)
        parts.append(QStringLiteral("等待 %1").arg(queued));
    if (done > 0)
        parts.append(QStringLiteral("完成 %1").arg(done));
    if (failed > 0)
        parts.append(QStringLiteral("失败 %1").arg(failed));
    return parts.join(QStringLiteral(" · "));
}

int FileTransferService::enqueueTask(const QString &kind, const QStringList &sources,
                                     const QString &destDir, const QString &newName,
                                     bool permanent, const QStringList &selectNames,
                                     bool clearClipboardAfter, const QVariantMap &probeOptions,
                                     bool undoOrigin)
{
    QString invalid;
    if (kind == QStringLiteral("copy") || kind == QStringLiteral("move")) {
        if (sources.isEmpty())
            invalid = QStringLiteral("没有可处理的文件");
        else if (destDir.isEmpty() || !isDirAttrs(attrsOf(destDir)))
            invalid = QStringLiteral("目标文件夹不存在");
        if (invalid.isEmpty()) {
            for (const QString &src : sources) {
                if (isDirAttrs(attrsOf(src)) && isDescendantOrSelf(destDir, src)) {
                    invalid = QStringLiteral("不能将文件夹移动到其自身或子文件夹内");
                    break;
                }
            }
        }
    } else if (kind == QStringLiteral("delete")) {
        if (sources.isEmpty())
            invalid = QStringLiteral("没有可删除的项目");
    } else if (kind == QStringLiteral("restore")) {
        if (sources.isEmpty())
            invalid = QStringLiteral("没有可还原的项目");
    } else if (kind == QStringLiteral("rename")) {
        if (sources.size() != 1 || sources.first().isEmpty() || newName.trimmed().isEmpty())
            invalid = QStringLiteral("重命名参数无效");
    } else if (kind == QStringLiteral("newFolder")) {
        if (sources.isEmpty() || !isDirAttrs(attrsOf(sources.first())))
            invalid = QStringLiteral("目标文件夹不存在");
    }

    const int id = m_nextTaskId++;
    QVariantMap task;
    task.insert(QStringLiteral("id"), id);
    task.insert(QStringLiteral("kind"), kind);
    task.insert(QStringLiteral("sources"), sources);
    task.insert(QStringLiteral("destDir"), destDir);
    task.insert(QStringLiteral("newName"), newName);
    task.insert(QStringLiteral("permanent"), permanent);
    task.insert(QStringLiteral("selectNames"), selectNames);
    task.insert(QStringLiteral("clearClipboardAfter"), clearClipboardAfter);
    task.insert(QStringLiteral("undoOrigin"), undoOrigin);
    task.insert(QStringLiteral("cancelRequested"), false);
    task.insert(QStringLiteral("state"),
                invalid.isEmpty() ? QStringLiteral("queued") : QStringLiteral("failed"));
    task.insert(QStringLiteral("error"), invalid);
    task.insert(QStringLiteral("errorCode"), 0);
    task.insert(QStringLiteral("message"), invalid);
    task.insert(QStringLiteral("bytesDone"), qint64(0));
    task.insert(QStringLiteral("bytesTotal"), qint64(0));
    task.insert(QStringLiteral("itemsDone"), 0);
    task.insert(QStringLiteral("itemsTotal"), sources.isEmpty() ? 1 : sources.size());
    task.insert(QStringLiteral("speedBps"), 0.0);
    task.insert(QStringLiteral("etaMs"), qint64(-1));
    task.insert(QStringLiteral("lastTickMs"), qint64(0));
    task.insert(QStringLiteral("lastBytes"), qint64(0));
    task.insert(QStringLiteral("producedNames"), QStringList());
    task.insert(QStringLiteral("failedSources"), QStringList());
    task.insert(QStringLiteral("decisions"), QVariantList());
    if (!probeOptions.isEmpty()) {
        task.insert(QStringLiteral("probeMode"), true);
        task.insert(QStringLiteral("probeConflict"),
                    probeOptions.value(QStringLiteral("conflict")).toString());
        task.insert(QStringLiteral("probeError"),
                    probeOptions.value(QStringLiteral("error")).toString());
        task.insert(QStringLiteral("probeUnlock"),
                    probeOptions.value(QStringLiteral("unlock")).toString());
    }
    if (!invalid.isEmpty() && probeOptions.isEmpty()) {
        // Non-probe invalid requests never stay in the transfer window.
        return id;
    }
    bool retainFinished = false;
    for (const QVariant &v : m_tasks) {
        const QString s = v.toMap().value(QStringLiteral("state")).toString();
        if (s == QStringLiteral("done") || s == QStringLiteral("failed")
            || s == QStringLiteral("cancelled") || s == QStringLiteral("skipped")) {
            retainFinished = true;
            break;
        }
    }
    if (m_keepFinished && !busy() && retainFinished) {
        // A new task starts after the retained batch finished: the old held
        // results are released so the next completion summary covers only the
        // new batch.
        m_keepFinished = false;
        QVariantList kept;
        for (const QVariant &v : m_tasks) {
            const QString s = v.toMap().value(QStringLiteral("state")).toString();
            if (s == QStringLiteral("done") || s == QStringLiteral("failed")
                || s == QStringLiteral("cancelled") || s == QStringLiteral("skipped"))
                continue;
            kept.append(v);
        }
        m_tasks = kept;
    }
    m_tasks.append(task);
    notifyTasksChanged();
    if (invalid.isEmpty())
        pumpQueue();
    return id;
}

int FileTransferService::enqueueCopy(const QStringList &sources, const QString &destDir)
{
    return enqueueTask(QStringLiteral("copy"), sources, destDir, QString(), false, {}, false);
}

int FileTransferService::enqueueMove(const QStringList &sources, const QString &destDir)
{
    return enqueueTask(QStringLiteral("move"), sources, destDir, QString(), false, {}, false);
}

int FileTransferService::enqueueDelete(const QStringList &sources, bool permanent)
{
    return enqueueTask(QStringLiteral("delete"), sources, QString(), QString(), permanent, {},
                       false);
}

int FileTransferService::enqueueRestore(const QStringList &sources)
{
    return enqueueTask(QStringLiteral("restore"), sources, QString(), QString(), true, {}, false);
}

int FileTransferService::enqueueRename(const QString &path, const QString &newName)
{
    return enqueueTask(QStringLiteral("rename"), QStringList{path}, QString(), newName, false, {},
                       false);
}

int FileTransferService::enqueueNewFolder(const QString &dir, const QString &name)
{
    return enqueueTask(QStringLiteral("newFolder"), QStringList{dir}, QString(), name, false, {},
                       false);
}

int FileTransferService::enqueueEmptyRecycle()
{
    return enqueueTask(QStringLiteral("emptyRecycle"), QStringList(), QString(), QString(), false,
                       {}, false);
}

int FileTransferService::enqueueFromFileManager(const QString &kind, const QStringList &sources,
                                                const QString &destDir, bool permanent,
                                                const QStringList &selectNames,
                                                bool clearClipboardAfter)
{
    if (kind == QStringLiteral("emptyRecycle"))
        return enqueueEmptyRecycle();
    return enqueueTask(kind, sources, destDir, QString(), permanent, selectNames,
                       clearClipboardAfter);
}

int FileTransferService::enqueueUndo(const QString &kind, const QStringList &sources,
                                     const QString &destDir, const QString &newName,
                                     bool permanent)
{
    return enqueueTask(kind, sources, destDir, newName, permanent, {}, false, {}, true);
}

void FileTransferService::cancelTask(int id)
{
    const int idx = indexOfTask(id);
    if (idx < 0)
        return;
    const QVariantMap t = m_tasks.at(idx).toMap();
    const bool probeMode = t.value(QStringLiteral("probeMode")).toBool();
    const QString state = t.value(QStringLiteral("state")).toString();
    if (state == QStringLiteral("done") || state == QStringLiteral("failed")
        || state == QStringLiteral("cancelled") || state == QStringLiteral("skipped"))
        return;
    const auto activeIt = m_active.constFind(id);
    if (activeIt != m_active.constEnd()) {
        const auto exec = activeIt.value();
        {
            QMutexLocker locker(&exec->mutex);
            exec->cancel.store(true);
            exec->cond.wakeAll();
        }
        QVariantMap pending = t;
        pending.insert(QStringLiteral("cancelRequested"), true);
        pending.insert(QStringLiteral("message"), QStringLiteral("正在取消…"));
        m_tasks[idx] = pending;
        const bool ownedPrompt = m_promptTaskId == id;
        if (ownedPrompt) {
            clearPromptUi();
            emit promptChanged();
        }
        notifyTasksChanged();
        if (ownedPrompt && !m_suppressPromptNext)
            promptNextPending();
        return;
    }
    if (probeMode) {
        QVariantMap m = t;
        m.insert(QStringLiteral("state"), QStringLiteral("cancelled"));
        m.insert(QStringLiteral("message"), QStringLiteral("已取消"));
        m.insert(QStringLiteral("speedBps"), 0.0);
        m.insert(QStringLiteral("etaMs"), qint64(-1));
        m_tasks[idx] = m;
        notifyTasksChanged();
        return;
    }
    // Cancelled means abandoned: remove queued tasks outright.
    m_tasks.removeAt(idx);
    notifyTasksChanged();
    maybeCloseWhenIdle();
}

void FileTransferService::cancelAll()
{
    QList<int> activeIds;
    for (auto it = m_active.constBegin(); it != m_active.constEnd(); ++it)
        activeIds.append(it.key());
    for (int i = m_tasks.size() - 1; i >= 0; --i) {
        const QVariantMap t = m_tasks.at(i).toMap();
        const int id = t.value(QStringLiteral("id")).toInt();
        const QString s = t.value(QStringLiteral("state")).toString();
        if (s == QStringLiteral("done") || s == QStringLiteral("failed")
            || s == QStringLiteral("cancelled") || s == QStringLiteral("skipped"))
            continue;
        if (activeIds.contains(id))
            continue; // handled below
        if (t.value(QStringLiteral("probeMode")).toBool()) {
            QVariantMap m = t;
            m.insert(QStringLiteral("state"), QStringLiteral("cancelled"));
            m.insert(QStringLiteral("message"), QStringLiteral("已取消"));
            m_tasks[i] = m;
        } else {
            m_tasks.removeAt(i);
        }
    }
    if (!activeIds.isEmpty()) {
        bool hadPrompt = false;
        m_suppressPromptNext = true;
        for (int id : activeIds) {
            if (m_promptTaskId == id)
                hadPrompt = true;
            cancelTask(id);
        }
        m_suppressPromptNext = false;
        if (hadPrompt)
            promptNextPending();
    } else {
        notifyTasksChanged();
        maybeCloseWhenIdle();
    }
}

bool FileTransferService::moveTransferTask(int id, int delta)
{
    if (delta != -1 && delta != 1)
        return false;
    QList<int> heavyRows;
    for (int i = 0; i < m_tasks.size(); ++i) {
        const QVariantMap t = m_tasks.at(i).toMap();
        if (t.value(QStringLiteral("state")).toString() != QStringLiteral("queued"))
            continue;
        if (isLightKind(t.value(QStringLiteral("kind")).toString()))
            continue;
        heavyRows.append(i);
    }
    int pos = -1;
    for (int p = 0; p < heavyRows.size(); ++p) {
        if (m_tasks.at(heavyRows.at(p)).toMap().value(QStringLiteral("id")).toInt() == id) {
            pos = p;
            break;
        }
    }
    if (pos < 0)
        return false;
    const int target = pos + delta;
    if (target < 0 || target >= heavyRows.size())
        return false;
    const int a = heavyRows.at(pos);
    const int b = heavyRows.at(target);
    QVariant va = m_tasks.at(a);
    QVariant vb = m_tasks.at(b);
    m_tasks[a] = vb;
    m_tasks[b] = va;
    notifyTasksChanged();
    pumpQueue();
    return true;
}

bool FileTransferService::pinTransferTask(int id)
{
    QList<int> heavyRows;
    for (int i = 0; i < m_tasks.size(); ++i) {
        const QVariantMap t = m_tasks.at(i).toMap();
        if (t.value(QStringLiteral("state")).toString() != QStringLiteral("queued"))
            continue;
        if (isLightKind(t.value(QStringLiteral("kind")).toString()))
            continue;
        heavyRows.append(i);
    }
    int pos = -1;
    for (int p = 0; p < heavyRows.size(); ++p) {
        if (m_tasks.at(heavyRows.at(p)).toMap().value(QStringLiteral("id")).toInt() == id) {
            pos = p;
            break;
        }
    }
    if (pos <= 0)
        return false;
    const int from = heavyRows.at(pos);
    const int to = heavyRows.at(0);
    const QVariant moved = m_tasks.takeAt(from);
    m_tasks.insert(to, moved);
    notifyTasksChanged();
    pumpQueue();
    return true;
}

void FileTransferService::retryTask(int id)
{
    const int idx = indexOfTask(id);
    if (idx < 0)
        return;
    QVariantMap t = m_tasks.at(idx).toMap();
    const QString s = t.value(QStringLiteral("state")).toString();
    if (s != QStringLiteral("failed") && s != QStringLiteral("cancelled"))
        return;
    t.insert(QStringLiteral("state"), QStringLiteral("queued"));
    t.insert(QStringLiteral("error"), QString());
    t.insert(QStringLiteral("errorCode"), 0);
    t.insert(QStringLiteral("message"), QString());
    t.insert(QStringLiteral("bytesDone"), qint64(0));
    t.insert(QStringLiteral("speedBps"), 0.0);
    t.insert(QStringLiteral("etaMs"), qint64(-1));
    t.insert(QStringLiteral("lastTickMs"), qint64(0));
    t.insert(QStringLiteral("lastBytes"), qint64(0));
    t.insert(QStringLiteral("producedNames"), QStringList());
    t.insert(QStringLiteral("failedSources"), QStringList());
    t.insert(QStringLiteral("decisions"), QVariantList());
    t.insert(QStringLiteral("cancelRequested"), false);
    m_tasks[idx] = t;
    notifyTasksChanged();
    pumpQueue();
}

void FileTransferService::retryFailed()
{
    const QList<int> ids = [this]() {
        QList<int> out;
        for (const QVariant &v : m_tasks) {
            const QVariantMap t = v.toMap();
            const QString s = t.value(QStringLiteral("state")).toString();
            if (s == QStringLiteral("failed") || s == QStringLiteral("cancelled"))
                out.append(t.value(QStringLiteral("id")).toInt());
        }
        return out;
    }();
    for (int id : ids)
        retryTask(id);
}

void FileTransferService::clearFinished()
{
    QVariantList kept;
    for (const QVariant &v : m_tasks) {
        const QVariantMap t = v.toMap();
        const QString s = t.value(QStringLiteral("state")).toString();
        if (s == QStringLiteral("done") || s == QStringLiteral("failed")
            || s == QStringLiteral("cancelled") || s == QStringLiteral("skipped"))
            continue;
        kept.append(t);
    }
    if (kept.size() == m_tasks.size())
        return;
    m_tasks = kept;
    notifyTasksChanged();
}

void FileTransferService::clearPromptUi()
{
    m_promptTaskId = 0;
    m_promptType.clear();
    m_conflictInfo.clear();
    m_errorInfo.clear();
}

void FileTransferService::resolveConflict(const QString &policy)
{
    if (m_promptType != QStringLiteral("conflict"))
        return;
    const int taskId = m_promptTaskId;
    const auto it = m_active.constFind(taskId);
    if (it == m_active.constEnd() || !it.value())
        return;
    const auto exec = it.value();
    QString answer = policy;
    QString applyPolicy;
    if (policy == QStringLiteral("allKeepBoth") || policy == QStringLiteral("applyAll")) {
        answer = QStringLiteral("keepBoth");
        applyPolicy = QStringLiteral("keepBoth");
    } else if (policy == QStringLiteral("replaceAll")) {
        answer = QStringLiteral("replace");
        applyPolicy = QStringLiteral("replace");
    } else if (policy == QStringLiteral("skipAll")) {
        answer = QStringLiteral("skip");
        applyPolicy = QStringLiteral("skip");
    }
    {
        QMutexLocker locker(&exec->mutex);
        if (!applyPolicy.isEmpty())
            exec->applyAllConflictPolicy = applyPolicy;
        exec->answer = answer;
        exec->answered = true;
        exec->cond.wakeAll();
    }
    clearPromptUi();
    const int idx = indexOfTask(taskId);
    if (idx >= 0) {
        QVariantMap t = m_tasks.at(idx).toMap();
        t.insert(QStringLiteral("state"), QStringLiteral("running"));
        t.insert(QStringLiteral("message"), QString());
        m_tasks[idx] = t;
    }
    emit promptChanged();
    notifyTasksChanged();
    promptNextPending();
}

void FileTransferService::resolveError(const QString &choice)
{
    if (m_promptType != QStringLiteral("error"))
        return;
    const int taskId = m_promptTaskId;
    const auto it = m_active.constFind(taskId);
    if (it == m_active.constEnd() || !it.value())
        return;
    const auto exec = it.value();
    QString answer = choice;
    bool skipAll = false;
    bool cancelTask = false;
    if (choice == QStringLiteral("skipAll")) {
        answer = QStringLiteral("skip");
        skipAll = true;
    } else if (choice == QStringLiteral("retry")) {
        answer = QStringLiteral("retry");
    } else if (choice == QStringLiteral("skip")) {
        answer = QStringLiteral("skip");
    } else if (choice == QStringLiteral("cancel")) {
        answer = QStringLiteral("cancel");
        cancelTask = true;
    }
    {
        QMutexLocker locker(&exec->mutex);
        if (skipAll)
            exec->skipAllErrors = true;
        if (cancelTask)
            exec->cancel.store(true);
        exec->answer = answer;
        exec->answered = true;
        exec->cond.wakeAll();
    }
    clearPromptUi();
    const int idx = indexOfTask(taskId);
    if (idx >= 0) {
        QVariantMap t = m_tasks.at(idx).toMap();
        t.insert(QStringLiteral("state"), QStringLiteral("running"));
        t.insert(QStringLiteral("message"), QString());
        m_tasks[idx] = t;
    }
    emit promptChanged();
    notifyTasksChanged();
    promptNextPending();
}

void FileTransferService::handleUnlockResult(const QString &path, bool ok)
{
    Q_UNUSED(path);
    if (m_promptType != QStringLiteral("unlock"))
        return;
    const int taskId = m_promptTaskId;
    const auto it = m_active.constFind(taskId);
    if (it == m_active.constEnd() || !it.value())
        return;
    const auto exec = it.value();
    {
        QMutexLocker locker(&exec->mutex);
        if (exec->promptType != QStringLiteral("unlock"))
            return;
        exec->answer = ok ? QStringLiteral("retry") : QStringLiteral("cancel");
        exec->answered = true;
        exec->cond.wakeAll();
    }
    clearPromptUi();
    const int idx = indexOfTask(taskId);
    if (idx >= 0) {
        QVariantMap t = m_tasks.at(idx).toMap();
        t.insert(QStringLiteral("state"), QStringLiteral("running"));
        t.insert(QStringLiteral("message"),
                 ok ? QStringLiteral("解锁完成，正在重试…") : QStringLiteral("未解锁"));
        m_tasks[idx] = t;
    }
    emit promptChanged();
    notifyTasksChanged();
    // ShellController::closeUnlockWindow calls this while the unlock window is
    // still tearing down; defer the next prompt so it cannot reopen reentrantly.
    QTimer::singleShot(0, this, [this]() { promptNextPending(); });
}

void FileTransferService::seedDemo()
{
    if (!m_tasks.isEmpty())
        return;
    auto add = [this](const QString &kind, const QStringList &sources, const QString &dest,
                      const QString &state, qint64 done, qint64 total, double speed, qint64 eta,
                      const QString &message) {
        QVariantMap t;
        const int id = m_nextTaskId++;
        t.insert(QStringLiteral("id"), id);
        t.insert(QStringLiteral("kind"), kind);
        t.insert(QStringLiteral("sources"), sources);
        t.insert(QStringLiteral("destDir"), dest);
        t.insert(QStringLiteral("newName"), QString());
        t.insert(QStringLiteral("permanent"), false);
        t.insert(QStringLiteral("state"), state);
        t.insert(QStringLiteral("bytesDone"), done);
        t.insert(QStringLiteral("bytesTotal"), total);
        t.insert(QStringLiteral("itemsDone"), 0);
        t.insert(QStringLiteral("itemsTotal"), qMax(1, sources.size()));
        t.insert(QStringLiteral("speedBps"), speed);
        t.insert(QStringLiteral("etaMs"), eta);
        t.insert(QStringLiteral("message"), message);
        t.insert(QStringLiteral("error"), QString());
        t.insert(QStringLiteral("producedNames"), QStringList());
        t.insert(QStringLiteral("failedSources"), QStringList());
        m_tasks.append(t);
    };
    add(QStringLiteral("copy"), {QStringLiteral("C:\\Users\\Demo\\Downloads\\video.mp4")},
        QStringLiteral("D:\\备份"), QStringLiteral("running"), 47LL * 1024 * 1024,
        100LL * 1024 * 1024, 12.5 * 1024 * 1024, 4300, QStringLiteral("正在复制…"));
    add(QStringLiteral("move"), {QStringLiteral("C:\\Users\\Demo\\Documents\\report.docx")},
        QStringLiteral("D:\\归档"), QStringLiteral("queued"), 0, 0, 0, -1, QString());
    add(QStringLiteral("delete"), {QStringLiteral("C:\\Users\\Demo\\Temp\\old.tmp")}, QString(),
        QStringLiteral("done"), 2048, 2048, 0, 0, QStringLiteral("已完成"));
    notifyTasksChanged();
}

namespace {

QStringList transferTaskPaths(const QVariantMap &task)
{
    const QString kind = task.value(QStringLiteral("kind")).toString();
    const QStringList sources = task.value(QStringLiteral("sources")).toStringList();
    const QString newName = task.value(QStringLiteral("newName")).toString();
    const QString destDir = task.value(QStringLiteral("destDir")).toString();
    QStringList paths;
    auto addPath = [&paths](const QString &path) {
        if (!path.trimmed().isEmpty())
            paths.append(QDir::toNativeSeparators(path));
    };
    auto cleanPath = [](const QString &path) {
        return QDir::cleanPath(QDir::fromNativeSeparators(path));
    };

    if (kind == QStringLiteral("rename")) {
        for (const QString &src : sources)
            addPath(src);
        if (!sources.isEmpty() && !newName.trimmed().isEmpty()) {
            addPath(QDir(QFileInfo(cleanPath(sources.first())).absolutePath()).filePath(newName));
        }
        return paths;
    }
    if (kind == QStringLiteral("newFolder")) {
        if (!sources.isEmpty()) {
            const QString base = newName.trimmed().isEmpty() ? QStringLiteral("新建文件夹")
                                                             : newName.trimmed();
            addPath(QDir(cleanPath(sources.first())).filePath(base));
        }
        return paths;
    }

    // copy / move / delete / restore / emptyRecycle: sources are affected.
    for (const QString &src : sources)
        addPath(src);
    // copy / move only write destDir/<source basename>, never the whole destDir:
    // a rename in the destination folder's parent (e.g. Desktop\tender.md while
    // copying into Desktop\Vibe Coding) must not be deferred behind a long copy.
    if ((kind == QStringLiteral("copy") || kind == QStringLiteral("move"))
        && !destDir.isEmpty()) {
        for (const QString &src : sources) {
            const QString name = QFileInfo(cleanPath(src)).fileName();
            addPath(name.isEmpty() ? destDir : QDir(destDir).filePath(name));
        }
    }
    return paths;
}

bool transferTasksOverlap(const QVariantMap &a, const QVariantMap &b)
{
    const QStringList pa = transferTaskPaths(a);
    const QStringList pb = transferTaskPaths(b);
    for (const QString &x : pa) {
        for (const QString &y : pb) {
            if (FileTransferService::isDescendantOrSelf(x, y)
                || FileTransferService::isDescendantOrSelf(y, x))
                return true;
        }
    }
    return false;
}

} // namespace

int FileTransferService::laneTaskId(Lane lane) const
{
    return lane == LightLane ? m_lightTaskId : m_heavyTaskId;
}

void FileTransferService::setLaneTaskId(Lane lane, int id)
{
    if (lane == LightLane)
        m_lightTaskId = id;
    else
        m_heavyTaskId = id;
}

void FileTransferService::pumpQueue()
{
    if (m_destroying.load())
        return;
    pumpLane(LightLane);
    pumpLane(HeavyLane);
}

void FileTransferService::pumpLane(Lane lane)
{
    if (m_destroying.load() || laneTaskId(lane) != 0)
        return;
    for (int i = 0; i < m_tasks.size(); ++i) {
        const QVariantMap t = m_tasks.at(i).toMap();
        if (t.value(QStringLiteral("state")).toString() != QStringLiteral("queued"))
            continue;
        const QString kind = t.value(QStringLiteral("kind")).toString();
        const Lane taskLane = isLightKind(kind) ? LightLane : HeavyLane;
        if (taskLane != lane)
            continue;
        // Path overlap protection against the other lane's active task:
        // defer this lane's queue head (FIFO) until the other task finishes.
        const int otherId = laneTaskId(lane == LightLane ? HeavyLane : LightLane);
        if (otherId != 0) {
            const int otherIdx = indexOfTask(otherId);
            if (otherIdx >= 0 && transferTasksOverlap(t, m_tasks.at(otherIdx).toMap()))
                return;
        }
        startLaneTask(i, lane);
        return;
    }
}

void FileTransferService::startLaneTask(int idx, Lane lane)
{
    QVariantMap task = m_tasks.at(idx).toMap();
    const int id = task.value(QStringLiteral("id")).toInt();
    auto exec = std::make_shared<ExecutionState>();
    exec->taskId.store(id);
    exec->probeMode = task.value(QStringLiteral("probeMode")).toBool();
    exec->probeConflict = task.value(QStringLiteral("probeConflict")).toString();
    exec->probeError = task.value(QStringLiteral("probeError")).toString();
    exec->probeUnlock = task.value(QStringLiteral("probeUnlock")).toString();
    m_active.insert(id, exec);
    setLaneTaskId(lane, id);
    ++m_completionGeneration;
    task.insert(QStringLiteral("state"), QStringLiteral("running"));
    task.insert(QStringLiteral("cancelRequested"), false);
    task.insert(QStringLiteral("message"), QStringLiteral("正在处理…"));
    task.insert(QStringLiteral("speedBps"), 0.0);
    task.insert(QStringLiteral("etaMs"), qint64(-1));
    task.insert(QStringLiteral("lastTickMs"), qint64(0));
    task.insert(QStringLiteral("lastBytes"), qint64(0));
    m_tasks[idx] = task;
    notifyTasksChanged();

    QThreadPool &pool = lane == LightLane ? m_lightPool : m_heavyPool;
    pool.start(new FunctionRunnable([this, id, task, exec]() { runTaskWorker(id, task, exec); }));

    if (!exec->probeMode && lane == HeavyLane) {
        // 传输窗口仅在重通道操作耗时较长（>1.2s）时出现，避免小文件操作闪窗。
        // 等待 Unlock / 等待冲突 / 等待错误处理的项由对应窗口接管，不弹传输窗；
        // 轻通道（rename/newFolder）永远不弹传输窗。
        QTimer::singleShot(1200, this, [this, id]() {
            if (m_destroying.load() || m_heavyTaskId != id || !m_active.contains(id))
                return;
            const int taskIndex = indexOfTask(id);
            if (taskIndex < 0)
                return;
            const QVariantMap t = m_tasks.at(taskIndex).toMap();
            const QString state = t.value(QStringLiteral("state")).toString();
            if (state == QStringLiteral("waitingUnlock")
                || state == QStringLiteral("waitingConflict")
                || state == QStringLiteral("waitingError"))
                return;
            if (isLightKind(t.value(QStringLiteral("kind")).toString()))
                return;
            emit windowRequested();
        });
    }
}

void FileTransferService::postProgressFromWorker(int taskId, qint64 bytesDone, int itemsDone,
                                                 qint64 bytesTotal, const QString &message)
{
    if (m_destroying.load())
        return;
    QMetaObject::invokeMethod(
        this,
        [this, taskId, bytesDone, itemsDone, bytesTotal, message]() {
            onWorkerProgress(taskId, bytesDone, itemsDone, bytesTotal, message);
        },
        Qt::QueuedConnection);
}

void FileTransferService::onWorkerProgress(int taskId, qint64 bytesDone, int itemsDone,
                                           qint64 bytesTotal, const QString &message)
{
    if (!m_active.contains(taskId))
        return;
    const int idx = indexOfTask(taskId);
    if (idx < 0)
        return;
    QVariantMap t = m_tasks.at(idx).toMap();
    const QString state = t.value(QStringLiteral("state")).toString();
    if (state != QStringLiteral("running") && state != QStringLiteral("waitingUnlock")
        && state != QStringLiteral("waitingConflict") && state != QStringLiteral("waitingError"))
        return;
    t.insert(QStringLiteral("bytesDone"),
             qMax(t.value(QStringLiteral("bytesDone")).toLongLong(), bytesDone));
    t.insert(QStringLiteral("itemsDone"),
             qMax(t.value(QStringLiteral("itemsDone")).toInt(), itemsDone));
    if (bytesTotal > 0)
        t.insert(QStringLiteral("bytesTotal"),
                 qMax(t.value(QStringLiteral("bytesTotal")).toLongLong(), bytesTotal));
    t.insert(QStringLiteral("message"), message);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 lastMs = t.value(QStringLiteral("lastTickMs")).toLongLong();
    const qint64 lastBytes = t.value(QStringLiteral("lastBytes")).toLongLong();
    const qint64 curDone = t.value(QStringLiteral("bytesDone")).toLongLong();
    if (lastMs == 0) {
        t.insert(QStringLiteral("lastTickMs"), now);
        t.insert(QStringLiteral("lastBytes"), curDone);
    } else if (now - lastMs >= 120) {
        const double dt = double(now - lastMs) / 1000.0;
        const double inst = double(curDone - lastBytes) / dt;
        const double prev = t.value(QStringLiteral("speedBps")).toDouble();
        const double speed = prev > 0.0 ? prev * 0.6 + inst * 0.4 : inst;
        const double smooth = qMax(0.0, speed);
        t.insert(QStringLiteral("speedBps"), smooth);
        t.insert(QStringLiteral("lastTickMs"), now);
        t.insert(QStringLiteral("lastBytes"), curDone);
        const qint64 total = t.value(QStringLiteral("bytesTotal")).toLongLong();
        if (total > curDone && smooth > 1.0)
            t.insert(QStringLiteral("etaMs"), qint64(double(total - curDone) / smooth * 1000.0));
        else
            t.insert(QStringLiteral("etaMs"),
                     total > 0 && curDone >= total ? qint64(0) : qint64(-1));
    }
    m_tasks[idx] = t;
    notifyTasksChanged();
}

void FileTransferService::postFinishedFromWorker(int taskId, const QString &state,
                                                 const QString &error, int errorCode,
                                                 const QStringList &produced,
                                                 const QStringList &producedPaths,
                                                 const QStringList &failed)
{
    if (m_destroying.load())
        return;
    QMetaObject::invokeMethod(
        this,
        [this, taskId, state, error, errorCode, produced, producedPaths, failed]() {
            onWorkerFinished(taskId, state, error, errorCode, produced, producedPaths, failed);
        },
        Qt::QueuedConnection);
}

void FileTransferService::onWorkerFinished(int taskId, const QString &state,
                                           const QString &error, int errorCode,
                                           const QStringList &produced,
                                           const QStringList &producedPaths,
                                           const QStringList &failed)
{
    if (!m_active.contains(taskId))
        return;
    const int idx = indexOfTask(taskId);
    QVariantMap t = idx >= 0 ? m_tasks.at(idx).toMap() : QVariantMap();
    const QString finishedKind = t.value(QStringLiteral("kind")).toString();
    const Lane finishedLane = isLightKind(finishedKind) ? LightLane : HeavyLane;
    m_active.remove(taskId);
    if (laneTaskId(finishedLane) == taskId)
        setLaneTaskId(finishedLane, 0);
    const bool probeMode = t.value(QStringLiteral("probeMode")).toBool();
    const bool discard = idx >= 0 && !probeMode && !m_keepFinished
        && (state == QStringLiteral("failed") || state == QStringLiteral("cancelled"));
    if (idx >= 0 && discard) {
        // Failed/cancelled tasks are not kept in the transfer window.
        m_tasks.removeAt(idx);
    } else if (idx >= 0) {
        t.insert(QStringLiteral("state"), state);
        t.insert(QStringLiteral("error"), error);
        t.insert(QStringLiteral("errorCode"), errorCode);
        t.insert(QStringLiteral("producedNames"), produced);
        t.insert(QStringLiteral("failedSources"), failed);
        if (!error.isEmpty())
            t.insert(QStringLiteral("message"), error);
        else if (state == QStringLiteral("done"))
            t.insert(QStringLiteral("message"), QStringLiteral("已完成"));
        else if (state == QStringLiteral("cancelled"))
            t.insert(QStringLiteral("message"), QStringLiteral("已取消"));
        else
            t.insert(QStringLiteral("message"), QString());
        const qint64 total = t.value(QStringLiteral("bytesTotal")).toLongLong();
        if (state == QStringLiteral("done") && total > 0)
            t.insert(QStringLiteral("bytesDone"), total);
        t.insert(QStringLiteral("speedBps"), 0.0);
        t.insert(QStringLiteral("etaMs"), qint64(state == QStringLiteral("done") ? 0 : -1));
        m_tasks[idx] = t;
    }
    const QString kind = t.value(QStringLiteral("kind")).toString();
    QStringList selectNames = t.value(QStringLiteral("selectNames")).toStringList();
    for (const QString &n : produced) {
        if (!selectNames.contains(n))
            selectNames.append(n);
    }
    const bool wasDelete = kind == QStringLiteral("delete")
        || kind == QStringLiteral("emptyRecycle") || kind == QStringLiteral("restore");
    const bool allSucceeded = state == QStringLiteral("done") && failed.isEmpty()
        && produced.size() == t.value(QStringLiteral("sources")).toList().size();
    const bool clearCut = t.value(QStringLiteral("clearClipboardAfter")).toBool() && allSucceeded;
    const bool existed = idx >= 0;
    const bool hadPrompt = m_promptTaskId == taskId;
    if (hadPrompt) {
        clearPromptUi();
    } else {
        if (m_conflictInfo.value(QStringLiteral("taskId")).toInt() == taskId)
            m_conflictInfo.clear();
        if (m_errorInfo.value(QStringLiteral("taskId")).toInt() == taskId)
            m_errorInfo.clear();
    }
    emit promptChanged();
    notifyTasksChanged();
    emit taskFinished(taskId, state == QStringLiteral("done"), produced);
    // Absolute paths of the produced items for Ctrl+Z (derived for every kind
    // except restore, where the worker reports the restored destination).
    const QString destDir = t.value(QStringLiteral("destDir")).toString();
    QStringList absoluteProduced = producedPaths;
    if (absoluteProduced.size() != produced.size()) {
        absoluteProduced.clear();
        const QStringList sources = t.value(QStringLiteral("sources")).toStringList();
        const QString baseDir = (kind == QStringLiteral("rename") && !sources.isEmpty())
            ? QFileInfo(sources.first()).absolutePath()
            : (kind == QStringLiteral("newFolder") ? sources.value(0) : destDir);
        for (const QString &n : produced)
            absoluteProduced.append(QDir::toNativeSeparators(QDir(baseDir).filePath(n)));
    }
    emit taskCompleted(taskId, state == QStringLiteral("done"), kind,
                       t.value(QStringLiteral("sources")).toStringList(), destDir,
                       t.value(QStringLiteral("newName")).toString(),
                       t.value(QStringLiteral("permanent")).toBool(), produced, absoluteProduced,
                       t.value(QStringLiteral("undoOrigin")).toBool());
    if (existed)
        emit transferFinished(selectNames, clearCut, wasDelete);
    pumpQueue();
    maybeCloseWhenIdle();
    if (hadPrompt)
        promptNextPending();
}

void FileTransferService::appendDecision(int taskId, const QString &type, const QString &path,
                                         const QString &target, int errorCode,
                                         const QString &hint, const QString &answer)
{
    const int idx = indexOfTask(taskId);
    if (idx < 0)
        return;
    QVariantMap t = m_tasks.at(idx).toMap();
    QVariantList list = t.value(QStringLiteral("decisions")).toList();
    QVariantMap d;
    d.insert(QStringLiteral("type"), type);
    d.insert(QStringLiteral("path"), path);
    d.insert(QStringLiteral("target"), target);
    d.insert(QStringLiteral("errorCode"), errorCode);
    d.insert(QStringLiteral("hint"), hint);
    d.insert(QStringLiteral("answer"), answer);
    list.append(d);
    t.insert(QStringLiteral("decisions"), list);
    m_tasks[idx] = t;
}

void FileTransferService::promptNextPending()
{
    if (m_promptTaskId != 0 || m_destroying.load())
        return;
    for (const QVariant &v : m_tasks) {
        const int id = v.toMap().value(QStringLiteral("id")).toInt();
        const auto it = m_active.constFind(id);
        if (it == m_active.constEnd() || !it.value())
            continue;
        const auto exec = it.value();
        bool pending = false;
        {
            QMutexLocker locker(&exec->mutex);
            pending = exec->promptActive && !exec->answered && !exec->cancel.load();
        }
        if (!pending)
            continue;
        onWorkerPrompt(id);
        if (m_promptTaskId != 0)
            return;
    }
}

void FileTransferService::onWorkerPrompt(int taskId)
{
    const auto it = m_active.constFind(taskId);
    if (it == m_active.constEnd() || !it.value())
        return;
    const auto execHolder = it.value();
    ExecutionState *exec = execHolder.get();
    QString type;
    QString path;
    QString target;
    QString message;
    QString hint;
    int code = 0;
    {
        QMutexLocker locker(&exec->mutex);
        if (exec->cancel.load() || !exec->promptActive)
            return;
        type = exec->promptType;
        path = exec->promptPath;
        target = exec->promptTarget;
        message = exec->promptMessage;
        code = exec->promptErrorCode;
        hint = exec->promptHint;
    }
    if (exec->probeMode) {
        QString answer;
        if (type == QStringLiteral("conflict")) {
            const QString p = exec->probeConflict;
            if (hint == QStringLiteral("rename")) {
                answer = (p == QStringLiteral("replace")) ? QStringLiteral("replace")
                                                          : QStringLiteral("cancel");
            } else if (p == QStringLiteral("replace") || p == QStringLiteral("keepBoth")
                       || p == QStringLiteral("skip")) {
                answer = p;
            } else {
                answer = QStringLiteral("keepBoth");
            }
        } else if (type == QStringLiteral("error")) {
            answer = exec->probeError == QStringLiteral("retry") ? QStringLiteral("retry")
                                                                 : QStringLiteral("skip");
        } else {
            answer = QStringLiteral("cancel");
        }
        appendDecision(taskId, type, path, target, code, hint, answer);
        {
            QMutexLocker locker(&exec->mutex);
            exec->answer = answer;
            exec->answered = true;
            exec->cond.wakeAll();
        }
        return;
    }
    // Prompt dialogs and the Unlock window are single instances: only one
    // task may own the prompt at a time. Other waiting tasks keep waiting in
    // their worker until the current prompt resolves and promptNextPending()
    // picks them up.
    if (m_promptTaskId != 0 && m_promptTaskId != taskId)
        return;
    const int idx = indexOfTask(taskId);
    const QString taskKind = idx >= 0
        ? m_tasks.at(idx).toMap().value(QStringLiteral("kind")).toString()
        : QString();
    const bool lightTask = isLightKind(taskKind);
    if (type == QStringLiteral("conflict")) {
        m_promptTaskId = taskId;
        m_promptType = QStringLiteral("conflict");
        const bool renameConflict = hint == QStringLiteral("rename");
        QVariantMap info;
        info.insert(QStringLiteral("type"),
                    renameConflict ? QStringLiteral("renameConflict")
                                   : QStringLiteral("nameConflict"));
        info.insert(QStringLiteral("taskId"), taskId);
        info.insert(QStringLiteral("kind"), taskKind);
        info.insert(QStringLiteral("path"), path);
        info.insert(QStringLiteral("targetPath"), target);
        info.insert(QStringLiteral("sourceName"), QFileInfo(path).fileName());
        info.insert(QStringLiteral("targetName"), QFileInfo(target).fileName());
        info.insert(QStringLiteral("message"), message);
        info.insert(QStringLiteral("options"),
                    renameConflict
                        ? QVariantList{QStringLiteral("replace"), QStringLiteral("cancel")}
                        : QVariantList{QStringLiteral("replace"), QStringLiteral("keepBoth"),
                                       QStringLiteral("skip"), QStringLiteral("allKeepBoth")});
        m_conflictInfo = info;
        if (idx >= 0) {
            QVariantMap t = m_tasks.at(idx).toMap();
            t.insert(QStringLiteral("state"), QStringLiteral("waitingConflict"));
            t.insert(QStringLiteral("message"), QStringLiteral("目标位置已存在同名项目"));
            m_tasks[idx] = t;
        }
        emit promptChanged();
        notifyTasksChanged();
        if (!lightTask)
            emit windowRequested();
    } else if (type == QStringLiteral("error")) {
        m_promptTaskId = taskId;
        m_promptType = QStringLiteral("error");
        QVariantMap info;
        info.insert(QStringLiteral("type"), QStringLiteral("error"));
        info.insert(QStringLiteral("taskId"), taskId);
        info.insert(QStringLiteral("kind"), taskKind);
        info.insert(QStringLiteral("path"), path);
        info.insert(QStringLiteral("targetPath"), target);
        info.insert(QStringLiteral("errorCode"), code);
        info.insert(QStringLiteral("message"), message);
        info.insert(QStringLiteral("options"),
                    QVariantList{QStringLiteral("retry"), QStringLiteral("skip"),
                                 QStringLiteral("skipAll"), QStringLiteral("cancel")});
        m_errorInfo = info;
        if (idx >= 0) {
            QVariantMap t = m_tasks.at(idx).toMap();
            t.insert(QStringLiteral("state"), QStringLiteral("waitingError"));
            t.insert(QStringLiteral("message"), message);
            m_tasks[idx] = t;
        }
        emit promptChanged();
        notifyTasksChanged();
        if (!lightTask)
            emit windowRequested();
    } else if (type == QStringLiteral("unlock")) {
        m_promptTaskId = taskId;
        m_promptType = QStringLiteral("unlock");
        if (idx >= 0) {
            QVariantMap t = m_tasks.at(idx).toMap();
            t.insert(QStringLiteral("state"), QStringLiteral("waitingUnlock"));
            t.insert(QStringLiteral("message"), QStringLiteral("等待解锁（%1）").arg(hint));
            m_tasks[idx] = t;
        }
        notifyTasksChanged();
        emit unlockRequested(path, hint, target);
    }
}

// ---------------- worker ----------------

void FileTransferService::runTaskWorker(int taskId, QVariantMap task,
                                        std::shared_ptr<ExecutionState> exec)
{
    const QString kind = task.value(QStringLiteral("kind")).toString();
    const QStringList sources = task.value(QStringLiteral("sources")).toStringList();
    const QString destDir = task.value(QStringLiteral("destDir")).toString();
    const QString newName = task.value(QStringLiteral("newName")).toString();
    const bool permanent = task.value(QStringLiteral("permanent")).toBool();

    // Rename is a single metadata operation: never walk the tree for a byte
    // total (a large directory would stall for a long time before MoveFileEx).
    qint64 totalBytes = 0;
    QHash<QString, qint64> sourceSizes;
    if (kind == QStringLiteral("copy") || kind == QStringLiteral("move")
        || kind == QStringLiteral("delete")) {
        postProgressFromWorker(taskId, 0, 0, 0, QStringLiteral("正在统计大小…"));
        qint64 lastScanPost = 0;
        auto scanTick = [&](qint64, int items) {
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (now - lastScanPost < 150)
                return;
            lastScanPost = now;
            postProgressFromWorker(taskId, 0, 0, 0,
                                   QStringLiteral("正在统计大小… %1 项").arg(items));
        };
        for (const QString &s : sources) {
            const qint64 sz = computePathSize(s, scanTick);
            sourceSizes.insert(s, sz);
            totalBytes += sz;
        }
        if (totalBytes > 0)
            postProgressFromWorker(taskId, 0, 0, totalBytes, QString());
    }
    exec->bytesTotal.store(totalBytes);
    exec->itemsTotal.store(qMax(1, sources.size()));

    QStringList produced;
    QStringList producedPaths;
    QStringList failedSources;
    QString lastError;
    int lastErrorCode = 0;
    qint64 lastPostMs = 0;
    bool cancelled = false;

    auto progressTick = [&](bool force) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (!force && now - lastPostMs < 100)
            return;
        lastPostMs = now;
        postProgressFromWorker(taskId, exec->bytesDone.load(), exec->itemsDone.load(),
                               exec->bytesTotal.load(), QString());
    };

    auto failItem = [&](const QString &src, const QString &msg, int code) {
        failedSources.append(src);
        lastError = msg;
        lastErrorCode = code;
    };

    // Undo a just-completed shell restore when a cancel arrived meanwhile:
    // wait briefly for the item to materialize, then recycle it again.
    auto undoRestore = [](const QString &original) {
        if (original.isEmpty())
            return;
        for (int wait = 0; wait < 40 && attrsOf(original) == INVALID_FILE_ATTRIBUTES; ++wait)
            Sleep(50);
        if (attrsOf(original) != INVALID_FILE_ATTRIBUTES)
            recycleDeleteOne(original);
    };

    auto ask = [&](const QString &type, const QString &path, const QString &target,
                   const QString &message, int errorCode, const QString &hint) -> QString {
        {
            QMutexLocker locker(&exec->mutex);
            if (type == QStringLiteral("conflict")
                && !exec->applyAllConflictPolicy.isEmpty() && hint != QStringLiteral("rename"))
                return exec->applyAllConflictPolicy;
            if (type == QStringLiteral("error") && exec->skipAllErrors)
                return QStringLiteral("skip");
            if (exec->cancel.load())
                return QStringLiteral("cancel");
            exec->promptType = type;
            exec->promptPath = path;
            exec->promptTarget = target;
            exec->promptMessage = message;
            exec->promptErrorCode = errorCode;
            exec->promptHint = hint;
            exec->answered = false;
            exec->answer.clear();
            exec->promptActive = true;
        }
        if (m_destroying.load())
            return QStringLiteral("cancel");
        QMetaObject::invokeMethod(
            this, [this, taskId]() { onWorkerPrompt(taskId); }, Qt::QueuedConnection);
        QMutexLocker locker(&exec->mutex);
        while (!exec->answered && !exec->cancel.load() && !m_destroying.load())
            exec->cond.wait(&exec->mutex, 100);
        if (m_destroying.load() || exec->cancel.load()) {
            exec->answered = false;
            exec->promptActive = false;
            return QStringLiteral("cancel");
        }
        exec->answered = false;
        exec->promptActive = false;
        return exec->answer;
    };

    auto askUnlockMaybe = [&](const QString &src, const QString &hint, int code,
                              int &tries, const QString &target) -> QString {
        if (tries >= 2)
            return QStringLiteral("limit");
        ++tries;
        return ask(QStringLiteral("unlock"), src, target, win32Message(code), code, hint);
    };

    auto progressProc = [](const COPYFILE2_MESSAGE *msg, PVOID rawCtx) -> COPYFILE2_MESSAGE_ACTION {
        auto *ctx = static_cast<CopyProgressCtx *>(rawCtx);
        if (ctx->cancel && ctx->cancel->load())
            return COPYFILE2_PROGRESS_CANCEL;
        if (msg->Type == COPYFILE2_CALLBACK_CHUNK_FINISHED) {
            auto *st = static_cast<ExecutionState *>(ctx->execRaw);
            const qint64 fileDone = qint64(msg->Info.ChunkFinished.uliTotalBytesTransferred.QuadPart);
            const qint64 done = ctx->baseDone + fileDone;
            qint64 prev = st->bytesDone.load();
            while (done > prev && !st->bytesDone.compare_exchange_weak(prev, done)) {
            }
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (now - ctx->lastPostMs >= 100) {
                ctx->lastPostMs = now;
                if (ctx->svc && !ctx->svc->m_destroying.load())
                    ctx->svc->postProgressFromWorker(ctx->taskId, done, st->itemsDone.load(),
                                                     st->bytesTotal.load(), QString());
            }
        }
        return COPYFILE2_PROGRESS_CONTINUE;
    };

    auto copyTree = [&](auto &&self, const QString &src, const QString &dst, int *errOut) -> bool {
        if (exec->cancel.load()) {
            *errOut = ERROR_REQUEST_ABORTED;
            return false;
        }
        const DWORD a = attrsOf(src);
        if (a == INVALID_FILE_ATTRIBUTES) {
            const int e = int(GetLastError());
            *errOut = e != 0 ? e : int(ERROR_FILE_NOT_FOUND);
            return false;
        }
        if (isDirAttrs(a)) {
            const std::wstring wd = extendedWinPath(dst);
            if (!CreateDirectoryW(wd.c_str(), nullptr)) {
                const int e = int(GetLastError());
                if (e != ERROR_ALREADY_EXISTS) {
                    *errOut = e;
                    return false;
                }
            }
            const QStringList children = listDirectoryChildren(src);
            for (const QString &childSrc : children) {
                const int slash = childSrc.lastIndexOf(QLatin1Char('\\'));
                const QString childName =
                    slash >= 0 ? childSrc.mid(slash + 1) : childSrc;
                const QString childDst = nativeJoinPath(dst, childName);
                if (!self(self, childSrc, childDst, errOut))
                    return false;
            }
            copyFileMeta(src, dst);
            return true;
        }
        CopyProgressCtx ctx;
        ctx.svc = this;
        ctx.execRaw = exec.get();
        ctx.taskId = taskId;
        ctx.cancel = &exec->cancel;
        ctx.baseDone = exec->bytesDone.load();
        ctx.itemsDone = exec->itemsDone.load();
        ctx.lastPostMs = lastPostMs;
        const int code = copyFileStreaming(src, dst, &ctx, progressProc);
        lastPostMs = ctx.lastPostMs;
        if (code != 0) {
            if (code != ERROR_REQUEST_ABORTED)
                DeleteFileW(extendedWinPath(dst).c_str());
            *errOut = code;
            return false;
        }
        exec->bytesDone.store(ctx.baseDone + fileSizeOf(src));
        copyFileMeta(src, dst);
        return true;
    };

    auto removeExisting = [&](const QString &target, int *errOut) -> bool {
        *errOut = 0;
        const DWORD a = attrsOf(target);
        if (a == INVALID_FILE_ATTRIBUTES)
            return true;
        if (isDirAttrs(a))
            return deleteSimpleRecursive(target, errOut);
        const std::wstring w = extendedWinPath(target);
        if (DeleteFileW(w.c_str()))
            return true;
        int e = int(GetLastError());
        if (e == ERROR_ACCESS_DENIED && (a & FILE_ATTRIBUTE_READONLY)) {
            SetFileAttributesW(w.c_str(), a & ~DWORD(FILE_ATTRIBUTE_READONLY));
            if (DeleteFileW(w.c_str()))
                return true;
            e = int(GetLastError());
        }
        *errOut = e;
        return false;
    };

    auto processMoveOrCopy = [&](const QString &src, QString *producedName) -> int {
        // 0 ok, 1 failed/skipped, 2 cancelled
        const QString base = QFileInfo(src).fileName();
        const DWORD srcAttrs = attrsOf(src);
        if (srcAttrs == INVALID_FILE_ATTRIBUTES) {
            failItem(src, QStringLiteral("找不到源文件：") + base, ERROR_FILE_NOT_FOUND);
            return 1;
        }
        QString target = QDir::toNativeSeparators(QDir(destDir).filePath(base));
        const auto cachedSize = sourceSizes.constFind(src);
        const qint64 srcSize =
            cachedSize != sourceSizes.constEnd() ? cachedSize.value() : computePathSize(src);
        const qint64 bytesBase = exec->bytesDone.load();
        bool targetResolved = false;
        bool forceConflict = false;
        // Copying into the source's own folder: auto-name the duplicate
        // ("name - 副本.ext") instead of asking a same-name conflict.
        if (kind == QStringLiteral("copy")) {
            const QString srcParent = QDir::cleanPath(QDir::fromNativeSeparators(
                QFileInfo(src).absolutePath()));
            const QString destClean = QDir::cleanPath(QDir::fromNativeSeparators(destDir));
            if (srcParent.compare(destClean, Qt::CaseInsensitive) == 0) {
                const QString dup = duplicateName(destDir, base, isDirAttrs(srcAttrs));
                target = QDir::toNativeSeparators(QDir(destDir).filePath(dup));
                targetResolved = true;
            }
        }
        bool copied = false;
        int unlockTries = 0;
        auto finishUnlockedMove = [&]() -> int {
            exec->bytesDone.store(bytesBase + srcSize);
            exec->itemsDone.fetch_add(1);
            if (producedName)
                *producedName = QFileInfo(target).fileName();
            return 0;
        };
        auto unlockedMoveFinished = [&]() {
            return attrsOf(src) == INVALID_FILE_ATTRIBUTES
                && attrsOf(target) != INVALID_FILE_ATTRIBUTES;
        };
        for (int guard = 0; guard < 24; ++guard) {
            if (exec->cancel.load())
                return 2;
            if (!targetResolved) {
                if (!forceConflict && attrsOf(target) == INVALID_FILE_ATTRIBUTES)
                    targetResolved = true;
                else {
                    forceConflict = false;
                    const QString policy = ask(QStringLiteral("conflict"), src, target,
                                              QStringLiteral("目标位置已存在同名项目"), 0, QString());
                    if (exec->cancel.load())
                        return 2;
                    if (policy == QStringLiteral("cancel"))
                        return 2;
                    if (policy == QStringLiteral("skip"))
                        return 1;
                    if (policy == QStringLiteral("keepBoth")) {
                        target = QDir::toNativeSeparators(
                            QDir(destDir).filePath(keepBothName(destDir, base)));
                        targetResolved = true;
                    } else if (policy == QStringLiteral("replace")) {
                        int rmErr = 0;
                        if (removeExisting(target, &rmErr)) {
                            targetResolved = true;
                        } else if (isBusyError(rmErr) && kind == QStringLiteral("move")) {
                            const QString u = askUnlockMaybe(target, QStringLiteral("delete"),
                                                             rmErr, unlockTries, QString());
                            if (exec->cancel.load())
                                return 2;
                            if (u == QStringLiteral("retry"))
                                continue;
                            failItem(src,
                                     QStringLiteral("文件被占用，需要 Unlock（delete）"), rmErr);
                            return 1;
                        } else {
                            const QString e = ask(
                                QStringLiteral("error"), src, target,
                                QStringLiteral("无法替换目标：%1").arg(win32Message(rmErr)), rmErr,
                                QString());
                            if (exec->cancel.load())
                                return 2;
                            if (e == QStringLiteral("retry"))
                                continue;
                            if (e == QStringLiteral("cancel"))
                                return 2;
                            failItem(src, QStringLiteral("无法替换目标：%1").arg(win32Message(rmErr)),
                                     rmErr);
                            return 1;
                        }
                    } else {
                        targetResolved = true;
                    }
                }
            }
            if (exec->cancel.load())
                return 2;

            if (kind == QStringLiteral("copy")) {
                int err = 0;
                if (!copyTree(copyTree, src, target, &err)) {
                    const bool aborted = exec->cancel.load() || err == ERROR_REQUEST_ABORTED;
                    deleteSimpleRecursive(target, nullptr);
                    if (aborted)
                        return 2;
                    if (isNameConflictError(err)) {
                        forceConflict = true;
                        targetResolved = false;
                        continue;
                    }
                    const QString e = ask(QStringLiteral("error"), src, target,
                                          QStringLiteral("复制失败：%1").arg(win32Message(err)),
                                          err, QString());
                    if (exec->cancel.load())
                        return 2;
                    if (e == QStringLiteral("retry")) {
                        targetResolved = false;
                        continue;
                    }
                    if (e == QStringLiteral("cancel"))
                        return 2;
                    failItem(src, QStringLiteral("复制失败：%1").arg(win32Message(err)), err);
                    return 1;
                }
                exec->itemsDone.fetch_add(1);
                if (producedName)
                    *producedName = QFileInfo(target).fileName();
                return 0;
            }

            // move
            if (!copied) {
                if (sameVolume(src, destDir)) {
                    const std::wstring wsrc = extendedWinPath(src);
                    const std::wstring wtarget = extendedWinPath(target);
                    if (MoveFileExW(wsrc.c_str(), wtarget.c_str(), 0)) {
                        exec->bytesDone.store(bytesBase + srcSize);
                        exec->itemsDone.fetch_add(1);
                        if (producedName)
                            *producedName = QFileInfo(target).fileName();
                        return 0;
                    }
                    const int err = int(GetLastError());
                    if (isNameConflictError(err)) {
                        forceConflict = true;
                        targetResolved = false;
                        continue;
                    }
                    if (isBusyError(err)) {
                        const QString u = askUnlockMaybe(src, QStringLiteral("move"), err,
                                                         unlockTries, target);
                        if (exec->cancel.load())
                            return 2;
                        if (u == QStringLiteral("retry")) {
                            if (unlockedMoveFinished())
                                return finishUnlockedMove();
                            continue;
                        }
                        failItem(src, QStringLiteral("文件被占用，需要 Unlock（move）"), err);
                        return 1;
                    }
                    const QString e = ask(QStringLiteral("error"), src, target,
                                          QStringLiteral("移动失败：%1").arg(win32Message(err)),
                                          err, QString());
                    if (exec->cancel.load())
                        return 2;
                    if (e == QStringLiteral("retry"))
                        continue;
                    if (e == QStringLiteral("cancel"))
                        return 2;
                    failItem(src, QStringLiteral("移动失败：%1").arg(win32Message(err)), err);
                    return 1;
                }
                int err = 0;
                if (!copyTree(copyTree, src, target, &err)) {
                    const bool aborted = exec->cancel.load() || err == ERROR_REQUEST_ABORTED;
                    deleteSimpleRecursive(target, nullptr);
                    if (aborted)
                        return 2;
                    if (isNameConflictError(err)) {
                        forceConflict = true;
                        targetResolved = false;
                        continue;
                    }
                    if (isBusyError(err)) {
                        const QString u = askUnlockMaybe(src, QStringLiteral("move"), err,
                                                         unlockTries, target);
                        if (exec->cancel.load())
                            return 2;
                        if (u == QStringLiteral("retry")) {
                            if (unlockedMoveFinished())
                                return finishUnlockedMove();
                            targetResolved = false;
                            continue;
                        }
                        failItem(src, QStringLiteral("文件被占用，需要 Unlock（move）"), err);
                        return 1;
                    }
                    const QString e = ask(QStringLiteral("error"), src, target,
                                          QStringLiteral("移动失败：%1").arg(win32Message(err)),
                                          err, QString());
                    if (exec->cancel.load())
                        return 2;
                    if (e == QStringLiteral("retry")) {
                        targetResolved = false;
                        continue;
                    }
                    if (e == QStringLiteral("cancel"))
                        return 2;
                    failItem(src, QStringLiteral("移动失败：%1").arg(win32Message(err)), err);
                    return 1;
                }
                copied = true;
            }
            int derr = 0;
            const bool deleted = deleteRecursiveProgress(
                src, &exec->cancel, nullptr, &derr, [&]() { progressTick(false); });
            if (deleted) {
                exec->itemsDone.fetch_add(1);
                if (producedName)
                    *producedName = QFileInfo(target).fileName();
                return 0;
            }
            if (exec->cancel.load() || derr == ERROR_REQUEST_ABORTED)
                return 2;
            if (isBusyError(derr)) {
                const QString u = askUnlockMaybe(src, QStringLiteral("delete"), derr, unlockTries,
                                                 QString());
                if (exec->cancel.load())
                    return 2;
                if (u == QStringLiteral("retry")) {
                    if (unlockedMoveFinished())
                        return finishUnlockedMove();
                    continue;
                }
                failItem(src, QStringLiteral("文件被占用，需要 Unlock（delete）"), derr);
                return 1;
            }
            const QString e = ask(
                QStringLiteral("error"), src, target,
                QStringLiteral("已复制但无法删除源：%1").arg(win32Message(derr)), derr, QString());
            if (exec->cancel.load())
                return 2;
            if (e == QStringLiteral("retry"))
                continue;
            if (e == QStringLiteral("cancel"))
                return 2;
            failItem(src, QStringLiteral("已复制但无法删除源：%1").arg(win32Message(derr)), derr);
            return 1;
        }
        failItem(src, QStringLiteral("重试次数过多"), ERROR_TOO_MANY_OPEN_FILES);
        return 1;
    };

    auto processDelete = [&](const QString &src) -> int {
        const QString base = QFileInfo(src).fileName();
        // Recycle-bin items live in a virtual shell folder: permanent delete
        // must go through IFileOperation on the enumerated recycle IShellItem
        // ($R + $I pair are removed together).
        if (permanent && isRecycleItemPath(src)) {
            for (int shellGuard = 0; shellGuard < 20; ++shellGuard) {
                if (exec->cancel.load())
                    return 2;
                const int serr = shellDeletePermanentOne(src);
                if (serr == 0) {
                    exec->itemsDone.fetch_add(1);
                    return 0;
                }
                const QString e = ask(QStringLiteral("error"), src, QString(),
                                      QStringLiteral("删除失败：%1").arg(win32Message(serr)), serr,
                                      QString());
                if (exec->cancel.load())
                    return 2;
                if (e == QStringLiteral("retry"))
                    continue;
                if (e == QStringLiteral("cancel"))
                    return 2;
                failItem(src, QStringLiteral("删除失败：%1").arg(win32Message(serr)), serr);
                return 1;
            }
            failItem(src, QStringLiteral("重试次数过多"), ERROR_TOO_MANY_OPEN_FILES);
            return 1;
        }
        int unlockTries = 0;
        bool attempted = false;
        const auto cachedSize = sourceSizes.constFind(src);
        const qint64 srcSize =
            cachedSize != sourceSizes.constEnd() ? cachedSize.value() : computePathSize(src);
        const qint64 bytesBase = exec->bytesDone.load();
        for (int guard = 0; guard < 20; ++guard) {
            if (exec->cancel.load())
                return 2;
            const DWORD a = attrsOf(src);
            if (a == INVALID_FILE_ATTRIBUTES) {
                if (attempted) {
                    exec->bytesDone.store(bytesBase + srcSize);
                    exec->itemsDone.fetch_add(1);
                    return 0;
                }
                failItem(src, QStringLiteral("找不到项目：") + base, ERROR_FILE_NOT_FOUND);
                return 1;
            }
            attempted = true;
            int err = 0;
            if (permanent) {
                if (deleteRecursiveProgress(src, &exec->cancel, &exec->bytesDone, &err,
                                            [&]() { progressTick(false); })) {
                    exec->itemsDone.fetch_add(1);
                    return 0;
                }
            } else {
                err = recycleDeleteOne(src);
                if (err == 0) {
                    exec->bytesDone.store(bytesBase + srcSize);
                    exec->itemsDone.fetch_add(1);
                    if (exec->cancel.load()) {
                        // The cancel arrived while the shell was recycling this
                        // item (IFileOperation cannot be interrupted): put it
                        // back so cancelling really leaves the file in place.
                        QString recycled = recycleItemForSource(src);
                        for (int tries = 0; recycled.isEmpty() && tries < 10; ++tries) {
                            Sleep(50);
                            recycled = recycleItemForSource(src);
                        }
                        if (!recycled.isEmpty())
                            shellRestoreOne(recycled);
                        return 2;
                    }
                    return 0;
                }
            }
            if (exec->cancel.load() || err == ERROR_REQUEST_ABORTED)
                return 2;
            if (isBusyError(err)) {
                const QString u = askUnlockMaybe(src, QStringLiteral("delete"), err, unlockTries,
                                                 QString());
                if (exec->cancel.load())
                    return 2;
                if (u == QStringLiteral("retry"))
                    continue;
                failItem(src, QStringLiteral("文件被占用，需要 Unlock（delete）"), err);
                return 1;
            }
            const QString e = ask(QStringLiteral("error"), src, QString(),
                                  QStringLiteral("删除失败：%1").arg(win32Message(err)), err,
                                  QString());
            if (exec->cancel.load())
                return 2;
            if (e == QStringLiteral("retry"))
                continue;
            if (e == QStringLiteral("cancel"))
                return 2;
            failItem(src, QStringLiteral("删除失败：%1").arg(win32Message(err)), err);
            return 1;
        }
        failItem(src, QStringLiteral("重试次数过多"), ERROR_TOO_MANY_OPEN_FILES);
        return 1;
    };

    auto processRename = [&](const QString &src) -> int {
        const QFileInfo si(src);
        const QString parentDir = QDir::toNativeSeparators(si.absolutePath());
        QString nameErr;
        if (!UnlockService::validateName(newName, &nameErr)) {
            failItem(src, nameErr, ERROR_INVALID_NAME);
            return 1;
        }
        if (newName == si.fileName()) {
            exec->itemsDone.fetch_add(1);
            produced.append(newName);
            return 0;
        }
        const QString target = QDir::toNativeSeparators(QDir(parentDir).filePath(newName));
        const bool caseOnly = src.compare(target, Qt::CaseInsensitive) == 0;
        bool targetResolved = caseOnly;
        bool forceConflict = false;
        int unlockTries = 0;
        int busyRetries = 0;
        for (int guard = 0; guard < 24; ++guard) {
            if (exec->cancel.load())
                return 2;
            if (!targetResolved) {
                if (!forceConflict && attrsOf(target) == INVALID_FILE_ATTRIBUTES)
                    targetResolved = true;
                else {
                    forceConflict = false;
                    const QString policy = ask(QStringLiteral("conflict"), src, target,
                                              QStringLiteral("目标位置已存在同名项目"), 0,
                                              QStringLiteral("rename"));
                    if (exec->cancel.load())
                        return 2;
                    if (policy != QStringLiteral("replace"))
                        return 2;
                    int rmErr = 0;
                    if (removeExisting(target, &rmErr)) {
                        targetResolved = true;
                    } else if (isBusyError(rmErr)) {
                        const QString u = askUnlockMaybe(src, QStringLiteral("rename"), rmErr,
                                                         unlockTries, QString());
                        if (exec->cancel.load())
                            return 2;
                        if (u == QStringLiteral("retry"))
                            continue;
                        failItem(src, QStringLiteral("文件被占用，需要 Unlock（rename）"), rmErr);
                        return 1;
                    } else {
                        const QString e = ask(
                            QStringLiteral("error"), src, target,
                            QStringLiteral("无法替换目标：%1").arg(win32Message(rmErr)), rmErr,
                            QString());
                        if (exec->cancel.load())
                            return 2;
                        if (e == QStringLiteral("retry"))
                            continue;
                        if (e == QStringLiteral("cancel"))
                            return 2;
                        failItem(src, QStringLiteral("无法替换目标：%1").arg(win32Message(rmErr)),
                                 rmErr);
                        return 1;
                    }
                }
            }
            if (exec->cancel.load())
                return 2;
            const std::wstring wsrc = extendedWinPath(src);
            const std::wstring wtarget = extendedWinPath(target);
            if (MoveFileExW(wsrc.c_str(), wtarget.c_str(), 0)) {
                exec->itemsDone.fetch_add(1);
                exec->bytesDone.store(exec->bytesTotal.load());
                produced.append(newName);
                return 0;
            }
            const int err = int(GetLastError());
            if (isNameConflictError(err)) {
                forceConflict = true;
                targetResolved = false;
                continue;
            }
            if (isBusyError(err)) {
                // Indexers/thumbnails often hold a child handle transiently:
                // retry briefly before sending the user to the Unlock window.
                if (busyRetries < 5 && !exec->cancel.load()) {
                    ++busyRetries;
                    Sleep(80);
                    continue;
                }
                const QString u = askUnlockMaybe(src, QStringLiteral("rename"), err, unlockTries,
                                                 target);
                if (exec->cancel.load())
                    return 2;
                if (u == QStringLiteral("retry")) {
                    if (attrsOf(src) == INVALID_FILE_ATTRIBUTES
                            && attrsOf(target) != INVALID_FILE_ATTRIBUTES) {
                        exec->itemsDone.fetch_add(1);
                        exec->bytesDone.store(exec->bytesTotal.load());
                        produced.append(newName);
                        return 0;
                    }
                    continue;
                }
                failItem(src, QStringLiteral("文件被占用，需要 Unlock（rename）"), err);
                return 1;
            }
            const QString e = ask(QStringLiteral("error"), src, target,
                                  QStringLiteral("重命名失败：%1").arg(win32Message(err)), err,
                                  QString());
            if (exec->cancel.load())
                return 2;
            if (e == QStringLiteral("retry"))
                continue;
            if (e == QStringLiteral("cancel"))
                return 2;
            failItem(src, QStringLiteral("重命名失败：%1").arg(win32Message(err)), err);
            return 1;
        }
        failItem(src, QStringLiteral("重试次数过多"), ERROR_TOO_MANY_OPEN_FILES);
        return 1;
    };

    auto processNewFolder = [&]() -> int {
        const QString dir = sources.value(0);
        const QString base = newName.trimmed().isEmpty() ? QStringLiteral("新建文件夹")
                                                          : newName.trimmed();
        for (int guard = 0; guard < 10; ++guard) {
            if (exec->cancel.load())
                return 2;
            QString nameErr;
            if (!UnlockService::validateName(base, &nameErr)) {
                failItem(dir, nameErr, ERROR_INVALID_NAME);
                return 1;
            }
            const QString first = QDir::toNativeSeparators(QDir(dir).filePath(base));
            const QString finalName = attrsOf(first) != INVALID_FILE_ATTRIBUTES
                ? keepBothName(dir, base)
                : base;
            const QString target = QDir::toNativeSeparators(QDir(dir).filePath(finalName));
            if (CreateDirectoryW(extendedWinPath(target).c_str(), nullptr)) {
                exec->itemsDone.fetch_add(1);
                produced.append(finalName);
                return 0;
            }
            const int err = int(GetLastError());
            if (err == ERROR_ALREADY_EXISTS)
                continue;
            const QString e = ask(QStringLiteral("error"), dir, target,
                                  QStringLiteral("无法新建文件夹：%1").arg(win32Message(err)),
                                  err, QString());
            if (exec->cancel.load())
                return 2;
            if (e == QStringLiteral("retry"))
                continue;
            if (e == QStringLiteral("cancel"))
                return 2;
            failItem(dir, QStringLiteral("无法新建文件夹：%1").arg(win32Message(err)), err);
            return 1;
        }
        failItem(dir, QStringLiteral("重试次数过多"), ERROR_TOO_MANY_OPEN_FILES);
        return 1;
    };

    if (kind == QStringLiteral("emptyRecycle")) {
        if (exec->cancel.load()) {
            cancelled = true;
        } else {
            const HRESULT hr = SHEmptyRecycleBinW(nullptr, nullptr,
                                                  SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI);
            if (FAILED(hr)) {
                const int code = win32ErrorFromHresult(hr);
                failItem(QString(), QStringLiteral("清空回收站失败：%1").arg(win32Message(code)),
                         code);
            } else {
                exec->itemsDone.fetch_add(1);
            }
        }
    } else if (kind == QStringLiteral("newFolder")) {
        if (processNewFolder() == 2)
            cancelled = true;
    } else if (kind == QStringLiteral("rename")) {
        for (const QString &src : sources) {
            const int st = processRename(src);
            progressTick(true);
            if (st == 2) {
                cancelled = true;
                break;
            }
        }
    } else if (kind == QStringLiteral("delete")) {
        for (const QString &src : sources) {
            const int st = processDelete(src);
            progressTick(true);
            if (st == 2) {
                cancelled = true;
                break;
            }
        }
    } else if (kind == QStringLiteral("restore")) {
        for (const QString &src : sources) {
            if (exec->cancel.load()) {
                cancelled = true;
                break;
            }
            if (!isRecycleItemPath(src)) {
                failItem(src, QStringLiteral("不是回收站项目：%1").arg(src), ERROR_INVALID_PARAMETER);
                progressTick(true);
                continue;
            }
            const QString original = recycleOriginalPathFor(src);
            const int err = shellRestoreOne(src);
            if (err != 0) {
                failItem(src, QStringLiteral("还原失败：%1").arg(win32Message(err)), err);
                progressTick(true);
                continue;
            }
            if (exec->cancel.load()) {
                // Cancelled while the shell restored this item: send it back to
                // the recycle bin so the restore is genuinely cancelled.
                undoRestore(original);
                cancelled = true;
                break;
            }
            if (destDir.isEmpty() || original.isEmpty()) {
                exec->itemsDone.fetch_add(1);
                produced.append(original.isEmpty() ? QFileInfo(src).fileName()
                                                   : QFileInfo(original).fileName());
                if (!original.isEmpty())
                    producedPaths.append(QDir::toNativeSeparators(original));
                progressTick(true);
                continue;
            }
            // Wait briefly for the shell verb to materialize the restored file
            // (bailing out as soon as a cancel is requested).
            for (int wait = 0; wait < 40 && attrsOf(original) == INVALID_FILE_ATTRIBUTES
                 && !exec->cancel.load();
                 ++wait)
                Sleep(50);
            if (exec->cancel.load()) {
                undoRestore(original);
                cancelled = true;
                break;
            }
            const QString origDir =
                QDir::toNativeSeparators(QFileInfo(original).absolutePath());
            const QString destNorm = QDir::toNativeSeparators(destDir);
            if (origDir.compare(destNorm, Qt::CaseInsensitive) == 0) {
                exec->itemsDone.fetch_add(1);
                produced.append(QFileInfo(original).fileName());
                producedPaths.append(QDir::toNativeSeparators(original));
                progressTick(true);
                continue;
            }
            // Restore dropped on a different folder: move the restored item there.
            QString movedName;
            const int st = processMoveOrCopy(original, &movedName);
            if (st == 2) {
                undoRestore(original);
                cancelled = true;
                break;
            }
            if (st != 0) {
                if (!failedSources.contains(original) && !failedSources.contains(src)) {
                    failedSources.append(src);
                    if (lastError.isEmpty())
                        lastError = QStringLiteral("还原后移动失败");
                }
            } else if (!movedName.isEmpty()) {
                produced.append(movedName);
                producedPaths.append(QDir::toNativeSeparators(QDir(destDir).filePath(movedName)));
            }
            progressTick(true);
        }
    } else if (kind == QStringLiteral("copy") || kind == QStringLiteral("move")) {
        for (const QString &src : sources) {
            QString prodName;
            const int st = processMoveOrCopy(src, &prodName);
            if (st == 0 && !prodName.isEmpty())
                produced.append(prodName);
            progressTick(true);
            if (st == 2) {
                cancelled = true;
                break;
            }
        }
    }

    postProgressFromWorker(taskId, exec->bytesDone.load(), exec->itemsDone.load(),
                           exec->bytesTotal.load(), QString());
    QString finalState;
    QString error;
    int errorCode = 0;
    if (cancelled) {
        finalState = QStringLiteral("cancelled");
    } else if (!failedSources.isEmpty()) {
        finalState = QStringLiteral("failed");
        error = lastError.isEmpty() ? QStringLiteral("部分项目未完成") : lastError;
        errorCode = lastErrorCode;
    } else {
        finalState = QStringLiteral("done");
    }
    postFinishedFromWorker(taskId, finalState, error, errorCode, produced, producedPaths,
                           failedSources);
}
