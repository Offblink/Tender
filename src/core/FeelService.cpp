#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include "core/FeelService.h"

#include "core/FeelStore.h"
#include "core/Settings.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QKeySequence>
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
    const QString dirPath = normalizePath(rawDir);
    if (dirPath.isEmpty())
        return {};
    const QDir dir(dirPath);
    if (!dir.exists())
        return {};
    const QFileInfoList infos = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::NoSort);
    QList<QFileInfo> files;
    files.reserve(infos.size());
    for (const QFileInfo &fi : infos) {
        if (isMediaPath(fi.fileName()))
            files.append(fi);
    }
    const QString mode = sortMode.isEmpty() ? QStringLiteral("name") : sortMode;
    std::sort(files.begin(), files.end(), [&mode](const QFileInfo &a, const QFileInfo &b) {
        if (mode == QStringLiteral("time_desc") || mode == QStringLiteral("time_asc")) {
            const qint64 ta = a.lastModified().toMSecsSinceEpoch();
            const qint64 tb = b.lastModified().toMSecsSinceEpoch();
            if (ta != tb)
                return mode == QStringLiteral("time_desc") ? ta > tb : ta < tb;
        }
        return naturalLess(a.fileName(), b.fileName());
    });
    QVariantList out;
    out.reserve(files.size());
    for (const QFileInfo &fi : files) {
        QVariantMap item;
        item.insert(QStringLiteral("path"), QDir::toNativeSeparators(QDir::cleanPath(fi.absoluteFilePath())));
        item.insert(QStringLiteral("url"), QUrl::fromLocalFile(QDir::cleanPath(fi.absoluteFilePath())).toString());
        item.insert(QStringLiteral("name"), fi.fileName());
        item.insert(QStringLiteral("kind"), mediaKind(fi.fileName()));
        item.insert(QStringLiteral("size"), static_cast<qlonglong>(fi.size()));
        item.insert(QStringLiteral("mtimeMs"), static_cast<qlonglong>(fi.lastModified().toMSecsSinceEpoch()));
        item.insert(QStringLiteral("extension"), fi.suffix().toLower());
        out.append(item);
    }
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

    const QString folderName = m_folderPath.isEmpty() ? QString() : QFileInfo(m_folderPath).fileName();
    QVariantList filtered;
    filtered.reserve(m_allMedia.size());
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
    if (!m_folderPath.isEmpty()) {
        if (m_filePath.isEmpty())
            startScan(m_folderPath, QString(), false, true);
        else
            refresh();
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
    const bool wasCurrent = pathsEqual(m_filePath, oldPath);
    if (wasCurrent) {
        // Release the active media source before renaming.
        setCurrentFile(QString());
        emit currentChanged();
    }
    const bool ok = isDir ? QDir().rename(oldPath, newPath) : QFile::rename(oldPath, newPath);
    if (!ok) {
        if (wasCurrent) {
            setCurrentFile(oldPath);
            emit currentChanged();
        }
        setLastError(QStringLiteral("无法重命名：文件可能被占用"));
        return false;
    }
    if (m_store)
        m_store->renamePath(oldPath, newPath);
    if (isPathFavorite(oldPath))
        reloadFavorites();

    auto updateList = [&](QVariantList &list) {
        for (int i = 0; i < list.size(); ++i) {
            QVariantMap item = list.at(i).toMap();
            if (!pathsEqual(item.value(QStringLiteral("path")).toString(), oldPath))
                continue;
            item.insert(QStringLiteral("path"), newPath);
            item.insert(QStringLiteral("url"), QUrl::fromLocalFile(newPath).toString());
            item.insert(QStringLiteral("name"), QFileInfo(newPath).fileName());
            item.insert(QStringLiteral("extension"), QFileInfo(newPath).suffix().toLower());
            if (!isDir)
                item.insert(QStringLiteral("kind"), mediaKind(newPath));
            list[i] = item;
        }
    };
    updateList(m_allMedia);
    updateList(m_playlist);
    emit playlistChanged();
    if (isDir && pathsEqual(m_folderPath, oldPath)) {
        m_folderPath = newPath;
        emit folderChanged();
    }
    rebuildLibrary();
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
    startScan(fi.absolutePath(), path, false, true);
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
    startScan(fi.absoluteFilePath(), QString(), true, false);
}

void FeelService::browseFolder(const QString &raw)
{
    const QString path = normalizePath(raw);
    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isDir()) {
        setError(QStringLiteral("文件夹不存在：") + path);
        return;
    }
    setError(QString());
    startScan(fi.absoluteFilePath(), QString(), false, false);
}

void FeelService::requestOpenFile()
{
    emit pickerRequested(QStringLiteral("openFile"), mediaFilter(), m_folderPath,
                         QStringLiteral("feel.openFile"));
}

void FeelService::requestOpenFolder()
{
    emit pickerRequested(QStringLiteral("pickFolder"), QString(), m_folderPath,
                         QStringLiteral("feel.openFolder"));
}

void FeelService::refresh()
{
    if (m_folderPath.isEmpty()) {
        ++m_requestId;
        setLoading(false);
        setError(QStringLiteral("尚未打开文件夹"));
        return;
    }
    startScan(m_folderPath, m_filePath, false, true);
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
    const QString path = m_libraryItems.at(index).toMap().value(QStringLiteral("path")).toString();
    if (mediaKind(path) == QStringLiteral("none"))
        return;
    // Queue = current filtered result; fall back to the full directory list if needed.
    QVariantList queue;
    queue.reserve(m_libraryItems.size());
    for (const QVariant &raw : m_libraryItems) {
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

void FeelService::startScan(const QString &dir, const QString &selectPath, bool openFirst,
                            bool keepCurrent)
{
    const int generation = ++m_requestId;
    setLoading(true);
    if (!keepCurrent)
        setError(QString());
    const QString sortMode = m_settings ? m_settings->feelSortMode() : QStringLiteral("name");
    const QString normalizedDir = normalizePath(dir);
    const std::shared_ptr<std::atomic<bool>> alive = m_alive;
    QThreadPool::globalInstance()->start(
        [this, alive, generation, normalizedDir, selectPath, openFirst, keepCurrent, sortMode]() {
            const QVariantList list = scanMediaDirectory(normalizedDir, sortMode);
            if (!alive || !alive->load())
                return;
            QMetaObject::invokeMethod(
                this,
                [this, alive, generation, normalizedDir, selectPath, openFirst, keepCurrent, list]() {
                    if (!alive || !alive->load())
                        return;
                    applyScanResult(generation, normalizedDir, selectPath, openFirst, keepCurrent,
                                    list);
                },
                Qt::QueuedConnection);
        });
}

void FeelService::applyScanResult(int generation, const QString &dir, const QString &selectPath,
                                  bool openFirst, bool keepCurrent, const QVariantList &list)
{
    if (generation != m_requestId)
        return;
    setLoading(false);
    if (openFirst && list.isEmpty()) {
        setError(QStringLiteral("此文件夹没有媒体文件"));
        return;
    }
    m_folderPath = QDir::toNativeSeparators(QDir::cleanPath(dir));
    emit folderChanged();
    m_playlist = list;
    emit playlistChanged();
    m_allMedia = list;
    rebuildLibrary();

    if (!selectPath.isEmpty()) {
        int idx = -1;
        for (int i = 0; i < list.size(); ++i) {
            if (pathsEqual(list.at(i).toMap().value(QStringLiteral("path")).toString(), selectPath)) {
                idx = i;
                break;
            }
        }
        m_currentIndex = idx;
        if (idx >= 0) {
            const QString path = list.at(idx).toMap().value(QStringLiteral("path")).toString();
            setCurrentFile(path);
        } else {
            setCurrentFile(QString());
            setError(QStringLiteral("文件不在当前文件夹"));
        }
    } else if (openFirst) {
        m_currentIndex = 0;
        setCurrentFile(list.first().toMap().value(QStringLiteral("path")).toString());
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
         QStringLiteral("返回"), QStringLiteral("Alt+Left"), false},
        {QStringLiteral("lib.forward"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("前进"), QStringLiteral("Alt+Right"), false},
        {QStringLiteral("lib.move"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("移入文件夹"), QStringLiteral("F7"), false},
        {QStringLiteral("lib.search"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("搜索"), QStringLiteral("Ctrl+F"), true},
        {QStringLiteral("lib.open"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("打开选中"), QStringLiteral("Enter"), false},
        {QStringLiteral("lib.selectAll"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("全选"), QStringLiteral("Ctrl+A"), false},
        {QStringLiteral("lib.rename"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("重命名"), QStringLiteral("F2"), false},
        {QStringLiteral("lib.delete"), QStringLiteral("资料库"), QStringLiteral("library"),
         QStringLiteral("删除选中"), QStringLiteral("Del"), false},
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
