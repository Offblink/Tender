#include "core/FileManagerService.h"
#include "core/WindowRaise.h"

#include "core/FileContextMenuClient.h"
#include "core/FileIconTheme.h"
#include "core/FileTransferService.h"
#include "core/IconProvider.h"
#include "core/Settings.h"
#include "core/UnlockService.h"
#include "core/Win32Util.h"

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlguid.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propsys.h>
#include <knownfolders.h>

#include <QClipboard>
#include <QCollator>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QMetaType>
#include <QProcess>
#include <QRunnable>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <QThreadPool>

#include <algorithm>
#include <functional>
#include <string>

#ifndef FOFX_RECYCLEONDELETE
#define FOFX_RECYCLEONDELETE 0x00080000
#endif

namespace {

struct BoundedSize {
    qint64 bytes = 0;
    bool truncated = false;
};

// Iterative, time/entry-bounded size scan for status-bar totals and
// selection sizes. Reparse points are not followed so junctions/symlinks
// cannot loop or escape the folder. A huge tree (C:\, Windows, …) stays
// bounded and cancellable instead of pinning a worker thread forever.
BoundedSize boundedPathsSize(const QStringList &paths,
                             const std::shared_ptr<std::atomic<bool>> &cancel,
                             qint64 budgetMs, int maxEntries)
{
    BoundedSize out;
    if (cancel && cancel->load())
        return out;
    QElapsedTimer timer;
    timer.start();
    QStringList stack = paths;
    int entries = 0;
    while (!stack.isEmpty()) {
        if (cancel && cancel->load()) {
            out.truncated = true;
            break;
        }
        if (timer.elapsed() > budgetMs || entries > maxEntries) {
            out.truncated = true;
            break;
        }
        const QString path = stack.takeLast();
        if (path.isEmpty()
            || path.startsWith(QStringLiteral("shell:"), Qt::CaseInsensitive))
            continue;
        const std::wstring w = QDir::toNativeSeparators(path).toStdWString();
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (!GetFileAttributesExW(w.c_str(), GetFileExInfoStandard, &fad))
            continue;
        if (!(fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            out.bytes += (qint64(fad.nFileSizeHigh) << 32) | qint64(fad.nFileSizeLow);
            ++entries;
            continue;
        }
        if (fad.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            continue;
        const QString pattern = QDir(path).filePath(QStringLiteral("*"));
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW(pattern.toStdWString().c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        do {
            if (fd.cFileName[0] == L'.'
                && (fd.cFileName[1] == 0
                    || (fd.cFileName[1] == L'.' && fd.cFileName[2] == 0)))
                continue;
            ++entries;
            if (entries > maxEntries || timer.elapsed() > budgetMs) {
                out.truncated = true;
                break;
            }
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                    stack.append(QDir(path).filePath(QString::fromWCharArray(fd.cFileName)));
                }
            } else {
                out.bytes += (qint64(fd.nFileSizeHigh) << 32) | qint64(fd.nFileSizeLow);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        if (out.truncated)
            break;
    }
    return out;
}

bool queryDriveUsageText(const QString &path, QString *text)
{
    QString root = QDir::toNativeSeparators(path);
    while (root.size() > 3 && root.endsWith(QLatin1Char('\\')))
        root.chop(1);
    if (!root.endsWith(QLatin1Char('\\')))
        root += QLatin1Char('\\');
    ULARGE_INTEGER availToCaller{};
    ULARGE_INTEGER totalBytes{};
    ULARGE_INTEGER totalFree{};
    if (!GetDiskFreeSpaceExW(root.toStdWString().c_str(), &availToCaller, &totalBytes,
                             &totalFree))
        return false;
    const quint64 used = totalBytes.QuadPart > totalFree.QuadPart
        ? totalBytes.QuadPart - totalFree.QuadPart
        : 0;
    if (text) {
        *text = FileListModel::formatSize(qint64(used)) + QStringLiteral(" / ")
            + FileListModel::formatSize(qint64(totalBytes.QuadPart));
    }
    return true;
}

bool thumbnailEligible(const FileEntry &e)
{
    if (e.isDir || e.path.isEmpty() || e.size > 64LL * 1024 * 1024)
        return false;
    static const QSet<QString> thumbExts = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("jfif"), QStringLiteral("gif"), QStringLiteral("bmp"),
        QStringLiteral("webp"), QStringLiteral("ico"), QStringLiteral("svg"),
        QStringLiteral("tif"), QStringLiteral("tiff")
    };
    QString ext = e.extension.trimmed().toLower();
    if (ext.startsWith(QLatin1Char('.')))
        ext.remove(0, 1);
    if (ext.isEmpty())
        ext = QFileInfo(e.path).suffix().toLower();
    return thumbExts.contains(ext);
}

// Qt 6.8.3 on this box ships without the qwebp/qti imageformat plugins;
// those formats must go through the Windows Shell thumbnail factory (WIC).
bool qtCanDecodeImageExt(const QString &rawExt)
{
    static const QSet<QString> supported = [] {
        QSet<QString> out;
        const QList<QByteArray> formats = QImageReader::supportedImageFormats();
        for (const QByteArray &f : formats)
            out.insert(QString::fromLatin1(f).toLower());
        return out;
    }();
    QString ext = rawExt.trimmed().toLower();
    if (ext.startsWith(QLatin1Char('.')))
        ext.remove(0, 1);
    return supported.contains(ext);
}

QString entryExtensionForThumb(const FileEntry &e)
{
    QString ext = e.extension.trimmed().toLower();
    if (ext.startsWith(QLatin1Char('.')))
        ext.remove(0, 1);
    if (ext.isEmpty() && !e.path.isEmpty())
        ext = QFileInfo(e.path).suffix().toLower();
    return ext;
}

class SizeRunnable : public QRunnable
{
public:
    explicit SizeRunnable(std::function<void()> fn)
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

// Create a .lnk shortcut in destDir pointing at sourcePath (Alt+drag / link
// drop). Returns the created path, or an empty string on failure.
QString FileManagerService::createShellShortcut(const QString &sourcePath, const QString &destDir)
{
    const QFileInfo src(sourcePath);
    const std::wstring wsrc = QDir::toNativeSeparators(src.absoluteFilePath()).toStdWString();
    const DWORD srcAttrs = GetFileAttributesW(wsrc.c_str());
    if (destDir.isEmpty() || srcAttrs == INVALID_FILE_ATTRIBUTES)
        return {};
    const bool srcIsDir = (srcAttrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool needUninit = SUCCEEDED(comHr);
    IShellLinkW *link = nullptr;
    QString created;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&link)))
        && link) {
        const QString nativeSrc = QDir::toNativeSeparators(src.absoluteFilePath());
        link->SetPath(nativeSrc.toStdWString().c_str());
        const QString workDir = srcIsDir ? src.absoluteFilePath() : src.absolutePath();
        link->SetWorkingDirectory(QDir::toNativeSeparators(workDir).toStdWString().c_str());
        link->SetDescription(src.fileName().toStdWString().c_str());
        QString base = src.fileName();
        if (base.isEmpty())
            base = QStringLiteral("快捷方式");
        QString lnkName = base + QStringLiteral(".lnk");
        const QString firstTarget = QDir::toNativeSeparators(QDir(destDir).filePath(lnkName));
        if (GetFileAttributesW(firstTarget.toStdWString().c_str()) != INVALID_FILE_ATTRIBUTES) {
            lnkName = FileTransferService::duplicateName(destDir, lnkName, false);
        }
        const QString target = QDir::toNativeSeparators(QDir(destDir).filePath(lnkName));
        IPersistFile *file = nullptr;
        if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file))) && file) {
            const std::wstring wt = target.toStdWString();
            if (SUCCEEDED(file->Save(wt.c_str(), TRUE)))
                created = target;
            file->Release();
        }
        link->Release();
    }
    if (needUninit)
        CoUninitialize();
    return created;
}

namespace {

// Qt's QFileInfo::exists()/isFile() report false for regular .lnk files on
// Windows, so every existence/type decision goes through Win32 attributes.
DWORD pathAttributes(const QString &path)
{
    if (path.isEmpty())
        return INVALID_FILE_ATTRIBUTES;
    const std::wstring wpath = QDir::toNativeSeparators(path).toStdWString();
    return GetFileAttributesW(wpath.c_str());
}

bool attributeIsDir(DWORD attrs)
{
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

qint64 fileTimeToMs(const FILETIME &ft)
{
    const quint64 raw = (quint64(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    if (raw == 0)
        return 0;
    const qint64 ms = qint64(raw / 10000ULL) - 11644473600000LL;
    return ms > 0 ? ms : 0;
}

QString fileExtension(const QString &name, bool isDir)
{
    if (isDir)
        return {};
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot >= name.size() - 1)
        return {};
    return name.mid(dot + 1).toLower();
}

QString localizedKnownFolderName(const QString &path)
{
    if (path.isEmpty())
        return {};
    const struct {
        const KNOWNFOLDERID *id;
        const wchar_t *label;
    } known[] = {
        {&FOLDERID_Desktop, L"桌面"},
        {&FOLDERID_Downloads, L"下载"},
        {&FOLDERID_Documents, L"文档"},
        {&FOLDERID_Pictures, L"图片"},
        {&FOLDERID_Videos, L"视频"},
        {&FOLDERID_Music, L"音乐"},
    };
    for (const auto &entry : known) {
        PWSTR raw = nullptr;
        if (FAILED(SHGetKnownFolderPath(*entry.id, 0, nullptr, &raw)) || !raw)
            continue;
        const QString knownPath = QDir::toNativeSeparators(QString::fromWCharArray(raw));
        CoTaskMemFree(raw);
        if (knownPath.compare(path, Qt::CaseInsensitive) == 0)
            return QString::fromWCharArray(entry.label);
    }
    return {};
}

bool openClipboardRetry(HWND owner)
{
    for (int i = 0; i < 12; ++i) {
        if (OpenClipboard(owner))
            return true;
        Sleep(10);
    }
    return false;
}

struct DirScanResult {
    QVector<FileEntry> entries;
    QString error;
};

DirScanResult scanDirectory(const QString &path, bool showHidden)
{
    DirScanResult result;

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool needUninit = SUCCEEDED(comHr);

    const bool recycleMode = FileManagerService::isRecyclePath(path);
    IShellItem *folder = nullptr;
    HRESULT hr = E_FAIL;
    if (recycleMode) {
        hr = SHGetKnownFolderItem(FOLDERID_RecycleBinFolder, KF_FLAG_DEFAULT, nullptr,
                                  IID_PPV_ARGS(&folder));
    } else {
        const std::wstring wpath = path.toStdWString();
        hr = SHCreateItemFromParsingName(wpath.c_str(), nullptr, IID_PPV_ARGS(&folder));
    }
    if (FAILED(hr) || !folder) {
        result.error = QStringLiteral("无法打开文件夹：") + path;
        if (needUninit)
            CoUninitialize();
        return result;
    }

    PROPERTYKEY propDeletedFrom{};
    PROPERTYKEY propDateDeleted{};
    const bool hasDeletedFrom = recycleMode
        && SUCCEEDED(PSGetPropertyKeyFromName(L"System.Recycle.DeletedFrom", &propDeletedFrom));
    const bool hasDateDeleted = recycleMode
        && SUCCEEDED(PSGetPropertyKeyFromName(L"System.Recycle.DateDeleted", &propDateDeleted));

    IEnumShellItems *enumerator = nullptr;
    hr = folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&enumerator));
    if (FAILED(hr) || !enumerator) {
        result.error = QStringLiteral("无法列出文件夹内容：") + path;
        folder->Release();
        if (needUninit)
            CoUninitialize();
        return result;
    }

    IShellItem *item = nullptr;
    while (enumerator->Next(1, &item, nullptr) == S_OK) {
        SFGAOF attrs = 0;
        const bool attrsOk = SUCCEEDED(item->GetAttributes(
            SFGAO_FOLDER | SFGAO_HIDDEN | SFGAO_SYSTEM | SFGAO_STREAM | SFGAO_LINK, &attrs));
        // Zip-like containers carry SFGAO_FOLDER too; treat them as files.
        const bool isDir = attrsOk && (attrs & SFGAO_FOLDER) && !(attrs & SFGAO_STREAM);
        const bool isLnkAttr = attrsOk && (attrs & SFGAO_LINK);
        const bool hidden = attrsOk && (attrs & SFGAO_HIDDEN);
        const bool system = attrsOk && (attrs & SFGAO_SYSTEM);
        if (system || (hidden && !showHidden)) {
            item->Release();
            continue;
        }

        PWSTR rawPath = nullptr;
        QString fullPath;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath)) && rawPath) {
            fullPath = QString::fromWCharArray(rawPath);
        }
        if (rawPath) {
            CoTaskMemFree(rawPath);
            rawPath = nullptr;
        }
        if (fullPath.isEmpty() && recycleMode) {
            if (SUCCEEDED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &rawPath)) && rawPath)
                fullPath = QString::fromWCharArray(rawPath);
            if (rawPath) {
                CoTaskMemFree(rawPath);
                rawPath = nullptr;
            }
        }
        if (fullPath.isEmpty()) {
            item->Release();
            continue;
        }

        QString name;
        PWSTR rawName = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &rawName)) && rawName) {
            name = QString::fromWCharArray(rawName);
            CoTaskMemFree(rawName);
        }
        if (name.isEmpty())
            name = QFileInfo(fullPath).fileName();
        if (name.isEmpty())
            name = fullPath;
        // Recycle items report their original full path as the display name;
        // the card only shows the item name (never the original location).
        if (recycleMode && (name.contains(QLatin1Char('\\')) || name.contains(QLatin1Char('/')))) {
            QString cleaned = name;
            while (cleaned.endsWith(QLatin1Char('\\')) || cleaned.endsWith(QLatin1Char('/')))
                cleaned.chop(1);
            cleaned.replace(QLatin1Char('/'), QLatin1Char('\\'));
            const int sep = cleaned.lastIndexOf(QLatin1Char('\\'));
            if (sep >= 0 && sep < cleaned.size() - 1)
                name = cleaned.mid(sep + 1);
        }

        FileEntry entry;
        entry.name = name;
        entry.path = fullPath;
        entry.isDir = isDir;
        entry.hidden = hidden;

        qint64 modified = 0;
        qint64 size = 0;
        qint64 created = 0;
        qint64 deletedAt = 0;
        QString typeName;
        QString originalPath;
        IShellItem2 *item2 = nullptr;
        if (SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&item2))) && item2) {
            FILETIME ft{};
            if (SUCCEEDED(item2->GetFileTime(PKEY_DateModified, &ft)))
                modified = fileTimeToMs(ft);
            FILETIME cft{};
            if (SUCCEEDED(item2->GetFileTime(PKEY_DateCreated, &cft)))
                created = fileTimeToMs(cft);
            ULONGLONG itemSize = 0;
            if (!isDir && SUCCEEDED(item2->GetUInt64(PKEY_Size, &itemSize)))
                size = qint64(itemSize);
            PWSTR typeRaw = nullptr;
            if (SUCCEEDED(item2->GetString(PKEY_ItemTypeText, &typeRaw)) && typeRaw) {
                typeName = QString::fromWCharArray(typeRaw);
                CoTaskMemFree(typeRaw);
            }
            if (recycleMode && hasDeletedFrom) {
                PWSTR fromRaw = nullptr;
                if (SUCCEEDED(item2->GetString(propDeletedFrom, &fromRaw)) && fromRaw) {
                    originalPath = QString::fromWCharArray(fromRaw);
                    CoTaskMemFree(fromRaw);
                }
            }
            if (recycleMode && hasDateDeleted) {
                FILETIME delFt{};
                if (SUCCEEDED(item2->GetFileTime(propDateDeleted, &delFt)))
                    deletedAt = fileTimeToMs(delFt);
            }
            item2->Release();
        }

        // Fallback metadata when the property system gives us nothing useful.
        if (modified == 0 || created == 0 || (!isDir && size == 0)) {
            WIN32_FILE_ATTRIBUTE_DATA fad{};
            const std::wstring wfull = fullPath.toStdWString();
            if (GetFileAttributesExW(wfull.c_str(), GetFileExInfoStandard, &fad)) {
                if (modified == 0)
                    modified = fileTimeToMs(fad.ftLastWriteTime);
                if (created == 0)
                    created = fileTimeToMs(fad.ftCreationTime);
                if (!isDir && size == 0)
                    size = (qint64(fad.nFileSizeHigh) << 32) | qint64(fad.nFileSizeLow);
            }
        }
        entry.modified = modified;
        entry.created = created;
        entry.size = isDir ? 0 : size;
        entry.deletedAt = deletedAt;
        entry.originalPath = originalPath;
        entry.extension = isDir ? QString()
                                : fileExtension(QFileInfo(fullPath).fileName(), false);
        if (entry.extension.isEmpty() && !isDir)
            entry.extension = fileExtension(name, false);
        if (!isDir && (isLnkAttr || entry.extension == QStringLiteral("lnk")
                       || entry.extension == QStringLiteral("url"))) {
            const QString resolved = winutil::resolveShortcutTarget(fullPath);
            if (!resolved.isEmpty()) {
                const DWORD targetAttrs = pathAttributes(resolved);
                if (targetAttrs != INVALID_FILE_ATTRIBUTES
                    && (targetAttrs & FILE_ATTRIBUTE_DIRECTORY))
                    entry.isDirShortcut = true;
            }
        }
        if (typeName.isEmpty()) {
            if (isDir)
                typeName = QStringLiteral("文件夹");
            else if (!entry.extension.isEmpty())
                typeName = entry.extension.toUpper() + QStringLiteral(" 文件");
            else
                typeName = QStringLiteral("文件");
        }
        entry.typeName = typeName;
        entry.iconKind = entry.isDirShortcut
            ? QStringLiteral("folder")
            : FileIconTheme::kindFor(name, isDir, entry.extension,
                                     isLnkAttr || entry.extension == QStringLiteral("lnk"));

        result.entries.push_back(std::move(entry));
        item->Release();
        item = nullptr;
    }

    enumerator->Release();
    folder->Release();
    if (needUninit)
        CoUninitialize();

    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(result.entries.begin(), result.entries.end(),
              [&collator](const FileEntry &a, const FileEntry &b) {
                  if (a.isDir != b.isDir)
                      return a.isDir;
                  const int c = collator.compare(a.name, b.name);
                  if (c != 0)
                      return c < 0;
                  return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
              });
    return result;
}

class FileScanTask : public QRunnable
{
public:
    FileScanTask(FileManagerService *service, int requestId, QString path,
                 bool showHidden, QStringList selectNames)
        : m_service(service)
        , m_requestId(requestId)
        , m_path(std::move(path))
        , m_showHidden(showHidden)
        , m_selectNames(std::move(selectNames))
    {
    }

    void run() override
    {
        DirScanResult result = scanDirectory(m_path, m_showHidden);
        FileManagerService *service = m_service;
        if (!service)
            return;
        QMetaObject::invokeMethod(
            service,
            [service, id = m_requestId, path = m_path, entries = std::move(result.entries),
             error = std::move(result.error), select = std::move(m_selectNames)]() mutable {
                service->applyScanResult(id, path, std::move(entries), error, select);
            },
            Qt::QueuedConnection);
    }

private:
    FileManagerService *m_service = nullptr;
    int m_requestId = 0;
    QString m_path;
    bool m_showHidden = false;
    QStringList m_selectNames;
};

} // namespace

FileManagerService::FileManagerService(IconStore *icons, Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_icons(icons)
{
    m_pool.setMaxThreadCount(2);
    m_sizePool.setMaxThreadCount(1);
    m_thumbPool.setMaxThreadCount(1);

    m_errorTimer = new QTimer(this);
    m_errorTimer->setSingleShot(true);
    m_errorTimer->setInterval(4000);
    connect(m_errorTimer, &QTimer::timeout, this, [this]() { setError(QString()); });

    m_contextMenu = new FileContextMenuClient(this);
    connect(m_contextMenu, &FileContextMenuClient::finished, this, [this]() {
        QTimer::singleShot(80, this, [this]() { refresh(); });
    });
    connect(m_contextMenu, &FileContextMenuClient::enumerated, this,
            [this](int requestId, const QVariantList &shellItems, bool ok, bool needFallback,
                   const QString &) {
        if (requestId != m_shellMenuRequestId)
            return;
        auto makeSep = []() {
            QVariantMap m;
            m.insert(QStringLiteral("id"), QString());
            m.insert(QStringLiteral("label"), QString());
            m.insert(QStringLiteral("shortcut"), QString());
            m.insert(QStringLiteral("enabled"), false);
            m.insert(QStringLiteral("checked"), false);
            m.insert(QStringLiteral("separator"), true);
            m.insert(QStringLiteral("submenu"), QVariantList());
            return m;
        };
        QVariantList out;
        out.append(makeSep());
        for (const QVariant &v : shellItems)
            out.append(v);
        if (!ok || needFallback || shellItems.isEmpty()) {
            if (!shellItems.isEmpty())
                out.append(makeSep());
            QVariantMap more;
            more.insert(QStringLiteral("id"), QStringLiteral("shellMore"));
            more.insert(QStringLiteral("label"), QStringLiteral("更多选项（系统菜单）"));
            more.insert(QStringLiteral("shortcut"), QString());
            more.insert(QStringLiteral("enabled"), true);
            more.insert(QStringLiteral("checked"), false);
            more.insert(QStringLiteral("separator"), false);
            more.insert(QStringLiteral("submenu"), QVariantList());
            out.append(more);
        }
        emit shellContextItemsReady(requestId, out);
    });

    if (m_settings) {
        m_sortKey = m_settings->fileManagerSortKey();
        m_sortDescending = m_settings->fileManagerSortDescending();
        m_previewVisible = m_settings->fileManagerPreviewVisible();
    }

    connect(&m_model, &FileListModel::selectionChanged, this, [this]() {
        emit selectionChanged();
        updatePreview();
        updateSelectionSize();
        emit statusChanged();
    });
    connect(&m_model, &FileListModel::countChanged, this, &FileManagerService::statusChanged);

    // Auto-refresh without holding a directory handle. Windows blocks
    // renaming/deleting any ancestor while a handle to the subtree is open
    // (even with FILE_SHARE_DELETE), so no QFileSystemWatcher/ReadDirectoryChangesW:
    // poll short-lived metadata (GetFileAttributesExW keeps no handle), debounce
    // bursts, and detect folder rename/delete by directory identity (creation
    // time) plus the ancestor identity chain.
    m_watchTimer = new QTimer(this);
    m_watchTimer->setSingleShot(true);
    m_watchTimer->setInterval(120);
    connect(m_watchTimer, &QTimer::timeout, this, [this]() {
        if (!m_watchEnabled)
            return;
        if (m_loading) {
            m_watchTimer->start();
            return;
        }
        refresh();
    });
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(450);
    connect(m_pollTimer, &QTimer::timeout, this, &FileManagerService::pollWatch);

    // Seed the default quick-access folders once. Defaults follow the user's
    // current arrangement (Downloads, Videos/屏幕录制, Pictures/Screenshots,
    // Pictures/Camera Roll); fall back to the known folders when none exist.
    if (m_settings && !m_settings->hasFileManagerQuickAccess()) {
        const QDir home(QDir::homePath());
        QStringList defaults;
        for (const QString &rel : {QStringLiteral("Downloads"),
                                   QStringLiteral("Videos/屏幕录制"),
                                   QStringLiteral("Pictures/Screenshots"),
                                   QStringLiteral("Pictures/Camera Roll")}) {
            const QString path = QDir::toNativeSeparators(home.filePath(rel));
            if (QFileInfo(path).isDir())
                defaults.append(path);
        }
        if (defaults.isEmpty()) {
            auto addKnown = [&defaults](const KNOWNFOLDERID &id) {
                PWSTR raw = nullptr;
                if (FAILED(SHGetKnownFolderPath(id, 0, nullptr, &raw)) || !raw)
                    return;
                const QString path = QDir::toNativeSeparators(QString::fromWCharArray(raw));
                CoTaskMemFree(raw);
                if (QFileInfo(path).isDir())
                    defaults.append(path);
            };
            addKnown(FOLDERID_Desktop);
            addKnown(FOLDERID_Downloads);
            addKnown(FOLDERID_Pictures);
            addKnown(FOLDERID_Videos);
        }
        m_settings->setFileManagerQuickAccess(defaults);
    }

    buildLocations();
}

FileManagerService::~FileManagerService()
{
    if (m_pollTimer)
        m_pollTimer->stop();
    if (m_watchTimer)
        m_watchTimer->stop();
    m_requestId.fetch_add(1);
    if (m_sizeCancel)
        m_sizeCancel->store(true);
    if (m_totalSizeCancel)
        m_totalSizeCancel->store(true);
    ++m_thumbGeneration;
    m_pool.waitForDone();
    m_sizePool.waitForDone();
    m_thumbPool.waitForDone();
}

QVector<FileEntry> FileManagerService::scanDirectoryEntries(const QString &path, bool showHidden,
                                                             QString *error)
{
    DirScanResult result = scanDirectory(path, showHidden);
    if (error)
        *error = result.error;
    return result.entries;
}

void FileManagerService::applyCustomIconsToEntries(const Settings *settings,
                                                   QVector<FileEntry> &entries)
{
    QHash<QString, QString> overrides;
    if (settings) {
        for (const QString &line : settings->fileManagerCustomIcons()) {
            const int tab = line.indexOf(QLatin1Char('\t'));
            if (tab <= 0)
                continue;
            const QString p = normalizeInputPath(line.left(tab));
            if (p.isEmpty())
                continue;
            overrides.insert(p.toLower(), line.mid(tab + 1));
        }
    }
    for (FileEntry &e : entries) {
        e.customIcon = false;
        e.iconKey.clear();
        const auto it = overrides.constFind(e.path.toLower());
        if (it != overrides.constEnd() && !it.value().isEmpty()) {
            const QString value = it.value();
            e.customIcon = true;
            if (value.endsWith(QStringLiteral(".ico"), Qt::CaseInsensitive))
                e.iconFile = QDir::toNativeSeparators(value);
            else
                e.iconKind = value;
            continue;
        }
        if (thumbnailEligible(e) && qtCanDecodeImageExt(entryExtensionForThumb(e)))
            e.iconFile = e.path;
    }
}

QImage FileManagerService::shellFileTypeIcon(const QString &path, const QString &extension,
                                             bool useFileAttributes)
{
    QString ext = extension.trimmed().toLower();
    while (ext.startsWith(QLatin1Char('.')))
        ext.remove(0, 1);
    // Even for a type-keyed cache entry, prefer the real file's Shell image
    // factory when the path exists: it returns a proper full-canvas HD icon
    // for the associated application, whereas the system image list can hand
    // back a tiny glyph placed in the corner of a larger canvas. 128px covers
    // the 52px file cards (96px at 150% DPI) without storing needless 256px
    // copies for every cached file.
    if (useFileAttributes && !path.isEmpty()) {
        const DWORD attrs = pathAttributes(path);
        if (attrs != INVALID_FILE_ATTRIBUTES && !attributeIsDir(attrs)) {
            const QImage perFile = winutil::shellIcon(path, ext, false, 128);
            if (!perFile.isNull())
                return perFile;
        }
    }
    return winutil::shellIcon(path, ext, useFileAttributes, 128);
}

void FileManagerService::applyShellFileIcons(IconStore *icons, QVector<FileEntry> &entries)
{
    if (!icons)
        return;
    for (FileEntry &e : entries)
        e.iconKey.clear();
    for (FileEntry &e : entries) {
        if (e.isDir || e.isDirShortcut || e.customIcon || !e.iconFile.isEmpty())
            continue;
        const QString ext = e.extension.toLower();
        if (ext.isEmpty() || ext == QStringLiteral("ico"))
            continue;
        // .exe/.lnk carry their own icon; other files use the icon of the
        // application associated with their extension.
        const bool perFile = (ext == QStringLiteral("exe") || ext == QStringLiteral("lnk"));
        QString key;
        if (perFile) {
            key = QStringLiteral("fic2:")
                + QString::fromLatin1(QCryptographicHash::hash(e.path.toLower().toUtf8(),
                                                               QCryptographicHash::Md5)
                                          .toHex());
        } else {
            key = QStringLiteral("fext2:")
                + QString::fromLatin1(ext.toUtf8().toHex());
        }
        if (!icons->contains(key)) {
            const QImage image = FileManagerService::shellFileTypeIcon(e.path, ext, !perFile);
            if (image.isNull())
                continue;
            icons->setImage(key, image);
        }
        e.iconKey = key;
    }
}

bool FileManagerService::isDriveRootPath(const QString &path)
{
    QString p = QDir::fromNativeSeparators(path.trimmed());
    while (p.size() > 3 && p.endsWith(QLatin1Char('/')))
        p.chop(1);
    if (p.size() == 2)
        p += QLatin1Char('/');
    return p.size() == 3 && p.at(0).isLetter() && p.at(1) == QLatin1Char(':')
        && p.at(2) == QLatin1Char('/');
}

qint64 FileManagerService::boundedDirectorySize(const QString &path, qint64 budgetMs,
                                                int maxEntries, bool *truncated)
{
    const QString normalized = normalizeInputPath(path);
    const BoundedSize result =
        boundedPathsSize({normalized}, nullptr, budgetMs, maxEntries);
    if (truncated)
        *truncated = result.truncated;
    return result.bytes;
}

bool FileManagerService::isVideoExtension(const QString &ext)
{
    QString e = ext.trimmed().toLower();
    if (e.startsWith(QLatin1Char('.')))
        e.remove(0, 1);
    static const QSet<QString> exts = {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("avi"),
        QStringLiteral("mov"), QStringLiteral("wmv"), QStringLiteral("webm"),
        QStringLiteral("m4v"), QStringLiteral("flv"), QStringLiteral("mpg"),
        QStringLiteral("mpeg"), QStringLiteral("ts"), QStringLiteral("3gp"),
        QStringLiteral("mts"), QStringLiteral("m2ts"), QStringLiteral("rmvb")
    };
    return exts.contains(e);
}

bool FileManagerService::isImageExtension(const QString &ext)
{
    QString e = ext.trimmed().toLower();
    if (e.startsWith(QLatin1Char('.')))
        e.remove(0, 1);
    static const QSet<QString> exts = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("jfif"), QStringLiteral("gif"), QStringLiteral("bmp"),
        QStringLiteral("webp"), QStringLiteral("avif"), QStringLiteral("heic"),
        QStringLiteral("ico"), QStringLiteral("tif"), QStringLiteral("tiff")
    };
    return exts.contains(e);
}

namespace {
bool isTextPreviewExtension(const QString &ext)
{
    QString e = ext.trimmed().toLower();
    if (e.startsWith(QLatin1Char('.')))
        e.remove(0, 1);
    static const QSet<QString> exts = {
        QStringLiteral("txt"), QStringLiteral("md"), QStringLiteral("markdown"),
        QStringLiteral("log"), QStringLiteral("ini"), QStringLiteral("cfg"),
        QStringLiteral("conf"), QStringLiteral("json"), QStringLiteral("xml"),
        QStringLiteral("yaml"), QStringLiteral("yml"), QStringLiteral("toml"),
        QStringLiteral("csv"), QStringLiteral("tsv"), QStringLiteral("bat"),
        QStringLiteral("cmd"), QStringLiteral("ps1"), QStringLiteral("sh"),
        QStringLiteral("py"), QStringLiteral("c"), QStringLiteral("cc"),
        QStringLiteral("cpp"), QStringLiteral("cxx"), QStringLiteral("h"),
        QStringLiteral("hpp"), QStringLiteral("hxx"), QStringLiteral("js"),
        QStringLiteral("mjs"), QStringLiteral("cjs"), QStringLiteral("ts"),
        QStringLiteral("tsx"), QStringLiteral("jsx"), QStringLiteral("html"),
        QStringLiteral("htm"), QStringLiteral("css"), QStringLiteral("scss"),
        QStringLiteral("qml"), QStringLiteral("cmake"), QStringLiteral("java"),
        QStringLiteral("kt"), QStringLiteral("kts"), QStringLiteral("go"),
        QStringLiteral("rs"), QStringLiteral("rb"), QStringLiteral("php"),
        QStringLiteral("sql"), QStringLiteral("gitignore"),
        QStringLiteral("editorconfig"), QStringLiteral("gradle"),
        QStringLiteral("properties")
    };
    return exts.contains(e);
}
} // namespace

QVariantMap FileManagerService::buildFilePreview(const QString &path)
{
    QVariantMap out;
    if (path.isEmpty())
        return out;
    const QFileInfo info(path);
    const QString ext = info.suffix().toLower();
    out.insert(QStringLiteral("path"), path);
    out.insert(QStringLiteral("name"), info.fileName());
    out.insert(QStringLiteral("url"), QUrl::fromLocalFile(path).toString());
    out.insert(QStringLiteral("kind"), QStringLiteral("other"));
    out.insert(QStringLiteral("ok"), false);
    out.insert(QStringLiteral("width"), 0);
    out.insert(QStringLiteral("height"), 0);
    out.insert(QStringLiteral("frames"), 1);
    out.insert(QStringLiteral("format"), QString());
    out.insert(QStringLiteral("sizeText"), QString());
    out.insert(QStringLiteral("modifiedText"), QString());
    out.insert(QStringLiteral("typeName"), QString());
    out.insert(QStringLiteral("iconKind"),
               FileIconTheme::kindFor(info.fileName(), info.isDir(), ext));
    out.insert(QStringLiteral("text"), QString());
    out.insert(QStringLiteral("error"), QString());

    if (!info.exists()) {
        out.insert(QStringLiteral("error"), QStringLiteral("找不到该项目"));
        return out;
    }
    const qint64 modifiedMs = info.lastModified().toMSecsSinceEpoch();
    out.insert(QStringLiteral("modifiedText"), FileListModel::formatModified(modifiedMs));
    if (info.isDir()) {
        out.insert(QStringLiteral("kind"), QStringLiteral("dir"));
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("typeName"), QStringLiteral("文件夹"));
        out.insert(QStringLiteral("iconKind"), QStringLiteral("folder"));
        return out;
    }
    out.insert(QStringLiteral("sizeText"), FileListModel::formatSize(info.size()));

    if (isImageExtension(ext)) {
        QImageReader reader(path);
        if (!reader.canRead()) {
            out.insert(QStringLiteral("error"), QStringLiteral("无法读取预览"));
            return out;
        }
        const QSize sz = reader.size();
        if (sz.isValid()) {
            out.insert(QStringLiteral("width"), sz.width());
            out.insert(QStringLiteral("height"), sz.height());
        }
        const int frames = reader.imageCount();
        out.insert(QStringLiteral("frames"), frames > 0 ? frames : 1);
        out.insert(QStringLiteral("format"), QString::fromLatin1(reader.format()).toUpper());
        out.insert(QStringLiteral("kind"), QStringLiteral("image"));
        out.insert(QStringLiteral("ok"), true);
        return out;
    }

    if (isTextPreviewExtension(ext)) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            out.insert(QStringLiteral("error"), QStringLiteral("无法读取预览"));
            return out;
        }
        constexpr qint64 kMaxTextBytes = 4096;
        QByteArray bytes = file.read(kMaxTextBytes);
        file.close();
        if (bytes.startsWith("\xEF\xBB\xBF"))
            bytes.remove(0, 3);
        if (bytes.contains('\0')) {
            out.insert(QStringLiteral("error"), QStringLiteral("无法预览此文件"));
            return out;
        }
        QString text = QString::fromUtf8(bytes);
        if (text.contains(QChar::ReplacementCharacter))
            text = QString::fromLocal8Bit(bytes);
        text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        if (info.size() > bytes.size())
            text += QStringLiteral("\n…");
        out.insert(QStringLiteral("kind"), QStringLiteral("text"));
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("text"), text);
        return out;
    }

    out.insert(QStringLiteral("ok"), true);
    return out;
}

bool FileManagerService::supportsDynWallpaper(const QString &ext)
{
    QString e = ext.trimmed().toLower();
    if (e.startsWith(QLatin1Char('.')))
        e.remove(0, 1);
    static const QSet<QString> exts = {
        QStringLiteral("gif"), QStringLiteral("png"), QStringLiteral("jpg"),
        QStringLiteral("jpeg"), QStringLiteral("bmp"), QStringLiteral("webp"),
        QStringLiteral("avif"), QStringLiteral("tif"), QStringLiteral("tiff")
    };
    return exts.contains(e);
}

QString FileManagerService::videoThumbnailKey(const QString &path, qint64 modified, qint64 size)
{
    const QByteArray payload = (QDir::toNativeSeparators(path).toLower()
                                + QLatin1Char('|') + QString::number(modified)
                                + QLatin1Char('|') + QString::number(size))
                                   .toUtf8();
    return QStringLiteral("vthumb2:")
        + QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Md5).toHex());
}

QImage FileManagerService::shellThumbnail(const QString &path, int size)
{
    if (path.isEmpty() || size <= 0)
        return {};
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellItemImageFactory *factory = nullptr;
    QImage image;
    const std::wstring w = QDir::toNativeSeparators(path).toStdWString();
    if (SUCCEEDED(SHCreateItemFromParsingName(w.c_str(), nullptr, IID_PPV_ARGS(&factory)))
        && factory) {
        HBITMAP bitmap = nullptr;
        SIZE sz{size, size};
        const auto flags = SIIGBF(int(SIIGBF_THUMBNAILONLY) | int(SIIGBF_BIGGERSIZEOK));
        if (SUCCEEDED(factory->GetImage(sz, flags, &bitmap)) && bitmap) {
            image = winutil::imageFromHBitmap(bitmap);
            DeleteObject(bitmap);
        }
        factory->Release();
    }
    if (SUCCEEDED(comHr))
        CoUninitialize();
    if (!image.isNull() && (image.width() > size || image.height() > size))
        image = image.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return image;
}

void FileManagerService::applyVideoThumbnails(QVector<FileEntry> &entries)
{
    if (!m_icons)
        return;
    QVariantList jobs;
    for (FileEntry &e : entries) {
        if (e.isDir || e.customIcon || !e.iconFile.isEmpty())
            continue;
        const QString ext = entryExtensionForThumb(e);
        if (!isVideoExtension(ext) && !(thumbnailEligible(e) && !qtCanDecodeImageExt(ext)))
            continue;
        const QString key = videoThumbnailKey(e.path, e.modified, e.size);
        if (m_icons->contains(key)) {
            e.iconKey = key;
            continue;
        }
        if (m_queuedVideoThumbs.contains(key) || m_failedVideoThumbs.contains(key))
            continue;
        m_queuedVideoThumbs.insert(key);
        QVariantMap job;
        job.insert(QStringLiteral("path"), e.path);
        job.insert(QStringLiteral("key"), key);
        job.insert(QStringLiteral("modified"), e.modified);
        job.insert(QStringLiteral("size"), e.size);
        jobs.append(job);
    }
    if (jobs.isEmpty())
        return;
    const int generation = m_thumbGeneration.load();
    m_thumbPool.start(new SizeRunnable([this, jobs, generation]() {
        for (const QVariant &v : jobs) {
            if (generation != m_thumbGeneration.load())
                break;
            const QVariantMap job = v.toMap();
            const QString path = job.value(QStringLiteral("path")).toString();
            const QString key = job.value(QStringLiteral("key")).toString();
            const qint64 modified = job.value(QStringLiteral("modified")).toLongLong();
            const qint64 size = job.value(QStringLiteral("size")).toLongLong();
            if (QThread::currentThread()->isInterruptionRequested())
                break;
            const QImage image = shellThumbnail(path, 128);
            QMetaObject::invokeMethod(
                this,
                [this, key, image, path, modified, size]() {
                    finishVideoThumbnail(key, image, path, modified, size);
                },
                Qt::QueuedConnection);
        }
    }));
}

void FileManagerService::finishVideoThumbnail(const QString &key, const QImage &image,
                                              const QString &path, qint64 modified, qint64 size)
{
    Q_UNUSED(modified);
    Q_UNUSED(size);
    m_queuedVideoThumbs.remove(key);
    if (image.isNull()) {
        m_failedVideoThumbs.insert(key);
        return;
    }
    if (m_icons && !m_icons->contains(key))
        m_icons->setImage(key, image);
    // Update just that row's iconKey — never rescan the directory here (a
    // rescan per thumbnail previously flooded the scan pool and stuck the
    // window on 正在加载…).
    m_model.setIconKeyForPath(path, key);
}

void FileManagerService::sortEntriesBy(QVector<FileEntry> &entries, const QString &key,
                                       bool desc)
{
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(entries.begin(), entries.end(), [&](const FileEntry &a, const FileEntry &b) {
        if (a.isDir != b.isDir)
            return a.isDir;
        int cmp = 0;
        if (key == QStringLiteral("type")) {
            cmp = collator.compare(a.typeName, b.typeName);
            if (cmp == 0)
                cmp = collator.compare(a.name, b.name);
        } else if (key == QStringLiteral("size")) {
            if (a.size != b.size)
                cmp = a.size < b.size ? -1 : 1;
            else
                cmp = collator.compare(a.name, b.name);
        } else if (key == QStringLiteral("modified")) {
            if (a.modified != b.modified)
                cmp = a.modified < b.modified ? -1 : 1;
            else
                cmp = collator.compare(a.name, b.name);
        } else if (key == QStringLiteral("created")) {
            if (a.created != b.created)
                cmp = a.created < b.created ? -1 : 1;
            else
                cmp = collator.compare(a.name, b.name);
        } else {
            cmp = collator.compare(a.name, b.name);
            if (cmp == 0)
                cmp = a.name.compare(b.name, Qt::CaseInsensitive);
        }
        return desc ? (cmp > 0) : (cmp < 0);
    });
}

QString FileManagerService::openWithArguments(const QStringList &files)
{
    QStringList parts;
    parts.reserve(files.size());
    for (const QString &file : files) {
        if (file.isEmpty())
            continue;
        QString quoted = QDir::toNativeSeparators(file);
        quoted.replace(QLatin1Char('"'), QLatin1Char('\''));
        parts.append(QLatin1Char('"') + quoted + QLatin1Char('"'));
    }
    return parts.join(QLatin1Char(' '));
}

bool FileManagerService::openWithExecutable(const QString &exePath, const QStringList &files)
{
    if (exePath.isEmpty() || files.isEmpty())
        return false;
    QString target = QDir::toNativeSeparators(exePath);
    const QFileInfo exeInfo(target);
    if (exeInfo.suffix().compare(QStringLiteral("lnk"), Qt::CaseInsensitive) == 0) {
        const QString resolved = winutil::resolveShortcutTarget(target);
        if (resolved.isEmpty()) {
            setError(QStringLiteral("无法解析快捷方式目标：") + exeInfo.fileName());
            return false;
        }
        target = QDir::toNativeSeparators(resolved);
    }
    const DWORD attrs = pathAttributes(target);
    if (attrs == INVALID_FILE_ATTRIBUTES || attributeIsDir(attrs)) {
        setError(QStringLiteral("所选程序无效：") + exeInfo.fileName());
        return false;
    }
    const QString params = openWithArguments(files);
    const std::wstring wexe = target.toStdWString();
    const std::wstring wparams = params.toStdWString();
    const QString workDir = QFileInfo(target).absolutePath();
    const std::wstring wdir = QDir::toNativeSeparators(workDir).toStdWString();
    const bool ok = winraise::launchAndRaise([&](DWORD *pid) {
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC | SEE_MASK_NOCLOSEPROCESS;
        sei.lpVerb = L"open";
        sei.lpFile = wexe.c_str();
        sei.lpParameters = wparams.c_str();
        sei.lpDirectory = wdir.c_str();
        sei.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&sei))
            return false;
        if (sei.hProcess) {
            if (pid)
                *pid = GetProcessId(sei.hProcess);
            CloseHandle(sei.hProcess);
        }
        return true;
    });
    if (!ok) {
        setError(QStringLiteral("无法使用所选程序打开文件：%1").arg(exeInfo.fileName()));
        return false;
    }
    return true;
}

void FileManagerService::finishTransfer(const QStringList &selectNames, bool clearCut,
                                        bool wasDelete)
{
    if (clearCut) {
        m_cutPaths.clear();
        m_model.setCutPaths({});
        clearClipboardPaths();
    }
    if (wasDelete)
        m_model.clearSelection();
    if (!m_path.isEmpty())
        loadDirectory(m_path, HistoryMode::Refresh, selectNames);
}

void FileManagerService::rebuildQuickAccess()
{
    m_quickAccess.clear();
    if (!m_settings)
        return;
    for (const QString &raw : m_settings->fileManagerQuickAccess()) {
        const QString path = normalizeInputPath(raw);
        if (path.isEmpty() || isShellPath(path))
            continue;
        const QFileInfo info(path);
        if (!info.isDir())
            continue;
        QVariantMap map;
        map.insert(QStringLiteral("kind"), QStringLiteral("item"));
        map.insert(QStringLiteral("section"), QStringLiteral("quick"));
        const QString localized = localizedKnownFolderName(path);
        map.insert(QStringLiteral("name"),
                   !localized.isEmpty() ? localized
                   : (info.fileName().isEmpty() ? path : info.fileName()));
        map.insert(QStringLiteral("path"), path);
        map.insert(QStringLiteral("iconKind"), QStringLiteral("folder"));
        m_quickAccess.append(map);
    }
}

void FileManagerService::rebuildFrequent()
{
    m_frequent.clear();
    if (!m_settings)
        return;
    for (const QString &entry : m_settings->fileManagerFrequent()) {
        const int tab = entry.indexOf(QLatin1Char('\t'));
        if (tab <= 0)
            continue;
        const int count = entry.left(tab).toInt();
        const QString path = normalizeInputPath(entry.mid(tab + 1));
        if (path.isEmpty() || isShellPath(path) || !QFileInfo(path).isDir())
            continue;
        const QFileInfo info(path);
        QVariantMap map;
        map.insert(QStringLiteral("kind"), QStringLiteral("item"));
        map.insert(QStringLiteral("section"), QStringLiteral("frequent"));
        const QString localized = localizedKnownFolderName(path);
        map.insert(QStringLiteral("name"),
                   !localized.isEmpty() ? localized
                   : (info.fileName().isEmpty() ? path : info.fileName()));
        map.insert(QStringLiteral("path"), path);
        map.insert(QStringLiteral("iconKind"), QStringLiteral("folder"));
        map.insert(QStringLiteral("count"), count);
        m_frequent.append(map);
    }
}

QString FileManagerService::windowTitle() const
{
    if (m_path.isEmpty())
        return QStringLiteral("Tender 文件");
    if (recycleView())
        return QStringLiteral("回收站 — Tender");
    const QFileInfo info(m_path);
    QString name = info.fileName();
    if (name.isEmpty())
        name = m_path;
    return name + QStringLiteral(" — Tender");
}

void FileManagerService::reloadLocations()
{
    rebuildQuickAccess();
    rebuildFrequent();
    rebuildSidebar();
    emit locationsChanged();
}

void FileManagerService::rebuildSidebar()
{
    m_sidebar.clear();
    auto addHeader = [this](const QString &title) {
        QVariantMap map;
        map.insert(QStringLiteral("kind"), QStringLiteral("header"));
        map.insert(QStringLiteral("name"), title);
        m_sidebar.append(map);
    };
    auto addDivider = [this]() {
        QVariantMap map;
        map.insert(QStringLiteral("kind"), QStringLiteral("divider"));
        m_sidebar.append(map);
    };
    auto addItems = [this](const QVariantList &items) {
        for (const QVariant &v : items)
            m_sidebar.append(v);
    };

    addHeader(QStringLiteral("快速访问"));
    addItems(m_quickAccess);
    addDivider();
    addHeader(QStringLiteral("经常访问"));
    addItems(m_frequent);
    addDivider();
    addHeader(QStringLiteral("此电脑"));
    addItems(m_locations);
}

void FileManagerService::buildLocations()
{
    m_locations.clear();

    wchar_t drives[512]{};
    const DWORD len = GetLogicalDriveStringsW(static_cast<DWORD>(std::size(drives) - 1), drives);
    if (len > 0) {
        for (const wchar_t *p = drives; *p; p += wcslen(p) + 1) {
            const QString root = QString::fromWCharArray(p);
            const UINT type = GetDriveTypeW(p);
            QString typeText;
            if (type == DRIVE_FIXED)
                typeText = QStringLiteral("本地磁盘");
            else if (type == DRIVE_REMOVABLE)
                typeText = QStringLiteral("可移动磁盘");
            else if (type == DRIVE_REMOTE)
                typeText = QStringLiteral("网络驱动器");
            else
                continue;

            wchar_t volume[256]{};
            const BOOL hasVolume = GetVolumeInformationW(
                p, volume, static_cast<DWORD>(std::size(volume)), nullptr, nullptr, nullptr,
                nullptr, 0);
            const QString label = hasVolume ? QString::fromWCharArray(volume).trimmed() : QString();
            const QString letter = root.left(2);
            QVariantMap map;
            map.insert(QStringLiteral("kind"), QStringLiteral("item"));
            map.insert(QStringLiteral("section"), QStringLiteral("locations"));
            map.insert(QStringLiteral("name"),
                       (label.isEmpty() ? typeText : label) + QStringLiteral(" (%1)").arg(letter));
            map.insert(QStringLiteral("path"), QDir::toNativeSeparators(root));
            map.insert(QStringLiteral("iconKind"), QStringLiteral("drive"));
            m_locations.append(map);
        }
    }

    QVariantMap recycle;
    recycle.insert(QStringLiteral("kind"), QStringLiteral("item"));
    recycle.insert(QStringLiteral("section"), QStringLiteral("locations"));
    recycle.insert(QStringLiteral("name"), QStringLiteral("回收站"));
    recycle.insert(QStringLiteral("path"), QStringLiteral("shell:RecycleBinFolder"));
    recycle.insert(QStringLiteral("iconKind"), QStringLiteral("recycle"));
    m_locations.append(recycle);

    rebuildQuickAccess();
    rebuildFrequent();
    rebuildSidebar();
}

void FileManagerService::recordVisit(const QString &path)
{
    if (!m_settings)
        return;
    const QString normalized = normalizeInputPath(path);
    if (normalized.isEmpty() || isShellPath(normalized))
        return;
    const QFileInfo info(normalized);
    if (!info.isDir())
        return;

    struct Entry {
        int count = 0;
        QString path;
    };
    QList<Entry> entries;
    for (const QString &raw : m_settings->fileManagerFrequent()) {
        const int tab = raw.indexOf(QLatin1Char('\t'));
        if (tab <= 0)
            continue;
        Entry e;
        e.count = raw.left(tab).toInt();
        e.path = raw.mid(tab + 1);
        if (!e.path.isEmpty() && QFileInfo(e.path).isDir())
            entries.append(e);
    }
    bool found = false;
    for (Entry &e : entries) {
        if (e.path.compare(normalized, Qt::CaseInsensitive) == 0) {
            e.count += 1;
            found = true;
            break;
        }
    }
    if (!found) {
        Entry e;
        e.count = 1;
        e.path = normalized;
        entries.append(e);
    }
    std::stable_sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        return a.count > b.count;
    });
    while (entries.size() > 6)
        entries.removeLast();
    QStringList serialized;
    for (const Entry &e : entries)
        serialized.append(QStringLiteral("%1\t%2").arg(e.count).arg(e.path));
    m_settings->setFileManagerFrequent(serialized);
    rebuildFrequent();
    rebuildSidebar();
    emit locationsChanged();
}

QString FileManagerService::normalizeInputPath(const QString &input)
{
    QString p = input.trimmed();
    if (p.size() >= 2 && p.startsWith(QLatin1Char('"')) && p.endsWith(QLatin1Char('"')))
        p = p.mid(1, p.size() - 2).trimmed();
    if (p.isEmpty())
        return {};
    if (p.startsWith(QStringLiteral("shell:"), Qt::CaseInsensitive))
        return p;

    const std::wstring wsrc = p.toStdWString();
    wchar_t expanded[32768]{};
    const DWORD n = ExpandEnvironmentStringsW(wsrc.c_str(), expanded,
                                              static_cast<DWORD>(std::size(expanded)));
    if (n > 0 && n <= std::size(expanded))
        p = QString::fromWCharArray(expanded, int(n) - 1);
    if (p.trimmed().isEmpty())
        return {};

    p = QDir::fromNativeSeparators(p);
    // Reject URL-like inputs (file:// handled by callers; http etc. not paths).
    if (p.contains(QStringLiteral("://")))
        return {};
    p = QFileInfo(p).absoluteFilePath();
    p = QDir::cleanPath(p);
    while (p.size() > 3 && p.endsWith(QLatin1Char('/')))
        p.chop(1);
    if (p.isEmpty())
        return {};
    return QDir::toNativeSeparators(p);
}

bool FileManagerService::isShellPath(const QString &path)
{
    return path.trimmed().startsWith(QStringLiteral("shell:"), Qt::CaseInsensitive);
}

bool FileManagerService::isRecyclePath(const QString &path)
{
    const QString p = path.trimmed();
    if (p.compare(QStringLiteral("shell:RecycleBinFolder"), Qt::CaseInsensitive) == 0)
        return true;
    static const QString clsid = QStringLiteral("::{645FF040-5081-101B-9F08-00AA002F954E}");
    return p.compare(clsid, Qt::CaseInsensitive) == 0;
}

bool FileManagerService::isExplorerHomePath(const QString &path)
{
    static const QString clsid = QStringLiteral("::{F874310E-B6B7-47DC-BC84-B9E6B38F5903}");
    return path.trimmed().compare(clsid, Qt::CaseInsensitive) == 0;
}

QByteArray FileManagerService::encodeDropFiles(const QStringList &paths)
{
    QByteArray out;
    if (paths.isEmpty())
        return out;
    out.resize(int(sizeof(DROPFILES)));
    DROPFILES df{};
    df.pFiles = sizeof(DROPFILES);
    df.fWide = TRUE;
    memcpy(out.data(), &df, sizeof(df));
    const QChar nul(0);
    for (const QString &raw : paths) {
        const QString native = QDir::toNativeSeparators(raw);
        out.append(reinterpret_cast<const char *>(native.utf16()),
                   native.size() * int(sizeof(QChar)));
        out.append(reinterpret_cast<const char *>(&nul), int(sizeof(QChar)));
    }
    out.append(reinterpret_cast<const char *>(&nul), int(sizeof(QChar)));
    return out;
}

QStringList FileManagerService::decodeDropFiles(const QByteArray &data)
{
    QStringList out;
    if (data.size() < int(sizeof(DROPFILES)))
        return out;
    DROPFILES df{};
    memcpy(&df, data.constData(), sizeof(df));
    if (df.pFiles < int(sizeof(DROPFILES)) || df.pFiles >= data.size())
        return out;
    const char *p = data.constData() + df.pFiles;
    const char *end = data.constData() + data.size();
    if (df.fWide) {
        QString cur;
        while (p + int(sizeof(QChar)) <= end) {
            quint16 ch = 0;
            memcpy(&ch, p, sizeof(ch));
            p += int(sizeof(QChar));
            if (ch == 0) {
                if (cur.isEmpty())
                    break;
                out.append(cur);
                cur.clear();
            } else {
                cur.append(QChar(ch));
            }
        }
        if (!cur.isEmpty())
            out.append(cur);
    } else {
        while (p < end) {
            const char *start = p;
            while (p < end && *p != '\0')
                ++p;
            if (p == start)
                break;
            out.append(QString::fromLocal8Bit(QByteArray(start, int(p - start))));
            if (p < end)
                ++p;
        }
    }
    return out;
}

bool FileManagerService::writeClipboardPaths(const QStringList &paths, bool cut)
{
    if (paths.isEmpty())
        return false;
    const QByteArray blob = encodeDropFiles(paths);
    if (blob.isEmpty())
        return false;
    if (!openClipboardRetry(nullptr))
        return false;
    bool ok = false;
    if (EmptyClipboard()) {
        HGLOBAL hDrop = GlobalAlloc(GMEM_MOVEABLE, SIZE_T(blob.size()));
        if (hDrop) {
            void *dst = GlobalLock(hDrop);
            if (dst) {
                memcpy(dst, blob.constData(), size_t(blob.size()));
                GlobalUnlock(hDrop);
            }
            if (SetClipboardData(CF_HDROP, hDrop))
                ok = true;
            else
                GlobalFree(hDrop);
        }
        const UINT fmt = RegisterClipboardFormatW(L"Preferred DropEffect");
        HGLOBAL hEff = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
        if (fmt && hEff) {
            void *dst = GlobalLock(hEff);
            if (dst) {
                const DWORD effect = cut ? DROPEFFECT_MOVE : DROPEFFECT_COPY;
                memcpy(dst, &effect, sizeof(effect));
                GlobalUnlock(hEff);
            }
            if (!SetClipboardData(fmt, hEff))
                GlobalFree(hEff);
        } else if (hEff) {
            GlobalFree(hEff);
        }
    }
    CloseClipboard();
    return ok;
}

bool FileManagerService::readClipboardPaths(QStringList *paths, bool *cut)
{
    if (!paths)
        return false;
    paths->clear();
    if (cut)
        *cut = false;
    if (!openClipboardRetry(nullptr))
        return false;
    HANDLE hDrop = GetClipboardData(CF_HDROP);
    if (!hDrop) {
        CloseClipboard();
        return false;
    }
    const SIZE_T total = GlobalSize(hDrop);
    const DROPFILES *df = static_cast<const DROPFILES *>(GlobalLock(hDrop));
    if (df) {
        const char *base = reinterpret_cast<const char *>(df);
        const SIZE_T header = sizeof(DROPFILES);
        if (df->pFiles >= header && SIZE_T(df->pFiles) < total) {
            const char *p = base + df->pFiles;
            const char *end = base + total;
            if (df->fWide) {
                QString cur;
                while (p + int(sizeof(QChar)) <= end) {
                    quint16 ch = 0;
                    memcpy(&ch, p, sizeof(ch));
                    p += int(sizeof(QChar));
                    if (ch == 0) {
                        if (cur.isEmpty())
                            break;
                        paths->append(cur);
                        cur.clear();
                    } else {
                        cur.append(QChar(ch));
                    }
                }
                if (!cur.isEmpty())
                    paths->append(cur);
            } else {
                while (p < end) {
                    const char *start = p;
                    while (p < end && *p != '\0')
                        ++p;
                    if (p == start)
                        break;
                    paths->append(QString::fromLocal8Bit(QByteArray(start, int(p - start))));
                    if (p < end)
                        ++p;
                }
            }
        }
        GlobalUnlock(hDrop);
    }
    const UINT fmt = RegisterClipboardFormatW(L"Preferred DropEffect");
    if (fmt && cut) {
        HANDLE hEff = GetClipboardData(fmt);
        if (hEff) {
            const DWORD *eff = static_cast<const DWORD *>(GlobalLock(hEff));
            if (eff) {
                *cut = ((*eff) & DROPEFFECT_MOVE) != 0;
                GlobalUnlock(hEff);
            }
        }
    }
    CloseClipboard();
    return !paths->isEmpty();
}

void FileManagerService::clearClipboardPaths()
{
    if (!openClipboardRetry(nullptr))
        return;
    EmptyClipboard();
    CloseClipboard();
}

QVariantList FileManagerService::breadcrumb() const
{
    QVariantList out;
    if (m_path.isEmpty())
        return out;
    if (isRecyclePath(m_path)) {
        QVariantMap map;
        map.insert(QStringLiteral("name"), QStringLiteral("回收站"));
        map.insert(QStringLiteral("path"), QStringLiteral("shell:RecycleBinFolder"));
        out.append(map);
        return out;
    }
    const QString native = QDir::fromNativeSeparators(m_path);
    if (native.startsWith(QStringLiteral("//"))) {
        const QStringList parts = native.mid(2).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
            const QString root = QStringLiteral("//%1/%2").arg(parts.at(0), parts.at(1));
            QVariantMap rootMap;
            rootMap.insert(QStringLiteral("name"),
                           QStringLiteral("\\\\%1\\%2").arg(parts.at(0), parts.at(1)));
            rootMap.insert(QStringLiteral("path"), QDir::toNativeSeparators(root));
            out.append(rootMap);
            QString acc = root;
            for (int i = 2; i < parts.size(); ++i) {
                acc += QLatin1Char('/') + parts.at(i);
                QVariantMap map;
                map.insert(QStringLiteral("name"), parts.at(i));
                map.insert(QStringLiteral("path"), QDir::toNativeSeparators(acc));
                out.append(map);
            }
        }
        return out;
    }
    const QStringList parts = native.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return out;
    QString acc = parts.at(0);
    QVariantMap rootMap;
    rootMap.insert(QStringLiteral("name"), parts.at(0));
    rootMap.insert(QStringLiteral("path"), QDir::toNativeSeparators(acc + QLatin1Char('/')));
    out.append(rootMap);
    for (int i = 1; i < parts.size(); ++i) {
        acc += QLatin1Char('/') + parts.at(i);
        QVariantMap map;
        map.insert(QStringLiteral("name"), parts.at(i));
        map.insert(QStringLiteral("path"), QDir::toNativeSeparators(acc));
        out.append(map);
    }
    return out;
}

bool FileManagerService::canUp() const
{
    if (m_path.isEmpty() || isRecyclePath(m_path))
        return false;
    QString p = QDir::fromNativeSeparators(m_path);
    while (p.size() > 3 && p.endsWith(QLatin1Char('/')))
        p.chop(1);
    if (p.startsWith(QStringLiteral("//"))) {
        const QStringList parts = p.mid(2).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        return parts.size() > 2;
    }
    if (p.size() <= 3 && p.endsWith(QLatin1Char('/')))
        return false;
    return p.size() > 3 && p.contains(QLatin1Char('/'));
}

QString FileManagerService::statusText() const
{
    if (m_loading)
        return QStringLiteral("正在加载…");
    QString text = m_model.filter().isEmpty()
        ? QStringLiteral("%1 项").arg(m_model.count())
        : QStringLiteral("%1 项（共 %2 项）").arg(m_model.count()).arg(m_model.totalCount());
    if (m_model.selectedCount() > 0) {
        text += QStringLiteral(" · 已选 %1 项").arg(m_model.selectedCount());
        if (!m_selectedSizeText.isEmpty())
            text += QStringLiteral(" · ") + m_selectedSizeText;
    } else if (!m_totalSizeText.isEmpty()) {
        text += QStringLiteral(" · 大小 ") + m_totalSizeText;
    }
    return text;
}

QString FileManagerService::viewPathText() const
{
    if (recycleView())
        return QStringLiteral("shell:RecycleBinFolder");
    if (m_path.isEmpty())
        return QString();
    return QDir::toNativeSeparators(m_path);
}

void FileManagerService::applyTotalSizeResult(int requestId, qint64 bytes, bool truncated)
{
    if (requestId != m_totalSizeRequestId.load())
        return;
    QString text = FileListModel::formatSize(bytes);
    if (truncated)
        text += QLatin1Char('+');
    if (m_totalSizeText == text)
        return;
    m_totalSizeText = text;
    emit statusChanged();
}

QString FileManagerService::selectedFullName() const
{
    if (m_model.selectedCount() != 1)
        return QString();
    const QSet<QString> selected = m_model.selectedPaths();
    for (const FileEntry &e : m_model.entries()) {
        if (selected.contains(e.path))
            return QDir::toNativeSeparators(e.path);
    }
    return QString();
}

void FileManagerService::updateSelectionSize()
{
    const int id = ++m_sizeRequestId;
    if (m_sizeCancel)
        m_sizeCancel->store(true);
    m_sizeCancel.reset();
    const QSet<QString> selected = m_model.selectedPaths();
    if (selected.isEmpty()) {
        if (!m_selectedSizeText.isEmpty()) {
            m_selectedSizeText.clear();
            emit statusChanged();
        }
        return;
    }
    qint64 total = 0;
    bool hasDir = false;
    QStringList paths;
    paths.reserve(selected.size());
    for (const FileEntry &e : m_model.entries()) {
        if (!selected.contains(e.path))
            continue;
        paths.append(e.path);
        if (e.isDir)
            hasDir = true;
        else
            total += e.size;
    }
    if (!hasDir) {
        const QString text = FileListModel::formatSize(total);
        if (m_selectedSizeText != text) {
            m_selectedSizeText = text;
            emit statusChanged();
        }
        return;
    }
    const QString pending = QStringLiteral("计算中…");
    if (m_selectedSizeText != pending) {
        m_selectedSizeText = pending;
        emit statusChanged();
    }
    // Directory sizes are scanned on a dedicated bounded/cancellable pool so
    // they can never starve directory enumeration.
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    m_sizeCancel = cancel;
    m_sizePool.start(new SizeRunnable([this, id, paths, cancel]() {
        const BoundedSize result = boundedPathsSize(paths, cancel, 500, 30000);
        QMetaObject::invokeMethod(
            this,
            [this, id, bytes = result.bytes, truncated = result.truncated]() {
                applySelectionSize(id, bytes, truncated);
            },
            Qt::QueuedConnection);
    }));
}

void FileManagerService::applySelectionSize(int requestId, qint64 bytes, bool truncated)
{
    if (requestId != m_sizeRequestId.load())
        return;
    QString text = FileListModel::formatSize(bytes);
    if (truncated)
        text += QLatin1Char('+');
    if (m_selectedSizeText != text) {
        m_selectedSizeText = text;
        emit statusChanged();
    }
}

void FileManagerService::setError(const QString &error)
{
    if (m_errorTimer) {
        if (error.isEmpty())
            m_errorTimer->stop();
        else
            m_errorTimer->start();
    }
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}

void FileManagerService::setLoading(bool loading)
{
    if (m_loading == loading)
        return;
    m_loading = loading;
    emit loadingChanged();
    emit statusChanged();
}

void FileManagerService::loadDirectory(const QString &target, HistoryMode mode,
                                       const QStringList &selectNames)
{
    if (target.isEmpty())
        return;

    const QString previous = m_path;
    if (mode == HistoryMode::NewEntry) {
        if (!previous.isEmpty() && previous != target)
            m_back.append(previous);
        m_forward.clear();
        emit historyChanged();
    } else if (mode == HistoryMode::Back) {
        if (!previous.isEmpty())
            m_forward.prepend(previous);
        emit historyChanged();
    } else if (mode == HistoryMode::Forward) {
        if (!previous.isEmpty())
            m_back.append(previous);
        emit historyChanged();
    }

    if (target != previous) {
        m_path = target;
        if (!m_model.filter().isEmpty()) {
            // Current-folder search applies only to the directory it was typed in.
            m_model.setFilter(QString());
            emit searchQueryChanged();
        }
        m_model.clear();
        updatePreview();
        m_lastSelectedRow = -1;
        m_countVisit = !isRecyclePath(target) && !isShellPath(target);
        ++m_totalSizeRequestId;
        m_totalSizeText.clear();
        if (m_totalSizeCancel)
            m_totalSizeCancel->store(true);
        m_totalSizeCancel.reset();
        if (m_sizeCancel)
            m_sizeCancel->store(true);
        m_sizeCancel.reset();
        ++m_thumbGeneration;
        m_queuedVideoThumbs.clear();
        emit pathChanged();
    } else {
        m_countVisit = false;
    }
    setError(QString());
    setLoading(true);

    const int requestId = ++m_requestId;
    const bool showHidden = m_settings && m_settings->fileManagerShowHidden();
    m_pool.start(new FileScanTask(this, requestId, target, showHidden, selectNames));
}

bool FileManagerService::navigate(const QString &input)
{
    // Shell virtual items (Explorer's Home page / This PC / etc.) are not file
    // system paths. Explorer's Home can arrive via the Explorer-window
    // redirect on Win+E; map it to Tender's default folder instead of failing
    // with "找不到该文件夹：::{...}". Other virtual CLSIDs keep opening in
    // Explorer (with the watcher suppressed for the launched window).
    QString raw = input.trimmed();
    if (raw.size() >= 2 && raw.startsWith(QLatin1Char('"')) && raw.endsWith(QLatin1Char('"')))
        raw = raw.mid(1, raw.size() - 2).trimmed();
    if (isExplorerHomePath(raw)) {
        const QString fallback = defaultFallbackPath(QString());
        if (!fallback.isEmpty() && !isExplorerHomePath(fallback))
            return navigate(fallback);
        setError(QStringLiteral("找不到该文件夹：") + raw);
        return false;
    }
    if (raw.startsWith(QStringLiteral("::{"), Qt::CaseInsensitive) && !isRecyclePath(raw)) {
        openInExplorer(raw);
        return true;
    }
    const QString normalized = normalizeInputPath(input);
    if (normalized.isEmpty()) {
        setError(QStringLiteral("路径无效：") + input);
        return false;
    }
    if (isRecyclePath(normalized)) {
        const QString canonical = QStringLiteral("shell:RecycleBinFolder");
        if (canonical == m_path) {
            refresh();
            return true;
        }
        loadDirectory(canonical, HistoryMode::NewEntry);
        return true;
    }
    if (isShellPath(normalized)) {
        openInExplorer(normalized);
        return true;
    }
    const DWORD attrs = pathAttributes(normalized);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        setError(QStringLiteral("找不到该文件夹：") + normalized);
        return false;
    }
    if (!attributeIsDir(attrs)) {
        // A file (including .lnk/exe) navigates to its parent and selects it.
        const QFileInfo info(normalized);
        const QString parent = normalizeInputPath(info.absolutePath());
        if (parent.isEmpty()) {
            setError(QStringLiteral("路径无效：") + input);
            return false;
        }
        loadDirectory(parent, HistoryMode::NewEntry, {info.fileName()});
        return true;
    }
    if (normalized == m_path) {
        refresh();
        return true;
    }
    loadDirectory(normalized, HistoryMode::NewEntry);
    return true;
}

bool FileManagerService::navigateSelect(const QString &input, const QString &select)
{
    const QString normalized = normalizeInputPath(input);
    if (normalized.isEmpty())
        return navigate(input);
    const DWORD attrs = pathAttributes(normalized);
    if (attrs == INVALID_FILE_ATTRIBUTES || !attributeIsDir(attrs))
        return navigate(input);
    if (select.trimmed().isEmpty()) {
        if (normalized == m_path) {
            refresh();
            return true;
        }
        loadDirectory(normalized, HistoryMode::NewEntry);
        return true;
    }
    if (normalized == m_path) {
        loadDirectory(normalized, HistoryMode::Refresh, {select});
        return true;
    }
    loadDirectory(normalized, HistoryMode::NewEntry, {select});
    return true;
}

void FileManagerService::back()
{
    if (m_back.isEmpty())
        return;
    const QString target = m_back.takeLast();
    QStringList reveal;
    const QString cur = QDir::fromNativeSeparators(m_path);
    QString anc = QDir::fromNativeSeparators(target);
    if (!anc.isEmpty() && !anc.endsWith(QLatin1Char('/')))
        anc += QLatin1Char('/');
    if (!cur.isEmpty() && !anc.isEmpty() && cur.startsWith(anc, Qt::CaseInsensitive)) {
        QString rest = cur.mid(anc.size());
        while (rest.startsWith(QLatin1Char('/')))
            rest.remove(0, 1);
        const int slash = rest.indexOf(QLatin1Char('/'));
        if (slash >= 0)
            rest.truncate(slash);
        if (!rest.isEmpty())
            reveal << rest;
    }
    loadDirectory(target, HistoryMode::Back, reveal);
}

void FileManagerService::forward()
{
    if (m_forward.isEmpty())
        return;
    const QString target = m_forward.takeFirst();
    loadDirectory(target, HistoryMode::Forward);
}

void FileManagerService::up()
{
    if (!canUp())
        return;
    QString p = QDir::fromNativeSeparators(m_path);
    while (p.size() > 3 && p.endsWith(QLatin1Char('/')))
        p.chop(1);
    const int slash = p.lastIndexOf(QLatin1Char('/'));
    if (slash <= 0)
        return;
    QString parent = p.left(slash);
    if (parent.size() == 2 && parent.endsWith(QLatin1Char(':')))
        parent += QLatin1Char('/');
    const QString normalized = normalizeInputPath(parent);
    if (normalized.isEmpty() || normalized == m_path)
        return;
    // Reveal the folder we just left in the parent (select + scroll to it),
    // like "open file location" — the parent remembers where the child lives.
    const QFileInfo currentInfo(m_path);
    const QString childName = currentInfo.fileName();
    const QStringList reveal = childName.isEmpty() ? QStringList()
                                                   : QStringList{childName};
    loadDirectory(normalized, HistoryMode::NewEntry, reveal);
}

void FileManagerService::refresh()
{
    if (m_path.isEmpty())
        return;
    const QStringList selected = selectedPaths();
    loadDirectory(m_path, HistoryMode::Refresh, selected);
}

void FileManagerService::applyScanResult(int requestId, const QString &path,
                                         QVector<FileEntry> entries,
                                         const QString &error, const QStringList &selectNames)
{
    if (requestId != m_requestId.load() || path != m_path)
        return;

    if (!error.isEmpty()) {
        m_model.clear();
        updatePreview();
        setError(error);
        setLoading(false);
        return;
    }

    setError(QString());
    applyCustomIcons(entries);
    sortEntries(entries);
    m_model.setEntries(std::move(entries));
    m_model.setCutPaths(m_cutPaths);
    int revealRow = -1;
    if (!selectNames.isEmpty()) {
        m_model.selectPaths(selectNames);
        const QSet<QString> selected = m_model.selectedPaths();
        for (int r = 0; r < m_model.count(); ++r) {
            const FileEntry *rowEntry = m_model.entryAt(r);
            if (rowEntry && selected.contains(rowEntry->path)) {
                revealRow = r;
                break;
            }
        }
    }
    updatePreview();
    setLoading(false);
    updateWatch(path);
    if (m_countVisit) {
        m_countVisit = false;
        recordVisit(path);
    }
    if (revealRow >= 0)
        emit revealRequested(revealRow);

    // §23.5 status-bar directory size: files are summed inline, folders on
    // a bounded/cancellable pool; drive roots use disk usage (instant) so
    // opening C:\ never kicks off a whole-disk recursive scan.
    const int totalId = ++m_totalSizeRequestId;
    m_totalSizeText.clear();
    if (m_totalSizeCancel)
        m_totalSizeCancel->store(true);
    m_totalSizeCancel.reset();
    if (isDriveRootPath(path)) {
        QString usage;
        if (queryDriveUsageText(path, &usage))
            m_totalSizeText = usage;
        emit statusChanged();
    } else {
        QVector<QPair<QString, qint64>> sizeInputs;
        sizeInputs.reserve(m_model.entries().size());
        for (const FileEntry &e : m_model.entries()) {
            if (e.isDir)
                sizeInputs.append({e.path, -1});
            else
                sizeInputs.append({QString(), e.size});
        }
        auto cancel = std::make_shared<std::atomic<bool>>(false);
        m_totalSizeCancel = cancel;
        m_sizePool.start(new SizeRunnable([this, totalId, sizeInputs, cancel]() {
            QElapsedTimer timer;
            timer.start();
            qint64 total = 0;
            bool truncated = false;
            QStringList dirs;
            for (const auto &item : sizeInputs) {
                if (cancel->load() || timer.elapsed() > 450) {
                    truncated = true;
                    break;
                }
                if (item.second >= 0)
                    total += item.second;
                else
                    dirs.append(item.first);
            }
            if (!dirs.isEmpty()) {
                if (!truncated) {
                    const BoundedSize dirSize = boundedPathsSize(
                        dirs, cancel, qMax<qint64>(1, 450 - timer.elapsed()), 20000);
                    total += dirSize.bytes;
                    truncated = dirSize.truncated;
                } else {
                    truncated = true;
                }
            }
            QMetaObject::invokeMethod(
                this,
                [this, totalId, total, truncated]() {
                    applyTotalSizeResult(totalId, total, truncated);
                },
                Qt::QueuedConnection);
        }));
        emit statusChanged();
    }
}

namespace {

std::wstring extendedWinPath(const QString &path)
{
    const QString native = QDir::toNativeSeparators(path);
    if (native.startsWith(QStringLiteral("\\\\?\\")))
        return native.toStdWString();
    if (native.startsWith(QStringLiteral("\\\\")))
        return (QStringLiteral("\\\\?\\UNC\\") + native.mid(2)).toStdWString();
    if (native.size() >= 240 && native.size() >= 2 && native.at(1) == QLatin1Char(':'))
        return (QStringLiteral("\\\\?\\") + native).toStdWString();
    return native.toStdWString();
}

} // namespace

bool FileManagerService::directoryStamp(const QString &path, quint64 *creation,
                                        qint64 *lastWrite)
{
    if (path.isEmpty() || isRecyclePath(path) || isShellPath(path))
        return false;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(extendedWinPath(path).c_str(), GetFileExInfoStandard, &fad))
        return false;
    if (!(fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return false;
    if (creation) {
        *creation = (quint64(fad.ftCreationTime.dwHighDateTime) << 32)
            | quint64(fad.ftCreationTime.dwLowDateTime);
    }
    if (lastWrite) {
        *lastWrite = qint64((quint64(fad.ftLastWriteTime.dwHighDateTime) << 32)
                            | quint64(fad.ftLastWriteTime.dwLowDateTime));
    }
    return true;
}

bool FileManagerService::pathIsUnder(const QString &path, const QString &prefix)
{
    if (path.isEmpty() || prefix.isEmpty())
        return false;
    const QString a = QDir::cleanPath(QDir::fromNativeSeparators(path));
    QString b = QDir::cleanPath(QDir::fromNativeSeparators(prefix));
    while (b.size() > 3 && b.endsWith(QLatin1Char('/')))
        b.chop(1);
    if (a.compare(b, Qt::CaseInsensitive) == 0)
        return true;
    if (!b.endsWith(QLatin1Char('/')))
        b.append(QLatin1Char('/'));
    return a.size() > b.size() && a.startsWith(b, Qt::CaseInsensitive);
}

QString FileManagerService::rewritePathPrefix(const QString &path, const QString &oldPrefix,
                                              const QString &newPrefix)
{
    if (!pathIsUnder(path, oldPrefix))
        return path;
    const QString a = QDir::cleanPath(QDir::fromNativeSeparators(path));
    QString oldB = QDir::cleanPath(QDir::fromNativeSeparators(oldPrefix));
    QString newB = QDir::cleanPath(QDir::fromNativeSeparators(newPrefix));
    while (oldB.size() > 3 && oldB.endsWith(QLatin1Char('/')))
        oldB.chop(1);
    while (newB.size() > 3 && newB.endsWith(QLatin1Char('/')))
        newB.chop(1);
    const QString rest = a.mid(oldB.size());
    QString out = newB;
    if (!rest.isEmpty()) {
        if (!rest.startsWith(QLatin1Char('/')))
            out.append(QLatin1Char('/'));
        out.append(rest);
    }
    return QDir::toNativeSeparators(QDir::cleanPath(out));
}

QString FileManagerService::winRarExecutable()
{
    QSettings reg(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WinRAR"),
                  QSettings::NativeFormat);
    QString exe = reg.value(QStringLiteral("exe64")).toString();
    if (exe.isEmpty())
        exe = reg.value(QStringLiteral("exe32")).toString();
    if (!exe.isEmpty() && QFileInfo::exists(exe))
        return QDir::toNativeSeparators(exe);
    const QStringList candidates = {
        QStringLiteral("C:/Program Files/WinRAR/WinRAR.exe"),
        QStringLiteral("C:/Program Files (x86)/WinRAR/WinRAR.exe"),
    };
    for (const QString &candidate : candidates) {
        if (QFileInfo::exists(candidate))
            return QDir::toNativeSeparators(candidate);
    }
    return {};
}

QString FileManagerService::defaultArchiveName(const QStringList &sources,
                                               const QString &extension)
{
    if (sources.isEmpty())
        return {};
    QString ext = extension.trimmed().toLower();
    if (ext == QStringLiteral(".zip"))
        ext = QStringLiteral("zip");
    else if (ext == QStringLiteral(".rar"))
        ext = QStringLiteral("rar");
    else if (ext.isEmpty())
        ext = QStringLiteral("rar");

    const QFileInfo first(sources.first());
    QString dir = first.absolutePath();
    QString base;
    if (sources.size() == 1) {
        const DWORD attrs = pathAttributes(sources.first());
        const bool isDir = attributeIsDir(attrs);
        base = isDir ? first.fileName() : first.completeBaseName();
        if (base.isEmpty())
            base = first.fileName();
    } else {
        base = QFileInfo(dir).fileName();
        if (base.isEmpty())
            base = QStringLiteral("压缩文件");
    }
    if (base.isEmpty())
        base = QStringLiteral("压缩文件");

    QString candidate = QDir(dir).filePath(base + QLatin1Char('.') + ext);
    int n = 2;
    while (QFileInfo::exists(candidate)) {
        candidate = QDir(dir).filePath(QStringLiteral("%1 (%2).%3").arg(base).arg(n).arg(ext));
        ++n;
    }
    return QDir::toNativeSeparators(candidate);
}

bool FileManagerService::winRarCompress(const QStringList &sources, const QString &extension,
                                        QString *error)
{
    const QString exe = winRarExecutable();
    if (exe.isEmpty()) {
        if (error)
            *error = QStringLiteral("未找到 WinRAR");
        return false;
    }
    QStringList valid;
    for (const QString &raw : sources) {
        if (raw.isEmpty() || isShellPath(raw) || isRecyclePath(raw))
            continue;
        const QString normalized = normalizeInputPath(raw);
        if (normalized.isEmpty() || pathAttributes(normalized) == INVALID_FILE_ATTRIBUTES)
            continue;
        valid.append(QDir::toNativeSeparators(normalized));
    }
    if (valid.isEmpty()) {
        if (error)
            *error = QStringLiteral("没有可压缩的项目");
        return false;
    }
    const QString ext = extension.compare(QStringLiteral("zip"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("zip")
        : QStringLiteral("rar");
    const QString archive = defaultArchiveName(valid, ext);
    const QString workDir = QFileInfo(valid.first()).absolutePath();
    QStringList args;
    args << QStringLiteral("a") << QStringLiteral("-r") << QStringLiteral("-y")
         << QStringLiteral("-ibck");
    if (ext == QStringLiteral("zip"))
        args << QStringLiteral("-afzip");
    args << archive;
    for (const QString &source : valid) {
        const QString abs = QDir::toNativeSeparators(QFileInfo(source).absoluteFilePath());
        const QString rel = QDir::toNativeSeparators(QDir(workDir).relativeFilePath(abs));
        if (!rel.isEmpty() && !rel.startsWith(QStringLiteral(".."))
            && !rel.contains(QLatin1Char(':')))
            args << rel;
        else
            args << abs;
    }
    const bool ok = QProcess::startDetached(exe, args, workDir);
    if (!ok && error)
        *error = QStringLiteral("无法启动 WinRAR");
    return ok;
}

QString FileManagerService::defaultFallbackPath(const QString &avoidPrefix) const
{
    auto acceptable = [&avoidPrefix](const QString &path) {
        if (path.isEmpty() || isShellPath(path) || isRecyclePath(path))
            return false;
        if (!avoidPrefix.isEmpty() && pathIsUnder(path, avoidPrefix))
            return false;
        const DWORD attrs = pathAttributes(path);
        return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
    };
    if (m_settings) {
        for (const QString &raw : m_settings->fileManagerFrequent()) {
            const int tab = raw.indexOf(QLatin1Char('\t'));
            if (tab <= 0)
                continue;
            const QString path = normalizeInputPath(raw.mid(tab + 1));
            if (acceptable(path))
                return path;
        }
        const QString last = normalizeInputPath(m_settings->fileManagerLastPath());
        if (acceptable(last))
            return last;
    }
    const QString home = normalizeInputPath(QDir::homePath());
    if (acceptable(home))
        return home;
    return home.isEmpty() ? QDir::homePath() : home;
}

bool FileManagerService::applyMovedPath(const QString &oldPrefix, const QString &newPrefix,
                                        bool emitSignal)
{
    const QString oldP = oldPrefix;
    const QString newP = newPrefix;
    if (oldP.isEmpty() || newP.isEmpty()
        || oldP.compare(newP, Qt::CaseInsensitive) == 0)
        return false;
    bool changed = false;
    for (QString &p : m_back) {
        if (pathIsUnder(p, oldP)) {
            p = rewritePathPrefix(p, oldP, newP);
            changed = true;
        }
    }
    for (QString &p : m_forward) {
        if (pathIsUnder(p, oldP)) {
            p = rewritePathPrefix(p, oldP, newP);
            changed = true;
        }
    }
    const bool currentAffected = !m_path.isEmpty() && pathIsUnder(m_path, oldP);
    if (currentAffected) {
        const QString newPath = rewritePathPrefix(m_path, oldP, newP);
        loadDirectory(newPath, HistoryMode::Refresh);
        changed = true;
    }
    if (changed)
        emit historyChanged();
    if (emitSignal)
        emit directoryMoved(oldP, newP);
    return changed;
}

bool FileManagerService::applyRemovedPath(const QString &removedPrefix, const QString &fallback)
{
    if (removedPrefix.isEmpty())
        return false;
    auto underRemoved = [&removedPrefix](const QString &p) {
        return pathIsUnder(p, removedPrefix);
    };
    const int backBefore = m_back.size();
    const int forwardBefore = m_forward.size();
    m_back.erase(std::remove_if(m_back.begin(), m_back.end(), underRemoved), m_back.end());
    m_forward.erase(std::remove_if(m_forward.begin(), m_forward.end(), underRemoved),
                    m_forward.end());
    bool changed = backBefore != m_back.size() || forwardBefore != m_forward.size();
    if (!m_path.isEmpty() && pathIsUnder(m_path, removedPrefix)) {
        QString target = fallback;
        if (target.isEmpty() || pathIsUnder(target, removedPrefix)
            || !directoryStamp(target, nullptr, nullptr))
            target = defaultFallbackPath(removedPrefix);
        if (target.isEmpty() || pathIsUnder(target, removedPrefix))
            target = QDir::homePath();
        loadDirectory(target, HistoryMode::Refresh);
        changed = true;
    }
    if (changed)
        emit historyChanged();
    return changed;
}

void FileManagerService::buildWatchIdentity(const QString &path)
{
    m_ancestorIdentity.clear();
    QString current = normalizeInputPath(path);
    while (!current.isEmpty()) {
        quint64 creation = 0;
        if (!directoryStamp(current, &creation, nullptr))
            break;
        m_ancestorIdentity.prepend(qMakePair(current, creation));
        QFileInfo info(current);
        const QString parent = normalizeInputPath(info.absolutePath());
        if (parent.isEmpty() || parent.compare(current, Qt::CaseInsensitive) == 0)
            break;
        current = parent;
    }
}

bool FileManagerService::tryResolveMovedPath(QString *newPath) const
{
    if (m_ancestorIdentity.isEmpty())
        return false;
    QString resolved;
    for (int i = 0; i < m_ancestorIdentity.size(); ++i) {
        const QString &oldPath = m_ancestorIdentity.at(i).first;
        const quint64 creation = m_ancestorIdentity.at(i).second;
        if (i == 0) {
            quint64 c = 0;
            if (!directoryStamp(oldPath, &c, nullptr) || c != creation)
                return false;
            resolved = oldPath;
            continue;
        }
        const QString name = QFileInfo(oldPath).fileName();
        const QString direct = QDir(resolved).filePath(name);
        quint64 c = 0;
        if (directoryStamp(direct, &c, nullptr) && c == creation) {
            resolved = direct;
            continue;
        }
        // Component renamed in place: sibling directory with the same
        // creation time (same FileId; no persistent handle needed).
        bool found = false;
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW(extendedWinPath(QDir(resolved).filePath(QStringLiteral("*"))).c_str(),
                                  &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                    continue;
                const QString childName = QString::fromWCharArray(fd.cFileName);
                if (childName == QStringLiteral(".") || childName == QStringLiteral(".."))
                    continue;
                const quint64 childCreation = (quint64(fd.ftCreationTime.dwHighDateTime) << 32)
                    | quint64(fd.ftCreationTime.dwLowDateTime);
                if (childCreation != creation)
                    continue;
                const QString childPath = QDir(resolved).filePath(childName);
                quint64 cc = 0;
                if (!directoryStamp(childPath, &cc, nullptr) || cc != creation)
                    continue;
                resolved = childPath;
                found = true;
                break;
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        if (!found)
            return false;
    }
    if (resolved.isEmpty() || resolved.compare(m_path, Qt::CaseInsensitive) == 0)
        return false;
    if (newPath)
        *newPath = resolved;
    return true;
}

void FileManagerService::pollWatch()
{
    if (!m_watchEnabled || m_loading || m_path.isEmpty() || !m_watchValid)
        return;
    if (isRecyclePath(m_path) || isShellPath(m_path))
        return;
    quint64 creation = 0;
    qint64 lastWrite = 0;
    const bool exists = directoryStamp(m_path, &creation, &lastWrite);
    if (!exists || creation != m_watchCreation) {
        QString moved;
        if (!exists && tryResolveMovedPath(&moved) && !moved.isEmpty()) {
            const QString oldPath = m_path;
            applyMovedPath(oldPath, moved, true);
            return;
        }
        const QString oldPath = m_path;
        applyRemovedPath(oldPath, defaultFallbackPath(oldPath));
        return;
    }
    if (lastWrite != m_watchLastWrite) {
        m_watchLastWrite = lastWrite;
        if (m_watchTimer && !m_watchTimer->isActive())
            m_watchTimer->start();
    }
}

void FileManagerService::updateWatch(const QString &path)
{
    if (!m_pollTimer)
        return;
    m_pollTimer->stop();
    if (m_watchTimer)
        m_watchTimer->stop();
    m_watchValid = false;
    m_ancestorIdentity.clear();
    if (!m_watchEnabled || path.isEmpty() || isRecyclePath(path) || isShellPath(path))
        return;
    quint64 creation = 0;
    qint64 lastWrite = 0;
    if (!directoryStamp(path, &creation, &lastWrite))
        return;
    m_watchCreation = creation;
    m_watchLastWrite = lastWrite;
    m_watchValid = true;
    buildWatchIdentity(path);
    m_pollTimer->start();
}

void FileManagerService::setWatching(bool enabled)
{
    if (m_watchEnabled == enabled)
        return;
    m_watchEnabled = enabled;
    if (!enabled) {
        if (m_watchTimer)
            m_watchTimer->stop();
        if (m_pollTimer)
            m_pollTimer->stop();
        m_watchValid = false;
    } else {
        updateWatch(m_path);
        if (!m_loading && !m_path.isEmpty())
            refresh();
    }
}

bool FileManagerService::isValidNewName(const QString &name) const
{
    QString err;
    return UnlockService::validateName(name.trimmed(), &err);
}

bool FileManagerService::requestRename(const QString &path, const QString &newName)
{
    if (path.isEmpty() || recycleView() || isRecyclePath(path) || isShellPath(path))
        return false;
    const QString name = newName.trimmed();
    QString err;
    if (!UnlockService::validateName(name, &err)) {
        setError(err);
        return false;
    }
    if (name == QFileInfo(path).fileName())
        return false;
    emit renameRequested(path, name);
    return true;
}

void FileManagerService::restoreSelection()
{
    if (!recycleView())
        return;
    const QStringList paths = selectedPaths();
    if (paths.isEmpty())
        return;
    emit restoreRequested(paths);
}

void FileManagerService::dropPaths(const QVariantList &paths, const QString &targetPath,
                                   const QString &action)
{
    if (isShellPath(m_path) && !recycleView())
        return;
    QStringList sources;
    sources.reserve(paths.size());
    for (const QVariant &v : paths) {
        const QString p = normalizeInputPath(v.toString());
        if (!p.isEmpty() && !sources.contains(p))
            sources.append(p);
    }
    if (sources.isEmpty())
        return;

    const bool targetIsRecycle = isRecyclePath(targetPath)
        || targetPath.compare(QStringLiteral("shell:RecycleBinFolder"), Qt::CaseInsensitive) == 0;
    const bool recycleSources = std::any_of(
        sources.cbegin(), sources.cend(), [](const QString &src) {
            return FileTransferService::isRecycleItemPath(src);
        });

    if (targetIsRecycle) {
        // Moving files back into the recycle bin while viewing it (or from
        // anywhere else) is a normal recycle delete; dropping recycle-bin
        // items onto the recycle bin itself is a no-op.
        QStringList toDelete;
        for (const QString &src : sources) {
            if (!FileTransferService::isRecycleItemPath(src))
                toDelete.append(src);
        }
        if (!toDelete.isEmpty())
            emit transferRequested(QStringLiteral("delete"), toDelete, QString(), false,
                                   QStringList(), false);
        return;
    }

    if (recycleView() || recycleSources) {
        // Dragging a recycle-bin item onto a folder restores it to that folder
        // (when it differs from the original location the worker moves it
        // after the shell restore).
        if (isShellPath(targetPath))
            return;
        QString dest = normalizeInputPath(targetPath);
        if (dest.isEmpty())
            return;
        const DWORD attrs = pathAttributes(dest);
        if (attrs == INVALID_FILE_ATTRIBUTES)
            return;
        if (!attributeIsDir(attrs))
            dest = normalizeInputPath(QFileInfo(dest).absolutePath());
        if (dest.isEmpty())
            return;
        emit transferRequested(QStringLiteral("restore"), sources, dest, false,
                               QStringList(), false);
        return;
    }

    QString dest = targetPath.isEmpty() ? m_path : normalizeInputPath(targetPath);
    if (dest.isEmpty())
        dest = m_path;
    const DWORD attrs = pathAttributes(dest);
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return;
    if (!attributeIsDir(attrs))
        dest = normalizeInputPath(QFileInfo(dest).absolutePath());
    if (dest.isEmpty())
        return;

    if (action.compare(QStringLiteral("link"), Qt::CaseInsensitive) == 0) {
        for (const QString &src : sources)
            createShellShortcut(src, dest);
        if (dest.compare(m_path, Qt::CaseInsensitive) == 0)
            refresh();
        return;
    }

    const bool copy = action.compare(QStringLiteral("copy"), Qt::CaseInsensitive) == 0;
    QStringList filtered;
    for (const QString &src : sources) {
        if (FileTransferService::isDescendantOrSelf(dest, src))
            continue; // never copy/move a folder into itself or a descendant
        if (!copy) {
            const QString parent = normalizeInputPath(QFileInfo(src).absolutePath());
            if (parent.compare(dest, Qt::CaseInsensitive) == 0)
                continue; // moving into the same folder is a no-op
        }
        filtered.append(src);
    }
    if (filtered.isEmpty())
        return;
    emit transferRequested(copy ? QStringLiteral("copy") : QStringLiteral("move"), filtered,
                           dest, false, QStringList(), false);
}

QString FileManagerService::localPathFromUrl(const QString &url) const
{
    const QUrl u(url);
    if (!u.isLocalFile())
        return QString();
    return QDir::toNativeSeparators(u.toLocalFile());
}

QString FileManagerService::fileUrlForPath(const QString &path) const
{
    if (path.isEmpty())
        return QString();
    return QUrl::fromLocalFile(QDir::toNativeSeparators(path)).toString(QUrl::FullyEncoded);
}

void FileManagerService::selectRow(int row, bool ctrl, bool shift)
{
    if (row < 0 || row >= m_model.count())
        return;
    if (shift && m_lastSelectedRow >= 0) {
        m_model.selectRange(m_lastSelectedRow, row, ctrl);
        return;
    }
    if (ctrl) {
        m_model.toggleSelection(row);
        m_lastSelectedRow = row;
        return;
    }
    m_model.selectOnly(row);
    m_lastSelectedRow = row;
}

void FileManagerService::deselectRow(int row)
{
    if (row < 0 || row >= m_model.count())
        return;
    if (!m_model.isSelected(row))
        return;
    m_model.toggleSelection(row);
    if (m_lastSelectedRow == row)
        m_lastSelectedRow = -1;
}

void FileManagerService::clearSelection()
{
    m_model.clearSelection();
}

void FileManagerService::selectAll()
{
    m_model.selectAll();
}

void FileManagerService::setSelectedPaths(const QStringList &paths)
{
    QSet<QString> selected;
    selected.reserve(paths.size());
    for (const QString &path : paths) {
        if (!path.isEmpty())
            selected.insert(path);
    }
    m_model.restoreSelection(selected);
}

void FileManagerService::openInExplorer(const QString &target)
{
    auto launchExplorer = [](const QString &params) {
        winraise::launchAndRaise([&](DWORD *pid) {
            SHELLEXECUTEINFOW sei{};
            sei.cbSize = sizeof(sei);
            sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
            sei.lpVerb = L"open";
            sei.lpFile = L"explorer.exe";
            const std::wstring wparams = params.toStdWString();
            sei.lpParameters = wparams.c_str();
            sei.nShow = SW_SHOWNORMAL;
            if (!ShellExecuteExW(&sei))
                return false;
            if (sei.hProcess) {
                if (pid)
                    *pid = GetProcessId(sei.hProcess);
                CloseHandle(sei.hProcess);
            }
            return true;
        });
    };
    if (isShellPath(target)
        || target.trimmed().startsWith(QStringLiteral("::{"), Qt::CaseInsensitive)) {
        emit explorerLaunched(target);
        launchExplorer(target);
        return;
    }
    const QString normalized = normalizeInputPath(target);
    if (normalized.isEmpty())
        return;
    if (attributeIsDir(pathAttributes(normalized))) {
        emit explorerLaunched(normalized);
        launchExplorer(QStringLiteral("\"%1\"").arg(normalized));
    } else {
        const QString parent = normalizeInputPath(QFileInfo(normalized).absolutePath());
        if (!parent.isEmpty())
            emit explorerLaunched(parent);
        launchExplorer(QStringLiteral("/select,\"%1\"").arg(normalized));
    }
}

void FileManagerService::activateRow(int row)
{
    const FileEntry *entry = m_model.entryAt(row);
    if (!entry)
        return;
    const QString path = entry->path;
    const bool isDir = entry->isDir;
    if (isDir && !recycleView()) {
        navigate(path);
        return;
    }
    openItem(path, entry->name);
}

void FileManagerService::openSelected()
{
    const QSet<QString> selected = m_model.selectedPaths();
    if (selected.isEmpty())
        return;
    QString dirTarget;
    for (const FileEntry &entry : m_model.entries()) {
        if (!selected.contains(entry.path))
            continue;
        if (entry.isDir && !recycleView()) {
            dirTarget = entry.path;
            continue;
        }
        openItem(entry.path, entry.name);
    }
    if (!dirTarget.isEmpty())
        navigate(dirTarget);
}

void FileManagerService::sortEntries(QVector<FileEntry> &entries) const
{
    sortEntriesBy(entries, m_sortKey, m_sortDescending);
}

void FileManagerService::setSort(const QString &key)
{
    static const QStringList allowed = {
        QStringLiteral("name"), QStringLiteral("type"), QStringLiteral("size"),
        QStringLiteral("modified"), QStringLiteral("created")
    };
    const QString k = allowed.contains(key) ? key : QStringLiteral("name");
    if (m_sortKey == k)
        m_sortDescending = !m_sortDescending;
    else {
        m_sortKey = k;
        m_sortDescending = false;
    }
    if (m_settings) {
        m_settings->setFileManagerSortKey(m_sortKey);
        m_settings->setFileManagerSortDescending(m_sortDescending);
    }
    QVector<FileEntry> entries = m_model.entries();
    sortEntries(entries);
    m_model.setEntries(std::move(entries));
    emit sortChanged();
}

void FileManagerService::setSortKey(const QString &key)
{
    static const QStringList allowed = {
        QStringLiteral("name"), QStringLiteral("type"), QStringLiteral("size"),
        QStringLiteral("modified"), QStringLiteral("created")
    };
    const QString k = allowed.contains(key) ? key : QStringLiteral("name");
    if (m_sortKey == k)
        return;
    m_sortKey = k;
    if (m_settings)
        m_settings->setFileManagerSortKey(m_sortKey);
    QVector<FileEntry> entries = m_model.entries();
    sortEntries(entries);
    m_model.setEntries(std::move(entries));
    emit sortChanged();
}

void FileManagerService::setSortDescending(bool descending)
{
    if (m_sortDescending == descending)
        return;
    m_sortDescending = descending;
    if (m_settings)
        m_settings->setFileManagerSortDescending(m_sortDescending);
    QVector<FileEntry> entries = m_model.entries();
    sortEntries(entries);
    m_model.setEntries(std::move(entries));
    emit sortChanged();
}

QString FileManagerService::searchQuery() const
{
    return m_model.filter();
}

void FileManagerService::setSearchQuery(const QString &query)
{
    if (m_model.filter() == query.trimmed())
        return;
    m_model.setFilter(query);
    emit searchQueryChanged();
}

void FileManagerService::setPreviewVisible(bool visible)
{
    if (m_previewVisible == visible)
        return;
    m_previewVisible = visible;
    if (m_settings)
        m_settings->setFileManagerPreviewVisible(visible);
    emit previewVisibleChanged();
    updatePreview();
}

void FileManagerService::updatePreview()
{
    QVariantMap next;
    if (m_previewVisible) {
        const QStringList selected = selectedPaths();
        if (selected.size() == 1) {
            const QString target = selected.first();
            const FileEntry *entry = nullptr;
            for (const FileEntry &candidate : m_model.entries()) {
                if (candidate.path.compare(target, Qt::CaseInsensitive) == 0) {
                    entry = &candidate;
                    break;
                }
            }
            if (entry && entry->deletedAt > 0) {
                // Recycle-bin items no longer exist at their original path:
                // show stored metadata instead of touching the filesystem.
                next.insert(QStringLiteral("path"), entry->path);
                next.insert(QStringLiteral("name"), entry->name);
                next.insert(QStringLiteral("url"), QString());
                next.insert(QStringLiteral("kind"), QStringLiteral("other"));
                next.insert(QStringLiteral("ok"), true);
                next.insert(QStringLiteral("width"), 0);
                next.insert(QStringLiteral("height"), 0);
                next.insert(QStringLiteral("frames"), 1);
                next.insert(QStringLiteral("format"), QString());
                next.insert(QStringLiteral("sizeText"), FileListModel::formatSize(entry->size));
                next.insert(QStringLiteral("modifiedText"),
                            FileListModel::formatModified(entry->modified));
                next.insert(QStringLiteral("typeName"), entry->typeName);
                next.insert(QStringLiteral("iconKind"), entry->iconKind);
                next.insert(QStringLiteral("text"), QString());
                next.insert(QStringLiteral("error"), QString());
            } else {
                next = buildFilePreview(target);
                if (entry) {
                    if (!entry->typeName.isEmpty())
                        next.insert(QStringLiteral("typeName"), entry->typeName);
                    if (!entry->iconKind.isEmpty())
                        next.insert(QStringLiteral("iconKind"), entry->iconKind);
                    if (next.value(QStringLiteral("name")).toString().isEmpty())
                        next.insert(QStringLiteral("name"), entry->name);
                }
            }
        } else if (selected.size() > 1) {
            next.insert(QStringLiteral("multi"), true);
            next.insert(QStringLiteral("count"), selected.size());
        }
    }
    if (next == m_preview)
        return;
    m_preview = next;
    emit previewChanged();
}

void FileManagerService::moveQuickAccess(int from, int to)
{
    if (!m_settings)
        return;
    if (from == to || from < 0 || to < 0 || from >= m_quickAccess.size()
        || to >= m_quickAccess.size())
        return;
    const QString fromPath = m_quickAccess.at(from).toMap().value(QStringLiteral("path")).toString();
    const QString toPath = m_quickAccess.at(to).toMap().value(QStringLiteral("path")).toString();
    QStringList list = m_settings->fileManagerQuickAccess();
    int rawFrom = -1;
    int rawTo = -1;
    for (int i = 0; i < list.size(); ++i) {
        const QString normalized = normalizeInputPath(list.at(i));
        if (rawFrom < 0 && normalized.compare(fromPath, Qt::CaseInsensitive) == 0)
            rawFrom = i;
        if (rawTo < 0 && normalized.compare(toPath, Qt::CaseInsensitive) == 0)
            rawTo = i;
    }
    if (rawFrom < 0 || rawTo < 0)
        return;
    list.move(rawFrom, rawTo);
    m_settings->setFileManagerQuickAccess(list);
    rebuildQuickAccess();
    rebuildSidebar();
    emit locationsChanged();
}

QVariantList FileManagerService::contextMenuItems(const QString &path, bool backdrop)
{
    QVariantList items;
    QVariantList more;

    auto makeItem = [](const QString &id, const QString &label, const QString &shortcut,
                       bool enabled, const QVariantList &submenu, bool checked) {
        QVariantMap map;
        map.insert(QStringLiteral("id"), id);
        map.insert(QStringLiteral("label"), label);
        map.insert(QStringLiteral("shortcut"), shortcut);
        map.insert(QStringLiteral("enabled"), enabled);
        map.insert(QStringLiteral("separator"), false);
        map.insert(QStringLiteral("submenu"), submenu);
        map.insert(QStringLiteral("checked"), checked);
        return map;
    };
    auto add = [&items, &makeItem](const QString &id, const QString &label,
                                   const QString &shortcut = QString(), bool enabled = true,
                                   const QVariantList &submenu = QVariantList(),
                                   bool checked = false) {
        items.append(makeItem(id, label, shortcut, enabled, submenu, checked));
    };
    auto addMore = [&more, &makeItem](const QString &id, const QString &label,
                                      const QString &shortcut = QString(), bool enabled = true,
                                      const QVariantList &submenu = QVariantList(),
                                      bool checked = false) {
        more.append(makeItem(id, label, shortcut, enabled, submenu, checked));
    };
    auto addMoreContainer = [&add, &more]() {
        add(QStringLiteral("moreOptions"), QStringLiteral("显示更多选项"), QString(), true, more);
    };

    if (backdrop) {
        if (recycleView()) {
            add(QStringLiteral("emptyRecycle"), QStringLiteral("清空回收站…"));
            add(QStringLiteral("refresh"), QStringLiteral("刷新"), QStringLiteral("F5"));
            addMoreContainer();
            return items;
        }
        add(QStringLiteral("newFolder"), QStringLiteral("新建目录"), QStringLiteral("Ctrl+Shift+N"));
        add(QStringLiteral("refresh"), QStringLiteral("刷新"), QStringLiteral("F5"));
        addMore(QStringLiteral("openInExplorer"), QStringLiteral("用资源管理器打开"));
        addMoreContainer();
        return items;
    }

    if (recycleView() || isRecyclePath(path)) {
        add(QStringLiteral("open"), QStringLiteral("打开"));
        add(QStringLiteral("restore"), QStringLiteral("还原"));
        add(QStringLiteral("deletePermanent"), QStringLiteral("永久删除"));
        add(QStringLiteral("refresh"), QStringLiteral("刷新"), QStringLiteral("F5"));
        addMoreContainer();
        return items;
    }

    const QFileInfo info(path);
    const DWORD fileAttrs = pathAttributes(path);
    const bool exists = fileAttrs != INVALID_FILE_ATTRIBUTES;
    if (!exists) {
        add(QStringLiteral("refresh"), QStringLiteral("刷新"), QStringLiteral("F5"));
        return items;
    }
    const bool isDir = attributeIsDir(fileAttrs);
    const QString ext = info.suffix().toLower();
    const bool isExe = !isDir && ext == QStringLiteral("exe");
    const bool isLnk = !isDir && ext == QStringLiteral("lnk");

    add(QStringLiteral("open"), QStringLiteral("打开"));
    if (!isDir)
        add(QStringLiteral("openWith"), QStringLiteral("打开方式…"));
    add(QStringLiteral("rename"), QStringLiteral("重命名"), QStringLiteral("F2"));
    if (!isDir && supportsDynWallpaper(ext))
        add(QStringLiteral("dyn"), QStringLiteral("动态壁纸…"));
    if (isExe || isLnk)
        add(QStringLiteral("openLocation"), QStringLiteral("打开文件所在的位置"));
    add(QStringLiteral("copyPath"), QStringLiteral("复制文件地址"), QStringLiteral("Ctrl+Shift+C"));
    {
        const QStringList selected = selectedPaths();
        const QStringList targets = (!path.isEmpty() && selected.contains(path) && selected.size() > 1)
            ? selected
            : QStringList{path};
        if (!winRarExecutable().isEmpty() && !targets.isEmpty()) {
            QVariantList winrarSub;
            const QString rarName = QFileInfo(defaultArchiveName(targets, QStringLiteral("rar"))).fileName();
            const QString zipName = QFileInfo(defaultArchiveName(targets, QStringLiteral("zip"))).fileName();
            winrarSub.append(makeItem(QStringLiteral("winrarRar"),
                                      QStringLiteral("添加到 \"%1\"").arg(rarName),
                                      QString(), true, QVariantList(), false));
            winrarSub.append(makeItem(QStringLiteral("winrarZip"),
                                      QStringLiteral("添加到 \"%1\"").arg(zipName),
                                      QString(), true, QVariantList(), false));
            add(QStringLiteral("winrarCompress"), QStringLiteral("WinRAR 压缩"), QString(), true,
                winrarSub);
        }
    }

    if (isExe || isLnk)
        addMore(QStringLiteral("runAsAdmin"), QStringLiteral("保持管理员方式运行"), QString(), true,
                QVariantList(), isAdminRun(path));
    addMore(QStringLiteral("pinStart"), QStringLiteral("置顶到启动页"));
    addMore(QStringLiteral("pinTaskbar"), QStringLiteral("固定到任务栏"));
    if (isExe || isLnk)
        addMore(QStringLiteral("lockApp"), QStringLiteral("设置应用锁"));
    if (isDir) {
        addMore(QStringLiteral("pinQuick"),
                isQuickAccessPinned(path) ? QStringLiteral("取消固定快速访问")
                                          : QStringLiteral("固定到快速访问"));
    }
    addMore(QStringLiteral("changeIcon"), QStringLiteral("更改图标"));
    if (!customIconFor(path).isEmpty())
        addMore(QStringLiteral("resetIcon"), QStringLiteral("恢复默认图标"));
    addMore(QStringLiteral("hideFile"), QStringLiteral("隐藏文件"), QString(), true, QVariantList(),
            (fileAttrs & FILE_ATTRIBUTE_HIDDEN) != 0);
    addMore(QStringLiteral("openInExplorer"), QStringLiteral("在资源管理器中显示"));
    addMoreContainer();
    return items;
}

void FileManagerService::runAsAdmin(const QString &path)
{
    if (path.isEmpty())
        return;
    const std::wstring wpath = QDir::toNativeSeparators(path).toStdWString();
    const bool ok = winraise::launchAndRaise([&](DWORD *) {
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_INVOKEIDLIST;
        sei.lpVerb = L"runas";
        sei.lpFile = wpath.c_str();
        sei.nShow = SW_SHOWNORMAL;
        return ShellExecuteExW(&sei) != FALSE;
    });
    if (!ok)
        setError(QStringLiteral("无法以管理员身份运行：") + QFileInfo(path).fileName());
}

void FileManagerService::openItem(const QString &path, const QString &name)
{
    if (path.isEmpty())
        return;
    const QString suffix = QFileInfo(path).suffix();
    if (suffix.compare(QStringLiteral("lnk"), Qt::CaseInsensitive) == 0
        || suffix.compare(QStringLiteral("url"), Qt::CaseInsensitive) == 0) {
        const QString resolved = winutil::resolveShortcutTarget(path);
        if (!resolved.isEmpty()) {
            const DWORD targetAttrs = pathAttributes(resolved);
            if (attributeIsDir(targetAttrs)) {
                navigate(resolved);
                return;
            }
        }
    }
    const bool admin = isAdminRun(path);
    const std::wstring wpath = path.toStdWString();
    const bool ok = winraise::launchAndRaise([&](DWORD *pid) {
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_INVOKEIDLIST | SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
        sei.nShow = SW_SHOWNORMAL;
        sei.lpVerb = admin ? L"runas" : L"open";
        sei.lpFile = wpath.c_str();
        if (!ShellExecuteExW(&sei))
            return false;
        if (sei.hProcess) {
            if (pid)
                *pid = GetProcessId(sei.hProcess);
            CloseHandle(sei.hProcess);
        }
        return true;
    });
    if (!ok) {
        setError((admin ? QStringLiteral("无法以管理员身份运行：")
                        : QStringLiteral("无法打开："))
                 + (name.isEmpty() ? QFileInfo(path).fileName() : name));
    }
}

QString FileManagerService::customIconFor(const QString &path) const
{
    if (!m_settings || path.isEmpty())
        return {};
    const QString normalized = normalizeInputPath(path);
    if (normalized.isEmpty())
        return {};
    for (const QString &raw : m_settings->fileManagerCustomIcons()) {
        const int tab = raw.indexOf(QLatin1Char('\t'));
        if (tab <= 0)
            continue;
        if (normalizeInputPath(raw.left(tab)).compare(normalized, Qt::CaseInsensitive) == 0)
            return raw.mid(tab + 1);
    }
    return {};
}

void FileManagerService::setCustomIcon(const QString &path, const QString &kind)
{
    if (!m_settings || path.isEmpty())
        return;
    const QString normalized = normalizeInputPath(path);
    if (normalized.isEmpty())
        return;
    static const QStringList allowed = {
        QStringLiteral("folder"), QStringLiteral("file"), QStringLiteral("doc"),
        QStringLiteral("text"), QStringLiteral("image"), QStringLiteral("video"),
        QStringLiteral("audio"), QStringLiteral("archive"), QStringLiteral("code"),
        QStringLiteral("pdf"), QStringLiteral("exe"), QStringLiteral("lnk"),
    };
    QString chosen;
    const QString trimmed = kind.trimmed();
    if (allowed.contains(trimmed)) {
        chosen = trimmed;
    } else if (!trimmed.isEmpty()
               && QFileInfo(trimmed).suffix().compare(QStringLiteral("ico"), Qt::CaseInsensitive) == 0
               && QFileInfo::exists(trimmed)) {
        chosen = QDir::toNativeSeparators(QFileInfo(trimmed).absoluteFilePath());
    }

    QStringList out;
    for (const QString &raw : m_settings->fileManagerCustomIcons()) {
        const int tab = raw.indexOf(QLatin1Char('\t'));
        if (tab <= 0)
            continue;
        if (normalizeInputPath(raw.left(tab)).compare(normalized, Qt::CaseInsensitive) == 0)
            continue;
        out.append(raw);
    }
    if (!chosen.isEmpty())
        out.append(normalized + QLatin1Char('\t') + chosen);
    m_settings->setFileManagerCustomIcons(out);

    // Apply immediately without waiting for the async rescan.
    const bool chosenIsFile =
        !chosen.isEmpty() && chosen.endsWith(QStringLiteral(".ico"), Qt::CaseInsensitive);
    QVector<FileEntry> entries = m_model.entries();
    bool changed = false;
    for (FileEntry &e : entries) {
        if (e.path.compare(normalized, Qt::CaseInsensitive) != 0)
            continue;
        QString nextKind = e.iconKind;
        QString nextFile;
        if (chosenIsFile) {
            nextFile = chosen;
            nextKind = FileIconTheme::kindFor(e.name, e.isDir, e.extension,
                                              e.extension == QStringLiteral("lnk"));
        } else if (!chosen.isEmpty()) {
            nextKind = chosen;
        } else {
            nextKind = FileIconTheme::kindFor(e.name, e.isDir, e.extension,
                                              e.extension == QStringLiteral("lnk"));
            if (thumbnailEligible(e) && qtCanDecodeImageExt(entryExtensionForThumb(e)))
                nextFile = e.path;
        }
        e.customIcon = !chosen.isEmpty();
        e.iconKey.clear();
        if (e.iconKind != nextKind || e.iconFile != nextFile) {
            e.iconKind = nextKind;
            e.iconFile = nextFile;
            changed = true;
        }
    }
    applyShellFileIcons(m_icons, entries);
    if (changed) {
        sortEntries(entries);
        m_model.setEntries(std::move(entries));
    }
}

void FileManagerService::chooseCustomIcon(const QString &path)
{
    if (path.isEmpty() || recycleView() || isRecyclePath(path) || isShellPath(path))
        return;
    const QString startDir = QFileInfo(path).absolutePath();
    emit pickerRequested(QStringLiteral("pickIcon"), QString(), startDir,
                         QStringLiteral("file.icon"), path);
}

void FileManagerService::applyCustomIcons(QVector<FileEntry> &entries)
{
    applyCustomIconsToEntries(m_settings, entries);
    applyShellFileIcons(m_icons, entries);
    applyVideoThumbnails(entries);
}

bool FileManagerService::runAsAdminOnce(const QString &path)
{
    if (path.isEmpty() || recycleView() || isRecyclePath(path) || isShellPath(path))
        return false;
    const DWORD attrs = pathAttributes(path);
    if (attrs == INVALID_FILE_ATTRIBUTES || attributeIsDir(attrs))
        return false;
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext != QStringLiteral("exe") && ext != QStringLiteral("lnk"))
        return false;
    runAsAdmin(path);
    return true;
}

bool FileManagerService::isAdminRun(const QString &path) const
{
    if (!m_settings || path.isEmpty())
        return false;
    const QString normalized = normalizeInputPath(path);
    if (normalized.isEmpty())
        return false;
    for (const QString &p : m_settings->fileManagerAdminRun()) {
        if (normalizeInputPath(p).compare(normalized, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

void FileManagerService::toggleAdminRun(const QString &path)
{
    if (!m_settings || path.isEmpty())
        return;
    const QString normalized = normalizeInputPath(path);
    if (normalized.isEmpty())
        return;
    QStringList out;
    bool removed = false;
    for (const QString &p : m_settings->fileManagerAdminRun()) {
        if (normalizeInputPath(p).compare(normalized, Qt::CaseInsensitive) == 0) {
            removed = true;
            continue;
        }
        out.append(p);
    }
    if (!removed)
        out.append(normalized);
    m_settings->setFileManagerAdminRun(out);
}

void FileManagerService::toggleHidden(const QString &path)
{
    if (path.isEmpty() || recycleView() || isRecyclePath(path) || isShellPath(path))
        return;
    const DWORD attrs = pathAttributes(path);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        setError(QStringLiteral("找不到该项目：") + path);
        return;
    }
    const DWORD next = (attrs & FILE_ATTRIBUTE_HIDDEN) != 0
        ? (attrs & ~DWORD(FILE_ATTRIBUTE_HIDDEN))
        : (attrs | FILE_ATTRIBUTE_HIDDEN);
    const std::wstring wpath = QDir::toNativeSeparators(path).toStdWString();
    if (!SetFileAttributesW(wpath.c_str(), next)) {
        setError(QStringLiteral("无法修改隐藏属性：") + QFileInfo(path).fileName());
        return;
    }
    refresh();
}

void FileManagerService::createNewFolder()
{
    if (m_path.isEmpty() || recycleView() || isShellPath(m_path))
        return;
    emit newFolderRequested(m_path, QString());
}

void FileManagerService::invokeContextMenu(const QString &action, const QString &path)
{
    if (action == QStringLiteral("open")) {
        if (path.isEmpty())
            return;
        if (attributeIsDir(pathAttributes(path)) && !recycleView()) {
            navigate(path);
            return;
        }
        openItem(path, QFileInfo(path).fileName());
    } else if (action == QStringLiteral("openWith")) {
        QStringList targets;
        const QStringList selected = selectedPaths();
        auto eligible = [](const QString &p) {
            const DWORD attrs = pathAttributes(p);
            return attrs != INVALID_FILE_ATTRIBUTES && !attributeIsDir(attrs);
        };
        if (selected.contains(path) && selected.size() > 1) {
            for (const QString &p : selected) {
                if (eligible(p))
                    targets.append(p);
            }
        } else if (eligible(path)) {
            targets.append(path);
        }
        if (targets.isEmpty())
            return;
        QString startDir = QStringLiteral("C:\\Windows\\System32");
        const QString last = m_settings ? m_settings->fileManagerLastPickerDir() : QString();
        if (!last.isEmpty() && QDir(last).exists())
            startDir = last;
        QJsonArray arr;
        for (const QString &p : targets)
            arr.append(p);
        emit pickerRequested(QStringLiteral("openExecutable"), QString(), startDir,
                             QStringLiteral("file.openWith"),
                             QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
    } else if (action == QStringLiteral("runAsAdmin")) {
        toggleAdminRun(path);
    } else if (action == QStringLiteral("runAsAdminOnce")) {
        runAsAdminOnce(path);
    } else if (action == QStringLiteral("hideFile")) {
        toggleHidden(path);
    } else if (action == QStringLiteral("changeIcon")) {
        chooseCustomIcon(path);
    } else if (action == QStringLiteral("resetIcon")) {
        setCustomIcon(path, QString());
    } else if (action == QStringLiteral("pinStart")) {
        emit pinRequested(path, QStringLiteral("start"));
    } else if (action == QStringLiteral("pinTaskbar")) {
        emit pinRequested(path, QStringLiteral("taskbar"));
    } else if (action == QStringLiteral("lockApp")) {
        if (!path.isEmpty())
            emit lockAppRequested(path);
    } else if (action == QStringLiteral("pinQuick")) {
        toggleQuickAccessPin(path);
    } else if (action == QStringLiteral("openLocation")) {
        if (path.isEmpty())
            return;
        QString target = QDir::toNativeSeparators(path);
        const QFileInfo sourceInfo(target);
        if (sourceInfo.suffix().compare(QStringLiteral("lnk"), Qt::CaseInsensitive) == 0
            || sourceInfo.suffix().compare(QStringLiteral("url"), Qt::CaseInsensitive) == 0) {
            // Explorer semantics: a shortcut's "打开文件所在的位置" opens the
            // folder containing the shortcut's TARGET, not the .lnk itself.
            const QString resolved = winutil::resolveShortcutTarget(target);
            if (!resolved.isEmpty())
                target = QDir::toNativeSeparators(resolved);
        }
        const DWORD attrs = pathAttributes(target);
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            setError(QStringLiteral("找不到该项目：") + path);
            return;
        }
        // "打开文件所在的位置": jump to the parent folder and select + reveal
        // the target (both files and folders).
        const QFileInfo info(target);
        const QString name = info.fileName();
        const QString parent = normalizeInputPath(info.absolutePath());
        if (name.isEmpty() || parent.isEmpty()
            || parent.compare(normalizeInputPath(target), Qt::CaseInsensitive) == 0) {
            if (attributeIsDir(attrs))
                navigate(target);
            return;
        }
        if (parent == m_path)
            loadDirectory(parent, HistoryMode::Refresh, {name});
        else
            loadDirectory(parent, HistoryMode::NewEntry, {name});
    } else if (action == QStringLiteral("winrarRar") || action == QStringLiteral("winrarZip")) {
        QStringList targets;
        const QStringList selected = selectedPaths();
        if (!path.isEmpty() && selected.contains(path) && selected.size() > 1)
            targets = selected;
        else if (!path.isEmpty())
            targets.append(path);
        if (targets.isEmpty())
            return;
        QString err;
        const QString ext = action == QStringLiteral("winrarZip") ? QStringLiteral("zip")
                                                                  : QStringLiteral("rar");
        if (!winRarCompress(targets, ext, &err))
            setError(err.isEmpty() ? QStringLiteral("无法运行 WinRAR") : err);
    } else if (action == QStringLiteral("copyPath")) {
        copyPath(path);
    } else if (action == QStringLiteral("newFolder")) {
        createNewFolder();
    } else if (action == QStringLiteral("refresh")) {
        refresh();
    } else if (action == QStringLiteral("restore")) {
        restoreSelection();
    } else if (action == QStringLiteral("deletePermanent")) {
        deleteSelection(true);
    } else if (action == QStringLiteral("emptyRecycle")) {
        emit transferRequested(QStringLiteral("emptyRecycle"), QStringList(), QString(), false,
                               QStringList(), false);
    } else if (action == QStringLiteral("openInExplorer")) {
        openInExplorer(path.isEmpty() ? m_path : path);
    }
}

void FileManagerService::resolveShellMenuContext(const QString &path, bool backdrop,
                                                 QString *folder, QStringList *paths) const
{
    folder->clear();
    paths->clear();
    if (backdrop) {
        *folder = m_path;
        return;
    }
    const QStringList selected = selectedPaths();
    if (!path.isEmpty() && selected.contains(path) && selected.size() > 1)
        *paths = selected;
    else if (!path.isEmpty())
        paths->append(path);
    if (paths->isEmpty())
        return;
    if (isRecyclePath(m_path) || isRecyclePath(paths->first()))
        *folder = QStringLiteral("shell:RecycleBinFolder");
    else
        *folder = QFileInfo(paths->first()).absolutePath();
}

bool FileManagerService::isPathSelected(const QString &path) const
{
    return !path.isEmpty() && m_model.selectedPaths().contains(path);
}

int FileManagerService::requestShellContextItems(const QString &path, bool backdrop)
{
    if (!m_contextMenu)
        return 0;
    QString folder;
    QStringList paths;
    resolveShellMenuContext(path, backdrop, &folder, &paths);
    if (!backdrop && paths.isEmpty())
        return 0;
    if (folder.isEmpty() || (backdrop && isShellPath(folder) && !isRecyclePath(folder)))
        return 0;
    const int requestId = ++m_shellMenuRequestId;
    m_contextMenu->enumerateAsync(requestId, folder, paths, backdrop, 3000);
    return requestId;
}

void FileManagerService::invokeShellContext(const QString &itemId, const QString &path,
                                            bool backdrop)
{
    if (!m_contextMenu)
        return;
    QString folder;
    QStringList paths;
    resolveShellMenuContext(path, backdrop, &folder, &paths);
    if (!backdrop && paths.isEmpty())
        return;
    if (folder.isEmpty() || (backdrop && isShellPath(folder) && !isRecyclePath(folder)))
        return;
    if (itemId == QStringLiteral("shellMore")) {
        m_contextMenu->popupNative(folder, paths, backdrop);
        return;
    }
    if (!itemId.startsWith(QStringLiteral("shell:")))
        return;
    const QString rawId = itemId.mid(6);
    if (rawId.isEmpty())
        return;
    m_contextMenu->invokeCommand(folder, paths, backdrop, rawId);
}

bool FileManagerService::isQuickAccessPinned(const QString &path) const
{
    if (!m_settings)
        return false;
    const QString normalized = normalizeInputPath(path);
    if (normalized.isEmpty())
        return false;
    for (const QString &p : m_settings->fileManagerQuickAccess()) {
        if (normalizeInputPath(p).compare(normalized, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

void FileManagerService::toggleQuickAccessPin(const QString &path)
{
    if (!m_settings)
        return;
    const QString normalized = normalizeInputPath(path);
    if (normalized.isEmpty() || isShellPath(normalized) || !QFileInfo(normalized).isDir())
        return;
    QStringList list = m_settings->fileManagerQuickAccess();
    bool removed = false;
    for (int i = list.size() - 1; i >= 0; --i) {
        if (normalizeInputPath(list.at(i)).compare(normalized, Qt::CaseInsensitive) == 0) {
            list.removeAt(i);
            removed = true;
        }
    }
    if (!removed)
        list.append(normalized);
    m_settings->setFileManagerQuickAccess(list);
    rebuildQuickAccess();
    rebuildSidebar();
    emit locationsChanged();
}

void FileManagerService::removeFrequent(const QString &path)
{
    if (!m_settings || path.isEmpty())
        return;
    const QString target = normalizeInputPath(path);
    if (target.isEmpty())
        return;
    const QStringList before = m_settings->fileManagerFrequent();
    QStringList kept;
    for (const QString &entry : before) {
        const int tab = entry.indexOf(QLatin1Char('\t'));
        if (tab <= 0) {
            kept.append(entry);
            continue;
        }
        const QString p = normalizeInputPath(entry.mid(tab + 1));
        if (p.compare(target, Qt::CaseInsensitive) == 0)
            continue;
        kept.append(entry);
    }
    if (kept.size() == before.size())
        return;
    m_settings->setFileManagerFrequent(kept);
    rebuildFrequent();
    rebuildSidebar();
    emit locationsChanged();
}

QVariantList FileManagerService::buildUndoPlan(const QVariantMap &entry)
{
    QVariantList ops;
    auto addOp = [&ops](const QString &kind, const QStringList &sources, const QString &destDir,
                        const QString &newName, bool permanent) {
        QVariantMap m;
        m.insert(QStringLiteral("kind"), kind);
        m.insert(QStringLiteral("sources"), sources);
        m.insert(QStringLiteral("destDir"), destDir);
        m.insert(QStringLiteral("newName"), newName);
        m.insert(QStringLiteral("permanent"), permanent);
        ops.append(m);
    };
    const QString kind = entry.value(QStringLiteral("kind")).toString();
    const QStringList sources = entry.value(QStringLiteral("sources")).toStringList();
    const QStringList produced = entry.value(QStringLiteral("producedPaths")).toStringList();
    if (kind == QStringLiteral("rename")) {
        if (!produced.isEmpty() && !sources.isEmpty())
            addOp(QStringLiteral("rename"), {produced.first()}, QString(),
                  QFileInfo(sources.first()).fileName(), false);
    } else if (kind == QStringLiteral("newFolder") || kind == QStringLiteral("copy")
               || kind == QStringLiteral("restore")) {
        if (!produced.isEmpty())
            addOp(QStringLiteral("delete"), produced, QString(), QString(), false);
    } else if (kind == QStringLiteral("move")) {
        // Group by original parent directory: moving back is one move op per dir.
        QList<QPair<QString, QStringList>> groups;
        const int n = qMin(sources.size(), produced.size());
        for (int i = 0; i < n; ++i) {
            const QString parent =
                QDir::toNativeSeparators(QFileInfo(sources.at(i)).absolutePath());
            int found = -1;
            for (int g = 0; g < groups.size(); ++g) {
                if (groups.at(g).first.compare(parent, Qt::CaseInsensitive) == 0) {
                    found = g;
                    break;
                }
            }
            if (found >= 0)
                groups[found].second.append(produced.at(i));
            else
                groups.append({parent, QStringList{produced.at(i)}});
        }
        for (const auto &group : groups)
            addOp(QStringLiteral("move"), group.second, group.first, QString(), false);
    }
    return ops;
}

void FileManagerService::recordUndoFromTask(const QString &kind, const QStringList &sources,
                                            const QString &destDir, const QString &newName,
                                            bool permanent, const QStringList &producedNames,
                                            const QStringList &producedPaths)
{
    Q_UNUSED(producedNames);
    if (kind != QStringLiteral("rename") && kind != QStringLiteral("newFolder")
        && kind != QStringLiteral("copy") && kind != QStringLiteral("move")
        && kind != QStringLiteral("delete") && kind != QStringLiteral("restore"))
        return;
    if (kind == QStringLiteral("delete")) {
        // Permanent deletes cannot be undone.
        if (permanent || sources.isEmpty())
            return;
    } else if (producedPaths.isEmpty()) {
        return;
    }
    QVariantMap entry;
    entry.insert(QStringLiteral("kind"), kind);
    entry.insert(QStringLiteral("sources"), sources);
    entry.insert(QStringLiteral("destDir"), destDir);
    entry.insert(QStringLiteral("newName"), newName);
    entry.insert(QStringLiteral("permanent"), permanent);
    entry.insert(QStringLiteral("producedPaths"), producedPaths);
    m_undoStack.append(entry);
    while (m_undoStack.size() > 30)
        m_undoStack.removeFirst();
    emit undoChanged();
}

bool FileManagerService::undoLastAction()
{
    if (m_undoStack.isEmpty())
        return false;
    const QVariantMap entry = m_undoStack.takeLast();
    emit undoChanged();
    const QString kind = entry.value(QStringLiteral("kind")).toString();
    if (kind == QStringLiteral("delete")) {
        // Deleted to the recycle bin: restore the recycle items matching the
        // original paths.
        const QStringList sources = entry.value(QStringLiteral("sources")).toStringList();
        QVector<FileEntry> recycleItems;
        QString scanError;
        recycleItems = scanDirectoryEntries(QStringLiteral("shell:RecycleBinFolder"), true,
                                            &scanError);
        QHash<QString, QStringList> byOriginal;
        QHash<QString, QStringList> byFull;
        QHash<QString, QStringList> byName;
        for (const FileEntry &e : recycleItems) {
            byName[e.name.toLower()].append(e.path);
            if (!e.originalPath.isEmpty()) {
                QString orig = normalizeInputPath(e.originalPath).toLower();
                if (!orig.isEmpty()) {
                    byOriginal[orig].append(e.path);
                    // System.Recycle.DeletedFrom reports the original directory
                    // (not the full item path); combine it with the item name.
                    QString combined = orig;
                    while (combined.endsWith(QLatin1Char('\\')))
                        combined.chop(1);
                    combined += QLatin1Char('\\') + e.name.toLower();
                    byFull[combined].append(e.path);
                }
            }
        }
        QSet<QString> used;
        QStringList recyclePaths;
        for (const QString &src : sources) {
            const QString key = normalizeInputPath(src).toLower();
            QStringList candidates = byFull.value(key);
            if (candidates.isEmpty())
                candidates = byOriginal.value(key);
            if (candidates.isEmpty())
                candidates = byName.value(QFileInfo(src).fileName().toLower());
            for (const QString &candidate : candidates) {
                if (used.contains(candidate))
                    continue;
                used.insert(candidate);
                recyclePaths.append(candidate);
                break;
            }
        }
        if (recyclePaths.isEmpty()) {
            setError(QStringLiteral("无法撤销：回收站中找不到已删除的项目"));
            return false;
        }
        emit undoActionRequested(QStringLiteral("restore"), recyclePaths, QString(), QString(),
                                 false);
        return true;
    }
    const QVariantList ops = buildUndoPlan(entry);
    if (ops.isEmpty()) {
        setError(QStringLiteral("无法撤销该操作"));
        return false;
    }
    for (const QVariant &v : ops) {
        const QVariantMap op = v.toMap();
        emit undoActionRequested(op.value(QStringLiteral("kind")).toString(),
                                 op.value(QStringLiteral("sources")).toStringList(),
                                 op.value(QStringLiteral("destDir")).toString(),
                                 op.value(QStringLiteral("newName")).toString(),
                                 op.value(QStringLiteral("permanent")).toBool());
    }
    return true;
}

void FileManagerService::copyPath(const QString &path)
{
    QString target = path;
    if (target.isEmpty())
        target = firstSelectedPath();
    if (target.isEmpty())
        return;
    QGuiApplication::clipboard()->setText(QDir::toNativeSeparators(target));
}

QString FileManagerService::firstSelectedPath() const
{
    const QSet<QString> selected = m_model.selectedPaths();
    if (selected.isEmpty())
        return {};
    return *selected.constBegin();
}

QString FileManagerService::rowPath(int row) const
{
    const FileEntry *entry = m_model.entryAt(row);
    return entry ? entry->path : QString();
}

QStringList FileManagerService::selectedPaths() const
{
    const QSet<QString> selected = m_model.selectedPaths();
    QStringList out;
    if (selected.isEmpty())
        return out;
    for (const FileEntry &entry : m_model.entries()) {
        if (selected.contains(entry.path))
            out.append(entry.path);
    }
    return out;
}

bool FileManagerService::confirmDelete() const
{
    return m_settings ? m_settings->fileManagerConfirmDelete() : true;
}

void FileManagerService::copySelection()
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty() || recycleView())
        return;
    if (writeClipboardPaths(paths, false)) {
        m_cutPaths.clear();
        m_model.setCutPaths({});
    }
}

void FileManagerService::cutSelection()
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty() || recycleView())
        return;
    // Pressing Ctrl+X again on already-cut items cancels their cut state
    // (non-idempotent toggle) and updates/clears the clipboard accordingly.
    bool allAlreadyCut = !m_cutPaths.isEmpty();
    for (const QString &p : paths) {
        if (!m_cutPaths.contains(p)) {
            allAlreadyCut = false;
            break;
        }
    }
    if (allAlreadyCut) {
        for (const QString &p : paths)
            m_cutPaths.remove(p);
        m_model.setCutPaths(m_cutPaths);
        if (m_cutPaths.isEmpty())
            clearClipboardPaths();
        else
            writeClipboardPaths(m_cutPaths.values(), true);
        return;
    }
    if (writeClipboardPaths(paths, true)) {
        m_cutPaths = QSet<QString>(paths.begin(), paths.end());
        m_model.setCutPaths(m_cutPaths);
    }
}

void FileManagerService::clearCut()
{
    if (m_cutPaths.isEmpty())
        return;
    m_cutPaths.clear();
    m_model.setCutPaths({});
}

void FileManagerService::paste()
{
    if (m_path.isEmpty() || recycleView() || isShellPath(m_path))
        return;
    QStringList paths;
    bool cut = false;
    if (!readClipboardPaths(&paths, &cut))
        return;
    QStringList names;
    names.reserve(paths.size());
    for (const QString &p : paths)
        names.append(QFileInfo(p).fileName());
    emit transferRequested(cut ? QStringLiteral("move") : QStringLiteral("copy"), paths, m_path,
                           false, names, cut);
}

void FileManagerService::deleteSelection(bool permanent)
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty())
        return;
    const bool perm = permanent || recycleView() || isShellPath(m_path);
    emit transferRequested(QStringLiteral("delete"), paths, QString(), perm, QStringList(), false);
}

bool FileManagerService::probeToFile(const QString &dir, const QString &file)
{
    const QString normalized = normalizeInputPath(dir);
    QJsonObject root;
    root.insert(QStringLiteral("input"), dir);
    root.insert(QStringLiteral("path"), normalized);

    QVector<FileEntry> entries;
    QString error;
    bool ok = false;
    const bool recycle = isRecyclePath(normalized);
    root.insert(QStringLiteral("recycleView"), recycle);
    if (normalized.isEmpty()) {
        error = QStringLiteral("路径无效");
    } else if (recycle) {
        DirScanResult result = scanDirectory(QStringLiteral("shell:RecycleBinFolder"), false);
        entries = std::move(result.entries);
        error = result.error;
        ok = error.isEmpty();
    } else if (isShellPath(normalized)) {
        error = QStringLiteral("shell 路径不在 probe 支持范围");
    } else if (!QFileInfo(normalized).isDir()) {
        error = QStringLiteral("不是文件夹");
    } else {
        DirScanResult result = scanDirectory(normalized, false);
        entries = std::move(result.entries);
        error = result.error;
        ok = error.isEmpty();
    }

    root.insert(QStringLiteral("ok"), ok);
    root.insert(QStringLiteral("error"), error);
    root.insert(QStringLiteral("count"), entries.size());
    QJsonArray array;
    for (const FileEntry &e : entries) {
        QJsonObject row;
        row.insert(QStringLiteral("name"), e.name);
        row.insert(QStringLiteral("path"), e.path);
        row.insert(QStringLiteral("isDir"), e.isDir);
        row.insert(QStringLiteral("size"), e.size);
        row.insert(QStringLiteral("sizeText"), e.isDir ? QString() : FileListModel::formatSize(e.size));
        row.insert(QStringLiteral("modified"), e.modified);
        row.insert(QStringLiteral("modifiedText"), FileListModel::formatModified(e.modified));
        row.insert(QStringLiteral("created"), e.created);
        row.insert(QStringLiteral("createdText"), FileListModel::formatModified(e.created));
        row.insert(QStringLiteral("typeName"), e.typeName);
        row.insert(QStringLiteral("iconKind"), e.iconKind);
        row.insert(QStringLiteral("hidden"), e.hidden);
        row.insert(QStringLiteral("deletedAt"), e.deletedAt);
        row.insert(QStringLiteral("deletedText"), FileListModel::formatModified(e.deletedAt));
        array.append(row);
    }
    root.insert(QStringLiteral("entries"), array);

    QFile out(file);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return ok;
}
