#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include "core/FeelService.h"

#include "core/FileManagerService.h"
#include "core/FeelStore.h"
#include "core/Settings.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QKeySequence>
#include <QSet>
#include <QMetaObject>
#include <QThreadPool>

namespace {

const QStringList &imageExtensions()
{
    static const QStringList list = {
        QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"),
        QStringLiteral("bmp"), QStringLiteral("gif"), QStringLiteral("webp"),
        QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("ico"),
        QStringLiteral("avif")
    };
    return list;
}

const QStringList &videoExtensions()
{
    static const QStringList list = {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("avi"),
        QStringLiteral("mov"), QStringLiteral("wmv"), QStringLiteral("flv"),
        QStringLiteral("webm"), QStringLiteral("m4v"), QStringLiteral("mpg"),
        QStringLiteral("mpeg"), QStringLiteral("ts")
    };
    return list;
}

const QStringList &audioExtensions()
{
    static const QStringList list = {
        QStringLiteral("mp3"), QStringLiteral("wav"), QStringLiteral("flac"),
        QStringLiteral("aac"), QStringLiteral("m4a"), QStringLiteral("wma"),
        QStringLiteral("ogg"), QStringLiteral("opus"), QStringLiteral("aiff")
    };
    return list;
}

QString normalizeSequence(const QString &raw)
{
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty())
        return QString();
    const QKeySequence seq(trimmed, QKeySequence::PortableText);
    if (seq.isEmpty())
        return QString();
    return seq.toString(QKeySequence::PortableText);
}

bool validFileName(const QString &name)
{
    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral(".."))
        return false;
    if (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
        return false;
    static const QString invalid = QStringLiteral("<>:\"/\\|?*");
    for (const QChar c : name) {
        if (c.unicode() < 32 || invalid.contains(c))
            return false;
    }
    return true;
}

QString uniqueMoveName(const QString &destDir, const QString &name, bool isDir,
                       const QSet<QString> &reserved)
{
    auto taken = [&](const QString &candidate) {
        if (reserved.contains(candidate.toLower()))
            return true;
        return QFileInfo::exists(QDir(destDir).filePath(candidate));
    };
    if (!taken(name))
        return name;
    QString base = name;
    QString ext;
    if (!isDir) {
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        if (dot > 0) {
            base = name.left(dot);
            ext = name.mid(dot);
        }
    }
    for (int n = 2; n < 100000; ++n) {
        const QString candidate = QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(ext);
        if (!taken(candidate))
            return candidate;
    }
    return name;
}

int compareNatural(const QString &a, const QString &b)
{
    int i = 0;
    int j = 0;
    const int n = a.size();
    const int m = b.size();
    while (i < n && j < m) {
        const QChar ca = a.at(i);
        const QChar cb = b.at(j);
        if (ca.isDigit() && cb.isDigit()) {
            const int si = i;
            const int sj = j;
            while (i < n && a.at(i).isDigit())
                ++i;
            while (j < m && b.at(j).isDigit())
                ++j;
            const QString na = a.mid(si, i - si);
            const QString nb = b.mid(sj, j - sj);
            int zi = 0;
            while (zi < na.size() - 1 && na.at(zi) == QLatin1Char('0'))
                ++zi;
            int zj = 0;
            while (zj < nb.size() - 1 && nb.at(zj) == QLatin1Char('0'))
                ++zj;
            const QString ta = na.mid(zi);
            const QString tb = nb.mid(zj);
            if (ta.size() != tb.size())
                return ta.size() < tb.size() ? -1 : 1;
            const int c = ta.compare(tb);
            if (c != 0)
                return c < 0 ? -1 : 1;
            if (na.size() != nb.size())
                return na.size() < nb.size() ? -1 : 1;
            continue;
        }
        const QChar la = ca.toLower();
        const QChar lb = cb.toLower();
        if (la != lb)
            return la < lb ? -1 : 1;
        ++i;
        ++j;
    }
    if (i < n)
        return 1;
    if (j < m)
        return -1;
    return 0;
}

} // namespace

FeelService::FeelService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_alive(std::make_shared<std::atomic<bool>>(true))
{
    const QString configDir = Settings::configDir();
    m_thumbDir = QDir(configDir).filePath(QStringLiteral("feel-thumbs"));
    QDir().mkpath(m_thumbDir);
    const QString dbPath = QDir(configDir).filePath(QStringLiteral("feel.db"));
    const bool dbExisted = QFileInfo::exists(dbPath);
    m_store = std::make_unique<FeelStore>(dbPath);
    QString dbError;
    if (!m_store->open(&dbError)) {
        m_store.reset();
        m_lastError = QStringLiteral("feel.db 打开失败：") + dbError;
    } else if (!dbExisted && !qEnvironmentVariableIsSet("TENDER_CONFIG_DIR")) {
        const QString appData = qEnvironmentVariable("APPDATA");
        if (!appData.isEmpty()) {
            const QString legacy = QDir(appData).filePath(QStringLiteral("Feel/feel.db"));
            const QString marker = QDir(configDir).filePath(QStringLiteral("feel.db.imported"));
            m_store->importLegacyIfNeeded(legacy, marker);
        }
    }
    reloadFavorites();
    buildActions();
    loadShortcutOverrides();
    rebuildShortcuts();
}

FeelService::~FeelService()
{
    if (m_alive)
        m_alive->store(false);
    ++m_requestId;
}

QString FeelService::mediaKind(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext.isEmpty())
        return QStringLiteral("none");
    if (imageExtensions().contains(ext))
        return QStringLiteral("image");
    if (videoExtensions().contains(ext))
        return QStringLiteral("video");
    if (audioExtensions().contains(ext))
        return QStringLiteral("audio");
    return QStringLiteral("none");
}

bool FeelService::isMediaPath(const QString &path)
{
    return mediaKind(path) != QStringLiteral("none");
}

QString FeelService::normalizePath(const QString &input)
{
    QString p = input.trimmed();
    if (p.size() >= 2 && p.startsWith(QLatin1Char('"')) && p.endsWith(QLatin1Char('"')))
        p = p.mid(1, p.size() - 2).trimmed();
    if (p.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
        const QUrl url(p);
        if (url.isLocalFile())
            p = url.toLocalFile();
    }
    if (p.isEmpty())
        return QString();
    return QDir::toNativeSeparators(QDir::cleanPath(QFileInfo(p).absoluteFilePath()));
}

bool FeelService::pathsEqual(const QString &a, const QString &b)
{
    if (a.isEmpty() || b.isEmpty())
        return a == b;
    const QString na = QDir::cleanPath(QFileInfo(a).absoluteFilePath());
    const QString nb = QDir::cleanPath(QFileInfo(b).absoluteFilePath());
    return QString::compare(na, nb, Qt::CaseInsensitive) == 0;
}

bool FeelService::naturalLess(const QString &a, const QString &b)
{
    const int c = compareNatural(a, b);
    if (c != 0)
        return c < 0;
    return a.compare(b) < 0;
}

QVariantList FeelService::scanMediaDirectory(const QString &rawDir, const QString &sortMode)
{
    return scanDirectory(rawDir, sortMode).value(QStringLiteral("media")).toList();
}

QVariantMap FeelService::scanDirectory(const QString &rawDir, const QString &sortMode)
{
    QVariantMap out;
    out.insert(QStringLiteral("folders"), QVariantList());
    out.insert(QStringLiteral("media"), QVariantList());
    const QString dirPath = normalizePath(rawDir);
    if (dirPath.isEmpty())
        return out;
    const QDir dir(dirPath);
    if (!dir.exists())
        return out;
    const QFileInfoList infos =
        dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::NoSort);
    QList<QFileInfo> folders;
    QList<QFileInfo> files;
    for (const QFileInfo &fi : infos) {
        if (fi.isDir()) {
            const std::wstring wpath = QDir::toNativeSeparators(QDir::cleanPath(fi.absoluteFilePath())).toStdWString();
            const DWORD attrs = GetFileAttributesW(wpath.c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_HIDDEN))
                continue;
            folders.append(fi);
        } else if (isMediaPath(fi.fileName())) {
            files.append(fi);
        }
    }
    const QString mode = sortMode.isEmpty() ? QStringLiteral("name") : sortMode;
    auto less = [&mode](const QFileInfo &a, const QFileInfo &b) {
        if (mode == QStringLiteral("time_desc") || mode == QStringLiteral("time_asc")) {
            const qint64 ta = a.lastModified().toMSecsSinceEpoch();
            const qint64 tb = b.lastModified().toMSecsSinceEpoch();
            if (ta != tb)
                return mode == QStringLiteral("time_desc") ? ta > tb : ta < tb;
        }
        return naturalLess(a.fileName(), b.fileName());
    };
    std::sort(folders.begin(), folders.end(), less);
    std::sort(files.begin(), files.end(), less);

    QVariantList folderList;
    folderList.reserve(folders.size());
    for (const QFileInfo &fi : folders) {
        QVariantMap item;
        item.insert(QStringLiteral("path"), QDir::toNativeSeparators(QDir::cleanPath(fi.absoluteFilePath())));
        item.insert(QStringLiteral("url"), QString());
        item.insert(QStringLiteral("name"), fi.fileName());
        item.insert(QStringLiteral("kind"), QStringLiteral("folder"));
        item.insert(QStringLiteral("size"), static_cast<qlonglong>(0));
        item.insert(QStringLiteral("mtimeMs"), static_cast<qlonglong>(fi.lastModified().toMSecsSinceEpoch()));
        item.insert(QStringLiteral("extension"), QString());
        folderList.append(item);
    }
    QVariantList mediaList;
    mediaList.reserve(files.size());
    for (const QFileInfo &fi : files) {
        QVariantMap item;
        item.insert(QStringLiteral("path"), QDir::toNativeSeparators(QDir::cleanPath(fi.absoluteFilePath())));
        item.insert(QStringLiteral("url"), QUrl::fromLocalFile(QDir::cleanPath(fi.absoluteFilePath())).toString());
        item.insert(QStringLiteral("name"), fi.fileName());
        item.insert(QStringLiteral("kind"), mediaKind(fi.fileName()));
        item.insert(QStringLiteral("size"), static_cast<qlonglong>(fi.size()));
        item.insert(QStringLiteral("mtimeMs"), static_cast<qlonglong>(fi.lastModified().toMSecsSinceEpoch()));
        item.insert(QStringLiteral("extension"), fi.suffix().toLower());
        mediaList.append(item);
    }
    out.insert(QStringLiteral("folders"), folderList);
    out.insert(QStringLiteral("media"), mediaList);
    return out;
}

bool FeelService::moveToRecycleBin(const QStringList &paths)
{
    if (paths.isEmpty())
        return false;
    std::wstring buffer;
    for (const QString &raw : paths) {
        const QString path = normalizePath(raw);
        if (path.isEmpty())
            continue;
        buffer += QDir::toNativeSeparators(path).toStdWString();
        buffer.push_back(L'\0');
    }
    if (buffer.empty())
        return false;
    buffer.push_back(L'\0');
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = buffer.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    const int rc = SHFileOperationW(&op);
    return rc == 0 && !op.fAnyOperationsAborted;
}

QString FeelService::formatDuration(qint64 ms)
{
    if (ms < 0)
        ms = 0;
    const qint64 totalSec = ms / 1000;
    const qint64 hours = totalSec / 3600;
    const qint64 minutes = (totalSec % 3600) / 60;
    const qint64 seconds = totalSec % 60;
    auto pad = [](qint64 v) {
        return v < 10 ? QStringLiteral("0%1").arg(v) : QString::number(v);
    };
    if (hours > 0)
        return QStringLiteral("%1:%2:%3").arg(hours).arg(pad(minutes), pad(seconds));
    return QStringLiteral("%1:%2").arg(minutes).arg(pad(seconds));
}

QString FeelService::imageFilter()
{
    return imageExtensions().join(QLatin1Char(';'));
}

QString FeelService::mediaFilter()
{
    QStringList all = imageExtensions();
    all += videoExtensions();
    all += audioExtensions();
    return all.join(QLatin1Char(';'));
}

QString FeelService::fileName() const
{
    if (m_filePath.isEmpty())
        return QString();
    return QFileInfo(m_filePath).fileName();
}

QString FeelService::currentLabel() const
{
    if (m_playlist.isEmpty() || m_currentIndex < 0 || m_currentIndex >= m_playlist.size())
        return QString();
    return QStringLiteral("%1 / %2").arg(m_currentIndex + 1).arg(m_playlist.size());
}

QUrl FeelService::imageUrl() const
{
    if (m_filePath.isEmpty() || m_mediaKind != QStringLiteral("image"))
        return QUrl();
    return QUrl::fromLocalFile(m_filePath);
}

void FeelService::setZoom(qreal value)
{
    setZoomInternal(value);
}

void FeelService::setZoomInternal(qreal value)
{
    const qreal clamped = qBound<qreal>(0.1, value, 8.0);
    if (qAbs(clamped - m_zoom) < 0.0001)
        return;
    m_zoom = clamped;
    emit zoomChanged();
}

void FeelService::zoomIn()
{
    setZoomInternal(m_zoom * 1.1);
}

void FeelService::zoomOut()
{
    setZoomInternal(m_zoom / 1.1);
}

void FeelService::resetZoom()
{
    setZoomInternal(1.0);
}

void FeelService::rotateLeft()
{
    setRotationInternal(m_rotation - 90);
}

void FeelService::rotateRight()
{
    setRotationInternal(m_rotation + 90);
}

void FeelService::setRotation(int degrees)
{
    setRotationInternal(degrees);
}

void FeelService::setRotationInternal(int degrees)
{
    int normalized = degrees % 360;
    if (normalized < 0)
        normalized += 360;
    if (normalized == m_rotation)
        return;
    m_rotation = normalized;
    if (m_store && !m_filePath.isEmpty())
        m_store->setRotation(m_filePath, normalized);
    emit rotationChanged();
}

void FeelService::setError(const QString &message)
{
    if (m_error == message)
        return;
    m_error = message;
    emit errorChanged();
}

void FeelService::setLoading(bool value)
{
    if (m_loading == value)
        return;
    m_loading = value;
    emit loadingChanged();
}

int FeelService::seekStepSec() const
{
    return m_settings ? m_settings->feelSeekStepSec() : 5;
}

void FeelService::setSeekStepSec(int value)
{
    if (!m_settings)
        return;
    m_settings->setFeelSeekStepSec(value);
    emit settingsChanged();
}

int FeelService::volumeStepPct() const
{
    return m_settings ? m_settings->feelVolumeStepPct() : 5;
}

void FeelService::setVolumeStepPct(int value)
{
    if (!m_settings)
        return;
    m_settings->setFeelVolumeStepPct(value);
    emit settingsChanged();
}

QString FeelService::playMode() const
{
    return m_settings ? m_settings->feelPlayMode() : QStringLiteral("list");
}

void FeelService::setPlayMode(const QString &value)
{
    if (!m_settings)
        return;
    m_settings->setFeelPlayMode(value);
    emit settingsChanged();
}

void FeelService::setFilterKind(const QString &value)
{
    const QString v = value.trimmed().toLower();
    static const QStringList allowed = {QStringLiteral("all"), QStringLiteral("image"),
                                        QStringLiteral("video"), QStringLiteral("audio"),
                                        QStringLiteral("favorite")};
    if (!allowed.contains(v) || m_filterKind == v)
        return;
    m_filterKind = v;
    emit filterChanged();
    rebuildLibrary();
}

void FeelService::setFilterExtension(const QString &value)
{
    QString v = value.trimmed().toLower();
    if (v.startsWith(QLatin1Char('.')))
        v.remove(0, 1);
    if (m_filterExtension == v)
        return;
    m_filterExtension = v;
    emit filterChanged();
    rebuildLibrary();
}

void FeelService::setSearchQuery(const QString &value)
{
    const QString v = value.trimmed();
    if (m_searchQuery == v)
        return;
    m_searchQuery = v;
    emit filterChanged();
    rebuildLibrary();
}

void FeelService::rebuildLibrary()
{
    QStringList exts;
    for (const QVariant &raw : m_allMedia) {
        const QString ext = raw.toMap().value(QStringLiteral("extension")).toString();
        if (!ext.isEmpty() && !exts.contains(ext))
            exts.append(ext);
    }
    std::sort(exts.begin(), exts.end());
    m_extensionOptions = exts;

    const QString libraryDir = !m_libraryPath.isEmpty() ? m_libraryPath : m_folderPath;
    const QString folderName = libraryDir.isEmpty() ? QString() : QFileInfo(libraryDir).fileName();
    QVariantList filtered;
    filtered.reserve(m_folders.size() + m_allMedia.size());
    // Folder cards sit before media; hidden by kind/extension/favorite filters.
    if (m_filterKind == QStringLiteral("all") && m_filterExtension.isEmpty()) {
        for (const QVariant &raw : m_folders) {
            const QVariantMap folder = raw.toMap();
            if (!m_searchQuery.isEmpty()
                && !folder.value(QStringLiteral("name")).toString().contains(m_searchQuery, Qt::CaseInsensitive))
                continue;
            filtered.append(raw);
        }
    }
    for (const QVariant &raw : m_allMedia) {
        const QVariantMap item = raw.toMap();
        const QString kind = item.value(QStringLiteral("kind")).toString();
        if (m_filterKind == QStringLiteral("favorite")) {
            if (!isPathFavorite(item.value(QStringLiteral("path")).toString()))
                continue;
        } else if (m_filterKind != QStringLiteral("all") && kind != m_filterKind) {
            continue;
        }
        if (!m_filterExtension.isEmpty()
            && item.value(QStringLiteral("extension")).toString() != m_filterExtension)
            continue;
        if (!m_searchQuery.isEmpty()) {
            const QString name = item.value(QStringLiteral("name")).toString();
            if (!name.contains(m_searchQuery, Qt::CaseInsensitive)
                && !folderName.contains(m_searchQuery, Qt::CaseInsensitive))
                continue;
        }
        filtered.append(raw);
    }
    m_libraryItems = filtered;
    pruneSelection();
    emit libraryChanged();
}

QString FeelService::sortMode() const
{
    return m_settings ? m_settings->feelSortMode() : QStringLiteral("name");
}

void FeelService::setSortMode(const QString &value)
{
    if (!m_settings)
        return;
    m_settings->setFeelSortMode(value);
    emit settingsChanged();
    const QString dir = !m_libraryPath.isEmpty() ? m_libraryPath : m_folderPath;
    if (!dir.isEmpty()) {
        const bool sameAsPlayback = !m_folderPath.isEmpty() && pathsEqual(dir, m_folderPath);
        startScan(dir, sameAsPlayback ? m_filePath : QString(), false, true, false, false);
    }
}

bool FeelService::ocrEnabled() const
{
    return m_settings ? m_settings->feelOcrEnabled() : true;
}

void FeelService::setOcrEnabled(bool value)
{
    if (!m_settings)
        return;
    m_settings->setFeelOcrEnabled(value);
    emit settingsChanged();
    if (!value && !m_searchQuery.isEmpty()) {
        m_searchQuery.clear();
        emit filterChanged();
        rebuildLibrary();
    }
}

bool FeelService::directDelete() const
{
    return m_settings ? m_settings->feelDirectDelete() : false;
}

void FeelService::setDirectDelete(bool value)
{
    if (!m_settings)
        return;
    m_settings->setFeelDirectDelete(value);
    emit settingsChanged();
}

void FeelService::setLastError(const QString &message)
{
    if (m_lastError == message)
        return;
    m_lastError = message;
    emit lastErrorChanged();
}

void FeelService::setCurrentFile(const QString &path)
{
    const QString norm = path.isEmpty() ? QString() : normalizePath(path);
    if (pathsEqual(norm, m_filePath) && norm.isEmpty() == m_filePath.isEmpty())
        return;
    m_filePath = norm;
    m_mediaKind = norm.isEmpty() ? QStringLiteral("none") : mediaKind(norm);
    const bool hadZoom = !qFuzzyCompare(m_zoom, 1.0);
    const int oldRotation = m_rotation;
    m_zoom = 1.0;
    m_rotation = (m_store && !norm.isEmpty()) ? m_store->rotation(norm) : 0;
    emit currentChanged();
    if (hadZoom)
        emit zoomChanged();
    if (oldRotation != m_rotation)
        emit rotationChanged();
    emit currentFavoriteChanged();
}

void FeelService::openPath(const QString &raw)
{
    const QString path = normalizePath(raw);
    if (path.isEmpty()) {
        setError(QStringLiteral("路径为空"));
        return;
    }
    const QFileInfo fi(path);
    if (!fi.exists()) {
        setError(QStringLiteral("文件不存在：") + path);
        return;
    }
    if (fi.isDir()) {
        openDirectory(path);
        return;
    }
    openFile(path);
}

bool FeelService::deleteFile(const QString &raw)
{
    const QString path = normalizePath(raw);
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        setError(QStringLiteral("文件不存在：") + path);
        return false;
    }
    const bool wasCurrent = pathsEqual(m_filePath, path);
    int idx = -1;
    for (int i = 0; i < m_playlist.size(); ++i) {
        if (pathsEqual(m_playlist.at(i).toMap().value(QStringLiteral("path")).toString(), path)) {
            idx = i;
            break;
        }
    }
    const int oldIndex = m_currentIndex;
    const QString oldFile = m_filePath;
    if (wasCurrent) {
        // Release the active image source before deleting the file.
        m_currentIndex = -1;
        setCurrentFile(QString());
        emit currentChanged();
    }
    if (!moveToRecycleBin({path})) {
        setError(QStringLiteral("无法删除：") + QFileInfo(path).fileName());
        if (wasCurrent) {
            m_currentIndex = oldIndex;
            setCurrentFile(oldFile);
            emit currentChanged();
        }
        return false;
    }
    if (idx >= 0) {
        m_playlist.removeAt(idx);
        emit playlistChanged();
    }
    for (int i = m_allMedia.size() - 1; i >= 0; --i) {
        if (pathsEqual(m_allMedia.at(i).toMap().value(QStringLiteral("path")).toString(), path))
            m_allMedia.removeAt(i);
    }
    for (int i = m_folders.size() - 1; i >= 0; --i) {
        if (pathsEqual(m_folders.at(i).toMap().value(QStringLiteral("path")).toString(), path))
            m_folders.removeAt(i);
    }
    for (int i = m_selectedPaths.size() - 1; i >= 0; --i) {
        if (pathsEqual(m_selectedPaths.at(i), path))
            m_selectedPaths.removeAt(i);
    }
    emit selectionChanged();
    if (m_store)
        m_store->removePath(path);
    reloadFavorites();
    rebuildLibrary();
    if (wasCurrent) {
        if (m_playlist.isEmpty()) {
            m_currentIndex = -1;
            setCurrentFile(QString());
        } else {
            openIndex(qBound(0, idx, m_playlist.size() - 1));
        }
        emit currentChanged();
    } else if (idx >= 0 && idx < m_currentIndex) {
        --m_currentIndex;
        emit currentChanged();
    }
    setError(QString());
    return true;
}

bool FeelService::deleteCurrent()
{
    if (m_filePath.isEmpty())
        return false;
    return deleteFile(m_filePath);
}

QStringList FeelService::favoritePaths() const
{
    return m_favoritePaths;
}

bool FeelService::isPathFavorite(const QString &path) const
{
    if (path.isEmpty())
        return false;
    for (const QString &fav : m_favoritePaths) {
        if (pathsEqual(fav, path))
            return true;
    }
    return false;
}

void FeelService::reloadFavorites()
{
    m_favoritePaths = m_store ? m_store->favoritePaths() : QStringList();
    emit favoritesChanged();
}

bool FeelService::isFavorite(const QString &path) const
{
    return isPathFavorite(normalizePath(path));
}

bool FeelService::toggleFavorite(const QString &rawPath)
{
    const QString path = normalizePath(rawPath);
    if (path.isEmpty())
        return false;
    const bool now = !isPathFavorite(path);
    if (m_store)
        m_store->setFavorite(path, now);
    reloadFavorites();
    if (pathsEqual(m_filePath, path))
        emit currentFavoriteChanged();
    if (m_filterKind == QStringLiteral("favorite"))
        rebuildLibrary();
    return now;
}

bool FeelService::renameFile(const QString &rawPath, const QString &rawNewName)
{
    const QString oldPath = normalizePath(rawPath);
    if (oldPath.isEmpty() || !QFileInfo::exists(oldPath)) {
        setLastError(QStringLiteral("文件不存在"));
        return false;
    }
    const QFileInfo oldInfo(oldPath);
    const QString newName = rawNewName.trimmed();
    if (!validFileName(newName)) {
        setLastError(QStringLiteral("文件名无效"));
        return false;
    }
    const bool isDir = oldInfo.isDir();
    if (!isDir && mediaKind(newName) == QStringLiteral("none")) {
        setLastError(QStringLiteral("不支持的媒体格式"));
        return false;
    }
    if (newName == oldInfo.fileName()) {
        setLastError(QString());
        return true;
    }
    const QString newPath = normalizePath(QDir(oldInfo.absolutePath()).filePath(newName));
    if (QFileInfo::exists(newPath)) {
        setLastError(QStringLiteral("同名项目已存在"));
        return false;
    }
    const QString sep = QString(QDir::separator());
    const QString oldPrefix = oldPath + sep;
    auto underOld = [&](const QString &p) {
        return !p.isEmpty()
            && (pathsEqual(p, oldPath)
                || (isDir && p.startsWith(oldPrefix, Qt::CaseInsensitive)));
    };
    auto rewrite = [&](const QString &p) {
        if (pathsEqual(p, oldPath))
            return newPath;
        if (isDir && p.startsWith(oldPrefix, Qt::CaseInsensitive))
            return newPath + p.mid(oldPath.size());
        return p;
    };
    const QString savedCurrent = m_filePath;
    const bool wasCurrent = pathsEqual(savedCurrent, oldPath);
    const bool affectedCurrent = underOld(m_filePath);
    if (affectedCurrent) {
        // Release the active media source before renaming.
        setCurrentFile(QString());
        emit currentChanged();
    }
    const bool ok = isDir ? QDir().rename(oldPath, newPath) : QFile::rename(oldPath, newPath);
    if (!ok) {
        if (affectedCurrent) {
            setCurrentFile(savedCurrent);
            emit currentChanged();
        }
        setLastError(QStringLiteral("无法重命名：文件可能被占用"));
        return false;
    }
    if (m_store) {
        if (isDir)
            m_store->renamePathPrefix(oldPath, newPath);
        else
            m_store->renamePath(oldPath, newPath);
    }
    if (isPathFavorite(oldPath))
        reloadFavorites();

    auto updateList = [&](QVariantList &list) {
        for (int i = 0; i < list.size(); ++i) {
            QVariantMap item = list.at(i).toMap();
            const QString oldItemPath = item.value(QStringLiteral("path")).toString();
            const QString newItemPath = rewrite(oldItemPath);
            if (newItemPath == oldItemPath)
                continue;
            item.insert(QStringLiteral("path"), newItemPath);
            if (!isDir)
                item.insert(QStringLiteral("url"), QUrl::fromLocalFile(newItemPath).toString());
            item.insert(QStringLiteral("name"), QFileInfo(newItemPath).fileName());
            if (!isDir) {
                item.insert(QStringLiteral("extension"), QFileInfo(newItemPath).suffix().toLower());
                item.insert(QStringLiteral("kind"), mediaKind(newItemPath));
            }
            list[i] = item;
        }
    };
    updateList(m_allMedia);
    updateList(m_playlist);
    updateList(m_folders);
    emit playlistChanged();
    if (isDir) {
        const QString newLib = rewrite(m_libraryPath);
        if (newLib != m_libraryPath) {
            m_libraryPath = newLib;
            emit libraryPathChanged();
        }
        for (int i = 0; i < m_history.size(); ++i)
            m_history[i] = rewrite(m_history.at(i));
        const QString newFolder = rewrite(m_folderPath);
        if (newFolder != m_folderPath) {
            m_folderPath = newFolder;
            emit folderChanged();
        }
        emit historyChanged();
    }
    rebuildLibrary();
    if (affectedCurrent && !wasCurrent) {
        const QString target = rewrite(savedCurrent);
        m_currentIndex = -1;
        setCurrentFile(target);
        emit currentChanged();
    }
    if (wasCurrent) {
        int idx = -1;
        for (int i = 0; i < m_playlist.size(); ++i) {
            if (pathsEqual(m_playlist.at(i).toMap().value(QStringLiteral("path")).toString(), newPath)) {
                idx = i;
                break;
            }
        }
        m_currentIndex = idx;
        setCurrentFile(newPath);
        emit currentChanged();
    }
    setLastError(QString());
    setError(QString());
    return true;
}

bool FeelService::isPathSelected(const QString &path) const
{
    if (path.isEmpty())
        return false;
    for (const QString &sp : m_selectedPaths) {
        if (pathsEqual(sp, path))
            return true;
    }
    return false;
}

void FeelService::pruneSelection()
{
    if (m_selectedPaths.isEmpty() || m_marqueeAnchor >= 0)
        return;
    QStringList kept;
    for (const QString &sp : m_selectedPaths) {
        for (const QVariant &raw : m_libraryItems) {
            if (pathsEqual(raw.toMap().value(QStringLiteral("path")).toString(), sp)) {
                kept.append(sp);
                break;
            }
        }
    }
    if (kept.size() != m_selectedPaths.size()) {
        m_selectedPaths = kept;
        emit selectionChanged();
    }
}

void FeelService::setSelectionMode(bool on)
{
    if (m_selectionMode == on)
        return;
    m_selectionMode = on;
    if (!on) {
        m_selectedPaths.clear();
        m_marqueeAnchor = -1;
        m_marqueeBase.clear();
    }
    emit selectionChanged();
}

void FeelService::clearSelection()
{
    if (m_selectedPaths.isEmpty())
        return;
    m_selectedPaths.clear();
    emit selectionChanged();
}

void FeelService::toggleSelectionAt(int index)
{
    if (index < 0 || index >= m_libraryItems.size())
        return;
    const QString path = m_libraryItems.at(index).toMap().value(QStringLiteral("path")).toString();
    if (path.isEmpty())
        return;
    if (!m_selectionMode) {
        m_selectionMode = true;
        emit selectionChanged();
    }
    bool removed = false;
    for (int i = m_selectedPaths.size() - 1; i >= 0; --i) {
        if (pathsEqual(m_selectedPaths.at(i), path)) {
            m_selectedPaths.removeAt(i);
            removed = true;
        }
    }
    if (!removed)
        m_selectedPaths.append(path);
    emit selectionChanged();
}

void FeelService::toggleSelectAll()
{
    if (m_libraryItems.isEmpty())
        return;
    if (!m_selectionMode) {
        m_selectionMode = true;
        emit selectionChanged();
    }
    bool all = true;
    for (const QVariant &raw : m_libraryItems) {
        if (!isPathSelected(raw.toMap().value(QStringLiteral("path")).toString())) {
            all = false;
            break;
        }
    }
    m_selectedPaths.clear();
    if (!all) {
        for (const QVariant &raw : m_libraryItems)
            m_selectedPaths.append(raw.toMap().value(QStringLiteral("path")).toString());
    }
    emit selectionChanged();
}

void FeelService::beginMarquee(int anchorIndex)
{
    if (anchorIndex < 0 || anchorIndex >= m_libraryItems.size()) {
        m_marqueeAnchor = -1;
        return;
    }
    if (!m_selectionMode) {
        m_selectionMode = true;
        emit selectionChanged();
    }
    m_marqueeAnchor = anchorIndex;
    m_marqueeBase = m_selectedPaths;
    const QString anchorPath = m_libraryItems.at(anchorIndex).toMap().value(QStringLiteral("path")).toString();
    m_marqueeAdd = !isPathSelected(anchorPath);
}

void FeelService::updateMarquee(int currentIndex)
{
    if (m_marqueeAnchor < 0 || m_marqueeAnchor >= m_libraryItems.size())
        return;
    if (m_libraryItems.isEmpty())
        return;
    currentIndex = qBound(0, currentIndex, m_libraryItems.size() - 1);
    m_selectedPaths = m_marqueeBase;
    const int lo = qMin(m_marqueeAnchor, currentIndex);
    const int hi = qMax(m_marqueeAnchor, currentIndex);
    for (int i = lo; i <= hi; ++i) {
        const QString path = m_libraryItems.at(i).toMap().value(QStringLiteral("path")).toString();
        if (path.isEmpty())
            continue;
        if (m_marqueeAdd) {
            if (!isPathSelected(path))
                m_selectedPaths.append(path);
        } else {
            for (int j = m_selectedPaths.size() - 1; j >= 0; --j) {
                if (pathsEqual(m_selectedPaths.at(j), path))
                    m_selectedPaths.removeAt(j);
            }
        }
    }
    emit selectionChanged();
}

void FeelService::endMarquee()
{
    m_marqueeAnchor = -1;
    m_marqueeBase.clear();
}

bool FeelService::deleteSelected()
{
    const QStringList targets = m_selectedPaths;
    if (targets.isEmpty())
        return false;
    const QString sep = QString(QDir::separator());
    auto covered = [&](const QString &p) {
        for (const QString &t : targets) {
            if (pathsEqual(p, t))
                return true;
            if (p.startsWith(t + sep, Qt::CaseInsensitive))
                return true;
        }
        return false;
    };
    const QString savedCurrent = m_filePath;
    const int savedIndex = m_currentIndex;
    const bool wasCurrent = !savedCurrent.isEmpty() && covered(savedCurrent);
    if (wasCurrent) {
        setCurrentFile(QString());
        emit currentChanged();
    }
    if (!moveToRecycleBin(targets)) {
        if (wasCurrent) {
            m_currentIndex = savedIndex;
            setCurrentFile(savedCurrent);
            emit currentChanged();
        }
        setError(QStringLiteral("无法删除选中的项目"));
        return false;
    }
    for (int i = m_allMedia.size() - 1; i >= 0; --i) {
        if (covered(m_allMedia.at(i).toMap().value(QStringLiteral("path")).toString()))
            m_allMedia.removeAt(i);
    }
    for (int i = m_folders.size() - 1; i >= 0; --i) {
        if (covered(m_folders.at(i).toMap().value(QStringLiteral("path")).toString()))
            m_folders.removeAt(i);
    }
    if (m_store) {
        for (const QString &t : targets)
            m_store->removePath(t);
    }
    QVariantList newPlaylist;
    for (int i = 0; i < m_playlist.size(); ++i) {
        const QString p = m_playlist.at(i).toMap().value(QStringLiteral("path")).toString();
        if (!covered(p))
            newPlaylist.append(m_playlist.at(i));
    }
    if (newPlaylist.size() != m_playlist.size()) {
        m_playlist = newPlaylist;
        emit playlistChanged();
    }
    if (wasCurrent) {
        if (m_playlist.isEmpty()) {
            m_currentIndex = -1;
            setCurrentFile(QString());
        } else {
            m_currentIndex = qBound(0, savedIndex, m_playlist.size() - 1);
            setCurrentFile(m_playlist.at(m_currentIndex).toMap().value(QStringLiteral("path")).toString());
        }
        emit currentChanged();
    } else if (!savedCurrent.isEmpty()) {
        int idx = -1;
        for (int i = 0; i < m_playlist.size(); ++i) {
            if (pathsEqual(m_playlist.at(i).toMap().value(QStringLiteral("path")).toString(), savedCurrent)) {
                idx = i;
                break;
            }
        }
        m_currentIndex = idx;
        emit currentChanged();
    }
    m_selectedPaths.clear();
    m_selectionMode = false;
    m_marqueeAnchor = -1;
    m_marqueeBase.clear();
    emit selectionChanged();
    reloadFavorites();
    rebuildLibrary();
    setError(QString());
    return true;
}

void FeelService::requestMoveTarget()
{
    if (m_selectedPaths.isEmpty()) {
        setLastError(QStringLiteral("请先选择要移动的项目"));
        return;
    }
    emit pickerRequested(QStringLiteral("pickFolder"), QString(),
                         m_libraryPath.isEmpty() ? m_folderPath : m_libraryPath,
                         QStringLiteral("feel.moveTarget"));
}

bool FeelService::moveSelectedTo(const QString &rawDest)
{
    const QString dest = normalizePath(rawDest);
    if (m_selectedPaths.isEmpty()) {
        setLastError(QStringLiteral("请先选择要移动的项目"));
        return false;
    }
    if (dest.isEmpty() || !QFileInfo(dest).isDir()) {
        setLastError(QStringLiteral("目标文件夹不存在"));
        return false;
    }
    const QString sep = QString(QDir::separator());
    struct MovePlan {
        QString src;
        QString dst;
        bool isDir;
    };
    QList<MovePlan> plans;
    QSet<QString> reserved;
    for (const QString &raw : m_selectedPaths) {
        const QString src = normalizePath(raw);
        if (src.isEmpty() || !QFileInfo::exists(src))
            continue;
        const QFileInfo fi(src);
        const bool isDir = fi.isDir();
        if (pathsEqual(fi.absolutePath(), dest))
            continue;
        if (isDir && (pathsEqual(dest, src) || dest.startsWith(src + sep, Qt::CaseInsensitive))) {
            setLastError(QStringLiteral("不能把文件夹移入自身或其子文件夹"));
            return false;
        }
        const QString targetName = uniqueMoveName(dest, fi.fileName(), isDir, reserved);
        reserved.insert(targetName.toLower());
        plans.append({src, normalizePath(QDir(dest).filePath(targetName)), isDir});
    }
    if (plans.isEmpty()) {
        setLastError(QString());
        return true;
    }
    auto inPlan = [&](const QString &p) {
        for (const MovePlan &pl : plans) {
            if (pathsEqual(p, pl.src))
                return true;
            if (pl.isDir && p.startsWith(pl.src + sep, Qt::CaseInsensitive))
                return true;
        }
        return false;
    };
    auto mapPath = [&](const QString &p) {
        for (const MovePlan &pl : plans) {
            if (pathsEqual(p, pl.src))
                return pl.dst;
            if (pl.isDir && p.startsWith(pl.src + sep, Qt::CaseInsensitive))
                return pl.dst + p.mid(pl.src.size());
        }
        return p;
    };
    const QString savedCurrent = m_filePath;
    const bool wasCurrent = !savedCurrent.isEmpty() && inPlan(savedCurrent);
    if (wasCurrent) {
        setCurrentFile(QString());
        emit currentChanged();
    }
    auto moveOne = [](const QString &src, const QString &dst) {
        if (QFileInfo(src).isDir()) {
            if (QDir().rename(src, dst))
                return true;
        } else if (QFile::rename(src, dst)) {
            return true;
        }
        std::wstring from = QDir::toNativeSeparators(src).toStdWString();
        from.push_back(L'\0');
        from.push_back(L'\0');
        std::wstring to = QDir::toNativeSeparators(dst).toStdWString();
        to.push_back(L'\0');
        to.push_back(L'\0');
        SHFILEOPSTRUCTW op{};
        op.wFunc = FO_MOVE;
        op.pFrom = from.c_str();
        op.pTo = to.c_str();
        op.fFlags = FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR | FOF_SILENT | FOF_NOERRORUI;
        const int rc = SHFileOperationW(&op);
        return rc == 0 && !op.fAnyOperationsAborted;
    };
    bool allOk = true;
    bool movedAny = false;
    for (const MovePlan &pl : plans) {
        if (!moveOne(pl.src, pl.dst)) {
            allOk = false;
            continue;
        }
        movedAny = true;
        if (m_store) {
            if (pl.isDir)
                m_store->renamePathPrefix(pl.src, pl.dst);
            else
                m_store->renamePath(pl.src, pl.dst);
        }
        auto removeFrom = [&](QVariantList &list) {
            for (int i = list.size() - 1; i >= 0; --i) {
                const QString p = list.at(i).toMap().value(QStringLiteral("path")).toString();
                if (pathsEqual(p, pl.src)
                    || (pl.isDir && p.startsWith(pl.src + sep, Qt::CaseInsensitive)))
                    list.removeAt(i);
            }
        };
        removeFrom(m_allMedia);
        removeFrom(m_folders);
        removeFrom(m_playlist);
    }
    if (movedAny)
        emit playlistChanged();
    if (wasCurrent) {
        const QString target = mapPath(savedCurrent);
        m_currentIndex = -1;
        if (QFileInfo::exists(target))
            setCurrentFile(target);
        emit currentChanged();
    } else if (!savedCurrent.isEmpty()) {
        m_currentIndex = -1;
        for (int i = 0; i < m_playlist.size(); ++i) {
            if (pathsEqual(m_playlist.at(i).toMap().value(QStringLiteral("path")).toString(), savedCurrent)) {
                m_currentIndex = i;
                break;
            }
        }
        emit currentChanged();
    }
    m_selectedPaths.clear();
    m_selectionMode = false;
    m_marqueeAnchor = -1;
    m_marqueeBase.clear();
    emit selectionChanged();
    reloadFavorites();
    rebuildLibrary();
    if (!allOk) {
        setError(QStringLiteral("部分项目移动失败"));
        setLastError(QStringLiteral("部分项目移动失败"));
        return false;
    }
    setError(QString());
    setLastError(QString());
    if (!m_libraryPath.isEmpty())
        startScan(m_libraryPath, QString(), false, true, false, false);
    return true;
}

QString FeelService::openSelected()
{
    if (m_selectedPaths.size() != 1)
        return QString();
    const QString target = m_selectedPaths.at(0);
    for (int i = 0; i < m_libraryItems.size(); ++i) {
        const QVariantMap item = m_libraryItems.at(i).toMap();
        if (!pathsEqual(item.value(QStringLiteral("path")).toString(), target))
            continue;
        if (item.value(QStringLiteral("kind")).toString() == QStringLiteral("folder")) {
            navigateLibrary(target);
            return QStringLiteral("folder");
        }
        openLibraryIndex(i);
        return QStringLiteral("media");
    }
    return QString();
}

void FeelService::openFile(const QString &raw)
{
    const QString path = normalizePath(raw);
    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile()) {
        setError(QStringLiteral("文件不存在：") + path);
        return;
    }
    if (!isMediaPath(path)) {
        setError(QStringLiteral("不支持的媒体格式"));
        return;
    }
    setError(QString());
    m_currentIndex = -1;
    setCurrentFile(path);
    startScan(fi.absolutePath(), path, false, true, true, true);
}

void FeelService::openDirectory(const QString &raw)
{
    const QString path = normalizePath(raw);
    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isDir()) {
        setError(QStringLiteral("文件夹不存在：") + path);
        return;
    }
    setError(QString());
    startScan(fi.absoluteFilePath(), QString(), true, false, true, true);
}

void FeelService::browseFolder(const QString &raw)
{
    navigateLibrary(raw);
}

void FeelService::navigateLibrary(const QString &raw)
{
    const QString path = normalizePath(raw);
    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isDir()) {
        setError(QStringLiteral("文件夹不存在：") + path);
        return;
    }
    setError(QString());
    startScan(fi.absoluteFilePath(), QString(), false, true, true, true);
}

bool FeelService::canGoBack() const
{
    for (int i = m_historyIndex - 1; i >= 0; --i) {
        if (QFileInfo(m_history.at(i)).isDir())
            return true;
    }
    return false;
}

bool FeelService::canGoForward() const
{
    for (int i = m_historyIndex + 1; i < m_history.size(); ++i) {
        if (QFileInfo(m_history.at(i)).isDir())
            return true;
    }
    return false;
}

void FeelService::goBack()
{
    int i = m_historyIndex - 1;
    while (i >= 0 && !QFileInfo(m_history.at(i)).isDir())
        --i;
    if (i < 0)
        return;
    m_historyIndex = i;
    emit historyChanged();
    setError(QString());
    startScan(m_history.at(i), QString(), false, true, true, false);
}

void FeelService::goForward()
{
    int i = m_historyIndex + 1;
    while (i < m_history.size() && !QFileInfo(m_history.at(i)).isDir())
        ++i;
    if (i >= m_history.size())
        return;
    m_historyIndex = i;
    emit historyChanged();
    setError(QString());
    startScan(m_history.at(i), QString(), false, true, true, false);
}

void FeelService::requestOpenFile()
{
    emit pickerRequested(QStringLiteral("openFile"), mediaFilter(),
                         m_libraryPath.isEmpty() ? m_folderPath : m_libraryPath,
                         QStringLiteral("feel.openFile"));
}

void FeelService::requestOpenFolder()
{
    emit pickerRequested(QStringLiteral("pickFolder"), QString(),
                         m_libraryPath.isEmpty() ? m_folderPath : m_libraryPath,
                         QStringLiteral("feel.openFolder"));
}

void FeelService::refresh()
{
    const QString dir = !m_libraryPath.isEmpty() ? m_libraryPath : m_folderPath;
    if (dir.isEmpty()) {
        ++m_requestId;
        setLoading(false);
        setError(QStringLiteral("尚未打开文件夹"));
        return;
    }
    const bool sameAsPlayback = !m_folderPath.isEmpty() && pathsEqual(dir, m_folderPath);
    startScan(dir, sameAsPlayback ? m_filePath : QString(), false, true, false, false);
}

void FeelService::next()
{
    if (m_playlist.isEmpty())
        return;
    int idx = m_currentIndex;
    if (idx < 0)
        idx = 0;
    else
        idx = (idx + 1) % m_playlist.size();
    openIndex(idx);
}

void FeelService::previous()
{
    if (m_playlist.isEmpty())
        return;
    int idx = m_currentIndex;
    if (idx < 0)
        idx = m_playlist.size() - 1;
    else
        idx = (idx - 1 + m_playlist.size()) % m_playlist.size();
    openIndex(idx);
}

void FeelService::openIndex(int index)
{
    if (index < 0 || index >= m_playlist.size())
        return;
    const QString path = m_playlist.at(index).toMap().value(QStringLiteral("path")).toString();
    m_currentIndex = index;
    setError(QString());
    setCurrentFile(path);
    emit currentChanged();
}

QString FeelService::currentPathFromPlaylist() const
{
    if (m_currentIndex < 0 || m_currentIndex >= m_playlist.size())
        return QString();
    return m_playlist.at(m_currentIndex).toMap().value(QStringLiteral("path")).toString();
}

void FeelService::openLibraryIndex(int index)
{
    if (index < 0 || index >= m_libraryItems.size())
        return;
    const QVariantMap chosen = m_libraryItems.at(index).toMap();
    const QString path = chosen.value(QStringLiteral("path")).toString();
    if (chosen.value(QStringLiteral("kind")).toString() == QStringLiteral("folder")) {
        navigateLibrary(path);
        return;
    }
    if (mediaKind(path) == QStringLiteral("none"))
        return;
    // Queue = current filtered result; fall back to the full directory list if needed.
    QVariantList queue;
    queue.reserve(m_libraryItems.size());
    for (const QVariant &raw : m_libraryItems) {
        if (raw.toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("folder"))
            continue;
        if (raw.toMap().value(QStringLiteral("kind")).toString() != QStringLiteral("none"))
            queue.append(raw);
    }
    int idx = -1;
    for (int i = 0; i < queue.size(); ++i) {
        if (pathsEqual(queue.at(i).toMap().value(QStringLiteral("path")).toString(), path)) {
            idx = i;
            break;
        }
    }
    if (idx < 0) {
        queue = m_allMedia;
        for (int i = 0; i < queue.size(); ++i) {
            if (pathsEqual(queue.at(i).toMap().value(QStringLiteral("path")).toString(), path)) {
                idx = i;
                break;
            }
        }
    }
    if (idx < 0)
        return;
    bool same = queue.size() == m_playlist.size();
    if (same) {
        for (int i = 0; i < queue.size(); ++i) {
            if (!pathsEqual(queue.at(i).toMap().value(QStringLiteral("path")).toString(),
                            m_playlist.at(i).toMap().value(QStringLiteral("path")).toString())) {
                same = false;
                break;
            }
        }
    }
    if (!same) {
        m_playlist = queue;
        emit playlistChanged();
    }
    m_currentIndex = idx;
    setError(QString());
    setCurrentFile(path);
    emit currentChanged();
}

void FeelService::pushLibraryHistory(const QString &dir)
{
    const QString norm = QDir::toNativeSeparators(QDir::cleanPath(dir));
    if (norm.isEmpty())
        return;
    if (m_historyIndex >= 0 && m_historyIndex < m_history.size()
        && pathsEqual(m_history.at(m_historyIndex), norm)) {
        return;
    }
    while (m_history.size() > m_historyIndex + 1)
        m_history.removeLast();
    m_history.append(norm);
    while (m_history.size() > 50)
        m_history.removeFirst();
    m_historyIndex = m_history.size() - 1;
    emit historyChanged();
}

void FeelService::startVideoThumbnails(int generation, const QVariantList &media)
{
    if (media.isEmpty() || m_thumbDir.isEmpty())
        return;
    QVariantList jobs;
    for (const QVariant &raw : media) {
        const QVariantMap item = raw.toMap();
        if (item.value(QStringLiteral("kind")).toString() != QStringLiteral("video"))
            continue;
        const QString path = item.value(QStringLiteral("path")).toString();
        const QFileInfo fi(path);
        const QString sig = path.toLower() + QLatin1Char('|')
            + QString::number(fi.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|')
            + QString::number(fi.size()) + QStringLiteral("|320x180");
        const QString key = QString::fromLatin1(
            QCryptographicHash::hash(sig.toUtf8(), QCryptographicHash::Sha1).toHex());
        const QString cachePath = QDir(m_thumbDir).filePath(key + QStringLiteral(".png"));
        QVariantMap job;
        job.insert(QStringLiteral("path"), path);
        job.insert(QStringLiteral("cache"), cachePath);
        job.insert(QStringLiteral("url"), QUrl::fromLocalFile(cachePath).toString());
        jobs.append(job);
    }
    if (jobs.isEmpty())
        return;
    const std::shared_ptr<std::atomic<bool>> alive = m_alive;
    QThreadPool::globalInstance()->start([this, alive, generation, jobs]() {
        QVariantList updates;
        for (const QVariant &v : jobs) {
            if (!alive || !alive->load())
                return;
            const QVariantMap job = v.toMap();
            const QString cachePath = job.value(QStringLiteral("cache")).toString();
            if (!QFileInfo::exists(cachePath)) {
                const QImage source = FileManagerService::shellThumbnail(
                    job.value(QStringLiteral("path")).toString(), 320);
                if (source.isNull())
                    continue;
                const QImage scaled = source.scaled(320, 180, Qt::KeepAspectRatioByExpanding,
                                                    Qt::SmoothTransformation);
                QImage out(320, 180, QImage::Format_ARGB32_Premultiplied);
                out.fill(Qt::transparent);
                QPainter p(&out);
                p.drawImage((320 - scaled.width()) / 2, (180 - scaled.height()) / 2, scaled);
                p.end();
                if (!out.save(cachePath, "PNG"))
                    continue;
            }
            QVariantMap upd;
            upd.insert(QStringLiteral("path"), job.value(QStringLiteral("path")));
            upd.insert(QStringLiteral("url"), job.value(QStringLiteral("url")));
            updates.append(upd);
        }
        if (!alive || !alive->load() || updates.isEmpty())
            return;
        QMetaObject::invokeMethod(
            this,
            [this, alive, generation, updates]() {
                if (!alive || !alive->load() || generation != m_requestId)
                    return;
                bool changed = false;
                for (const QVariant &v : updates) {
                    const QVariantMap upd = v.toMap();
                    for (int i = 0; i < m_allMedia.size(); ++i) {
                        QVariantMap item = m_allMedia.at(i).toMap();
                        if (!pathsEqual(item.value(QStringLiteral("path")).toString(),
                                        upd.value(QStringLiteral("path")).toString()))
                            continue;
                        if (item.value(QStringLiteral("thumb")).toBool()
                            && item.value(QStringLiteral("url")).toString()
                                == upd.value(QStringLiteral("url")).toString())
                            continue;
                        item.insert(QStringLiteral("url"), upd.value(QStringLiteral("url")));
                        item.insert(QStringLiteral("thumb"), true);
                        m_allMedia[i] = item;
                        changed = true;
                        break;
                    }
                }
                if (changed)
                    rebuildLibrary();
            },
            Qt::QueuedConnection);
    });
}

void FeelService::startScan(const QString &dir, const QString &selectPath, bool openFirst,
                            bool keepCurrent, bool navigateLibrary, bool pushHistory)
{
    const int generation = ++m_requestId;
    setLoading(true);
    if (!keepCurrent)
        setError(QString());
    const QString sortMode = m_settings ? m_settings->feelSortMode() : QStringLiteral("name");
    const QString normalizedDir = normalizePath(dir);
    const std::shared_ptr<std::atomic<bool>> alive = m_alive;
    QThreadPool::globalInstance()->start(
        [this, alive, generation, normalizedDir, selectPath, openFirst, keepCurrent, navigateLibrary,
         pushHistory, sortMode]() {
            const QVariantMap result = scanDirectory(normalizedDir, sortMode);
            if (!alive || !alive->load())
                return;
            QMetaObject::invokeMethod(
                this,
                [this, alive, generation, normalizedDir, selectPath, openFirst, keepCurrent,
                 navigateLibrary, pushHistory, result]() {
                    if (!alive || !alive->load())
                        return;
                    applyScanResult(generation, normalizedDir, selectPath, openFirst, keepCurrent,
                                    navigateLibrary, pushHistory, result);
                },
                Qt::QueuedConnection);
        });
}

void FeelService::applyScanResult(int generation, const QString &dir, const QString &selectPath,
                                  bool openFirst, bool keepCurrent, bool navigateLibrary,
                                  bool pushHistory, const QVariantMap &result)
{
    if (generation != m_requestId)
        return;
    setLoading(false);
    const QVariantList folders = result.value(QStringLiteral("folders")).toList();
    const QVariantList media = result.value(QStringLiteral("media")).toList();
    const QString cleanDir = QDir::toNativeSeparators(QDir::cleanPath(dir));
    if (openFirst && media.isEmpty()) {
        if (navigateLibrary) {
            m_libraryPath = cleanDir;
            if (pushHistory)
                pushLibraryHistory(cleanDir);
            m_folders = folders;
            m_allMedia = media;
            emit libraryPathChanged();
            rebuildLibrary();
        }
        setError(QStringLiteral("此文件夹没有媒体文件"));
        return;
    }
    m_folderPath = cleanDir;
    emit folderChanged();
    m_folders = folders;
    m_allMedia = media;
    if (navigateLibrary) {
        m_libraryPath = cleanDir;
        if (pushHistory)
            pushLibraryHistory(cleanDir);
        emit libraryPathChanged();
    }
    const bool shouldLoadQueue =
        openFirst || !keepCurrent || !selectPath.isEmpty() || !media.isEmpty();
    if (shouldLoadQueue) {
        m_playlist = media;
        emit playlistChanged();
    }
    rebuildLibrary();
    startVideoThumbnails(generation, media);
    setError(QString());

    if (!selectPath.isEmpty()) {
        int idx = -1;
        for (int i = 0; i < m_playlist.size(); ++i) {
            if (pathsEqual(m_playlist.at(i).toMap().value(QStringLiteral("path")).toString(), selectPath)) {
                idx = i;
                break;
            }
        }
        m_currentIndex = idx;
        if (idx >= 0) {
            const QString path = m_playlist.at(idx).toMap().value(QStringLiteral("path")).toString();
            setCurrentFile(path);
        } else {
            setCurrentFile(QString());
            setError(QStringLiteral("文件不在当前文件夹"));
        }
    } else if (openFirst) {
        m_currentIndex = 0;
        setCurrentFile(m_playlist.first().toMap().value(QStringLiteral("path")).toString());
    } else {
        m_currentIndex = -1;
        if (!keepCurrent)
            setCurrentFile(QString());
    }
    emit currentChanged();
}

void FeelService::buildActions()
{
    m_actions = {
        {QStringLiteral("global.openFile"), QStringLiteral("全局"), QStringLiteral("global"),
         QStringLiteral("打开文件"), QStringLiteral("Ctrl+O"), true},
        {QStringLiteral("global.openFolder"), QStringLiteral("全局"), QStringLiteral("global"),
         QStringLiteral("打开文件夹"), QStringLiteral("Ctrl+Shift+O"), true},
        {QStringLiteral("global.tabPlay"), QStringLiteral("全局"), QStringLiteral("global"),
         QStringLiteral("播放页"), QStringLiteral("Ctrl+1"), true},
        {QStringLiteral("global.tabLibrary"), QStringLiteral("全局"), QStringLiteral("global"),
         QStringLiteral("资料库"), QStringLiteral("Ctrl+2"), true},
        {QStringLiteral("global.tabSettings"), QStringLiteral("全局"), QStringLiteral("global"),
         QStringLiteral("设置页"), QStringLiteral("Ctrl+3"), true},
        {QStringLiteral("global.tabHelp"), QStringLiteral("全局"), QStringLiteral("global"),
         QStringLiteral("帮助页"), QStringLiteral("Ctrl+4"), true},
        {QStringLiteral("global.fullscreen"), QStringLiteral("全局"), QStringLiteral("global"),
         QStringLiteral("全屏"), QStringLiteral("F"), true},
        {QStringLiteral("global.esc"), QStringLiteral("全局"), QStringLiteral("global"),
         QStringLiteral("退出全屏 / 关闭浮层"), QStringLiteral("Esc"), true},

        {QStringLiteral("play.toggle"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("播放 / 暂停"), QStringLiteral("Space"), false},
        {QStringLiteral("play.seekBack"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("快退（非视频为上一个）"), QStringLiteral("Left"), true},
        {QStringLiteral("play.seekForward"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("快进（非视频为下一个）"), QStringLiteral("Right"), true},
        {QStringLiteral("play.prev"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("上一个"), QStringLiteral("Ctrl+Left"), true},
        {QStringLiteral("play.next"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("下一个"), QStringLiteral("Ctrl+Right"), true},
        {QStringLiteral("play.volumeUp"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("音量 +"), QStringLiteral("Up"), false},
        {QStringLiteral("play.volumeDown"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("音量 -"), QStringLiteral("Down"), false},
        {QStringLiteral("play.mode"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("切换播放模式"), QStringLiteral("M"), false},
        {QStringLiteral("play.speedDown"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("减速"), QStringLiteral("["), false},
        {QStringLiteral("play.speedUp"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("加速"), QStringLiteral("]"), false},
        {QStringLiteral("play.favorite"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("收藏"), QStringLiteral("E"), true},
        {QStringLiteral("play.bookmark"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("添加书签"), QStringLiteral("B"), false},
        {QStringLiteral("play.drawer"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("播放列表"), QStringLiteral("I"), true},
        {QStringLiteral("play.delete"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("删除当前文件"), QStringLiteral("Del"), true},
        {QStringLiteral("play.rotateLeft"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("向左旋转"), QStringLiteral("Ctrl+L"), true},
        {QStringLiteral("play.rotateRight"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("向右旋转"), QStringLiteral("Ctrl+R"), true},
        {QStringLiteral("play.zoomIn"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("放大"), QStringLiteral("="), true},
        {QStringLiteral("play.zoomOut"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("缩小"), QStringLiteral("-"), true},
        {QStringLiteral("play.zoomReset"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("重置缩放"), QStringLiteral("Ctrl+0"), true},

        {QStringLiteral("lib.refresh"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("刷新"), QStringLiteral("F5"), true},
        {QStringLiteral("lib.back"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("返回"), QStringLiteral("Alt+Left"), true},
        {QStringLiteral("lib.forward"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("前进"), QStringLiteral("Alt+Right"), true},
        {QStringLiteral("lib.move"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("移入文件夹"), QStringLiteral("F7"), true},
        {QStringLiteral("lib.search"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("搜索"), QStringLiteral("Ctrl+F"), true},
        {QStringLiteral("lib.open"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("打开选中"), QStringLiteral("Enter"), true},
        {QStringLiteral("lib.selectAll"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("全选"), QStringLiteral("Ctrl+A"), true},
        {QStringLiteral("lib.rename"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("重命名"), QStringLiteral("F2"), true},
        {QStringLiteral("lib.delete"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("删除选中"), QStringLiteral("Del"), true},
    };
}

QString FeelService::actionSequence(const ActionDef &def) const
{
    const auto it = m_overrides.constFind(def.id);
    if (it != m_overrides.constEnd() && !it.value().isEmpty())
        return it.value();
    return def.defaultSequence;
}

void FeelService::loadShortcutOverrides()
{
    m_overrides.clear();
    if (!m_settings)
        return;
    const QStringList entries = m_settings->feelShortcuts();
    for (const QString &entry : entries) {
        const int eq = entry.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const QString id = entry.left(eq).trimmed();
        const QString seq = normalizeSequence(entry.mid(eq + 1));
        if (!id.isEmpty() && !seq.isEmpty())
            m_overrides.insert(id, seq);
    }
}

void FeelService::persistShortcutOverrides()
{
    if (!m_settings)
        return;
    QStringList entries;
    for (auto it = m_overrides.constBegin(); it != m_overrides.constEnd(); ++it)
        entries.append(it.key() + QLatin1Char('=') + it.value());
    m_settings->setFeelShortcuts(entries);
}

void FeelService::rebuildShortcuts()
{
    QVariantList list;
    for (const ActionDef &def : m_actions) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), def.id);
        item.insert(QStringLiteral("group"), def.group);
        item.insert(QStringLiteral("context"), def.context);
        item.insert(QStringLiteral("label"), def.label);
        item.insert(QStringLiteral("sequence"), actionSequence(def));
        item.insert(QStringLiteral("defaultSequence"), def.defaultSequence);
        item.insert(QStringLiteral("implemented"), def.implemented);
        list.append(item);
    }
    m_shortcuts = list;
    emit shortcutsChanged();
}

QString FeelService::sequenceFor(const QString &id) const
{
    for (const ActionDef &def : m_actions) {
        if (def.id == id)
            return actionSequence(def);
    }
    return QString();
}

bool FeelService::isImplemented(const QString &id) const
{
    for (const ActionDef &def : m_actions) {
        if (def.id == id)
            return def.implemented;
    }
    return false;
}

bool FeelService::rebindAction(const QString &id, const QString &sequence)
{
    int target = -1;
    for (int i = 0; i < m_actions.size(); ++i) {
        if (m_actions.at(i).id == id) {
            target = i;
            break;
        }
    }
    if (target < 0) {
        setLastError(QStringLiteral("未知动作"));
        return false;
    }
    const QString normalized = normalizeSequence(sequence);
    if (normalized.isEmpty()) {
        setLastError(QStringLiteral("无效的快捷键"));
        return false;
    }
    const ActionDef &def = m_actions.at(target);
    for (int i = 0; i < m_actions.size(); ++i) {
        if (i == target)
            continue;
        const ActionDef &other = m_actions.at(i);
        if (QString::compare(actionSequence(other), normalized, Qt::CaseInsensitive) != 0)
            continue;
        const bool contextsConflict = other.context == def.context
            || other.context == QStringLiteral("global")
            || def.context == QStringLiteral("global");
        if (!contextsConflict)
            continue;
        setLastError(QStringLiteral("与「%1」冲突").arg(other.label));
        return false;
    }
    if (normalized == def.defaultSequence)
        m_overrides.remove(id);
    else
        m_overrides.insert(id, normalized);
    persistShortcutOverrides();
    setLastError(QString());
    rebuildShortcuts();
    return true;
}

void FeelService::invokeAction(const QString &id)
{
    if (id == QStringLiteral("global.openFile")) {
        requestOpenFile();
        return;
    }
    if (id == QStringLiteral("global.openFolder")) {
        requestOpenFolder();
        return;
    }
    if (id == QStringLiteral("play.prev")) {
        previous();
        return;
    }
    if (id == QStringLiteral("play.next")) {
        next();
        return;
    }
    if (id == QStringLiteral("play.seekBack")) {
        if (m_mediaKind == QStringLiteral("video")) {
            emit actionTriggered(id);
            return;
        }
        previous();
        return;
    }
    if (id == QStringLiteral("play.seekForward")) {
        if (m_mediaKind == QStringLiteral("video")) {
            emit actionTriggered(id);
            return;
        }
        next();
        return;
    }
    if (id == QStringLiteral("play.rotateLeft")) {
        rotateLeft();
        return;
    }
    if (id == QStringLiteral("play.rotateRight")) {
        rotateRight();
        return;
    }
    if (id == QStringLiteral("play.zoomIn")) {
        zoomIn();
        return;
    }
    if (id == QStringLiteral("play.zoomOut")) {
        zoomOut();
        return;
    }
    if (id == QStringLiteral("play.zoomReset")) {
        resetZoom();
        return;
    }
    if (id == QStringLiteral("lib.refresh")) {
        refresh();
        return;
    }
    if (id == QStringLiteral("play.favorite")) {
        if (!m_filePath.isEmpty()) {
            toggleFavorite(m_filePath);
            emit actionTriggered(id);
        }
        return;
    }
    if (id == QStringLiteral("lib.search")) {
        if (ocrEnabled())
            emit actionTriggered(id);
        return;
    }
    emit actionTriggered(id);
}
