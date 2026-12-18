#include "core/FileManagerService.h"

#include "core/FileIconTheme.h"
#include "core/Settings.h"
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
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QMetaType>
#include <QProcess>
#include <QRunnable>
#include <QStandardPaths>
#include <QThreadPool>

#include <algorithm>
#include <string>

#ifndef FOFX_RECYCLEONDELETE
#define FOFX_RECYCLEONDELETE 0x00080000
#endif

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
        entry.extension = fileExtension(name, isDir);
        if (entry.extension.isEmpty() && !isDir)
            entry.extension = fileExtension(QFileInfo(fullPath).fileName(), false);
        if (typeName.isEmpty()) {
            if (isDir)
                typeName = QStringLiteral("文件夹");
            else if (!entry.extension.isEmpty())
                typeName = entry.extension.toUpper() + QStringLiteral(" 文件");
            else
                typeName = QStringLiteral("文件");
        }
        entry.typeName = typeName;
        entry.iconKind = FileIconTheme::kindFor(name, isDir, entry.extension,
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

struct FileOpSpec {
    QString kind; // copy | move | delete
    QStringList sources;
    QString destDir;
    bool permanent = false;
};

struct FileOpOutcome {
    QStringList failed;
    QString error;
};

FileOpOutcome performFileOp(const FileOpSpec &spec)
{
    FileOpOutcome out;
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool needUninit = SUCCEEDED(comHr);

    IFileOperation *op = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&op));
    if (FAILED(hr) || !op) {
        out.error = QStringLiteral("无法初始化文件操作");
        if (needUninit)
            CoUninitialize();
        return out;
    }

    const bool isDelete = spec.kind == QStringLiteral("delete");
    DWORD flags = FOF_NOCONFIRMMKDIR;
    if (isDelete) {
        if (spec.permanent)
            flags |= FOF_NOCONFIRMATION;
        else
            flags |= FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE | FOF_NOCONFIRMATION;
    } else {
        flags |= FOF_ALLOWUNDO;
    }
    op->SetOperationFlags(flags);

    IShellItem *dest = nullptr;
    if (!isDelete && !spec.destDir.isEmpty()) {
        const std::wstring wdest = QDir::toNativeSeparators(spec.destDir).toStdWString();
        SHCreateItemFromParsingName(wdest.c_str(), nullptr, IID_PPV_ARGS(&dest));
    }

    int queued = 0;
    for (const QString &source : spec.sources) {
        const std::wstring wsrc = QDir::toNativeSeparators(source).toStdWString();
        IShellItem *item = nullptr;
        if (FAILED(SHCreateItemFromParsingName(wsrc.c_str(), nullptr, IID_PPV_ARGS(&item))) || !item) {
            out.failed.append(source);
            continue;
        }
        HRESULT qhr = E_FAIL;
        if (isDelete)
            qhr = op->DeleteItem(item, nullptr);
        else if (spec.kind == QStringLiteral("move") && dest)
            qhr = op->MoveItem(item, dest, nullptr, nullptr);
        else if (dest)
            qhr = op->CopyItem(item, dest, nullptr, nullptr);
        item->Release();
        if (SUCCEEDED(qhr))
            ++queued;
        else
            out.failed.append(source);
    }

    if (queued > 0) {
        hr = op->PerformOperations();
        BOOL aborted = FALSE;
        op->GetAnyOperationsAborted(&aborted);
        if (FAILED(hr) && out.error.isEmpty())
            out.error = QStringLiteral("文件操作失败（0x%1）")
                            .arg(quint32(hr), 8, 16, QLatin1Char('0'));
    }
    if (dest)
        dest->Release();
    op->Release();
    if (needUninit)
        CoUninitialize();

    // Verify which sources were not moved/deleted/copied.
    for (const QString &source : spec.sources) {
        if (out.failed.contains(source))
            continue;
        const QFileInfo srcInfo(source);
        bool failed = false;
        if (isDelete) {
            failed = srcInfo.exists();
        } else {
            const QString base = srcInfo.fileName();
            const QString dst = QDir(spec.destDir).filePath(base);
            if (spec.kind == QStringLiteral("move"))
                failed = srcInfo.exists() && !QFileInfo::exists(dst);
            else
                failed = !QFileInfo::exists(dst) && srcInfo.exists();
        }
        if (failed)
            out.failed.append(source);
    }
    return out;
}

class FileOpTask : public QRunnable
{
public:
    FileOpTask(FileManagerService *service, int opId, FileOpSpec spec)
        : m_service(service)
        , m_opId(opId)
        , m_spec(std::move(spec))
    {
    }

    void run() override
    {
        FileOpOutcome outcome = performFileOp(m_spec);
        FileManagerService *svc = m_service;
        if (!svc)
            return;
        QMetaObject::invokeMethod(
            svc,
            [svc, id = m_opId, failed = std::move(outcome.failed), error = std::move(outcome.error)]() {
                svc->applyFileOpResult(id, failed, error);
            },
            Qt::QueuedConnection);
    }

private:
    FileManagerService *m_service = nullptr;
    int m_opId = 0;
    FileOpSpec m_spec;
};

} // namespace

FileManagerService::FileManagerService(IconStore *icons, Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    Q_UNUSED(icons);
    m_pool.setMaxThreadCount(2);

    if (m_settings) {
        m_sortKey = m_settings->fileManagerSortKey();
        m_sortDescending = m_settings->fileManagerSortDescending();
    }

    connect(&m_model, &FileListModel::selectionChanged, this, [this]() {
        emit selectionChanged();
        emit statusChanged();
    });
    connect(&m_model, &FileListModel::countChanged, this, &FileManagerService::statusChanged);

    // Seed the default quick-access folders once (Windows Quick Access defaults).
    if (m_settings && !m_settings->hasFileManagerQuickAccess()) {
        QStringList defaults;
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
        m_settings->setFileManagerQuickAccess(defaults);
    }

    buildLocations();
}

FileManagerService::~FileManagerService()
{
    m_requestId.fetch_add(1);
    m_opId.fetch_add(1);
    m_pool.waitForDone();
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
    QString text = QStringLiteral("%1 项").arg(m_model.count());
    if (m_model.selectedCount() > 0)
        text += QStringLiteral(" · 已选 %1 项").arg(m_model.selectedCount());
    return text;
}

void FileManagerService::setError(const QString &error)
{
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
        m_model.clear();
        m_lastSelectedRow = -1;
        m_countVisit = !isRecyclePath(target) && !isShellPath(target);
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

void FileManagerService::back()
{
    if (m_back.isEmpty())
        return;
    const QString target = m_back.takeLast();
    loadDirectory(target, HistoryMode::Back);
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
    loadDirectory(normalized, HistoryMode::NewEntry);
}

void FileManagerService::refresh()
{
    if (m_path.isEmpty())
        return;
    loadDirectory(m_path, HistoryMode::Refresh);
}

void FileManagerService::applyScanResult(int requestId, const QString &path,
                                         QVector<FileEntry> entries,
                                         const QString &error, const QStringList &selectNames)
{
    if (requestId != m_requestId.load() || path != m_path)
        return;

    if (!error.isEmpty()) {
        m_model.clear();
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
        const QVector<FileEntry> &rows = m_model.entries();
        for (int r = 0; r < rows.size(); ++r) {
            if (selected.contains(rows.at(r).path)) {
                revealRow = r;
                break;
            }
        }
    }
    setLoading(false);
    if (m_countVisit) {
        m_countVisit = false;
        recordVisit(path);
    }
    if (revealRow >= 0)
        emit revealRequested(revealRow);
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

void FileManagerService::clearSelection()
{
    m_model.clearSelection();
}

void FileManagerService::selectAll()
{
    m_model.selectAll();
}

void FileManagerService::openInExplorer(const QString &target)
{
    if (isShellPath(target)) {
        const std::wstring params = target.toStdWString();
        ShellExecuteW(nullptr, L"open", L"explorer.exe", params.c_str(), nullptr, SW_SHOWNORMAL);
        return;
    }
    const QString normalized = normalizeInputPath(target);
    if (normalized.isEmpty())
        return;
    if (attributeIsDir(pathAttributes(normalized))) {
        const std::wstring params = QStringLiteral("\"%1\"").arg(normalized).toStdWString();
        ShellExecuteW(nullptr, L"open", L"explorer.exe", params.c_str(), nullptr, SW_SHOWNORMAL);
    } else {
        const std::wstring params = QStringLiteral("/select,\"%1\"").arg(normalized).toStdWString();
        ShellExecuteW(nullptr, L"open", L"explorer.exe", params.c_str(), nullptr, SW_SHOWNORMAL);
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
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    const QString key = m_sortKey;
    const bool desc = m_sortDescending;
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
    const QString unlockLabel = QStringLiteral("Unlock");

    auto makeSubItem = [](const QString &id, const QString &label) {
        QVariantMap map;
        map.insert(QStringLiteral("id"), id);
        map.insert(QStringLiteral("label"), label);
        map.insert(QStringLiteral("shortcut"), QString());
        map.insert(QStringLiteral("enabled"), true);
        map.insert(QStringLiteral("separator"), false);
        map.insert(QStringLiteral("submenu"), QVariantList());
        return map;
    };
    auto unlockSubmenu = [&makeSubItem]() {
        QVariantList sub;
        sub.append(makeSubItem(QStringLiteral("unlockMove"), QStringLiteral("强制移动到…")));
        sub.append(makeSubItem(QStringLiteral("unlockDelete"), QStringLiteral("强制删除")));
        sub.append(makeSubItem(QStringLiteral("unlockRename"), QStringLiteral("强制重命名…")));
        return sub;
    };
    auto add = [&items](const QString &id, const QString &label,
                        const QString &shortcut = QString(), bool enabled = true,
                        const QVariantList &submenu = QVariantList(), bool checked = false) {
        QVariantMap map;
        map.insert(QStringLiteral("id"), id);
        map.insert(QStringLiteral("label"), label);
        map.insert(QStringLiteral("shortcut"), shortcut);
        map.insert(QStringLiteral("enabled"), enabled);
        map.insert(QStringLiteral("separator"), false);
        map.insert(QStringLiteral("submenu"), submenu);
        map.insert(QStringLiteral("checked"), checked);
        items.append(map);
    };
    auto addSeparator = [&items]() {
        QVariantMap map;
        map.insert(QStringLiteral("id"), QString());
        map.insert(QStringLiteral("label"), QString());
        map.insert(QStringLiteral("shortcut"), QString());
        map.insert(QStringLiteral("enabled"), false);
        map.insert(QStringLiteral("separator"), true);
        map.insert(QStringLiteral("submenu"), QVariantList());
        map.insert(QStringLiteral("checked"), false);
        items.append(map);
    };

    if (backdrop) {
        if (recycleView()) {
            add(QStringLiteral("emptyRecycle"), QStringLiteral("清空回收站…"));
            addSeparator();
            add(QStringLiteral("refresh"), QStringLiteral("刷新"), QStringLiteral("F5"));
            return items;
        }
        add(QStringLiteral("newFolder"), QStringLiteral("新建目录"), QStringLiteral("Ctrl+Shift+N"));
        add(QStringLiteral("openTerminal"), QStringLiteral("在终端中打开"));
        add(QStringLiteral("refresh"), QStringLiteral("刷新"), QStringLiteral("F5"));
        addSeparator();
        add(QStringLiteral("unlock"), unlockLabel, QString(), true, unlockSubmenu());
        add(QStringLiteral("openInExplorer"), QStringLiteral("用资源管理器打开"));
        return items;
    }

    if (recycleView() || isRecyclePath(path)) {
        add(QStringLiteral("open"), QStringLiteral("打开"));
        addSeparator();
        add(QStringLiteral("refresh"), QStringLiteral("刷新"), QStringLiteral("F5"));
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
    if (isExe || isLnk) {
        add(QStringLiteral("runAsAdmin"), QStringLiteral("以管理员方式运行"), QString(), true,
            QVariantList(), isAdminRun(path));
        add(QStringLiteral("pinStart"), QStringLiteral("置顶到启动页"));
        add(QStringLiteral("pinTaskbar"), QStringLiteral("固定到任务栏"));
        add(QStringLiteral("lockApp"), QStringLiteral("设置应用锁"));
        add(QStringLiteral("openLocation"), QStringLiteral("打开文件所在的位置"));
    }
    if (isDir) {
        add(QStringLiteral("pinQuick"),
            isQuickAccessPinned(path) ? QStringLiteral("取消固定快速访问")
                                      : QStringLiteral("固定到快速访问"));
        add(QStringLiteral("openTerminal"), QStringLiteral("在终端中打开"));
    }
    add(QStringLiteral("changeIcon"), QStringLiteral("更改图标"));
    if (!customIconFor(path).isEmpty())
        add(QStringLiteral("resetIcon"), QStringLiteral("恢复默认图标"));
    add(QStringLiteral("hideFile"), QStringLiteral("隐藏文件"), QString(), true, QVariantList(),
        (fileAttrs & FILE_ATTRIBUTE_HIDDEN) != 0);
    add(QStringLiteral("copyPath"), QStringLiteral("复制文件地址"), QStringLiteral("Ctrl+Shift+C"));
    addSeparator();
    add(QStringLiteral("unlock"), unlockLabel, QString(), true, unlockSubmenu());
    addSeparator();
    add(QStringLiteral("openInExplorer"), QStringLiteral("在资源管理器中显示"));
    return items;
}

void FileManagerService::runAsAdmin(const QString &path)
{
    if (path.isEmpty())
        return;
    const std::wstring wpath = QDir::toNativeSeparators(path).toStdWString();
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_INVOKEIDLIST;
    sei.lpVerb = L"runas";
    sei.lpFile = wpath.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei))
        setError(QStringLiteral("无法以管理员身份运行：") + QFileInfo(path).fileName());
}

void FileManagerService::openItem(const QString &path, const QString &name)
{
    if (path.isEmpty())
        return;
    const bool admin = isAdminRun(path);
    const std::wstring wpath = path.toStdWString();
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_INVOKEIDLIST;
    sei.nShow = SW_SHOWNORMAL;
    sei.lpVerb = admin ? L"runas" : L"open";
    sei.lpFile = wpath.c_str();
    if (!ShellExecuteExW(&sei)) {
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
        }
        if (e.iconKind != nextKind || e.iconFile != nextFile) {
            e.iconKind = nextKind;
            e.iconFile = nextFile;
            changed = true;
        }
    }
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
    const QString picked = QFileDialog::getOpenFileName(
        nullptr, QStringLiteral("选择图标"), startDir, QStringLiteral("图标文件 (*.ico)"));
    if (picked.isEmpty())
        return;
    setCustomIcon(path, QDir::toNativeSeparators(picked));
}

void FileManagerService::applyCustomIcons(QVector<FileEntry> &entries) const
{
    if (!m_settings)
        return;
    const QStringList raw = m_settings->fileManagerCustomIcons();
    if (raw.isEmpty())
        return;
    QHash<QString, QString> overrides;
    for (const QString &line : raw) {
        const int tab = line.indexOf(QLatin1Char('\t'));
        if (tab <= 0)
            continue;
        const QString p = normalizeInputPath(line.left(tab));
        if (p.isEmpty())
            continue;
        overrides.insert(p.toLower(), line.mid(tab + 1));
    }
    if (overrides.isEmpty())
        return;
    for (FileEntry &e : entries) {
        const auto it = overrides.constFind(e.path.toLower());
        if (it == overrides.constEnd() || it.value().isEmpty())
            continue;
        const QString value = it.value();
        if (value.endsWith(QStringLiteral(".ico"), Qt::CaseInsensitive))
            e.iconFile = QDir::toNativeSeparators(value);
        else
            e.iconKind = value;
    }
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
    QString name = QStringLiteral("新建文件夹");
    int n = 2;
    while (QFileInfo::exists(QDir(m_path).filePath(name)))
        name = QStringLiteral("新建文件夹 (%1)").arg(n++);
    if (!QDir(m_path).mkdir(name)) {
        setError(QStringLiteral("无法新建文件夹"));
        return;
    }
    loadDirectory(m_path, HistoryMode::Refresh, {name});
}

void FileManagerService::openTerminalAt(const QString &path)
{
    if (path.isEmpty() || isRecyclePath(path) || isShellPath(path))
        return;
    const QFileInfo info(path);
    const QString dir = QDir::toNativeSeparators(info.isDir() ? info.absoluteFilePath()
                                                              : info.absolutePath());
    if (QProcess::startDetached(QStringLiteral("wt.exe"),
                                {QStringLiteral("-d"), dir}, dir))
        return;
    QString escaped = dir;
    escaped.replace(QLatin1Char('\''), QStringLiteral("''"));
    QProcess::startDetached(QStringLiteral("powershell.exe"),
                            {QStringLiteral("-NoExit"), QStringLiteral("-Command"),
                             QStringLiteral("Set-Location -LiteralPath '%1'").arg(escaped)},
                            dir);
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
        if (sourceInfo.suffix().compare(QStringLiteral("lnk"), Qt::CaseInsensitive) == 0) {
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
        if (attributeIsDir(attrs)) {
            navigate(target);
            return;
        }
        // Jump to the parent folder and select + reveal the item (exe/lnk).
        const QFileInfo info(target);
        const QString parent = normalizeInputPath(info.absolutePath());
        if (parent.isEmpty()) {
            setError(QStringLiteral("路径无效：") + path);
            return;
        }
        loadDirectory(parent, HistoryMode::NewEntry, {info.fileName()});
    } else if (action == QStringLiteral("copyPath")) {
        copyPath(path);
    } else if (action == QStringLiteral("unlockMove")) {
        emit unlockRequested(path.isEmpty() ? m_path : path, QStringLiteral("move"));
    } else if (action == QStringLiteral("unlockDelete")) {
        emit unlockRequested(path.isEmpty() ? m_path : path, QStringLiteral("delete"));
    } else if (action == QStringLiteral("unlockRename")) {
        emit unlockRequested(path.isEmpty() ? m_path : path, QStringLiteral("rename"));
    } else if (action == QStringLiteral("newFolder")) {
        createNewFolder();
    } else if (action == QStringLiteral("refresh")) {
        refresh();
    } else if (action == QStringLiteral("emptyRecycle")) {
        SHEmptyRecycleBinW(nullptr, nullptr, SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI);
        refresh();
    } else if (action == QStringLiteral("openInExplorer")) {
        openInExplorer(path.isEmpty() ? m_path : path);
    } else if (action == QStringLiteral("openTerminal")) {
        openTerminalAt(path.isEmpty() ? m_path : path);
    }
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
    startFileOp(cut ? QStringLiteral("move") : QStringLiteral("copy"), paths, m_path, false,
                QStringLiteral("move"), names, cut);
}

void FileManagerService::deleteSelection(bool permanent)
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty())
        return;
    const bool perm = permanent || recycleView() || isShellPath(m_path);
    startFileOp(QStringLiteral("delete"), paths, QString(), perm, QStringLiteral("delete"), {},
                false);
}

void FileManagerService::startFileOp(const QString &kind, const QStringList &sources,
                                     const QString &destDir, bool permanent, const QString &hint,
                                     const QStringList &selectNames, bool clearClipboardAfter)
{
    if (sources.isEmpty() || m_opBusy)
        return;
    m_opBusy = true;
    m_pendingOpKind = kind;
    m_pendingHint = hint;
    m_pendingSelectNames = selectNames;
    m_pendingClearClipboard = clearClipboardAfter;
    const int opId = ++m_opId;
    FileOpSpec spec;
    spec.kind = kind;
    spec.sources = sources;
    spec.destDir = destDir;
    spec.permanent = permanent;
    m_pool.start(new FileOpTask(this, opId, std::move(spec)));
}

void FileManagerService::applyFileOpResult(int opId, const QStringList &failed,
                                           const QString &error)
{
    if (opId != m_opId.load())
        return;
    m_opBusy = false;
    if (!error.isEmpty())
        setError(error);
    else if (!failed.isEmpty())
        setError(QStringLiteral("操作未完成，文件可能被占用"));
    if (!failed.isEmpty())
        emit unlockRequested(failed.first(), m_pendingHint);
    if (m_pendingClearClipboard) {
        m_cutPaths.clear();
        m_model.setCutPaths({});
        clearClipboardPaths();
    }
    const QStringList selectNames = m_pendingSelectNames;
    const bool wasDelete = m_pendingOpKind == QStringLiteral("delete");
    m_pendingSelectNames.clear();
    m_pendingClearClipboard = false;
    if (wasDelete)
        m_model.clearSelection();
    if (!m_path.isEmpty())
        loadDirectory(m_path, HistoryMode::Refresh, selectNames);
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
