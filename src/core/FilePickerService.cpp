#include "core/FilePickerService.h"

#include "core/FileManagerService.h"
#include "core/FileTransferService.h"
#include "core/Settings.h"
#include "core/UnlockService.h"
#include "core/Win32Util.h"
#include "core/WindowRaise.h"

#include <objbase.h>
#include <shlobj.h>
#include <shellapi.h>
#include <knownfolders.h>

#include <algorithm>
#include <memory>

#include <QClipboard>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QRegularExpression>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QRunnable>
#include <QSet>
#include <QTimer>
#include <QUrl>

namespace {

DWORD pickerPathAttributes(const QString &path)
{
    if (path.isEmpty())
        return INVALID_FILE_ATTRIBUTES;
    const std::wstring wpath = QDir::toNativeSeparators(path).toStdWString();
    return GetFileAttributesW(wpath.c_str());
}

bool pickerIsDir(DWORD attrs)
{
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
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

struct PickerScanResult {
    QVector<FileEntry> entries;
    QString error;
};

class PickerScanTask : public QRunnable
{
public:
    PickerScanTask(FilePickerService *service, int requestId, QString path, bool showHidden,
                   QStringList selectNames)
        : m_service(service)
        , m_requestId(requestId)
        , m_path(std::move(path))
        , m_showHidden(showHidden)
        , m_selectNames(std::move(selectNames))
    {
    }

    void run() override
    {
        QString error;
        QVector<FileEntry> entries =
            FileManagerService::scanDirectoryEntries(m_path, m_showHidden, &error);
        FilePickerService *service = m_service;
        if (!service)
            return;
        QMetaObject::invokeMethod(
            service,
            [service, id = m_requestId, path = m_path, entries = std::move(entries),
             error = error, select = m_selectNames]() mutable {
                service->applyScanResult(id, path, std::move(entries), error, select);
            },
            Qt::QueuedConnection);
    }

private:
    FilePickerService *m_service = nullptr;
    int m_requestId = 0;
    QString m_path;
    bool m_showHidden = false;
    QStringList m_selectNames;
};

class PickerSizeTask : public QRunnable
{
public:
    PickerSizeTask(FilePickerService *service, int requestId, qint64 fileBytes,
                   QStringList dirPaths, std::shared_ptr<std::atomic<bool>> cancel)
        : m_service(service)
        , m_requestId(requestId)
        , m_fileBytes(fileBytes)
        , m_dirPaths(std::move(dirPaths))
        , m_cancel(std::move(cancel))
    {
    }

    void run() override
    {
        qint64 total = m_fileBytes;
        bool truncated = false;
        for (const QString &path : m_dirPaths) {
            if (m_cancel && m_cancel->load())
                return;
            bool dirTruncated = false;
            total += FileManagerService::boundedDirectorySize(path, 500, 30000, &dirTruncated);
            if (dirTruncated)
                truncated = true;
        }
        FilePickerService *service = m_service;
        if (!service)
            return;
        QMetaObject::invokeMethod(
            service,
            [service, id = m_requestId, total, truncated]() {
                service->applySelectionSize(id, total, truncated);
            },
            Qt::QueuedConnection);
    }

private:
    FilePickerService *m_service = nullptr;
    int m_requestId = 0;
    qint64 m_fileBytes = 0;
    QStringList m_dirPaths;
    std::shared_ptr<std::atomic<bool>> m_cancel;
};

} // namespace

FilePickerService::FilePickerService(Settings *settings, QObject *parent, IconStore *icons)
    : QObject(parent)
    , m_settings(settings)
    , m_icons(icons)
{
    m_pool.setMaxThreadCount(1);
    m_sizePool.setMaxThreadCount(1);
    if (m_settings) {
        m_sortKey = m_settings->fileManagerSortKey();
        m_sortDescending = m_settings->fileManagerSortDescending();
        m_previewVisible = m_settings->fileManagerPickerPreviewVisible();
    }
    connect(&m_model, &FileListModel::selectionChanged, this, [this]() {
        m_selectedPath = selectedPath();
        updatePreview();
        updateSelectionSize();
        emit selectionChanged();
    });
    connect(&m_model, &FileListModel::countChanged, this, [this]() { emit selectionChanged(); });
    connect(this, &FilePickerService::selectionChanged, this, &FilePickerService::statusChanged);
    connect(this, &FilePickerService::modeChanged, this, &FilePickerService::statusChanged);
    connect(this, &FilePickerService::pathChanged, this, &FilePickerService::statusChanged);
    connect(this, &FilePickerService::filterChanged, this, &FilePickerService::statusChanged);
    connect(this, &FilePickerService::fileNameChanged, this, &FilePickerService::statusChanged);
    connect(this, &FilePickerService::loadingChanged, this, &FilePickerService::statusChanged);
    connect(this, &FilePickerService::errorChanged, this, &FilePickerService::statusChanged);
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(450);
    connect(m_pollTimer, &QTimer::timeout, this, &FilePickerService::pollWatch);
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
        if (!m_path.isEmpty())
            refresh();
    });
}

FilePickerService::~FilePickerService()
{
    stopWatch();
    m_requestId.fetch_add(1);
    if (m_sizeCancel)
        m_sizeCancel->store(true);
    m_pool.waitForDone();
    m_sizePool.waitForDone();
}

QStringList FilePickerService::validModes()
{
    return {QStringLiteral("openExecutable"), QStringLiteral("openFile"),
            QStringLiteral("pickFolder"), QStringLiteral("pickImage"),
            QStringLiteral("pickIcon"), QStringLiteral("saveFile")};
}

QString FilePickerService::titleForMode(const QString &mode)
{
    if (mode == QStringLiteral("openExecutable"))
        return QStringLiteral("选择程序");
    if (mode == QStringLiteral("openFile"))
        return QStringLiteral("选择文件");
    if (mode == QStringLiteral("pickFolder"))
        return QStringLiteral("选择文件夹");
    if (mode == QStringLiteral("pickImage"))
        return QStringLiteral("选择图片");
    if (mode == QStringLiteral("pickIcon"))
        return QStringLiteral("选择图标");
    if (mode == QStringLiteral("saveFile"))
        return QStringLiteral("保存文件");
    return QStringLiteral("选择文件");
}

QString FilePickerService::primaryTextForMode(const QString &mode)
{
    if (mode == QStringLiteral("pickFolder"))
        return QStringLiteral("选择此文件夹");
    if (mode == QStringLiteral("pickIcon"))
        return QStringLiteral("使用此图标");
    if (mode == QStringLiteral("openExecutable"))
        return QStringLiteral("选择");
    if (mode == QStringLiteral("saveFile"))
        return QStringLiteral("保存");
    return QStringLiteral("打开");
}

QStringList FilePickerService::extensionsForMode(const QString &mode)
{
    if (mode == QStringLiteral("openExecutable"))
        return {QStringLiteral("exe"), QStringLiteral("lnk")};
    if (mode == QStringLiteral("pickImage"))
        return {QStringLiteral("gif"), QStringLiteral("png"), QStringLiteral("jpg"),
                QStringLiteral("jpeg"), QStringLiteral("bmp"), QStringLiteral("tif"),
                QStringLiteral("tiff")};
    if (mode == QStringLiteral("pickIcon"))
        return {QStringLiteral("ico")};
    if (mode == QStringLiteral("saveFile"))
        return {QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg")};
    return {};
}

namespace {

QString validateSaveNameBase(const QString &raw)
{
    const QString name = raw.trimmed();
    if (name.isEmpty())
        return QStringLiteral("请输入文件名");
    if (name == QStringLiteral(".") || name == QStringLiteral(".."))
        return QStringLiteral("文件名无效");
    if (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
        return QStringLiteral("文件名不能以点或空格结尾");
    static const QString invalid = QStringLiteral("<>:\"/\\|?*");
    for (const QChar ch : name) {
        if (ch.unicode() < 32 || invalid.contains(ch))
            return QStringLiteral("文件名包含非法字符");
    }
    // Windows reserved device names (CON, NUL, COM1..9, LPT1..9), with or
    // without an extension, cannot be used as a file name.
    const int dot = name.indexOf(QLatin1Char('.'));
    const QString stem = (dot >= 0 ? name.left(dot) : name).toUpper();
    static const QSet<QString> reserved = {
        QStringLiteral("CON"), QStringLiteral("PRN"), QStringLiteral("AUX"),
        QStringLiteral("NUL"), QStringLiteral("COM1"), QStringLiteral("COM2"),
        QStringLiteral("COM3"), QStringLiteral("COM4"), QStringLiteral("COM5"),
        QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"),
        QStringLiteral("COM9"), QStringLiteral("LPT1"), QStringLiteral("LPT2"),
        QStringLiteral("LPT3"), QStringLiteral("LPT4"), QStringLiteral("LPT5"),
        QStringLiteral("LPT6"), QStringLiteral("LPT7"), QStringLiteral("LPT8"),
        QStringLiteral("LPT9")
    };
    if (reserved.contains(stem))
        return QStringLiteral("文件名与系统保留名冲突");
    return QString();
}

QString normalizeSaveExtension(QString ext)
{
    ext = ext.trimmed().toLower();
    while (ext.startsWith(QLatin1Char('.')))
        ext.remove(0, 1);
    return ext;
}

QStringList defaultSaveExtensions()
{
    return {QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg")};
}

} // namespace

QString FilePickerService::validateSaveFileName(const QString &raw)
{
    return validateSaveFileName(raw, defaultSaveExtensions());
}

QString FilePickerService::validateSaveFileName(const QString &raw,
                                                const QStringList &allowedExtensions)
{
    const QString baseError = validateSaveNameBase(raw);
    if (!baseError.isEmpty())
        return baseError;
    if (allowedExtensions.isEmpty())
        return {};
    const QString ext = QFileInfo(raw.trimmed()).suffix().toLower();
    if (!ext.isEmpty() && !allowedExtensions.contains(ext, Qt::CaseInsensitive))
        return QStringLiteral("仅支持 %1 扩展名")
            .arg(allowedExtensions.join(QStringLiteral(" / ")).toUpper());
    return {};
}

QString FilePickerService::completeSaveFileName(const QString &raw)
{
    return completeSaveFileName(raw, defaultSaveExtensions(), QStringLiteral("png"));
}

QString FilePickerService::completeSaveFileName(const QString &raw,
                                                const QStringList &allowedExtensions,
                                                const QString &defaultExtension)
{
    const QString name = raw.trimmed();
    if (!validateSaveFileName(name, allowedExtensions).isEmpty())
        return {};
    if (QFileInfo(name).suffix().isEmpty() && !defaultExtension.isEmpty())
        return name + QLatin1Char('.') + normalizeSaveExtension(defaultExtension);
    return name;
}

QStringList FilePickerService::parseFilter(const QString &filter)
{
    const QStringList parts = filter.split(QRegularExpression(QStringLiteral("[;,|\\s]+")),
                                           Qt::SkipEmptyParts);
    for (const QString &raw : parts) {
        const QString part = raw.trimmed().toLower();
        if (part == QStringLiteral("*") || part == QStringLiteral("*.*")
            || part == QStringLiteral("*."))
            return {}; // explicit "all files" wildcard: no restriction
    }
    QStringList out;
    for (QString part : parts) {
        part = part.trimmed().toLower();
        if (part.startsWith(QStringLiteral("*.")))
            part = part.mid(2);
        else if (part.startsWith(QLatin1Char('.')))
            part = part.mid(1);
        else if (part.startsWith(QLatin1Char('*')))
            part = part.mid(1);
        if (part.isEmpty() || part == QStringLiteral("*"))
            continue;
        out.append(part);
    }
    out.removeDuplicates();
    return out;
}

bool FilePickerService::matchesExtension(const QString &extension, bool isDir,
                                         const QStringList &extensions)
{
    if (isDir)
        return true;
    if (extensions.isEmpty())
        return true;
    return extensions.contains(extension.toLower());
}

bool FilePickerService::matchesExtensions(const QString &name, bool isDir,
                                           const QStringList &extensions)
{
    if (isDir)
        return true;
    if (extensions.isEmpty())
        return true;
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot >= name.size() - 1)
        return false;
    const QString ext = name.mid(dot + 1).toLower();
    return extensions.contains(ext);
}

bool FilePickerService::isAllowedByMode(const QString &mode, const QString &filter,
                                        const QString &name, bool isDir)
{
    if (isDir)
        return true; // directories stay visible and navigable in every mode
    if (mode == QStringLiteral("pickFolder"))
        return false; // folder picker only lists folders
    QStringList exts;
    const QString trimmed = filter.trimmed();
    if (!trimmed.isEmpty())
        exts = parseFilter(trimmed);
    else
        exts = extensionsForMode(mode);
    return matchesExtensions(name, false, exts);
}

bool FilePickerService::entryAllowed(const FileEntry &entry) const
{
    if (entry.isDir)
        return true;
    if (m_mode == QStringLiteral("pickFolder"))
        return false;
    const QString trimmed = m_filter.trimmed();
    const QStringList exts = !trimmed.isEmpty() ? parseFilter(trimmed)
                                                : extensionsForMode(m_mode);
    // entry.extension is derived from the full filesystem name, so it still
    // sees the .lnk that Shell hides from the normal display name.
    return matchesExtension(entry.extension, false, exts);
}

bool FilePickerService::entrySelectable(const FileEntry &entry) const
{
    if (entry.isDir)
        return m_mode == QStringLiteral("pickFolder");
    if (m_mode == QStringLiteral("pickFolder"))
        return false;
    return entryAllowed(entry);
}

bool FilePickerService::canSelect(const QString &mode, const QString &filter,
                                  const QString &name, bool isDir)
{
    if (isDir)
        return mode == QStringLiteral("pickFolder");
    if (mode == QStringLiteral("pickFolder"))
        return false;
    return isAllowedByMode(mode, filter, name, false);
}

QVariantMap FilePickerService::buildPreview(const QString &mode, const QString &path)
{
    if (path.isEmpty())
        return {};
    if (mode == QStringLiteral("openFile") || mode == QStringLiteral("saveFile"))
        return FileManagerService::buildFilePreview(path);
    QVariantMap out;
    out.insert(QStringLiteral("path"), path);
    out.insert(QStringLiteral("url"), QUrl::fromLocalFile(path).toString());
    out.insert(QStringLiteral("name"), QFileInfo(path).fileName());
    out.insert(QStringLiteral("ok"), false);
    out.insert(QStringLiteral("width"), 0);
    out.insert(QStringLiteral("height"), 0);
    out.insert(QStringLiteral("frames"), 1);
    out.insert(QStringLiteral("format"), QString());
    out.insert(QStringLiteral("sizeText"), FileListModel::formatSize(QFileInfo(path).size()));
    out.insert(QStringLiteral("error"), QString());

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
    out.insert(QStringLiteral("format"), QString::fromLatin1(reader.format()).toUpper());
    const int frames = reader.imageCount();
    out.insert(QStringLiteral("frames"), frames > 0 ? frames : 1);
    out.insert(QStringLiteral("ok"), true);
    return out;
}

bool FilePickerService::probeToFile(const QString &modeRaw, const QString &filter,
                                    const QString &dir, const QString &outFile)
{
    const QStringList modes = validModes();
    const QString mode = modes.contains(modeRaw) ? modeRaw : QStringLiteral("openFile");
    const QString normalized = FileManagerService::normalizeInputPath(dir);
    QJsonObject root;
    root.insert(QStringLiteral("mode"), mode);
    root.insert(QStringLiteral("filter"), filter);
    root.insert(QStringLiteral("title"), titleForMode(mode));
    root.insert(QStringLiteral("primaryText"), primaryTextForMode(mode));
    root.insert(QStringLiteral("path"), normalized);

    QVector<FileEntry> entries;
    QString error;
    bool ok = false;
    const bool recycle = FileManagerService::isRecyclePath(normalized);
    if (normalized.isEmpty())
        error = QStringLiteral("路径无效");
    else if (recycle)
        error = QStringLiteral("回收站不可作为选择目标");
    else if (FileManagerService::isShellPath(normalized))
        error = QStringLiteral("shell 路径不在 probe 支持范围");
    else if (!pickerIsDir(pickerPathAttributes(normalized)))
        error = QStringLiteral("不是文件夹");
    else {
        entries = FileManagerService::scanDirectoryEntries(normalized, false, &error);
        ok = error.isEmpty();
    }

    const QStringList exts = !filter.trimmed().isEmpty() ? parseFilter(filter)
                                                         : extensionsForMode(mode);
    QJsonArray array;
    int selectableCount = 0;
    for (const FileEntry &e : entries) {
        const bool allowed = e.isDir
            ? true
            : (mode == QStringLiteral("pickFolder")
                   ? false
                   : matchesExtension(e.extension, false, exts));
        if (!allowed)
            continue;
        const bool selectable = !recycle
            && (e.isDir ? mode == QStringLiteral("pickFolder")
                        : mode != QStringLiteral("pickFolder"));
        if (selectable)
            ++selectableCount;
        QJsonObject row;
        row.insert(QStringLiteral("name"), e.name);
        row.insert(QStringLiteral("path"), e.path);
        row.insert(QStringLiteral("isDir"), e.isDir);
        row.insert(QStringLiteral("extension"), e.extension);
        row.insert(QStringLiteral("iconKind"), e.iconKind);
        row.insert(QStringLiteral("typeName"), e.typeName);
        row.insert(QStringLiteral("size"), e.size);
        row.insert(QStringLiteral("selectable"), selectable);
        array.append(row);
    }
    root.insert(QStringLiteral("ok"), ok);
    root.insert(QStringLiteral("error"), error);
    root.insert(QStringLiteral("count"), array.size());
    root.insert(QStringLiteral("selectableCount"), selectableCount);
    root.insert(QStringLiteral("confirmable"), ok && mode == QStringLiteral("pickFolder"));
    root.insert(QStringLiteral("entries"), array);

    QFile out(outFile);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return ok;
}

bool FilePickerService::recycleView() const
{
    return FileManagerService::isRecyclePath(m_path);
}

bool FilePickerService::canUp() const
{
    if (m_path.isEmpty() || recycleView())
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

QVariantList FilePickerService::breadcrumb() const
{
    QVariantList out;
    if (m_path.isEmpty())
        return out;
    if (recycleView()) {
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

void FilePickerService::buildLocations()
{
    m_locations.clear();
    m_quickAccess.clear();
    m_frequent.clear();
    if (m_settings) {
        for (const QString &raw : m_settings->fileManagerQuickAccess()) {
            const QString path = FileManagerService::normalizeInputPath(raw);
            if (path.isEmpty() || FileManagerService::isShellPath(path)
                || !pickerIsDir(pickerPathAttributes(path)))
                continue;
            QVariantMap map;
            map.insert(QStringLiteral("kind"), QStringLiteral("item"));
            const QString localized = localizedKnownFolderName(path);
            const QString name = !localized.isEmpty()
                ? localized
                : (QFileInfo(path).fileName().isEmpty() ? path : QFileInfo(path).fileName());
            map.insert(QStringLiteral("name"), name);
            map.insert(QStringLiteral("path"), path);
            map.insert(QStringLiteral("iconKind"), QStringLiteral("folder"));
            m_quickAccess.append(map);
        }
        for (const QString &entry : m_settings->fileManagerFrequent()) {
            const int tab = entry.indexOf(QLatin1Char('\t'));
            if (tab <= 0)
                continue;
            const QString path = FileManagerService::normalizeInputPath(entry.mid(tab + 1));
            if (path.isEmpty() || FileManagerService::isShellPath(path)
                || !pickerIsDir(pickerPathAttributes(path)))
                continue;
            QVariantMap map;
            map.insert(QStringLiteral("kind"), QStringLiteral("item"));
            const QString localized = localizedKnownFolderName(path);
            const QString name = !localized.isEmpty()
                ? localized
                : (QFileInfo(path).fileName().isEmpty() ? path : QFileInfo(path).fileName());
            map.insert(QStringLiteral("name"), name);
            map.insert(QStringLiteral("path"), path);
            map.insert(QStringLiteral("iconKind"), QStringLiteral("folder"));
            m_frequent.append(map);
        }
    }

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
            map.insert(QStringLiteral("name"),
                       (label.isEmpty() ? typeText : label) + QStringLiteral(" (%1)").arg(letter));
            map.insert(QStringLiteral("path"), QDir::toNativeSeparators(root));
            map.insert(QStringLiteral("iconKind"), QStringLiteral("drive"));
            m_locations.append(map);
        }
    }
    if (m_mode == QStringLiteral("pickFolder")) {
        QVariantMap recycle;
        recycle.insert(QStringLiteral("kind"), QStringLiteral("item"));
        recycle.insert(QStringLiteral("name"), QStringLiteral("回收站"));
        recycle.insert(QStringLiteral("path"), QStringLiteral("shell:RecycleBinFolder"));
        recycle.insert(QStringLiteral("iconKind"), QStringLiteral("recycle"));
        m_locations.append(recycle);
    }
    emit locationsChanged();
}

QString FilePickerService::selectedPath() const
{
    const QSet<QString> selected = m_model.selectedPaths();
    if (selected.isEmpty())
        return {};
    for (const FileEntry &e : m_model.entries()) {
        if (selected.contains(e.path))
            return e.path;
    }
    return *selected.constBegin();
}

QStringList FilePickerService::selectedPathsOrdered() const
{
    QStringList out;
    if (!m_multi)
        return out;
    const QSet<QString> selected = m_model.selectedPaths();
    if (selected.isEmpty())
        return out;
    for (const FileEntry &e : m_model.entries()) {
        if (selected.contains(e.path) && !e.isDir && entrySelectable(e))
            out.append(e.path);
    }
    return out;
}

void FilePickerService::setFileName(const QString &name)
{
    if (m_fileName == name)
        return;
    m_fileName = name;
    emit fileNameChanged();
    if (m_mode == QStringLiteral("saveFile"))
        emit selectionChanged();
}

QString FilePickerService::saveValidationError(const QString &name) const
{
    if (m_saveAnyExtension)
        return validateSaveFileName(name, {});
    return validateSaveFileName(name, m_saveExtensions);
}

QString FilePickerService::completeSaveFileNameForOpen() const
{
    const QString name = m_fileName.trimmed();
    if (!saveValidationError(name).isEmpty())
        return {};
    if (QFileInfo(name).suffix().isEmpty() && !m_defaultExtension.isEmpty())
        return name + QLatin1Char('.') + m_defaultExtension;
    return name;
}

QString FilePickerService::saveFilePath() const
{
    if (m_mode != QStringLiteral("saveFile") || m_path.isEmpty() || recycleView())
        return {};
    const QString completed = completeSaveFileNameForOpen();
    if (completed.isEmpty())
        return {};
    return QDir(m_path).filePath(completed);
}

QString FilePickerService::confirmPath() const
{
    if (!m_active || recycleView())
        return {};
    if (m_multi) {
        const QStringList paths = selectedPathsOrdered();
        return paths.isEmpty() ? QString() : paths.first();
    }
    if (m_mode == QStringLiteral("saveFile"))
        return saveFilePath();
    if (m_mode == QStringLiteral("pickFolder")) {
        const QString sel = selectedPath();
        if (!sel.isEmpty() && pickerIsDir(pickerPathAttributes(sel)))
            return sel;
        return m_path;
    }
    const QString sel = selectedPath();
    if (sel.isEmpty())
        return {};
    const FileEntry *entry = nullptr;
    for (const FileEntry &e : m_model.entries()) {
        if (e.path == sel) {
            entry = &e;
            break;
        }
    }
    if (!entry || !entrySelectable(*entry))
        return {};
    return sel;
}

bool FilePickerService::confirmEnabled() const
{
    return !confirmPath().isEmpty();
}

QString FilePickerService::statusText() const
{
    if (m_loading)
        return QStringLiteral("正在加载…");
    if (m_mode == QStringLiteral("saveFile")) {
        const QString invalid = saveValidationError(m_fileName);
        if (!invalid.isEmpty())
            return invalid;
        const QString target = saveFilePath();
        if (!target.isEmpty() && QFileInfo::exists(target))
            return QStringLiteral("文件已存在，保存将覆盖");
        return QStringLiteral("保存到当前文件夹");
    }
    QString text = QStringLiteral("%1 项").arg(m_model.count());
    if (m_model.selectedCount() > 0) {
        text += QStringLiteral(" · 已选 %1 项").arg(m_model.selectedCount());
        if (!m_selectedSizeText.isEmpty())
            text += QStringLiteral(" · ") + m_selectedSizeText;
    }
    if (m_multi)
        text += QStringLiteral(" · Ctrl/Shift 多选，Ctrl+A 全选");
    return text;
}

QString FilePickerService::rowPath(int row) const
{
    const FileEntry *entry = m_model.entryAt(row);
    return entry ? entry->path : QString();
}

QString FilePickerService::rowName(int row) const
{
    const FileEntry *entry = m_model.entryAt(row);
    return entry ? entry->name : QString();
}

bool FilePickerService::rowSelectable(int row) const
{
    const FileEntry *entry = m_model.entryAt(row);
    if (!entry)
        return false;
    return entrySelectable(*entry) && !recycleView();
}

void FilePickerService::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}

void FilePickerService::setLoading(bool loading)
{
    if (m_loading == loading)
        return;
    m_loading = loading;
    emit loadingChanged();
}

void FilePickerService::applyFilterAndSort(QVector<FileEntry> &entries) const
{
    QVector<FileEntry> kept;
    kept.reserve(entries.size());
    for (FileEntry &e : entries) {
        if (!entryAllowed(e))
            continue;
        if (m_mode == QStringLiteral("pickIcon") && !e.isDir && e.iconFile.isEmpty())
            e.iconFile = e.path; // show the .ico itself as the card thumbnail
        kept.push_back(std::move(e));
    }
    FileManagerService::sortEntriesBy(kept, m_sortKey, m_sortDescending);
    entries = std::move(kept);
}

void FilePickerService::setPreviewVisible(bool visible)
{
    if (m_previewVisible == visible)
        return;
    m_previewVisible = visible;
    if (m_settings)
        m_settings->setFileManagerPickerPreviewVisible(visible);
    emit previewVisibleChanged();
}

void FilePickerService::updatePreview()
{
    QVariantMap next;
    if (m_mode == QStringLiteral("pickImage") || m_mode == QStringLiteral("pickIcon")) {
        const QString sel = selectedPath();
        if (!sel.isEmpty())
            next = buildPreview(m_mode, sel);
    } else if (m_mode == QStringLiteral("openFile") || m_mode == QStringLiteral("saveFile")) {
        const int count = m_model.selectedCount();
        if (count > 1) {
            next.insert(QStringLiteral("multi"), true);
            next.insert(QStringLiteral("count"), count);
        } else {
            const QString sel = selectedPath();
            if (!sel.isEmpty()) {
                next = buildPreview(m_mode, sel);
                for (const FileEntry &e : m_model.entries()) {
                    if (e.path != sel)
                        continue;
                    if (!e.typeName.isEmpty())
                        next.insert(QStringLiteral("typeName"), e.typeName);
                    if (!e.iconKind.isEmpty())
                        next.insert(QStringLiteral("iconKind"), e.iconKind);
                    break;
                }
            }
        }
    }
    if (next == m_preview)
        return;
    m_preview = next;
    emit previewChanged();
}

QVariantList FilePickerService::filterPresets() const
{
    QVariantList out;
    auto add = [&out](const QString &label, const QString &value) {
        QVariantMap m;
        m.insert(QStringLiteral("label"), label);
        m.insert(QStringLiteral("value"), value);
        out.append(m);
    };
    if (m_mode == QStringLiteral("openExecutable")) {
        add(QStringLiteral("程序 (*.exe *.lnk)"), QStringLiteral("*.exe;*.lnk"));
        add(QStringLiteral("所有文件 (*)"), QStringLiteral("*"));
    } else if (m_mode == QStringLiteral("pickImage")) {
        add(QStringLiteral("图片 (*.gif *.png *.jpg *.jpeg *.bmp *.tif *.tiff)"),
            QStringLiteral("*.gif;*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff"));
        add(QStringLiteral("GIF 动图 (*.gif)"), QStringLiteral("*.gif"));
        add(QStringLiteral("PNG (*.png)"), QStringLiteral("*.png"));
        add(QStringLiteral("JPG (*.jpg *.jpeg)"), QStringLiteral("*.jpg;*.jpeg"));
        add(QStringLiteral("所有文件 (*)"), QStringLiteral("*"));
    } else if (m_mode == QStringLiteral("pickIcon")) {
        add(QStringLiteral("图标 (*.ico)"), QStringLiteral("*.ico"));
        add(QStringLiteral("所有文件 (*)"), QStringLiteral("*"));
    } else {
        add(QStringLiteral("所有文件 (*)"), QStringLiteral("*"));
        add(QStringLiteral("文本 (*.txt *.md *.log *.ini *.json)"),
            QStringLiteral("*.txt;*.md;*.log;*.ini;*.json"));
        add(QStringLiteral("图片 (*.png *.jpg *.jpeg *.gif *.bmp)"),
            QStringLiteral("*.png;*.jpg;*.jpeg;*.gif;*.bmp"));
        add(QStringLiteral("文档 (*.doc *.docx *.pdf *.xls *.xlsx *.ppt *.pptx)"),
            QStringLiteral("*.doc;*.docx;*.pdf;*.xls;*.xlsx;*.ppt;*.pptx"));
        add(QStringLiteral("程序 (*.exe *.lnk)"), QStringLiteral("*.exe;*.lnk"));
    }
    return out;
}

QString FilePickerService::filterHint() const
{
    if (!m_filter.trimmed().isEmpty())
        return {};
    const QStringList exts = extensionsForMode(m_mode);
    if (exts.isEmpty())
        return QStringLiteral("所有文件 (*)");
    QStringList parts;
    for (const QString &ext : exts)
        parts.append(QStringLiteral("*.") + ext);
    return parts.join(QLatin1Char(';'));
}

void FilePickerService::setFilter(const QString &filter)
{
    const QString next = filter.trimmed();
    if (m_filter == next)
        return;
    m_filter = next;
    emit filterChanged();
    if (m_active && m_view == QStringLiteral("browse") && !m_path.isEmpty())
        refresh();
}

void FilePickerService::setHistoryFirst(bool enabled)
{
    if (m_historyFirst == enabled)
        return;
    m_historyFirst = enabled;
    emit viewChanged();
}

QString FilePickerService::resolveInitialDir(const QString &startDir) const
{
    QString start;
    if (!startDir.trimmed().isEmpty()) {
        const QString n = FileManagerService::normalizeInputPath(startDir);
        if (!n.isEmpty() && pickerIsDir(pickerPathAttributes(n)))
            start = n;
    }
    if (start.isEmpty() && m_settings) {
        const QString last =
            FileManagerService::normalizeInputPath(m_settings->fileManagerLastPickerDir());
        if (!last.isEmpty() && pickerIsDir(pickerPathAttributes(last)))
            start = last;
    }
    if (start.isEmpty()) {
        if (m_mode == QStringLiteral("openExecutable"))
            start = QStringLiteral("C:\\Windows\\System32");
        else
            start = FileManagerService::normalizeInputPath(QDir::homePath());
    }
    return start;
}

void FilePickerService::rebuildHistory()
{
    m_history.clear();
    if (m_settings && m_historyFirst) {
        for (const QString &raw : m_settings->fileManagerOpenWithHistory()) {
            const QString path = FileManagerService::normalizeInputPath(raw);
            if (path.isEmpty())
                continue;
            const QFileInfo info(path);
            const QString suffix = info.suffix().toLower();
            const bool exists = pickerPathAttributes(path) != INVALID_FILE_ATTRIBUTES;
            QString name = (suffix == QStringLiteral("exe") || suffix == QStringLiteral("lnk"))
                ? info.completeBaseName()
                : info.fileName();
            if (name.isEmpty())
                name = path;
            QVariantMap row;
            row.insert(QStringLiteral("name"), name);
            row.insert(QStringLiteral("path"), path);
            row.insert(QStringLiteral("exists"), exists);
            row.insert(QStringLiteral("iconKind"),
                       suffix == QStringLiteral("lnk") ? QStringLiteral("lnk")
                                                       : QStringLiteral("exe"));
            m_history.append(row);
        }
    }
    emit historyChanged();
}

void FilePickerService::recordHistory(const QString &path)
{
    if (!m_settings || !m_historyFirst || path.isEmpty())
        return;
    const QString normalized = FileManagerService::normalizeInputPath(path);
    if (normalized.isEmpty())
        return;
    QStringList out;
    out.append(normalized);
    for (const QString &existing : m_settings->fileManagerOpenWithHistory()) {
        const QString e = FileManagerService::normalizeInputPath(existing);
        if (e.isEmpty() || e.compare(normalized, Qt::CaseInsensitive) == 0)
            continue;
        out.append(existing);
    }
    while (out.size() > 12)
        out.removeLast();
    m_settings->setFileManagerOpenWithHistory(out);
    rebuildHistory();
}

void FilePickerService::open(const QString &mode, const QString &filter, const QString &startDir,
                             const QString &suggestedName, const QString &title,
                             const QString &defaultExtension, bool multi)
{
    const QStringList modes = validModes();
    m_mode = modes.contains(mode) ? mode : QStringLiteral("openFile");
    m_filter = filter.trimmed();
    m_titleOverride = title.trimmed();
    m_multi = multi && m_mode != QStringLiteral("saveFile")
        && m_mode != QStringLiteral("pickFolder");
    m_anchorRow = -1;
    m_saveExtensions.clear();
    m_saveAnyExtension = false;
    m_defaultExtension = QStringLiteral("png");
    if (m_mode == QStringLiteral("saveFile")) {
        if (m_filter.isEmpty()) {
            m_saveExtensions = defaultSaveExtensions();
        } else {
            const QStringList rawParts = m_filter.split(
                QRegularExpression(QStringLiteral("[;,|\\s]+")), Qt::SkipEmptyParts);
            bool allFiles = false;
            for (const QString &raw : rawParts) {
                const QString part = raw.trimmed().toLower();
                if (part == QStringLiteral("*") || part == QStringLiteral("*.*")
                    || part == QStringLiteral("*.")) {
                    allFiles = true;
                    break;
                }
            }
            if (allFiles) {
                m_saveAnyExtension = true;
            } else {
                m_saveExtensions = parseFilter(m_filter);
                if (m_saveExtensions.isEmpty())
                    m_saveExtensions = defaultSaveExtensions();
            }
        }
        const QString requestedExt = normalizeSaveExtension(defaultExtension);
        if (!requestedExt.isEmpty())
            m_defaultExtension = requestedExt;
        else if (!m_saveExtensions.isEmpty())
            m_defaultExtension = m_saveExtensions.first();
        else
            m_defaultExtension.clear();
    }
    m_fileName = m_mode == QStringLiteral("saveFile") ? suggestedName.trimmed() : QString();
    m_back.clear();
    m_forward.clear();
    m_cutPaths.clear();
    m_selectedSizeText.clear();
    if (m_sizeCancel)
        m_sizeCancel->store(true);
    m_sizeCancel.reset();
    ++m_sizeRequestId;
    stopWatch();
    m_model.clear();
    m_model.setCutPaths({});
    m_selectedPath.clear();
    m_preview.clear();
    m_error.clear();
    m_startDirHint = startDir;
    m_requestId.fetch_add(1);
    emit modeChanged();
    emit filterChanged();
    emit fileNameChanged();
    emit previewChanged();
    emit selectionChanged();
    buildLocations();

    if (!m_active) {
        m_active = true;
        emit activeChanged();
    }

    // 打开方式：先显示最近使用过的应用历史；点击「选择文件」再进入文件浏览。
    if (m_historyFirst) {
        m_view = QStringLiteral("history");
        emit viewChanged();
        emit historyChanged(); // title() depends on historyFirst
        rebuildHistory();
        return;
    }

    if (m_view != QStringLiteral("browse")) {
        m_view = QStringLiteral("browse");
        emit viewChanged();
    }
    const QString start = resolveInitialDir(startDir);
    m_path.clear();
    loadDirectory(start, HistoryMode::Initial);
}

void FilePickerService::showBrowser()
{
    if (!m_active || m_view == QStringLiteral("browse"))
        return;
    m_view = QStringLiteral("browse");
    emit viewChanged();
    if (m_path.isEmpty()) {
        const QString start = resolveInitialDir(m_startDirHint);
        m_path.clear();
        loadDirectory(start, HistoryMode::Initial);
    } else {
        refresh();
    }
}

void FilePickerService::showHistory()
{
    if (!m_active || !m_historyFirst)
        return;
    m_view = QStringLiteral("history");
    emit viewChanged();
    rebuildHistory();
}

void FilePickerService::activateHistory(int index)
{
    if (!m_active || !m_historyFirst)
        return;
    if (index < 0 || index >= m_history.size())
        return;
    const QVariantMap row = m_history.at(index).toMap();
    if (!row.value(QStringLiteral("exists")).toBool())
        return;
    const QString path = row.value(QStringLiteral("path")).toString();
    if (path.isEmpty())
        return;
    recordHistory(path);
    m_active = false;
    stopWatch();
    m_requestId.fetch_add(1);
    setLoading(false);
    emit activeChanged();
    emit picked(path);
}

void FilePickerService::removeHistory(int index)
{
    if (!m_active || !m_historyFirst || !m_settings)
        return;
    if (index < 0 || index >= m_history.size())
        return;
    const QString target = m_history.at(index).toMap().value(QStringLiteral("path")).toString();
    if (target.isEmpty())
        return;
    QStringList out;
    for (const QString &existing : m_settings->fileManagerOpenWithHistory()) {
        const QString e = FileManagerService::normalizeInputPath(existing);
        if (e.compare(target, Qt::CaseInsensitive) == 0)
            continue;
        out.append(existing);
    }
    m_settings->setFileManagerOpenWithHistory(out);
    rebuildHistory();
}

void FilePickerService::cancel()
{
    if (!m_active)
        return;
    m_active = false;
    stopWatch();
    if (m_sizeCancel)
        m_sizeCancel->store(true);
    m_requestId.fetch_add(1);
    setLoading(false);
    emit activeChanged();
    emit cancelled();
}

void FilePickerService::accept()
{
    if (!m_active)
        return;
    if (m_multi) {
        const QStringList paths = selectedPathsOrdered();
        if (paths.isEmpty())
            return;
        if (m_historyFirst)
            recordHistory(paths.first());
        m_active = false;
        stopWatch();
        if (m_sizeCancel)
            m_sizeCancel->store(true);
        m_requestId.fetch_add(1);
        setLoading(false);
        emit activeChanged();
        emit pickedMany(paths);
        return;
    }
    const QString p = confirmPath();
    if (p.isEmpty())
        return;
    if (m_historyFirst)
        recordHistory(p);
    m_active = false;
    stopWatch();
    if (m_sizeCancel)
        m_sizeCancel->store(true);
    m_requestId.fetch_add(1);
    setLoading(false);
    emit activeChanged();
    emit picked(p);
}

void FilePickerService::loadDirectory(const QString &target, HistoryMode mode,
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
        stopWatch();
        m_path = target;
        m_anchorRow = -1;
        m_model.clear();
        m_selectedPath.clear();
        emit pathChanged();
        emit selectionChanged();
        emit previewChanged();
    }
    if (m_settings && !FileManagerService::isRecyclePath(target)
        && !FileManagerService::isShellPath(target))
        m_settings->setFileManagerLastPickerDir(target);
    setError(QString());
    setLoading(true);
    const int requestId = ++m_requestId;
    const bool showHidden = m_settings && m_settings->fileManagerShowHidden();
    m_pool.start(new PickerScanTask(this, requestId, target, showHidden, selectNames));
}

bool FilePickerService::navigate(const QString &input)
{
    if (!m_active)
        return false;
    const QString normalized = FileManagerService::normalizeInputPath(input);
    if (normalized.isEmpty()) {
        setError(QStringLiteral("路径无效：") + input);
        return false;
    }
    if (FileManagerService::isRecyclePath(normalized)) {
        if (m_mode != QStringLiteral("pickFolder")) {
            setError(QStringLiteral("回收站不可作为选择目标"));
            return false;
        }
        const QString canonical = QStringLiteral("shell:RecycleBinFolder");
        if (canonical == m_path) {
            refresh();
            return true;
        }
        loadDirectory(canonical, HistoryMode::NewEntry);
        return true;
    }
    if (FileManagerService::isShellPath(normalized)) {
        setError(QStringLiteral("不支持的路径：") + input);
        return false;
    }
    const QString native = QDir::toNativeSeparators(normalized);
    const DWORD attrs = pickerPathAttributes(native);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        setError(QStringLiteral("找不到该文件夹：") + native);
        return false;
    }
    if (!pickerIsDir(attrs)) {
        const QFileInfo info(native);
        const QString parent = FileManagerService::normalizeInputPath(info.absolutePath());
        if (parent.isEmpty()) {
            setError(QStringLiteral("路径无效：") + input);
            return false;
        }
        QString ext = info.suffix().toLower();
        const QStringList exts = !m_filter.trimmed().isEmpty() ? parseFilter(m_filter)
                                                               : extensionsForMode(m_mode);
        const bool selectable = m_mode != QStringLiteral("pickFolder")
            && matchesExtension(ext, false, exts);
        loadDirectory(parent, HistoryMode::NewEntry,
                      selectable ? QStringList{info.fileName()} : QStringList());
        return true;
    }
    if (native == m_path) {
        refresh();
        return true;
    }
    loadDirectory(native, HistoryMode::NewEntry);
    return true;
}

void FilePickerService::back()
{
    if (m_back.isEmpty())
        return;
    const QString target = m_back.takeLast();
    loadDirectory(target, HistoryMode::Back);
}

void FilePickerService::forward()
{
    if (m_forward.isEmpty())
        return;
    const QString target = m_forward.takeFirst();
    loadDirectory(target, HistoryMode::Forward);
}

void FilePickerService::up()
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
    const QString normalized = FileManagerService::normalizeInputPath(parent);
    if (normalized.isEmpty() || normalized == m_path)
        return;
    loadDirectory(normalized, HistoryMode::NewEntry);
}

void FilePickerService::refresh()
{
    if (m_path.isEmpty())
        return;
    loadDirectory(m_path, HistoryMode::Refresh, selectedPaths());
}

void FilePickerService::selectRow(int row, bool ctrl, bool shift)
{
    const FileEntry *entry = m_model.entryAt(row);
    if (!entry)
        return;
    if (recycleView() || !entrySelectable(*entry))
        return;
    if (!m_multi) {
        m_model.selectOnly(row);
        m_selectedPath = selectedPath();
        if (m_mode == QStringLiteral("saveFile") && !entry->isDir)
            setFileName(QFileInfo(entry->path).fileName());
        emit selectionChanged();
        return;
    }
    if (shift) {
        if (m_anchorRow >= 0)
            m_model.selectRange(m_anchorRow, row, true);
        else
            m_model.selectOnly(row);
    } else if (ctrl) {
        m_model.toggleSelection(row);
    } else {
        m_model.selectOnly(row);
        m_anchorRow = row;
    }
    m_selectedPath = selectedPath();
    emit selectionChanged();
}

void FilePickerService::activateRow(int row)
{
    const FileEntry *entry = m_model.entryAt(row);
    if (!entry || !m_active)
        return;
    if (entry->isDir) {
        navigate(entry->path);
        return;
    }
    if (recycleView() || !entrySelectable(*entry))
        return;
    if (m_multi && m_model.isSelected(row) && !selectedPathsOrdered().isEmpty()) {
        accept();
        return;
    }
    m_model.selectOnly(row);
    m_selectedPath = selectedPath();
    if (m_mode == QStringLiteral("saveFile"))
        setFileName(QFileInfo(entry->path).fileName());
    emit selectionChanged();
    accept();
}

void FilePickerService::clearSelection()
{
    m_anchorRow = -1;
    m_model.clearSelection();
}

void FilePickerService::selectAll()
{
    if (!m_active || !m_multi || m_mode == QStringLiteral("saveFile")
        || m_mode == QStringLiteral("pickFolder"))
        return;
    QStringList paths;
    for (const FileEntry &e : m_model.entries()) {
        if (!e.isDir && entrySelectable(e))
            paths.append(e.path);
    }
    if (!paths.isEmpty())
        m_model.selectPaths(paths);
}

void FilePickerService::stopWatch()
{
    if (m_pollTimer)
        m_pollTimer->stop();
    if (m_watchTimer)
        m_watchTimer->stop();
    m_watchValid = false;
}

void FilePickerService::updateWatch(const QString &path)
{
    if (!m_pollTimer)
        return;
    m_pollTimer->stop();
    if (m_watchTimer)
        m_watchTimer->stop();
    m_watchValid = false;
    if (!m_watchEnabled || path.isEmpty() || !m_active
        || m_view != QStringLiteral("browse")
        || FileManagerService::isRecyclePath(path)
        || FileManagerService::isShellPath(path))
        return;
    quint64 creation = 0;
    qint64 lastWrite = 0;
    if (!FileManagerService::directoryStamp(path, &creation, &lastWrite))
        return;
    m_watchCreation = creation;
    m_watchLastWrite = lastWrite;
    m_watchValid = true;
    m_pollTimer->start();
}

void FilePickerService::pollWatch()
{
    if (!m_watchEnabled || m_loading || m_path.isEmpty() || !m_watchValid)
        return;
    if (FileManagerService::isRecyclePath(m_path) || FileManagerService::isShellPath(m_path))
        return;
    quint64 creation = 0;
    qint64 lastWrite = 0;
    const bool exists = FileManagerService::directoryStamp(m_path, &creation, &lastWrite);
    if (!exists || creation != m_watchCreation) {
        stopWatch();
        if (exists) {
            refresh();
        } else if (canUp()) {
            up();
        } else {
            setError(QStringLiteral("找不到该文件夹：") + m_path);
        }
        return;
    }
    if (lastWrite != m_watchLastWrite) {
        m_watchLastWrite = lastWrite;
        if (m_watchTimer && !m_watchTimer->isActive())
            m_watchTimer->start();
    }
}

void FilePickerService::setWatching(bool enabled)
{
    if (m_watchEnabled == enabled)
        return;
    m_watchEnabled = enabled;
    if (!enabled) {
        stopWatch();
    } else {
        updateWatch(m_path);
        if (!m_loading && !m_path.isEmpty() && m_active)
            refresh();
    }
}

const FileEntry *FilePickerService::entryForPath(const QString &path) const
{
    for (const FileEntry &e : m_model.entries()) {
        if (e.path.compare(path, Qt::CaseInsensitive) == 0)
            return &e;
    }
    return nullptr;
}

int FilePickerService::rowForPath(const QString &path) const
{
    const QVector<FileEntry> &entries = m_model.entries();
    for (int r = 0; r < entries.size(); ++r) {
        if (entries.at(r).path.compare(path, Qt::CaseInsensitive) == 0)
            return r;
    }
    return -1;
}

QStringList FilePickerService::selectedPaths() const
{
    const QSet<QString> selected = m_model.selectedPaths();
    QStringList out;
    if (selected.isEmpty())
        return out;
    for (const FileEntry &e : m_model.entries()) {
        if (selected.contains(e.path))
            out.append(e.path);
    }
    return out;
}

int FilePickerService::selectedRow() const
{
    const QSet<QString> selected = m_model.selectedPaths();
    if (selected.isEmpty())
        return -1;
    const QVector<FileEntry> &entries = m_model.entries();
    for (int r = 0; r < entries.size(); ++r) {
        if (selected.contains(entries.at(r).path))
            return r;
    }
    return -1;
}

void FilePickerService::setSelectedPaths(const QStringList &paths)
{
    QSet<QString> selected;
    selected.reserve(paths.size());
    for (const QString &p : paths) {
        if (!p.isEmpty())
            selected.insert(QDir::toNativeSeparators(p));
    }
    m_model.restoreSelection(selected);
}

void FilePickerService::updateSelectionSize()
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
    QStringList dirPaths;
    for (const FileEntry &e : m_model.entries()) {
        if (!selected.contains(e.path))
            continue;
        if (e.isDir) {
            hasDir = true;
            dirPaths.append(e.path);
        } else {
            total += e.size;
        }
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
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    m_sizeCancel = cancel;
    m_sizePool.start(new PickerSizeTask(this, id, total, dirPaths, cancel));
}

void FilePickerService::applySelectionSize(int requestId, qint64 bytes, bool truncated)
{
    if (requestId != m_sizeRequestId)
        return;
    QString text = FileListModel::formatSize(bytes);
    if (truncated)
        text += QLatin1Char('+');
    if (m_selectedSizeText != text) {
        m_selectedSizeText = text;
        emit statusChanged();
    }
}

bool FilePickerService::isValidNewName(const QString &name) const
{
    return UnlockService::validateName(name.trimmed(), nullptr);
}

bool FilePickerService::requestRename(const QString &path, const QString &newName)
{
    if (path.isEmpty() || recycleView() || FileManagerService::isRecyclePath(path)
        || FileManagerService::isShellPath(path))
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

void FilePickerService::createNewFolder()
{
    if (m_path.isEmpty() || recycleView() || FileManagerService::isShellPath(m_path))
        return;
    emit newFolderRequested(m_path, QString());
}

bool FilePickerService::confirmDelete() const
{
    return m_settings ? m_settings->fileManagerConfirmDelete() : true;
}

void FilePickerService::copySelection()
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty() || recycleView())
        return;
    if (FileManagerService::writeClipboardPaths(paths, false)) {
        m_cutPaths.clear();
        m_model.setCutPaths({});
    }
}

void FilePickerService::cutSelection()
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty() || recycleView())
        return;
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
            FileManagerService::clearClipboardPaths();
        else
            FileManagerService::writeClipboardPaths(m_cutPaths.values(), true);
        return;
    }
    if (FileManagerService::writeClipboardPaths(paths, true)) {
        m_cutPaths = QSet<QString>(paths.begin(), paths.end());
        m_model.setCutPaths(m_cutPaths);
    }
}

void FilePickerService::clearCut()
{
    if (m_cutPaths.isEmpty())
        return;
    m_cutPaths.clear();
    m_model.setCutPaths({});
}

void FilePickerService::paste()
{
    if (m_path.isEmpty() || recycleView() || FileManagerService::isShellPath(m_path))
        return;
    QStringList paths;
    bool cut = false;
    if (!FileManagerService::readClipboardPaths(&paths, &cut))
        return;
    QStringList names;
    names.reserve(paths.size());
    for (const QString &p : paths)
        names.append(QFileInfo(p).fileName());
    emit transferRequested(cut ? QStringLiteral("move") : QStringLiteral("copy"), paths, m_path,
                           false, names, cut);
}

void FilePickerService::deleteSelection(bool permanent)
{
    const QStringList paths = selectedPaths();
    if (paths.isEmpty())
        return;
    const bool perm = permanent || recycleView() || FileManagerService::isShellPath(m_path);
    emit transferRequested(QStringLiteral("delete"), paths, QString(), perm, QStringList(), false);
}

void FilePickerService::dropPaths(const QVariantList &paths, const QString &targetPath,
                                  const QString &action)
{
    if (!m_active)
        return;
    if (FileManagerService::isShellPath(m_path) && !recycleView())
        return;
    QStringList sources;
    sources.reserve(paths.size());
    for (const QVariant &v : paths) {
        const QString p = FileManagerService::normalizeInputPath(v.toString());
        if (!p.isEmpty() && !sources.contains(p))
            sources.append(p);
    }
    if (sources.isEmpty())
        return;

    const bool targetIsRecycle = FileManagerService::isRecyclePath(targetPath)
        || targetPath.compare(QStringLiteral("shell:RecycleBinFolder"), Qt::CaseInsensitive) == 0;
    if (targetIsRecycle) {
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

    const bool recycleSources = std::any_of(
        sources.cbegin(), sources.cend(),
        [](const QString &src) { return FileTransferService::isRecycleItemPath(src); });
    if (recycleView() || recycleSources) {
        if (FileManagerService::isShellPath(targetPath))
            return;
        QString dest = FileManagerService::normalizeInputPath(targetPath);
        if (dest.isEmpty())
            return;
        const DWORD attrs = pickerPathAttributes(dest);
        if (attrs == INVALID_FILE_ATTRIBUTES)
            return;
        if (!pickerIsDir(attrs))
            dest = FileManagerService::normalizeInputPath(QFileInfo(dest).absolutePath());
        if (dest.isEmpty())
            return;
        emit transferRequested(QStringLiteral("restore"), sources, dest, false,
                               QStringList(), false);
        return;
    }

    QString dest = targetPath.isEmpty() ? m_path : FileManagerService::normalizeInputPath(targetPath);
    if (dest.isEmpty())
        dest = m_path;
    const DWORD attrs = pickerPathAttributes(dest);
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return;
    if (!pickerIsDir(attrs))
        dest = FileManagerService::normalizeInputPath(QFileInfo(dest).absolutePath());
    if (dest.isEmpty())
        return;

    if (action.compare(QStringLiteral("link"), Qt::CaseInsensitive) == 0) {
        for (const QString &src : sources)
            FileManagerService::createShellShortcut(src, dest);
        if (dest.compare(m_path, Qt::CaseInsensitive) == 0)
            refresh();
        return;
    }

    const bool copy = action.compare(QStringLiteral("copy"), Qt::CaseInsensitive) == 0;
    QStringList filtered;
    for (const QString &src : sources) {
        if (FileTransferService::isDescendantOrSelf(dest, src))
            continue;
        if (!copy) {
            const QString parent = FileManagerService::normalizeInputPath(QFileInfo(src).absolutePath());
            if (parent.compare(dest, Qt::CaseInsensitive) == 0)
                continue;
        }
        filtered.append(src);
    }
    if (filtered.isEmpty())
        return;
    emit transferRequested(copy ? QStringLiteral("copy") : QStringLiteral("move"), filtered,
                           dest, false, QStringList(), false);
}

QVariantList FilePickerService::contextMenuItems(const QString &path, bool backdrop)
{
    QVariantList items;
    auto makeItem = [](const QString &id, const QString &label, const QString &shortcut,
                       bool enabled) {
        QVariantMap map;
        map.insert(QStringLiteral("id"), id);
        map.insert(QStringLiteral("label"), label);
        map.insert(QStringLiteral("shortcut"), shortcut);
        map.insert(QStringLiteral("enabled"), enabled);
        map.insert(QStringLiteral("checked"), false);
        map.insert(QStringLiteral("separator"), false);
        map.insert(QStringLiteral("submenu"), QVariantList());
        return map;
    };
    auto addSep = [&items, &makeItem]() {
        QVariantMap sep = makeItem(QString(), QString(), QString(), false);
        sep.insert(QStringLiteral("separator"), true);
        items.append(sep);
    };
    const bool recycle = recycleView();
    const bool shellDir = FileManagerService::isShellPath(m_path);
    QStringList clipPaths;
    bool clipCut = false;
    const bool hasClipboard = !recycle && !shellDir && !m_path.isEmpty()
        && FileManagerService::readClipboardPaths(&clipPaths, &clipCut) && !clipPaths.isEmpty();

    if (backdrop) {
        items.append(makeItem(QStringLiteral("newFolder"), QStringLiteral("新建目录"),
                              QStringLiteral("Ctrl+Shift+N"),
                              !recycle && !shellDir && !m_path.isEmpty()));
        addSep();
        items.append(makeItem(QStringLiteral("paste"), QStringLiteral("粘贴"),
                              QStringLiteral("Ctrl+V"), hasClipboard));
        items.append(makeItem(QStringLiteral("refresh"), QStringLiteral("刷新"),
                              QStringLiteral("F5"), !m_path.isEmpty()));
        addSep();
        items.append(makeItem(QStringLiteral("openInExplorer"), QStringLiteral("用资源管理器打开"),
                              QString(), !m_path.isEmpty()));
        return items;
    }

    const FileEntry *entry = entryForPath(path);
    const bool exists = entry != nullptr;
    const bool isDir = entry && entry->isDir;
    const bool canMutate = exists && !recycle && !FileManagerService::isShellPath(path);
    items.append(makeItem(QStringLiteral("open"), QStringLiteral("打开"), QString(),
                          exists && (isDir || entrySelectable(*entry))));
    items.append(makeItem(QStringLiteral("rename"), QStringLiteral("重命名"),
                          QStringLiteral("F2"), canMutate));
    addSep();
    items.append(makeItem(QStringLiteral("copy"), QStringLiteral("复制"),
                          QStringLiteral("Ctrl+C"), exists && !recycle));
    items.append(makeItem(QStringLiteral("cut"), QStringLiteral("剪切"),
                          QStringLiteral("Ctrl+X"), exists && !recycle));
    items.append(makeItem(QStringLiteral("delete"), QStringLiteral("删除"),
                          QStringLiteral("Delete"), exists && !recycle));
    addSep();
    items.append(makeItem(QStringLiteral("copyPath"), QStringLiteral("复制文件地址"),
                          QStringLiteral("Ctrl+Shift+C"), exists));
    items.append(makeItem(QStringLiteral("openInExplorer"), QStringLiteral("在资源管理器中显示"),
                          QString(), exists));
    return items;
}

void FilePickerService::invokeContextMenu(const QString &action, const QString &path)
{
    if (action == QStringLiteral("open")) {
        const FileEntry *entry = entryForPath(path);
        if (!entry)
            return;
        if (entry->isDir) {
            navigate(entry->path);
            return;
        }
        const int row = rowForPath(path);
        if (row < 0 || recycleView() || !entrySelectable(*entry))
            return;
        selectRow(row, false, false);
        accept();
    } else if (action == QStringLiteral("copy")) {
        copySelection();
    } else if (action == QStringLiteral("cut")) {
        cutSelection();
    } else if (action == QStringLiteral("paste")) {
        paste();
    } else if (action == QStringLiteral("delete")) {
        deleteSelection(false);
    } else if (action == QStringLiteral("deletePermanent")) {
        deleteSelection(true);
    } else if (action == QStringLiteral("copyPath")) {
        copyPath(path);
    } else if (action == QStringLiteral("openInExplorer")) {
        openInExplorer(path.isEmpty() ? m_path : path);
    } else if (action == QStringLiteral("newFolder")) {
        createNewFolder();
    } else if (action == QStringLiteral("refresh")) {
        refresh();
    }
}

void FilePickerService::copyPath(const QString &path)
{
    QStringList targets;
    const QStringList sel = selectedPaths();
    if (!path.isEmpty()) {
        if (sel.contains(path) && sel.size() > 1)
            targets = sel;
        else
            targets.append(path);
    } else if (!sel.isEmpty()) {
        targets = sel;
    }
    if (targets.isEmpty())
        return;
    QStringList native;
    native.reserve(targets.size());
    for (const QString &t : targets)
        native.append(QDir::toNativeSeparators(t));
    QGuiApplication::clipboard()->setText(native.join(QLatin1Char('\n')));
}

void FilePickerService::openInExplorer(const QString &target)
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
    if (FileManagerService::isShellPath(target)
        || target.trimmed().startsWith(QStringLiteral("::{"), Qt::CaseInsensitive)) {
        emit explorerLaunched(target);
        launchExplorer(target);
        return;
    }
    const QString normalized = FileManagerService::normalizeInputPath(target);
    if (normalized.isEmpty())
        return;
    if (pickerIsDir(pickerPathAttributes(normalized))) {
        emit explorerLaunched(normalized);
        launchExplorer(QStringLiteral("\"%1\"").arg(normalized));
    } else {
        const QString parent = FileManagerService::normalizeInputPath(QFileInfo(normalized).absolutePath());
        if (!parent.isEmpty())
            emit explorerLaunched(parent);
        launchExplorer(QStringLiteral("/select,\"%1\"").arg(normalized));
    }
}

QString FilePickerService::localPathFromUrl(const QString &url) const
{
    const QUrl u(url);
    if (!u.isLocalFile())
        return QString();
    return QDir::toNativeSeparators(u.toLocalFile());
}

void FilePickerService::finishTransfer(const QStringList &selectNames, bool clearCut,
                                       bool wasDelete)
{
    if (clearCut) {
        m_cutPaths.clear();
        m_model.setCutPaths({});
        FileManagerService::clearClipboardPaths();
    }
    if (wasDelete)
        m_model.clearSelection();
    if (!m_path.isEmpty() && m_active)
        loadDirectory(m_path, HistoryMode::Refresh, selectNames);
}

void FilePickerService::setSortKey(const QString &key)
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
    FileManagerService::sortEntriesBy(entries, m_sortKey, m_sortDescending);
    m_model.setEntries(std::move(entries));
    emit sortChanged();
}

void FilePickerService::setSortDescending(bool descending)
{
    if (m_sortDescending == descending)
        return;
    m_sortDescending = descending;
    if (m_settings)
        m_settings->setFileManagerSortDescending(m_sortDescending);
    QVector<FileEntry> entries = m_model.entries();
    FileManagerService::sortEntriesBy(entries, m_sortKey, m_sortDescending);
    m_model.setEntries(std::move(entries));
    emit sortChanged();
}

void FilePickerService::setSort(const QString &key)
{
    if (m_sortKey == key)
        setSortDescending(!m_sortDescending);
    else {
        m_sortKey = key;
        m_sortDescending = false;
        if (m_settings) {
            m_settings->setFileManagerSortKey(m_sortKey);
            m_settings->setFileManagerSortDescending(m_sortDescending);
        }
        QVector<FileEntry> entries = m_model.entries();
        FileManagerService::sortEntriesBy(entries, m_sortKey, m_sortDescending);
        m_model.setEntries(std::move(entries));
        emit sortChanged();
    }
}

void FilePickerService::applyScanResult(int requestId, const QString &path,
                                        QVector<FileEntry> entries, const QString &error,
                                        const QStringList &selectNames)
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
    FileManagerService::applyCustomIconsToEntries(m_settings, entries);
    FileManagerService::applyShellFileIcons(m_icons, entries);
    applyFilterAndSort(entries);
    m_model.setEntries(std::move(entries));
    m_model.setCutPaths(m_cutPaths);
    m_model.clearSelection();
    m_anchorRow = -1;
    QStringList resolvedSelection = selectNames;
    if (!m_multi && resolvedSelection.size() > 1)
        resolvedSelection = QStringList{resolvedSelection.last()};
    if (!resolvedSelection.isEmpty())
        m_model.selectPaths(resolvedSelection);
    m_selectedPath = selectedPath();
    updatePreview();
    setLoading(false);
    updateWatch(path);
    emit selectionChanged();
    emit statusChanged();
}
