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
#include "core/FeelLog.h"
#include "core/FeelMediaEngine.h"
#include "core/FeelStore.h"
#include "core/FeelThumbProvider.h"
#include "core/OcrService.h"
#include "core/Settings.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QKeySequence>
#include <QRandomGenerator>
#include <QSet>
#include <QMetaObject>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

namespace {

/// Cheap content identity: size + SHA1 of first/last 64 KiB. Used as a
/// fallback for per-file state (rotation) when the file moved elsewhere.
QString feelContentSignature(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    const qint64 size = file.size();
    if (size <= 0)
        return QString();
    constexpr qint64 kChunk = 64 * 1024;
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(QByteArray::number(size));
    hash.addData(file.read(qMin(kChunk, size)));
    if (size > kChunk) {
        if (file.seek(qMax<qint64>(kChunk, size - kChunk)))
            hash.addData(file.read(kChunk));
    }
    return QString::fromLatin1(hash.result().toHex());
}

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

const QSet<QString> &qtImageFormats()
{
    static const QSet<QString> formats = []() {
        QSet<QString> out;
        for (const QByteArray &format : QImageReader::supportedImageFormats())
            out.insert(QString::fromLatin1(format).toLower());
        return out;
    }();
    return formats;
}

bool qtCanDecodeImage(const QString &path)
{
    return qtImageFormats().contains(QFileInfo(path).suffix().toLower());
}

QString compactForSearch(const QString &text)
{
    QString out;
    out.reserve(text.size());
    for (const QChar c : text) {
        if (!c.isSpace())
            out.append(c);
    }
    return out;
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
    m_ocrPool.setMaxThreadCount(1);
    const QString configDir = Settings::configDir();
    m_thumbDir = QDir(configDir).filePath(QStringLiteral("feel-thumbs"));
    QDir().mkpath(m_thumbDir);
    {
        const std::shared_ptr<std::atomic<bool>> alive = m_alive;
        const QString thumbDir = m_thumbDir;
        QThreadPool::globalInstance()->start([alive, thumbDir]() {
            if (alive && alive->load())
                FeelLog::pruneThumbCache(thumbDir);
        });
    }
    FeelLog::write(QStringLiteral("启动 FeelService"));
    m_previewEngine = new FeelMediaEngine(this);
    m_previewEngine->setMuted(true);
    m_previewEngine->setVolume(0);
    connect(m_previewEngine, &FeelMediaEngine::frameChanged, this, &FeelService::composePreviewFrame);
    m_holdTimer = new QTimer(this);
    m_holdTimer->setSingleShot(true);
    m_holdTimer->setInterval(280);
    connect(m_holdTimer, &QTimer::timeout, this, [this]() {
        if (m_holdVk <= 0 || (GetAsyncKeyState(m_holdVk) & 0x8000) == 0) {
            cancelHold();
            return;
        }
        startTempRate(m_holdForward);
        if (m_holdPollTimer)
            m_holdPollTimer->start();
    });
    m_holdPollTimer = new QTimer(this);
    m_holdPollTimer->setInterval(30);
    connect(m_holdPollTimer, &QTimer::timeout, this, [this]() {
        if (m_holdVk > 0 && (GetAsyncKeyState(m_holdVk) & 0x8000) != 0)
            return;
        cancelHold();
    });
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
    m_engine = new FeelMediaEngine(this);
    connect(m_engine, &FeelMediaEngine::frameChanged, this, &FeelService::frameImageChanged);
    connect(m_engine, &FeelMediaEngine::positionChanged, this, &FeelService::positionChanged);
    connect(m_engine, &FeelMediaEngine::durationChanged, this, &FeelService::durationChanged);
    connect(m_engine, &FeelMediaEngine::durationChanged, this, [this]() {
        if (!m_currentInfo.isEmpty() && pathsEqual(m_currentInfoPath, m_filePath)) {
            const qint64 dur = durationMs();
            bool changed = false;
            if (m_currentInfo.value(QStringLiteral("durationMs")).toLongLong() != dur) {
                m_currentInfo.insert(QStringLiteral("durationMs"), dur);
                changed = true;
            }
            const QSize vs = m_engine ? m_engine->videoSize() : QSize();
            if (vs.isValid()) {
                const QString res = QStringLiteral("%1 × %2").arg(vs.width()).arg(vs.height());
                if (m_currentInfo.value(QStringLiteral("resolution")).toString() != res) {
                    m_currentInfo.insert(QStringLiteral("resolution"), res);
                    changed = true;
                }
            }
            if (changed)
                emit currentInfoChanged();
        }
    });
    connect(m_engine, &FeelMediaEngine::stateChanged, this, &FeelService::playbackStateChanged);
    connect(m_engine, &FeelMediaEngine::stateChanged, this, [this]() {
        if (!m_engine || m_currentInfo.isEmpty()
            || !pathsEqual(m_currentInfoPath, m_filePath))
            return;
        const QSize vs = m_engine->videoSize();
        if (!vs.isValid())
            return;
        const QString res = QStringLiteral("%1 × %2").arg(vs.width()).arg(vs.height());
        if (m_currentInfo.value(QStringLiteral("resolution")).toString() == res)
            return;
        m_currentInfo.insert(QStringLiteral("resolution"), res);
        emit currentInfoChanged();
    });
    connect(m_engine, &FeelMediaEngine::ended, this, &FeelService::onMediaEnded);
    connect(m_engine, &FeelMediaEngine::errorOccurred, this, [this](const QString &message) {
        FeelLog::write(QStringLiteral("播放失败 %1: %2").arg(m_filePath, message));
        setError(message);
    });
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
    return QUrl::fromLocalFile(m_imageFallbackPath.isEmpty() ? m_filePath : m_imageFallbackPath);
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
    if (m_store && !m_filePath.isEmpty()) {
        m_store->setRotation(m_filePath, normalized);
        const QString sig = feelContentSignature(m_filePath);
        if (!sig.isEmpty())
            m_store->setRotationByContent(sig, normalized);
    }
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
            bool match = name.contains(m_searchQuery, Qt::CaseInsensitive)
                || folderName.contains(m_searchQuery, Qt::CaseInsensitive);
            if (!match && m_store) {
                const QString ocr = m_store->ocrText(
                    item.value(QStringLiteral("path")).toString(),
                    item.value(QStringLiteral("mtimeMs")).toLongLong(),
                    item.value(QStringLiteral("size")).toLongLong());
                match = compactForSearch(ocr).contains(compactForSearch(m_searchQuery),
                                                       Qt::CaseInsensitive);
            }
            if (!match)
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
    if (!value) {
        ++m_ocrGeneration;
        if (!m_searchQuery.isEmpty()) {
            m_searchQuery.clear();
            emit filterChanged();
            rebuildLibrary();
        }
    } else {
        startOcr(m_requestId, m_allMedia, false);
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
    cancelHold();
    clearPreview();
    m_filePath = norm;
    m_mediaKind = norm.isEmpty() ? QStringLiteral("none") : mediaKind(norm);
    const bool hadZoom = !qFuzzyCompare(m_zoom, 1.0);
    const int oldRotation = m_rotation;
    m_zoom = 1.0;
    m_rotation = 0;
    if (m_store && !norm.isEmpty()) {
        m_rotation = m_store->rotation(norm);
        if (m_rotation == 0) {
            // The file may have moved to another folder/location since its
            // rotation was saved — fall back to its content identity.
            const QString sig = feelContentSignature(norm);
            if (!sig.isEmpty()) {
                const int byContent = m_store->rotationByContent(sig);
                if (byContent != 0) {
                    m_rotation = byContent;
                    m_store->setRotation(norm, byContent);
                }
            }
        }
    }
    m_imageFallbackPath.clear();
    if (m_mediaKind == QStringLiteral("image") && !norm.isEmpty() && !qtCanDecodeImage(norm)) {
        const QFileInfo fi(norm);
        const QString sig = norm.toLower() + QLatin1Char('|')
            + QString::number(fi.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|')
            + QString::number(fi.size()) + QStringLiteral("|view1920");
        const QString key = QString::fromLatin1(
            QCryptographicHash::hash(sig.toUtf8(), QCryptographicHash::Sha1).toHex());
        const QString cachePath = QDir(m_thumbDir).filePath(key + QStringLiteral(".png"));
        if (QFileInfo::exists(cachePath)) {
            m_imageFallbackPath = cachePath;
        } else {
            const std::shared_ptr<std::atomic<bool>> alive = m_alive;
            const QString target = norm;
            QThreadPool::globalInstance()->start([this, alive, target, cachePath]() {
                const QImage source = FileManagerService::shellThumbnail(target, 1920);
                if (source.isNull())
                    return;
                if (!source.save(cachePath, "PNG"))
                    return;
                QMetaObject::invokeMethod(
                    this,
                    [this, alive, target, cachePath]() {
                        if (!alive || !alive->load() || !pathsEqual(m_filePath, target))
                            return;
                        m_imageFallbackPath = cachePath;
                        emit currentChanged();
                    },
                    Qt::QueuedConnection);
            });
        }
    }
    if (m_engine) {
        if (m_mediaKind == QStringLiteral("video") || m_mediaKind == QStringLiteral("audio")) {
            m_engine->setVolume(mediaVolume());
            m_engine->setMuted(m_muted);
            m_engine->setRate(playbackRate());
            m_engine->open(norm, m_mediaKind == QStringLiteral("video"));
        } else {
            m_engine->close();
        }
    }
    reloadBookmarks();
    emit currentChanged();
    if (hadZoom)
        emit zoomChanged();
    if (oldRotation != m_rotation)
        emit rotationChanged();
    emit currentFavoriteChanged();
    updateCurrentInfoBase();
    emit currentInfoChanged();
    if (!norm.isEmpty() && m_mediaKind == QStringLiteral("image")) {
        const int infoReq = ++m_infoRequestId;
        const QString target = norm;
        const std::shared_ptr<std::atomic<bool>> alive = m_alive;
        QThreadPool::globalInstance()->start([this, alive, infoReq, target]() {
            QSize size;
            const QImageReader reader(target);
            if (reader.canRead())
                size = reader.size();
            if (!size.isValid()) {
                const QImage img = QImage(target);
                if (!img.isNull())
                    size = img.size();
            }
            if (!size.isValid()) {
                const QImage thumb = FileManagerService::shellThumbnail(target, 1600);
                if (!thumb.isNull())
                    size = thumb.size();
            }
            if (!alive || !alive->load() || !size.isValid())
                return;
            QMetaObject::invokeMethod(
                this,
                [this, alive, infoReq, target, size]() {
                    if (!alive || !alive->load() || infoReq != m_infoRequestId
                        || !pathsEqual(m_filePath, target))
                        return;
                    updateCurrentInfoResolution(target, size);
                },
                Qt::QueuedConnection);
        });
    }
    emit playbackStateChanged();
    emit positionChanged();
    emit durationChanged();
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
    FeelLog::write(QStringLiteral("删除 %1").arg(path));
    if (!moveToRecycleBin({path})) {
        FeelLog::write(QStringLiteral("删除失败 %1").arg(path));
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
    FeelLog::write(QStringLiteral("重命名 %1 -> %2").arg(oldPath, newPath));
    const bool ok = isDir ? QDir().rename(oldPath, newPath) : QFile::rename(oldPath, newPath);
    if (!ok) {
        FeelLog::write(QStringLiteral("重命名失败 %1 -> %2").arg(oldPath, newPath));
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
        for (HistoryEntry &entry : m_history) {
            if (!entry.path.isEmpty())
                entry.path = rewrite(entry.path);
        }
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
    FeelLog::write(QStringLiteral("批量删除 %1 项").arg(targets.size()));
    if (!moveToRecycleBin(targets)) {
        FeelLog::write(QStringLiteral("批量删除失败"));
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
    FeelLog::write(QStringLiteral("移入 %1 项 -> %2").arg(plans.size()).arg(dest));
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
        FeelLog::write(QStringLiteral("移入部分失败 -> %1").arg(dest));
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

qint64 FeelService::positionMs() const
{
    return m_engine ? m_engine->position() : 0;
}

qint64 FeelService::durationMs() const
{
    return m_engine ? m_engine->duration() : 0;
}

bool FeelService::playing() const
{
    return m_engine && m_engine->playing();
}

int FeelService::mediaVolume() const
{
    return m_settings ? m_settings->feelVolume() : 80;
}

void FeelService::setMediaVolume(int value)
{
    const int v = qBound(0, value, 100);
    if (m_settings)
        m_settings->setFeelVolume(v);
    if (m_engine) {
        m_engine->setVolume(v);
        if (v > 0 && m_muted) {
            m_muted = false;
            m_engine->setMuted(false);
            emit mutedChanged();
        }
    }
    emit volumeChanged();
    emit settingsChanged();
}

void FeelService::setMediaMuted(bool value)
{
    if (m_muted == value)
        return;
    m_muted = value;
    if (m_engine)
        m_engine->setMuted(value);
    emit mutedChanged();
}

double FeelService::playbackRate() const
{
    if (m_tempRateActive)
        return m_tempRateFast ? 2.0 : 0.5;
    return m_settings ? m_settings->feelSpeed() : 1.0;
}

void FeelService::setPlaybackRate(double value)
{
    const double v = qBound(0.5, value, 2.0);
    if (m_settings)
        m_settings->setFeelSpeed(v);
    if (m_tempRateActive) {
        m_tempRateSaved = v;
    } else if (m_engine) {
        m_engine->setRate(v);
    }
    emit rateChanged();
    emit settingsChanged();
}

QVariantMap FeelService::currentInfo() const
{
    return m_currentInfo;
}

void FeelService::updateCurrentInfoBase()
{
    m_currentInfoPath = m_filePath;
    if (m_filePath.isEmpty()) {
        m_currentInfo = QVariantMap();
        return;
    }
    const QFileInfo fi(m_filePath);
    QVariantMap out;
    out.insert(QStringLiteral("name"), fi.fileName());
    out.insert(QStringLiteral("path"), QDir::toNativeSeparators(m_filePath));
    out.insert(QStringLiteral("folder"), QDir::toNativeSeparators(fi.absolutePath()));
    out.insert(QStringLiteral("size"), static_cast<qlonglong>(fi.size()));
    out.insert(QStringLiteral("extension"), fi.suffix().toLower());
    out.insert(QStringLiteral("kind"), m_mediaKind);
    out.insert(QStringLiteral("modified"), fi.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
    if (m_engine && m_mediaKind == QStringLiteral("video")) {
        const QSize vs = m_engine->videoSize();
        if (vs.isValid())
            out.insert(QStringLiteral("resolution"),
                       QStringLiteral("%1 × %2").arg(vs.width()).arg(vs.height()));
    }
    m_currentInfo = out;
}

void FeelService::updateCurrentInfoResolution(const QString &path, const QSize &size)
{
    if (!pathsEqual(path, m_filePath) || !size.isValid())
        return;
    const QString res = QStringLiteral("%1 × %2").arg(size.width()).arg(size.height());
    if (m_currentInfo.value(QStringLiteral("resolution")).toString() == res)
        return;
    m_currentInfo.insert(QStringLiteral("resolution"), res);
    emit currentInfoChanged();
}

void FeelService::refreshCurrentInfo()
{
    if (m_filePath.isEmpty()) {
        m_currentInfo = QVariantMap();
        emit currentInfoChanged();
        return;
    }
    // Avoid touching the media engine from a QML binding: info is served from
    // the cached map, refreshed asynchronously here.
    updateCurrentInfoBase();
    if (m_engine && m_mediaKind != QStringLiteral("image")) {
        const qint64 dur = durationMs();
        if (dur > 0)
            m_currentInfo.insert(QStringLiteral("durationMs"), dur);
        const QSize vs = m_engine->videoSize();
        if (vs.isValid()) {
            m_currentInfo.insert(QStringLiteral("resolution"),
                                 QStringLiteral("%1 × %2").arg(vs.width()).arg(vs.height()));
        }
    }
    emit currentInfoChanged();
    if (m_mediaKind == QStringLiteral("image")) {
        const QString target = m_filePath;
        const int infoReq = ++m_infoRequestId;
        const std::shared_ptr<std::atomic<bool>> alive = m_alive;
        QThreadPool::globalInstance()->start([this, alive, infoReq, target]() {
            QSize size;
            const QImageReader reader(target);
            if (reader.canRead())
                size = reader.size();
            if (!size.isValid()) {
                const QImage img = QImage(target);
                if (!img.isNull())
                    size = img.size();
            }
            if (!size.isValid()) {
                const QImage thumb = FileManagerService::shellThumbnail(target, 1600);
                if (!thumb.isNull())
                    size = thumb.size();
            }
            if (!alive || !alive->load() || !size.isValid())
                return;
            QMetaObject::invokeMethod(
                this,
                [this, alive, infoReq, target, size]() {
                    if (!alive || !alive->load() || infoReq != m_infoRequestId
                        || !pathsEqual(m_filePath, target))
                        return;
                    updateCurrentInfoResolution(target, size);
                },
                Qt::QueuedConnection);
        });
    }
}

QImage FeelService::frameImage() const
{
    return m_engine ? m_engine->currentFrame() : QImage();
}

QString FeelService::thumbUrl(const QString &pathOrUrl) const
{
    if (pathOrUrl.isEmpty())
        return QString();
    QString local = pathOrUrl;
    if (local.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
        const QUrl url(local);
        if (url.isLocalFile())
            local = url.toLocalFile();
    }
    if (local.isEmpty())
        return QString();
    return FeelThumbProvider::urlForPath(local);
}

void FeelService::clearPreview()
{
    m_previewPending = false;
    m_previewReady = false;
    m_previewPosMs = 0;
    if (!m_previewPath.isEmpty()) {
        if (m_previewEngine)
            m_previewEngine->close();
        m_previewPath.clear();
    }
    if (!m_previewImage.isNull()) {
        m_previewImage = QImage();
        emit previewImageChanged();
    }
}

void FeelService::requestPreview(qint64 ms)
{
    if (m_filePath.isEmpty() || m_mediaKind != QStringLiteral("video") || !m_previewEngine)
        return;
    qint64 target = qMax<qint64>(0, ms);
    const qint64 dur = durationMs();
    if (dur > 0)
        target = qMin(target, dur);
    if (!pathsEqual(m_previewPath, m_filePath)) {
        m_previewPath = m_filePath;
        m_previewEngine->setMuted(true);
        m_previewEngine->setVolume(0);
        m_previewEngine->open(m_filePath, true);
    }
    m_previewPosMs = target;
    m_previewPending = true;
    m_previewReady = false;
    m_previewEngine->seekPreview(target);
}

void FeelService::cancelPreview()
{
    m_previewPending = false;
}

void FeelService::composePreviewFrame()
{
    if (!m_previewEngine)
        return;
    if (!m_previewPending && m_previewReady)
        return;
    const QImage src = m_previewEngine->currentFrame();
    if (src.isNull())
        return;
    QImage out(180, 132, QImage::Format_RGB32);
    out.fill(Qt::black);
    const QImage scaled = src.scaled(180, 132, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QPainter painter(&out);
    painter.drawImage((180 - scaled.width()) / 2, (132 - scaled.height()) / 2, scaled);
    painter.end();
    m_previewImage = out;
    m_previewPending = false;
    m_previewReady = true;
    emit previewImageChanged();
}

QString FeelService::logFilePath() const
{
    return FeelLog::logFile();
}

QString FeelService::logDirectory() const
{
    return FeelLog::logDir();
}

void FeelService::openLogFile()
{
    QDir().mkpath(FeelLog::logDir());
    if (!QFileInfo::exists(FeelLog::logFile()))
        FeelLog::write(QStringLiteral("打开日志文件"));
    QDesktopServices::openUrl(QUrl::fromLocalFile(FeelLog::logFile()));
}

void FeelService::openLogDir()
{
    QDir().mkpath(FeelLog::logDir());
    QDesktopServices::openUrl(QUrl::fromLocalFile(FeelLog::logDir()));
}

int FeelService::virtualKeyForSequence(const QString &sequence)
{
    QString key = sequence.trimmed();
    const int plus = key.lastIndexOf(QLatin1Char('+'));
    if (plus >= 0)
        key = key.mid(plus + 1);
    if (key == QStringLiteral("Left"))
        return VK_LEFT;
    if (key == QStringLiteral("Right"))
        return VK_RIGHT;
    if (key == QStringLiteral("Up"))
        return VK_UP;
    if (key == QStringLiteral("Down"))
        return VK_DOWN;
    if (key == QStringLiteral("Space"))
        return VK_SPACE;
    if (key == QStringLiteral("["))
        return VK_OEM_4;
    if (key == QStringLiteral("]"))
        return VK_OEM_6;
    if (key == QStringLiteral("-"))
        return VK_OEM_MINUS;
    if (key == QStringLiteral("="))
        return VK_OEM_PLUS;
    if (key.size() == 1) {
        const QChar c = key.at(0).toUpper();
        if ((c >= QLatin1Char('A') && c <= QLatin1Char('Z'))
            || (c >= QLatin1Char('0') && c <= QLatin1Char('9')))
            return c.unicode();
    }
    return 0;
}

void FeelService::scheduleHold(const QString &actionId, bool forward)
{
    if (!m_holdTimer)
        return;
    const int vk = virtualKeyForSequence(sequenceFor(actionId));
    if (vk <= 0)
        return;
    m_holdActionId = actionId;
    m_holdForward = forward;
    m_holdVk = vk;
    m_holdTimer->start();
}

void FeelService::cancelHold()
{
    if (m_holdTimer)
        m_holdTimer->stop();
    if (m_holdPollTimer)
        m_holdPollTimer->stop();
    m_holdActionId.clear();
    m_holdVk = 0;
    endTempRate();
}

void FeelService::startTempRate(bool fast)
{
    if (!m_tempRateActive) {
        m_tempRateSaved = m_settings ? m_settings->feelSpeed() : 1.0;
        m_tempRateActive = true;
    }
    m_tempRateFast = fast;
    if (m_engine)
        m_engine->setRate(fast ? 2.0 : 0.5);
    emit rateChanged();
    FeelLog::write(QStringLiteral("临时倍速 %1x").arg(fast ? 2.0 : 0.5));
}

void FeelService::endTempRate()
{
    if (!m_tempRateActive)
        return;
    m_tempRateActive = false;
    if (m_engine)
        m_engine->setRate(m_tempRateSaved > 0 ? m_tempRateSaved : 1.0);
    emit rateChanged();
}

void FeelService::togglePlayback()
{
    if (!m_engine)
        return;
    m_engine->toggle();
}

void FeelService::pausePlayback()
{
    if (!m_engine || !m_engine->isOpen() || !m_engine->playing())
        return;
    m_engine->pause();
    FeelLog::write(QStringLiteral("窗口隐藏，暂停播放"));
}

void FeelService::setWindowVisible(bool visible)
{
    const bool hidden = !visible;
    if (m_windowHidden == hidden)
        return;
    m_windowHidden = hidden;
    if (m_windowHidden)
        pausePlayback();
}

void FeelService::seekTo(qint64 ms)
{
    if (!m_engine)
        return;
    m_engine->seek(ms);
    emit positionChanged();
}

void FeelService::cyclePlayMode()
{
    const QString cur = playMode();
    QString next = QStringLiteral("list");
    if (cur == QStringLiteral("list"))
        next = QStringLiteral("once");
    else if (cur == QStringLiteral("once"))
        next = QStringLiteral("one");
    else if (cur == QStringLiteral("one"))
        next = QStringLiteral("shuffle");
    setPlayMode(next);
    emit actionTriggered(QStringLiteral("play.mode"));
}

void FeelService::cyclePlaybackRate(int direction)
{
    static const double rates[] = {0.5, 0.75, 1.0, 1.25, 1.5, 2.0};
    const double cur = playbackRate();
    int idx = 2;
    for (int i = 0; i < 6; ++i) {
        if (qAbs(rates[i] - cur) < 0.001)
            idx = i;
    }
    const int step = direction >= 0 ? 1 : -1;
    for (int tries = 0; tries < 6; ++tries) {
        idx = (idx + step + 6) % 6;
        if (m_engine && m_engine->isOpen() && !m_engine->isRateSupported(rates[idx]))
            continue;
        setPlaybackRate(rates[idx]);
        break;
    }
    emit actionTriggered(QStringLiteral("play.speed"));
}

bool FeelService::isRateSupported(double rate) const
{
    if (!m_engine || !m_engine->isOpen())
        return true;
    return m_engine->isRateSupported(rate);
}

void FeelService::addBookmark(qint64 posMs, const QString &label)
{
    if (!m_store || m_filePath.isEmpty())
        return;
    m_store->addBookmark(m_filePath, qMax<qint64>(0, posMs), label);
    reloadBookmarks();
    emit actionTriggered(QStringLiteral("play.bookmarkAdded"));
}

void FeelService::removeBookmark(qint64 id)
{
    if (!m_store)
        return;
    m_store->removeBookmark(id);
    reloadBookmarks();
}

void FeelService::jumpBookmark(qint64 posMs)
{
    seekTo(posMs);
}

void FeelService::reloadBookmarks()
{
    m_bookmarks = (m_store && !m_filePath.isEmpty()) ? m_store->bookmarks(m_filePath) : QVariantList();
    emit bookmarksChanged();
}

void FeelService::onMediaEnded()
{
    if (m_windowHidden) {
        if (m_engine)
            m_engine->pause();
        return;
    }
    const QString mode = playMode();
    if (mode == QStringLiteral("once")) {
        if (m_engine) {
            m_engine->seek(0);
            m_engine->pause();
        }
        emit playbackStateChanged();
        return;
    }
    if (mode == QStringLiteral("one")) {
        if (m_engine) {
            m_engine->seek(0);
            m_engine->play();
        }
        return;
    }
    if (mode == QStringLiteral("shuffle") && m_playlist.size() > 1) {
        int idx = m_currentIndex;
        for (int tries = 0; tries < 20; ++tries) {
            const int cand = QRandomGenerator::global()->bounded(m_playlist.size());
            if (cand != m_currentIndex) {
                idx = cand;
                break;
            }
        }
        openIndex(idx);
        if (m_engine)
            m_engine->play();
        return;
    }
    if (m_playlist.size() > 1) {
        next();
        if (m_engine)
            m_engine->play();
        return;
    }
    if (m_engine) {
        m_engine->seek(0);
        m_engine->play();
    }
}

void FeelService::openFile(const QString &raw)
{
    openFileInternal(raw, true, true);
}

void FeelService::openFileInternal(const QString &raw, bool pushHistoryEntry, bool navigateLibrary)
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
    FeelLog::write(QStringLiteral("打开文件 %1").arg(path));
    m_currentIndex = -1;
    setCurrentFile(path);
    if (m_engine && (m_mediaKind == QStringLiteral("video") || m_mediaKind == QStringLiteral("audio")))
        m_engine->play();
    if (pushHistoryEntry)
        pushPageHistory(QStringLiteral("play"), path);
    startScan(fi.absolutePath(), path, false, true, navigateLibrary, false);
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
    FeelLog::write(QStringLiteral("打开目录 %1").arg(fi.absoluteFilePath()));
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
    FeelLog::write(QStringLiteral("资料库导航 %1").arg(fi.absoluteFilePath()));
    startScan(fi.absoluteFilePath(), QString(), false, true, true, true);
}

bool FeelService::historyEntryAlive(const QString &section, const QString &path) const
{
    if (section == QStringLiteral("library"))
        return path.isEmpty() ? true : QFileInfo(path).isDir();
    if (section == QStringLiteral("play"))
        return !path.isEmpty() && QFileInfo(path).isFile();
    return true;
}

void FeelService::pushPageHistory(const QString &section, const QString &path)
{
    const QString sec = section.trimmed().toLower();
    const QString norm =
        (sec == QStringLiteral("library") || sec == QStringLiteral("play")) && !path.isEmpty()
            ? normalizePath(path)
            : QString();
    if (m_historyIndex >= 0 && m_historyIndex < m_history.size()) {
        const HistoryEntry &cur = m_history.at(m_historyIndex);
        if (cur.section == sec && (norm.isEmpty() || pathsEqual(cur.path, norm)))
            return;
    }
    while (m_history.size() > m_historyIndex + 1)
        m_history.removeLast();
    m_history.append(HistoryEntry{sec, norm});
    while (m_history.size() > 50)
        m_history.removeFirst();
    m_historyIndex = m_history.size() - 1;
    emit historyChanged();
}

bool FeelService::canGoBack() const
{
    for (int i = m_historyIndex - 1; i >= 0; --i) {
        const HistoryEntry &entry = m_history.at(i);
        if (historyEntryAlive(entry.section, entry.path))
            return true;
    }
    return false;
}

bool FeelService::canGoForward() const
{
    for (int i = m_historyIndex + 1; i < m_history.size(); ++i) {
        const HistoryEntry &entry = m_history.at(i);
        if (historyEntryAlive(entry.section, entry.path))
            return true;
    }
    return false;
}

void FeelService::goBack()
{
    int i = m_historyIndex - 1;
    while (i >= 0 && !historyEntryAlive(m_history.at(i).section, m_history.at(i).path))
        --i;
    if (i < 0)
        return;
    m_historyIndex = i;
    emit historyChanged();
    setError(QString());
    const HistoryEntry entry = m_history.at(i);
    applyHistoryEntry(entry.section, entry.path);
}

void FeelService::goForward()
{
    int i = m_historyIndex + 1;
    while (i < m_history.size()
           && !historyEntryAlive(m_history.at(i).section, m_history.at(i).path))
        ++i;
    if (i >= m_history.size())
        return;
    m_historyIndex = i;
    emit historyChanged();
    setError(QString());
    const HistoryEntry entry = m_history.at(i);
    applyHistoryEntry(entry.section, entry.path);
}

void FeelService::applyHistoryEntry(const QString &section, const QString &path)
{
    if (section == QStringLiteral("library")) {
        emit sectionRequested(section);
        if (!path.isEmpty() && QFileInfo(path).isDir())
            startScan(path, QString(), false, true, true, false);
        return;
    }
    if (section == QStringLiteral("play")) {
        emit sectionRequested(section);
        if (!path.isEmpty() && QFileInfo(path).isFile() && isMediaPath(path)) {
            if (!pathsEqual(path, m_filePath)) {
                openFileInternal(path, false, false);
            } else if (m_engine
                       && (m_mediaKind == QStringLiteral("video")
                           || m_mediaKind == QStringLiteral("audio"))) {
                m_engine->play();
            }
        }
        return;
    }
    emit sectionRequested(section);
}

void FeelService::recordSectionChange(const QString &section)
{
    const QString sec = section.trimmed().toLower();
    if (sec == QStringLiteral("play"))
        pushPageHistory(sec, m_filePath);
    else if (sec == QStringLiteral("library"))
        pushPageHistory(sec, m_libraryPath.isEmpty() ? m_folderPath : m_libraryPath);
    else if (sec == QStringLiteral("settings") || sec == QStringLiteral("help"))
        pushPageHistory(sec, QString());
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
    if (m_store)
        m_store->clearOcrCache();
    m_forceOcrPending = true;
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
    if (m_engine && (m_mediaKind == QStringLiteral("video") || m_mediaKind == QStringLiteral("audio")))
        m_engine->play();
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
    pushPageHistory(QStringLiteral("play"), path);
    if (m_engine && (m_mediaKind == QStringLiteral("video") || m_mediaKind == QStringLiteral("audio")))
        m_engine->play();
    emit currentChanged();
}

void FeelService::startVideoThumbnails(int generation, const QVariantList &media)
{
    if (media.isEmpty() || m_thumbDir.isEmpty())
        return;
    const std::shared_ptr<std::atomic<bool>> alive = m_alive;
    const QString thumbDir = m_thumbDir;
    QThreadPool::globalInstance()->start([this, alive, generation, media, thumbDir]() {
        QVariantList updates;
        for (const QVariant &raw : media) {
            if (!alive || !alive->load())
                return;
            const QVariantMap item = raw.toMap();
            const QString kind = item.value(QStringLiteral("kind")).toString();
            const QString path = item.value(QStringLiteral("path")).toString();
            const bool needsShell = kind == QStringLiteral("video")
                || (kind == QStringLiteral("image") && !path.isEmpty() && !qtCanDecodeImage(path));
            if (!needsShell)
                continue;
            const QFileInfo fi(path);
            const QString sig = path.toLower() + QLatin1Char('|')
                + QString::number(fi.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|')
                + QString::number(fi.size()) + QStringLiteral("|320x180");
            const QString key = QString::fromLatin1(
                QCryptographicHash::hash(sig.toUtf8(), QCryptographicHash::Sha1).toHex());
            const QString cachePath = QDir(thumbDir).filePath(key + QStringLiteral(".png"));
            if (!QFileInfo::exists(cachePath)) {
                const QImage source = FileManagerService::shellThumbnail(path, 320);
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
            upd.insert(QStringLiteral("path"), path);
            upd.insert(QStringLiteral("url"), QUrl::fromLocalFile(cachePath).toString());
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

void FeelService::startOcr(int generation, const QVariantList &media, bool force)
{
    const int ocrGen = ++m_ocrGeneration;
    if (!ocrEnabled() || media.isEmpty())
        return;
    QHash<QString, QPair<qint64, qint64>> existing;
    if (!force && m_store)
        existing = m_store->ocrEntries();
    QVariantList jobs;
    for (const QVariant &raw : media) {
        const QVariantMap item = raw.toMap();
        if (item.value(QStringLiteral("kind")).toString() != QStringLiteral("image"))
            continue;
        const QString path = item.value(QStringLiteral("path")).toString();
        const qint64 mtimeMs = item.value(QStringLiteral("mtimeMs")).toLongLong();
        const qint64 size = item.value(QStringLiteral("size")).toLongLong();
        if (!force && !existing.isEmpty()) {
            const QString key = QDir::toNativeSeparators(QDir::cleanPath(QFileInfo(path).absoluteFilePath())).toLower();
            const auto it = existing.constFind(key);
            if (it != existing.constEnd() && it->first == mtimeMs && it->second == size)
                continue;
        }
        QVariantMap job;
        job.insert(QStringLiteral("path"), path);
        job.insert(QStringLiteral("mtime"), mtimeMs);
        job.insert(QStringLiteral("size"), size);
        jobs.append(job);
    }
    if (jobs.isEmpty())
        return;
    FeelLog::write(QStringLiteral("OCR 开始 %1 项").arg(jobs.size()));
    const std::shared_ptr<std::atomic<bool>> alive = m_alive;
    m_ocrPool.start([this, alive, generation, ocrGen, jobs]() {
        for (const QVariant &v : jobs) {
            if (!alive || !alive->load() || ocrGen != m_ocrGeneration.load())
                return;
            const QVariantMap job = v.toMap();
            const QString path = job.value(QStringLiteral("path")).toString();
            const qint64 mtime = job.value(QStringLiteral("mtime")).toLongLong();
            const qint64 size = job.value(QStringLiteral("size")).toLongLong();
            const QVariantMap res = OcrService::recognizeFile(path, QStringLiteral("auto"));
            const QString text =
                res.value(QStringLiteral("ok")).toBool() ? res.value(QStringLiteral("text")).toString()
                                                         : QString();
            FeelLog::write(QStringLiteral("OCR %1 %2 字符%3")
                               .arg(path)
                               .arg(text.size())
                               .arg(res.value(QStringLiteral("ok")).toBool()
                                        ? QString()
                                        : QStringLiteral(" 失败：")
                                              + res.value(QStringLiteral("error")).toString()));
            QMetaObject::invokeMethod(
                this,
                [this, alive, generation, ocrGen, path, mtime, size, text]() {
                    if (!alive || !alive->load() || ocrGen != m_ocrGeneration.load()
                        || generation != m_requestId)
                        return;
                    if (!m_store)
                        return;
                    m_store->setOcrText(path, mtime, size, text);
                    if (!m_searchQuery.isEmpty())
                        rebuildLibrary();
                },
                Qt::QueuedConnection);
        }
    });
}

void FeelService::startScan(const QString &dir, const QString &selectPath, bool openFirst,
                            bool keepCurrent, bool navigateLibrary, bool pushHistory)
{
    ++m_ocrGeneration;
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
        m_forceOcrPending = false;
        if (navigateLibrary) {
            m_libraryPath = cleanDir;
            if (pushHistory)
                pushPageHistory(QStringLiteral("library"), cleanDir);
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
            pushPageHistory(QStringLiteral("library"), cleanDir);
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
    const bool forceOcr = m_forceOcrPending;
    m_forceOcrPending = false;
    startOcr(generation, media, forceOcr);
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
        const QString first = m_playlist.first().toMap().value(QStringLiteral("path")).toString();
        setCurrentFile(first);
        if (pushHistory)
            pushPageHistory(QStringLiteral("play"), first);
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
         QStringLiteral("播放 / 暂停"), QStringLiteral("Space"), true},
        {QStringLiteral("play.seekBack"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("快退（非视频为上一个）"), QStringLiteral("Left"), true},
        {QStringLiteral("play.seekForward"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("快进（非视频为下一个）"), QStringLiteral("Right"), true},
        {QStringLiteral("play.prev"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("上一个"), QStringLiteral("Ctrl+Left"), true},
        {QStringLiteral("play.next"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("下一个"), QStringLiteral("Ctrl+Right"), true},
        {QStringLiteral("play.volumeUp"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("音量 +"), QStringLiteral("Up"), true},
        {QStringLiteral("play.volumeDown"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("音量 -"), QStringLiteral("Down"), true},
        {QStringLiteral("play.mode"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("切换播放模式"), QStringLiteral("M"), true},
        {QStringLiteral("play.speedDown"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("减速"), QStringLiteral("["), true},
        {QStringLiteral("play.speedUp"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("加速"), QStringLiteral("]"), true},
        {QStringLiteral("play.favorite"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("收藏"), QStringLiteral("E"), true},
        {QStringLiteral("play.bookmark"), QStringLiteral("播放"), QStringLiteral("play"),
         QStringLiteral("添加书签"), QStringLiteral("B"), true},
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
        {QStringLiteral("lib.back"), QStringLiteral("资料库"), QStringLiteral("global"),
         QStringLiteral("上一页"), QStringLiteral("Alt+Left"), true},
        {QStringLiteral("lib.forward"), QStringLiteral("资料库"), QStringLiteral("global"),
         QStringLiteral("下一页"), QStringLiteral("Alt+Right"), true},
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
        FeelLog::write(QStringLiteral("快捷键改绑失败 %1=%2 与 %3 冲突")
                           .arg(id, normalized, other.id));
        setLastError(QStringLiteral("与「%1」冲突").arg(other.label));
        return false;
    }
    if (normalized == def.defaultSequence)
        m_overrides.remove(id);
    else
        m_overrides.insert(id, normalized);
    persistShortcutOverrides();
    FeelLog::write(QStringLiteral("快捷键改绑 %1=%2").arg(id, normalized));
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
    if (id == QStringLiteral("play.toggle")) {
        togglePlayback();
        return;
    }
    if (id == QStringLiteral("play.seekBack") || id == QStringLiteral("play.seekForward")) {
        const bool forward = id == QStringLiteral("play.seekForward");
        if (m_mediaKind == QStringLiteral("video")) {
            if (m_tempRateActive)
                return;
            if (forward) {
                const qint64 dur = durationMs();
                qint64 target = positionMs() + seekStepSec() * 1000LL;
                if (dur > 0)
                    target = qMin(target, dur);
                seekTo(target);
            } else {
                seekTo(qMax<qint64>(0, positionMs() - seekStepSec() * 1000LL));
            }
            scheduleHold(id, forward);
            return;
        }
        if (forward)
            next();
        else
            previous();
        return;
    }
    if (id == QStringLiteral("play.volumeUp")) {
        setMediaVolume(mediaVolume() + volumeStepPct());
        emit actionTriggered(id);
        return;
    }
    if (id == QStringLiteral("play.volumeDown")) {
        setMediaVolume(mediaVolume() - volumeStepPct());
        emit actionTriggered(id);
        return;
    }
    if (id == QStringLiteral("play.mode")) {
        cyclePlayMode();
        return;
    }
    if (id == QStringLiteral("play.speedDown")) {
        cyclePlaybackRate(-1);
        return;
    }
    if (id == QStringLiteral("play.speedUp")) {
        cyclePlaybackRate(1);
        return;
    }
    if (id == QStringLiteral("play.bookmark")) {
        if (m_filePath.length() > 0 && m_mediaKind != QStringLiteral("image"))
            emit actionTriggered(id);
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
