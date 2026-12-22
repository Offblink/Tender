#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "core/DesktopIconService.h"

#include "core/DesktopShellHost.h"
#include "core/FileContextMenuClient.h"
#include "core/FileIconTheme.h"
#include "core/FileManagerService.h"
#include "core/FileTransferService.h"
#include "core/IconProvider.h"
#include "core/Settings.h"
#include "core/UnlockService.h"
#include "core/Win32Util.h"
#include "core/WindowRaise.h"

#include <windows.h>
#include <knownfolders.h>
#include <shellapi.h>
#include <shlobj.h>

#include <QClipboard>
#include <QCollator>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QRunnable>
#include <QSaveFile>
#include <QScreen>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVector3D>

#include <algorithm>
#include <functional>

namespace {

QString knownFolderPath(const KNOWNFOLDERID &id)
{
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool needUninit = SUCCEEDED(hr);
    PWSTR raw = nullptr;
    QString out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &raw)) && raw) {
        out = QDir::toNativeSeparators(QString::fromWCharArray(raw));
        CoTaskMemFree(raw);
    }
    if (needUninit)
        CoUninitialize();
    return out;
}

QStringList desktopDirectories()
{
    return {knownFolderPath(FOLDERID_Desktop), knownFolderPath(FOLDERID_PublicDesktop)};
}

QString normalizedKey(const QString &path)
{
    if (path.isEmpty())
        return {};
    QString p = QDir::fromNativeSeparators(path.trimmed());
    const QFileInfo info(p);
    if (info.exists())
        p = QDir::toNativeSeparators(info.absoluteFilePath());
    else {
        p = QDir::cleanPath(p);
        p = QDir::toNativeSeparators(p);
    }
    return p;
}

class DesktopTask : public QRunnable
{
public:
    explicit DesktopTask(std::function<void()> fn)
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

DesktopIconService::DesktopIconService(Settings *settings, IconStore *icons, QObject *parent,
                                       const QStringList &desktopDirsOverride)
    : QObject(parent)
    , m_settings(settings)
    , m_desktopDirsOverride(desktopDirsOverride)
    , m_icons(icons)
{
    m_iconPool.setMaxThreadCount(1);
    m_dirSizePool.setMaxThreadCount(1);
    m_columns = currentColumns();
    if (m_settings) {
        connect(m_settings, &Settings::desktopIconsPagingEnabledChanged, this, [this]() {
            emit pagingChanged();
            if (pagingEnabled())
                m_currentPage = loadPagingState(desktopIconsJsonPath())
                                    .value(QStringLiteral("currentPage"))
                                    .toInt();
            else
                m_currentPage = 0;
            relayout();
            refresh();
        });
    }

    // Poll short-lived directory metadata instead of QFileSystemWatcher:
    // ReadDirectoryChangesW keeps a handle open on the Desktop folder, which
    // blocks ancestor renames/moves (Windows subtree handle semantics).
    m_watchTimer = new QTimer(this);
    m_watchTimer->setSingleShot(true);
    m_watchTimer->setInterval(150);
    connect(m_watchTimer, &QTimer::timeout, this, [this]() {
        if (m_active && m_watchEnabled)
            refresh();
    });
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(1200);
    connect(m_pollTimer, &QTimer::timeout, this, [this]() {
        if (!m_active || !m_watchEnabled)
            return;
        bool changed = false;
        for (auto it = m_watchKeys.begin(); it != m_watchKeys.end(); ++it) {
            quint64 creation = 0;
            qint64 lastWrite = 0;
            QPair<quint64, qint64> now{0, 0};
            if (FileManagerService::directoryStamp(it.key(), &creation, &lastWrite))
                now = qMakePair(creation, lastWrite);
            if (now != it.value()) {
                it.value() = now;
                changed = true;
            }
        }
        if (changed && m_watchTimer)
            m_watchTimer->start();
    });

    m_errorTimer = new QTimer(this);
    m_errorTimer->setSingleShot(true);
    m_errorTimer->setInterval(4000);
    connect(m_errorTimer, &QTimer::timeout, this, [this]() { setError(QString()); });

    m_contextMenu = new FileContextMenuClient(this);
    connect(m_contextMenu, &FileContextMenuClient::finished, this, [this]() {
        QTimer::singleShot(80, this, [this]() {
            if (m_active)
                refresh();
        });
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
                for (const QVariant &v : shellItems) {
                    const QVariantMap m = v.toMap();
                    if (m.value(QStringLiteral("separator")).toBool()) {
                        out.append(v);
                        continue;
                    }
                    const QString label = m.value(QStringLiteral("label")).toString().trimmed();
                    const QString lower = label.toLower();
                    if (label == QStringLiteral("固定到快速访问")
                        || label == QStringLiteral("取消固定快速访问")
                        || lower == QStringLiteral("pin to quick access")
                        || lower == QStringLiteral("unpin from quick access"))
                        continue;
                    out.append(v);
                }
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
        connect(m_settings, &Settings::desktopIconsAutoArrangeChanged, this, [this]() {
            relayout();
            emit settingsChanged();
        });
        connect(m_settings, &Settings::desktopIconsShowRecycleBinChanged, this, [this]() {
            if (m_active)
                refresh();
            emit settingsChanged();
        });
    }
}

DesktopIconService::~DesktopIconService()
{
    if (m_watchTimer)
        m_watchTimer->stop();
    if (m_pollTimer)
        m_pollTimer->stop();
    if (m_dirSizeCancel)
        m_dirSizeCancel->store(true);
    m_iconPool.clear();
    m_dirSizePool.clear();
    m_iconPool.waitForDone();
    m_dirSizePool.waitForDone();
}

// ---------------- static helpers ----------------

int DesktopIconService::computeColumns(int width)
{
    return qMax(1, (width - 2 * kPadding) / kCellW);
}

QVariantList DesktopIconService::computeLayout(const QStringList &keys,
                                               const QVariantMap &savedPositionsLower,
                                               int columns, bool autoArrange)
{
    return computeLayout(keys, savedPositionsLower, columns, autoArrange, false, 0, 1,
                         nullptr, nullptr);
}

QVariantList DesktopIconService::computeLayout(const QStringList &keys,
                                               const QVariantMap &savedPositionsLower,
                                               int columns, bool autoArrange, bool paging,
                                               int currentPage, int rowsPerPage,
                                               int *pageCountOut, int *currentPageOut)
{
    const int cols = qMax(1, columns);
    const int rows = qMax(1, rowsPerPage);
    const int capacity = cols * rows;
    QVariantList out;
    out.reserve(keys.size());
    int maxPage = 0;

    if (!paging) {
        if (autoArrange) {
            for (int i = 0; i < keys.size(); ++i) {
                QVariantMap m;
                m.insert(QStringLiteral("path"), keys.at(i));
                m.insert(QStringLiteral("col"), i % cols);
                m.insert(QStringLiteral("row"), i / cols);
                m.insert(QStringLiteral("page"), 0);
                out.append(m);
            }
        } else {
            QSet<int> occupied;
            QHash<QString, QPoint> placed;
            for (const QString &key : keys) {
                const QVariant v = savedPositionsLower.value(key.toLower());
                if (!v.isValid())
                    continue;
                const QVariantList pair = v.toList();
                if (pair.size() < 2)
                    continue;
                const int col = pair.at(0).toInt();
                const int row = pair.at(1).toInt();
                if (col < 0 || col >= cols || row < 0)
                    continue;
                const int slot = row * cols + col;
                if (occupied.contains(slot))
                    continue;
                occupied.insert(slot);
                placed.insert(key, QPoint(col, row));
            }
            int slot = 0;
            for (const QString &key : keys) {
                if (placed.contains(key))
                    continue;
                while (occupied.contains(slot))
                    ++slot;
                occupied.insert(slot);
                placed.insert(key, QPoint(slot % cols, slot / cols));
            }
            for (const QString &key : keys) {
                const QPoint p = placed.value(key);
                QVariantMap m;
                m.insert(QStringLiteral("path"), key);
                m.insert(QStringLiteral("col"), p.x());
                m.insert(QStringLiteral("row"), p.y());
                m.insert(QStringLiteral("page"), 0);
                out.append(m);
            }
        }
        if (pageCountOut)
            *pageCountOut = 1;
        if (currentPageOut)
            *currentPageOut = 0;
        return out;
    }

    if (autoArrange) {
        for (int i = 0; i < keys.size(); ++i) {
            const int page = i / capacity;
            const int rem = i % capacity;
            QVariantMap m;
            m.insert(QStringLiteral("path"), keys.at(i));
            m.insert(QStringLiteral("col"), rem % cols);
            m.insert(QStringLiteral("row"), rem / cols);
            m.insert(QStringLiteral("page"), page);
            out.append(m);
            maxPage = qMax(maxPage, page);
        }
    } else {
        QSet<qint64> occupied;
        struct Slot { int col; int row; int page; };
        QHash<QString, Slot> placed;
        auto slotKey = [cols](int page, int col, int row) -> qint64 {
            return static_cast<qint64>(page) * 1000000LL + row * cols + col;
        };
        for (const QString &key : keys) {
            const QVariant v = savedPositionsLower.value(key.toLower());
            if (!v.isValid())
                continue;
            const QVariantList triple = v.toList();
            if (triple.size() < 2)
                continue;
            const int col = triple.at(0).toInt();
            const int row = triple.at(1).toInt();
            const int page = triple.size() >= 3 ? qMax(0, triple.at(2).toInt()) : 0;
            if (col < 0 || col >= cols || row < 0 || row >= rows)
                continue;
            const qint64 sk = slotKey(page, col, row);
            if (occupied.contains(sk))
                continue;
            occupied.insert(sk);
            placed.insert(key, Slot{col, row, page});
        }
        struct FreeSlot { int col; int row; int page; };
        auto findSlotOnPage = [&](int page, FreeSlot *out) -> bool {
            for (int slot = 0; slot < capacity; ++slot) {
                const int col = slot % cols;
                const int row = slot / cols;
                if (!occupied.contains(slotKey(page, col, row))) {
                    out->col = col;
                    out->row = row;
                    out->page = page;
                    return true;
                }
            }
            return false;
        };
        for (const QString &key : keys) {
            if (placed.contains(key))
                continue;
            const int cur = qBound(0, currentPage, 11);
            FreeSlot fs{0, 0, cur};
            bool found = findSlotOnPage(cur, &fs);
            for (int page = 0; page < 12 && !found; ++page) {
                if (page != cur)
                    found = findSlotOnPage(page, &fs);
            }
            if (!found) {
                // All 12 pages full: fall back to the last page's first slot
                // rather than dropping the item.
                fs = FreeSlot{0, 0, 11};
            }
            occupied.insert(slotKey(fs.page, fs.col, fs.row));
            placed.insert(key, Slot{fs.col, fs.row, fs.page});
        }
        for (const QString &key : keys) {
            const Slot p = placed.value(key);
            QVariantMap m;
            m.insert(QStringLiteral("path"), key);
            m.insert(QStringLiteral("col"), p.col);
            m.insert(QStringLiteral("row"), p.row);
            m.insert(QStringLiteral("page"), p.page);
            out.append(m);
            maxPage = qMax(maxPage, p.page);
        }
    }

    const int count = qMax(1, maxPage + 1);
    if (pageCountOut)
        *pageCountOut = count;
    if (currentPageOut)
        *currentPageOut = qBound(0, currentPage, count - 1);
    return out;
}

QVariantMap DesktopIconService::loadPositions(const QString &file)
{
    QVariantMap out;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return out;
    const QJsonObject items = doc.object().value(QStringLiteral("items")).toObject();
    for (auto it = items.constBegin(); it != items.constEnd(); ++it) {
        const QJsonObject obj = it.value().toObject();
        if (!obj.contains(QStringLiteral("col")) || !obj.contains(QStringLiteral("row")))
            continue;
        QVariantList pair;
        pair << obj.value(QStringLiteral("col")).toInt(-1)
             << obj.value(QStringLiteral("row")).toInt(-1);
        out.insert(it.key().toLower(), pair);
    }
    return out;
}

QVariantMap DesktopIconService::loadPages(const QString &file)
{
    QVariantMap out;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return out;
    const QJsonObject items = doc.object().value(QStringLiteral("items")).toObject();
    for (auto it = items.constBegin(); it != items.constEnd(); ++it) {
        const QJsonObject obj = it.value().toObject();
        if (obj.contains(QStringLiteral("page")))
            out.insert(it.key().toLower(), obj.value(QStringLiteral("page")).toInt(0));
    }
    return out;
}

QVariantMap DesktopIconService::loadPagingState(const QString &file)
{
    QVariantMap out;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return out;
    const QJsonObject root = doc.object();
    const QJsonObject legacy = root.value(QStringLiteral("paging")).toObject();
    const int count = root.contains(QStringLiteral("pageCount"))
        ? root.value(QStringLiteral("pageCount")).toInt(1)
        : legacy.value(QStringLiteral("pageCount")).toInt(1);
    const int current = root.contains(QStringLiteral("currentPage"))
        ? root.value(QStringLiteral("currentPage")).toInt(0)
        : legacy.value(QStringLiteral("currentPage")).toInt(0);
    out.insert(QStringLiteral("pageCount"), qBound(1, count, 12));
    out.insert(QStringLiteral("currentPage"), qBound(0, current, 11));
    return out;
}

bool DesktopIconService::savePositions(const QString &file, const QVariantMap &positionsByPath,
                                       int columns)
{
    return savePositions(file, positionsByPath, columns, 1, 0, {}, true);
}

bool DesktopIconService::savePositions(const QString &file, const QVariantMap &positionsByPath,
                                       int columns, int pageCount, int currentPage,
                                       const QVariantMap &pagesByPath, bool keepPages)
{
    QJsonObject itemsObj;
    for (auto it = positionsByPath.constBegin(); it != positionsByPath.constEnd(); ++it) {
        const QVariantList pair = it.value().toList();
        if (pair.size() < 2)
            continue;
        QJsonObject obj;
        obj.insert(QStringLiteral("col"), pair.at(0).toInt());
        obj.insert(QStringLiteral("row"), pair.at(1).toInt());
        if (keepPages) {
            const int page = pagesByPath.contains(it.key().toLower())
                ? pagesByPath.value(it.key().toLower()).toInt()
                : (pair.size() >= 3 ? pair.at(2).toInt() : 0);
            obj.insert(QStringLiteral("page"), qMax(0, page));
        }
        itemsObj.insert(it.key(), obj);
    }
    QJsonObject grid;
    grid.insert(QStringLiteral("cols"), qMax(1, columns));
    grid.insert(QStringLiteral("cellW"), kCellW);
    grid.insert(QStringLiteral("cellH"), kCellH);
    grid.insert(QStringLiteral("padding"), kPadding);
    QJsonObject root;
    root.insert(QStringLiteral("version"), 2);
    root.insert(QStringLiteral("grid"), grid);
    root.insert(QStringLiteral("pageCount"), qBound(1, pageCount, 12));
    root.insert(QStringLiteral("currentPage"), qBound(0, currentPage, 11));
    root.insert(QStringLiteral("items"), itemsObj);
    root.insert(QStringLiteral("hidden"), QJsonArray());

    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly))
        return false;
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return out.commit();
}

QString DesktopIconService::desktopIconsJsonPath()
{
    return QDir(Settings::configDir()).filePath(QStringLiteral("desktop-icons.json"));
}

QString DesktopIconService::resolvedDirShortcutTarget(const QString &lnkPath)
{
    const QString resolved = winutil::resolveShortcutTarget(lnkPath);
    if (resolved.isEmpty())
        return {};
    const QString native = QDir::toNativeSeparators(QFileInfo(resolved).absoluteFilePath());
    const DWORD attrs = GetFileAttributesW(native.toStdWString().c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY))
        return {};
    return native;
}

bool DesktopIconService::probeToFile(const QString &file)
{
    Settings settings;
    DesktopIconService svc(&settings);
    svc.m_persistLayout = false;
    svc.refresh();
    QJsonObject root;
    root.insert(QStringLiteral("status"), settings.desktopIconsStatus());
    root.insert(QStringLiteral("enabled"), settings.desktopIconsEnabled());
    root.insert(QStringLiteral("autoArrange"), settings.desktopIconsAutoArrange());
    root.insert(QStringLiteral("showRecycleBin"), false); // deprecated/ignored in round 12
    root.insert(QStringLiteral("columns"), svc.columns());
    root.insert(QStringLiteral("pagingEnabled"), svc.pagingEnabled());
    root.insert(QStringLiteral("pageCount"), svc.pageCount());
    root.insert(QStringLiteral("currentPage"), svc.currentPage());
    root.insert(QStringLiteral("rowsPerPage"), svc.rowsPerPage());
    root.insert(QStringLiteral("jsonPath"), desktopIconsJsonPath());
    QJsonObject grid;
    grid.insert(QStringLiteral("cols"), svc.columns());
    grid.insert(QStringLiteral("cellW"), kCellW);
    grid.insert(QStringLiteral("cellH"), kCellH);
    grid.insert(QStringLiteral("padding"), kPadding);
    root.insert(QStringLiteral("grid"), grid);
    root.insert(QStringLiteral("defView"), DesktopShellHost::probeJson());
    QJsonArray items;
    for (const Item &it : svc.m_items) {
        QJsonObject o;
        o.insert(QStringLiteral("path"), it.key);
        o.insert(QStringLiteral("name"), it.name);
        o.insert(QStringLiteral("fileName"), it.fileName);
        o.insert(QStringLiteral("iconKind"), it.iconKind);
        o.insert(QStringLiteral("col"), it.col);
        o.insert(QStringLiteral("row"), it.row);
        o.insert(QStringLiteral("page"), it.page);
        o.insert(QStringLiteral("isDir"), it.isDir);
        o.insert(QStringLiteral("isDirShortcut"), it.isDirShortcut);
        o.insert(QStringLiteral("shortcutTargetDir"), it.shortcutTargetDir);
        o.insert(QStringLiteral("isLnk"), it.isLnk);
        o.insert(QStringLiteral("isRecycle"), it.isRecycle);
        o.insert(QStringLiteral("isPublic"), it.isPublic);
        o.insert(QStringLiteral("size"), it.size);
        o.insert(QStringLiteral("iconKey"), DesktopIconService::iconKeyForItem(it));
        items.append(o);
    }
    root.insert(QStringLiteral("itemCount"), items.size());
    root.insert(QStringLiteral("items"), items);
    root.insert(QStringLiteral("selected"),
                QJsonArray::fromStringList(svc.selectedPaths()));

    QFile out(file);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;
    return out.write(QJsonDocument(root).toJson(QJsonDocument::Indented)) >= 0;
}

// ---------------- desktop icons & directory sizes ----------------

QString DesktopIconService::iconKeyForItem(const Item &it)
{
    if (it.isDir || it.isRecycle || it.isDirShortcut)
        return {};
    const QString ext = it.extension.trimmed().toLower();
    if (ext == QStringLiteral("lnk") || ext == QStringLiteral("exe")
        || ext == QStringLiteral("url")) {
        return QStringLiteral("dicon2:")
            + QString::fromLatin1(QCryptographicHash::hash(it.key.toLower().toUtf8(),
                                                           QCryptographicHash::Md5)
                                      .toHex());
    }
    if (ext.isEmpty())
        return {};
    if (FileManagerService::isImageExtension(ext)
        || FileManagerService::isVideoExtension(ext)) {
        const QByteArray payload = (it.key.toLower() + QLatin1Char('|')
                                    + QString::number(it.modified) + QLatin1Char('|')
                                    + QString::number(it.size))
                                       .toUtf8();
        return QStringLiteral("dthumb2:")
            + QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Md5)
                                      .toHex());
    }
    // Regular files (md/txt/pdf/zip/…) show the icon of their associated
    // application ("打开它的应用"), matching the file window.
    return QStringLiteral("dext2:") + QString::fromLatin1(ext.toUtf8().toHex());
}

void DesktopIconService::scheduleIcons()
{
    bool changed = false;
    for (auto it = m_iconKeys.begin(); it != m_iconKeys.end();) {
        if (!findItem(it.key())) {
            it = m_iconKeys.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }

    QSet<QString> liveKeys;
    QVariantList jobs;
    for (const Item &it : m_items) {
        const QString key = iconKeyForItem(it);
        if (key.isEmpty())
            continue;
        liveKeys.insert(key);
        const QString current = m_iconKeys.value(it.key).toString();
        // A failed thumbnail may already have fallen back to its type icon;
        // keep that fallback instead of retrying the failed primary key.
        if (m_failedIconKeys.contains(key) && !current.isEmpty() && current != key)
            continue;
        if (m_icons && m_icons->contains(key)) {
            if (current != key) {
                m_iconKeys.insert(it.key, key);
                changed = true;
            }
            continue;
        }
        if (!current.isEmpty() && current != key) {
            m_iconKeys.remove(it.key);
            changed = true;
        }
        if (!m_icons)
            continue;
        if (m_pendingIconKeys.contains(key) || m_failedIconKeys.contains(key))
            continue;
        m_pendingIconKeys.insert(key);
        const QString ext = it.extension.trimmed().toLower();
        const bool thumb = key.startsWith(QStringLiteral("dthumb2:"));
        QVariantMap job;
        job.insert(QStringLiteral("path"), it.key);
        job.insert(QStringLiteral("key"), key);
        job.insert(QStringLiteral("thumb"), thumb);
        job.insert(QStringLiteral("ext"), ext);
        job.insert(QStringLiteral("fallbackKey"),
                   thumb && !ext.isEmpty()
                       ? (QStringLiteral("dext2:") + QString::fromLatin1(ext.toUtf8().toHex()))
                       : QString());
        jobs.append(job);
    }
    for (auto it = m_failedIconKeys.begin(); it != m_failedIconKeys.end();) {
        if (!liveKeys.contains(*it))
            it = m_failedIconKeys.erase(it);
        else
            ++it;
    }
    if (changed)
        emit iconsChanged();
    if (jobs.isEmpty() || !m_icons)
        return;
    m_iconPool.start(new DesktopTask([this, jobs]() {
        for (const QVariant &v : jobs) {
            const QVariantMap job = v.toMap();
            const QString path = job.value(QStringLiteral("path")).toString();
            const QString key = job.value(QStringLiteral("key")).toString();
            const QString ext = job.value(QStringLiteral("ext")).toString();
            const QString fallbackKey = job.value(QStringLiteral("fallbackKey")).toString();
            const bool thumb = job.value(QStringLiteral("thumb")).toBool();
            QImage image;
            QString finalKey = key;
            if (thumb) {
                image = FileManagerService::shellThumbnail(path, 128);
                if (image.isNull() && FileManagerService::isImageExtension(ext)) {
                    QImageReader reader(path);
                    reader.setAutoTransform(true);
                    const QSize sz = reader.size();
                    if (sz.isValid())
                        reader.setScaledSize(sz.scaled(128, 128, Qt::KeepAspectRatio));
                    image = reader.read();
                }
                if (image.isNull() && !fallbackKey.isEmpty()) {
                    image = FileManagerService::shellFileTypeIcon(path, ext, true);
                    finalKey = fallbackKey;
                }
            } else if (key.startsWith(QStringLiteral("dicon2:"))) {
                image = FileManagerService::shellFileTypeIcon(path, ext, false);
            } else {
                image = FileManagerService::shellFileTypeIcon(path, ext, true);
            }
            QMetaObject::invokeMethod(
                this,
                [this, path, key, finalKey, image]() {
                    finishIconJob(path, key, finalKey, image);
                },
                Qt::QueuedConnection);
        }
    }));
}

void DesktopIconService::finishIconJob(const QString &path, const QString &requestedKey,
                                       const QString &finalKey, const QImage &image)
{
    m_pendingIconKeys.remove(requestedKey);
    if (image.isNull()) {
        m_failedIconKeys.insert(requestedKey);
        return;
    }
    if (requestedKey != finalKey)
        m_failedIconKeys.insert(requestedKey);
    if (m_icons && !m_icons->contains(finalKey))
        m_icons->setImage(finalKey, image);
    const Item *it = findItem(path);
    if (!it)
        return;
    if (m_iconKeys.value(it->key).toString() == finalKey)
        return;
    m_iconKeys.insert(it->key, finalKey);
    emit iconsChanged();
}

void DesktopIconService::requestDirSize(const QString &path)
{
    const Item *it = findItem(path);
    if (!it || !it->isDir)
        return;
    const QString key = it->key;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const auto cachedTime = m_dirSizeTimes.constFind(key);
    if (m_dirSizes.contains(key) && cachedTime != m_dirSizeTimes.constEnd()
        && now - cachedTime.value() < 30000) {
        const QVariantMap cached = m_dirSizes.value(key).toMap();
        if (!cached.value(QStringLiteral("pending")).toBool()) {
            emit dirSizeReady(key, cached.value(QStringLiteral("bytes")).toLongLong(),
                              cached.value(QStringLiteral("truncated")).toBool());
            return;
        }
    }
    if (m_dirSizePending && m_dirSizePath == key)
        return;
    if (m_dirSizeCancel)
        m_dirSizeCancel->store(true);
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    m_dirSizeCancel = cancel;
    m_dirSizePath = key;
    m_dirSizePending = true;
    QVariantMap pending;
    pending.insert(QStringLiteral("pending"), true);
    m_dirSizes.insert(key, pending);
    emit dirSizesChanged();

    m_dirSizePool.start(new DesktopTask([this, key, cancel]() {
        bool truncated = false;
        qint64 bytes = 0;
        qint64 total = 0;
        const bool isDrive = FileManagerService::isDriveRootPath(key);
        if (isDrive) {
            ULARGE_INTEGER avail{}, totalBytes{}, freeBytes{};
            const std::wstring w = QDir::toNativeSeparators(key).toStdWString();
            if (GetDiskFreeSpaceExW(w.c_str(), &avail, &totalBytes, &freeBytes)) {
                total = qint64(totalBytes.QuadPart);
                bytes = qint64(totalBytes.QuadPart - freeBytes.QuadPart);
                if (bytes < 0)
                    bytes = 0;
            }
        } else {
            bytes = FileManagerService::boundedDirectorySize(key, 100, 20000, &truncated);
        }
        if (cancel->load())
            return;
        QMetaObject::invokeMethod(
            this,
            [this, key, cancel, bytes, truncated, isDrive, total]() {
                if (cancel->load())
                    return;
                QVariantMap m;
                m.insert(QStringLiteral("bytes"), bytes);
                m.insert(QStringLiteral("truncated"), truncated);
                m.insert(QStringLiteral("isDrive"), isDrive);
                if (isDrive)
                    m.insert(QStringLiteral("total"), total);
                m.insert(QStringLiteral("pending"), false);
                m_dirSizes.insert(key, m);
                m_dirSizeTimes.insert(key, QDateTime::currentMSecsSinceEpoch());
                if (m_dirSizePath == key)
                    m_dirSizePending = false;
                emit dirSizesChanged();
                emit dirSizeReady(key, bytes, truncated);
            },
            Qt::QueuedConnection);
    }));
}

// ---------------- service lifecycle ----------------

int DesktopIconService::currentColumns() const
{
    int width = 1920;
    if (QScreen *screen = QGuiApplication::primaryScreen())
        width = screen->availableGeometry().width();
    return computeColumns(width);
}

void DesktopIconService::start()
{
    m_active = true;
    if (pagingEnabled()) {
        m_currentPage = loadPagingState(desktopIconsJsonPath())
                            .value(QStringLiteral("currentPage"))
                            .toInt();
    }
    updateWatch();
    refresh();
}

void DesktopIconService::stop()
{
    m_active = false;
    if (m_watchTimer)
        m_watchTimer->stop();
    if (m_pollTimer)
        m_pollTimer->stop();
    m_watchedDirs.clear();
    m_watchKeys.clear();
    m_watchEnabled = true;
}

void DesktopIconService::setWatching(bool enabled)
{
    m_watchEnabled = enabled;
    if (!enabled) {
        if (m_watchTimer)
            m_watchTimer->stop();
        if (m_pollTimer)
            m_pollTimer->stop();
    } else {
        updateWatch();
    }
}

void DesktopIconService::updateWatch()
{
    const QStringList dirs = m_desktopDirsOverride.isEmpty() ? desktopDirectories()
                                                             : m_desktopDirsOverride;
    QStringList want;
    for (const QString &d : dirs) {
        if (!d.isEmpty() && FileManagerService::directoryStamp(d, nullptr, nullptr))
            want.append(d);
    }
    const bool same = want == m_watchedDirs && m_watchKeys.size() == want.size();
    if (!same) {
        m_watchedDirs = want;
        m_watchKeys.clear();
        for (const QString &d : m_watchedDirs) {
            quint64 creation = 0;
            qint64 lastWrite = 0;
            if (FileManagerService::directoryStamp(d, &creation, &lastWrite))
                m_watchKeys.insert(d, qMakePair(creation, lastWrite));
        }
    }
    if (m_pollTimer) {
        if (m_active && m_watchEnabled && !m_watchedDirs.isEmpty()) {
            if (!m_pollTimer->isActive())
                m_pollTimer->start();
        } else {
            m_pollTimer->stop();
        }
    }
}

void DesktopIconService::refresh()
{
    const QStringList dirs = m_desktopDirsOverride.isEmpty() ? desktopDirectories()
                                                             : m_desktopDirsOverride;
    const QString userDir = dirs.value(0);
    const QString publicDir = dirs.value(1);
    m_desktopDir = userDir;
    m_publicDir = publicDir;

    QHash<QString, Item> merged;
    auto scanInto = [&merged](const QString &dir, bool isPublic) {
        if (dir.isEmpty() || !QDir(dir).exists())
            return;
        QVector<FileEntry> entries = FileManagerService::scanDirectoryEntries(dir, false);
        for (const FileEntry &e : entries) {
            Item it;
            it.key = QDir::toNativeSeparators(QFileInfo(e.path).absoluteFilePath());
            it.fileName = QFileInfo(e.path).fileName();
            if (it.fileName.isEmpty())
                it.fileName = e.name;
            it.name = e.name.isEmpty() ? it.fileName : e.name;
            it.dirPath = dir;
            it.isDir = e.isDir;
            it.isDirShortcut = e.isDirShortcut;
            if (it.isDirShortcut) {
                it.shortcutTargetDir = resolvedDirShortcutTarget(it.key);
                if (it.shortcutTargetDir.isEmpty())
                    it.isDirShortcut = false;
            }
            it.extension = e.extension;
            it.isLnk = !e.isDir && e.extension.compare(QStringLiteral("lnk"), Qt::CaseInsensitive) == 0;
            it.isPublic = isPublic;
            it.size = e.size;
            it.modified = e.modified;
            it.iconKind = it.isDirShortcut
                ? QStringLiteral("folder")
                : FileIconTheme::kindFor(it.name, e.isDir, e.extension, it.isLnk);
            merged.insert(it.fileName.toLower(), it);
        }
    };
    scanInto(publicDir, true);
    scanInto(userDir, false);

    QVector<Item> items;
    QVector<Item> fileItems;
    fileItems.reserve(merged.size());
    for (auto it = merged.constBegin(); it != merged.constEnd(); ++it)
        fileItems.append(it.value());
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(fileItems.begin(), fileItems.end(), [&collator](const Item &a, const Item &b) {
        if (a.isDir != b.isDir)
            return a.isDir;
        const int c = collator.compare(a.name, b.name);
        if (c != 0)
            return c < 0;
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    items += fileItems;

    const int cols = currentColumns();
    m_columns = cols;
    int height = 1080;
    if (QScreen *screen = QGuiApplication::primaryScreen())
        height = screen->availableGeometry().height();
    m_rowsPerPage = computeRows(height);
    const bool paging = pagingEnabled();

    QStringList keys;
    keys.reserve(items.size());
    for (const Item &it : items)
        keys.append(it.key);

    const QString jsonFile = desktopIconsJsonPath();
    const QVariantMap savedBase = loadPositions(jsonFile);
    const QVariantMap savedPageMap = loadPages(jsonFile);
    m_storedPages = savedPageMap;
    QVariantMap savedForLayout;
    int pageCountHint = 1;
    int currentHint = 0;
    if (paging) {
        // Drop empty pages (including page 0) and remap to contiguous pages.
        QSet<int> used;
        for (const QString &key : keys) {
            const QString lower = key.toLower();
            if (savedBase.contains(lower))
                used.insert(qMax(0, savedPageMap.value(lower, 0).toInt()));
        }
        QList<int> sorted = used.values();
        std::sort(sorted.begin(), sorted.end());
        QHash<int, int> remap;
        for (int i = 0; i < sorted.size(); ++i)
            remap.insert(sorted.at(i), i);
        m_currentPage = remap.value(m_currentPage, qBound(0, m_currentPage, qMax(0, sorted.size() - 1)));
        currentHint = m_currentPage;
        if (m_tempPage && m_tempPrepend) {
            currentHint = 0;
        } else if (!m_tempPage && m_currentPage > 0 && !remap.contains(m_currentPage)) {
            // current page was dropped: fall back to nearest earlier page
            int fallback = 0;
            for (int i = 0; i < sorted.size(); ++i) {
                if (sorted.at(i) <= m_currentPage)
                    fallback = i;
            }
            m_currentPage = fallback;
            currentHint = fallback;
        }
        for (const QString &key : keys) {
            const QString lower = key.toLower();
            // New items have no saved slot yet: leave them out of savedForLayout
            // so computeLayout places them in a free slot on the current page.
            // (Filling in a synthetic {0,0,0} made a new drop steal the
            // page-0 (0,0) slot from an existing icon and push that icon to
            // the current page — visually swapping the two icons.)
            if (!savedBase.contains(lower))
                continue;
            int page = remap.value(qMax(0, savedPageMap.value(lower, 0).toInt()), 0);
            if (m_tempPage && m_tempPrepend)
                ++page;
            QVariantList triple;
            triple << savedBase.value(lower, QVariantList{0, 0}).toList().value(0, 0).toInt()
                   << savedBase.value(lower, QVariantList{0, 0}).toList().value(1, 0).toInt()
                   << page;
            savedForLayout.insert(lower, triple);
        }
        pageCountHint = qMax(1, sorted.size());
    } else {
        for (auto it = savedBase.constBegin(); it != savedBase.constEnd(); ++it)
            savedForLayout.insert(it.key(), it.value());
    }

    int computedPages = 1;
    int computedCurrent = 0;
    const QVariantList layout = computeLayout(keys, savedForLayout, cols, autoArrange(), paging,
                                              currentHint, m_rowsPerPage, &computedPages,
                                              &computedCurrent);
    int newPageCount = paging ? computedPages : 1;
    int newCurrentPage = paging ? computedCurrent : 0;
    if (paging) {
        if (m_tempPage && m_tempPrepend) {
            newPageCount = qMax(newPageCount, 1);
            newCurrentPage = 0;
        } else if (m_tempPage && !m_tempPrepend) {
            newPageCount = qMax(newPageCount, pageCountHint) + 1;
            newCurrentPage = newPageCount - 1;
        }
    }
    const bool pageStateChanged = newPageCount != m_pageCount || newCurrentPage != m_currentPage;
    m_pageCount = newPageCount;
    m_currentPage = newCurrentPage;

    QHash<QString, QVector3D> slotByLower;
    for (const QVariant &v : layout) {
        const QVariantMap m = v.toMap();
        slotByLower.insert(m.value(QStringLiteral("path")).toString().toLower(),
                           QVector3D(m.value(QStringLiteral("col")).toInt(),
                                     m.value(QStringLiteral("row")).toInt(),
                                     m.value(QStringLiteral("page")).toInt()));
    }
    for (Item &it : items) {
        const QVector3D p = slotByLower.value(it.key.toLower());
        it.col = int(p.x());
        it.row = int(p.y());
        it.page = paging ? int(p.z()) : 0;
    }

    // Detect a newly created folder (context menu "新建目录") to trigger rename.
    QString newFolderKey;
    if (m_pendingNewFolder) {
        for (const Item &it : items) {
            if (it.isRecycle)
                continue;
            if (!m_pendingKnownKeys.contains(it.key.toLower())) {
                newFolderKey = it.key;
                break;
            }
        }
        if (!newFolderKey.isEmpty())
            m_pendingNewFolder = false;
    }

    // Signature controls itemsChanged (avoid delegate churn on position-only changes).
    QString sig;
    for (const Item &it : items) {
        sig += it.key + QChar(0x1f) + it.name + QChar(0x1f) + it.iconKind + QChar(0x1f)
            + (it.isDir ? QLatin1Char('1') : QLatin1Char('0')) + QChar(0x1f)
            + (it.isDirShortcut ? QLatin1Char('1') : QLatin1Char('0')) + QChar(0x1f)
            + it.shortcutTargetDir + QChar(0x1f)
            + QString::number(it.size) + QChar(0x1e);
    }
    const bool itemsDiffer = sig != m_signature;
    m_signature = sig;

    QVariantList itemList;
    itemList.reserve(items.size());
    QVariantMap positions;
    QVariantMap currentLower;
    QHash<QString, QString> exactByLower;
    for (const Item &it : items) {
        QVariantMap m;
        m.insert(QStringLiteral("path"), it.key);
        m.insert(QStringLiteral("name"), it.name);
        m.insert(QStringLiteral("fileName"), it.fileName);
        m.insert(QStringLiteral("isDir"), it.isDir);
        m.insert(QStringLiteral("isDirShortcut"), it.isDirShortcut);
        m.insert(QStringLiteral("shortcutTargetDir"), it.shortcutTargetDir);
        m.insert(QStringLiteral("isLnk"), it.isLnk);
        m.insert(QStringLiteral("isRecycle"), it.isRecycle);
        m.insert(QStringLiteral("isPublic"), it.isPublic);
        m.insert(QStringLiteral("iconKind"), it.iconKind);
        m.insert(QStringLiteral("extension"), it.extension);
        m.insert(QStringLiteral("col"), it.col);
        m.insert(QStringLiteral("row"), it.row);
        m.insert(QStringLiteral("page"), it.page);
        m.insert(QStringLiteral("size"), it.size);
        itemList.append(m);
        QVariantList pair;
        pair << it.col << it.row;
        if (paging)
            pair << it.page;
        positions.insert(it.key, pair);
        currentLower.insert(it.key.toLower(), pair);
        exactByLower.insert(it.key.toLower(), it.key);
    }

    // Filter selection to still-existing keys.
    QSet<QString> newSelected;
    for (const QString &sel : m_selected) {
        const QString exact = exactByLower.value(sel.toLower());
        if (!exact.isEmpty())
            newSelected.insert(exact);
    }
    if (!newFolderKey.isEmpty())
        newSelected = QSet<QString>{newFolderKey};
    const bool selectionChangedNow = newSelected != m_selected;

    const bool positionsDiffer = positions != m_positions;
    m_items = items;
    m_itemsList = itemList;
    m_positions = positions;
    m_selected = newSelected;
    m_savedPositions = currentLower;
    m_lastSelectedIndex = indexOfKey(firstSelectedPath());

    QVariantMap originalSaved;
    if (paging) {
        for (const QString &key : keys) {
            const QString lower = key.toLower();
            if (!savedBase.contains(lower))
                continue;
            const QVariantList basePair = savedBase.value(lower).toList();
            QVariantList triple;
            triple << basePair.value(0).toInt() << basePair.value(1).toInt()
                   << savedPageMap.value(lower, 0).toInt();
            originalSaved.insert(lower, triple);
        }
    } else {
        originalSaved = savedBase;
    }
    if (!m_tempPage && currentLower != originalSaved)
        saveCurrentLayout();
    if (itemsDiffer)
        emit itemsChanged();
    if (positionsDiffer || pageStateChanged)
        emit layoutChanged();
    if (pageStateChanged)
        emit pageChanged();
    if (selectionChangedNow)
        emit selectionChanged();
    if (!m_dirSizes.isEmpty()) {
        m_dirSizes.clear();
        m_dirSizeTimes.clear();
        m_dirSizePending = false;
        if (m_dirSizeCancel)
            m_dirSizeCancel->store(true);
        emit dirSizesChanged();
    }
    scheduleIcons();
    if (m_active)
        updateWatch();
    if (!newFolderKey.isEmpty()) {
        emit startRenameRequested(newFolderKey);
    }
}

void DesktopIconService::relayout()
{
    const bool paging = pagingEnabled();
    int height = 1080;
    if (QScreen *screen = QGuiApplication::primaryScreen())
        height = screen->availableGeometry().height();
    m_rowsPerPage = computeRows(height);
    if (m_items.isEmpty()) {
        const int cols = currentColumns();
        if (cols != m_columns) {
            m_columns = cols;
            emit layoutChanged();
        }
        if (paging && (m_pageCount != 1 || m_currentPage != 0)) {
            m_pageCount = 1;
            m_currentPage = 0;
            emit pageChanged();
        }
        return;
    }
    const int cols = currentColumns();
    m_columns = cols;
    QStringList keys;
    keys.reserve(m_items.size());
    for (const Item &it : m_items)
        keys.append(it.key);
    QVariantMap saved = m_savedPositions.isEmpty()
        ? loadPositions(desktopIconsJsonPath()) : m_savedPositions;
    if (paging && m_tempPage && m_tempPrepend) {
        QVariantMap shifted;
        for (auto it = saved.constBegin(); it != saved.constEnd(); ++it) {
            const QVariantList triple = it.value().toList();
            QVariantList outTriple = triple;
            const int page = triple.size() >= 3 ? triple.at(2).toInt() : 0;
            if (outTriple.size() >= 3)
                outTriple[2] = page + 1;
            else
                outTriple << page + 1;
            shifted.insert(it.key(), outTriple);
        }
        saved = shifted;
    }
    int computedPages = 1;
    int computedCurrent = m_currentPage;
    const QVariantList layout = computeLayout(keys, saved, cols, autoArrange(), paging,
                                              m_currentPage, m_rowsPerPage, &computedPages,
                                              &computedCurrent);
    const int oldPageCount = m_pageCount;
    const int oldCurrentPage = m_currentPage;
    if (paging) {
        m_pageCount = computedPages;
        m_currentPage = computedCurrent;
        if (m_tempPage) {
            if (m_tempPrepend) {
                m_pageCount = qMax(m_pageCount, qMax(oldPageCount, 2));
                m_currentPage = 0;
            } else {
                m_pageCount = qMax(m_pageCount, oldPageCount);
                if (m_pageCount < 1)
                    m_pageCount = 1;
                m_currentPage = m_pageCount - 1;
            }
        }
    } else {
        m_pageCount = 1;
        m_currentPage = 0;
    }
    QVariantMap positions;
    QVariantMap currentLower;
    for (const QVariant &v : layout) {
        const QVariantMap m = v.toMap();
        const QString key = m.value(QStringLiteral("path")).toString();
        const int col = m.value(QStringLiteral("col")).toInt();
        const int row = m.value(QStringLiteral("row")).toInt();
        const int page = paging ? m.value(QStringLiteral("page")).toInt() : 0;
        QVariantList pair;
        pair << col << row;
        if (paging)
            pair << page;
        positions.insert(key, pair);
        currentLower.insert(key.toLower(), pair);
        for (Item &it : m_items) {
            if (it.key == key) {
                it.col = col;
                it.row = row;
                it.page = page;
                break;
            }
        }
    }
    for (int i = 0; i < m_itemsList.size() && i < m_items.size(); ++i) {
        QVariantMap m = m_itemsList.at(i).toMap();
        m.insert(QStringLiteral("col"), m_items.at(i).col);
        m.insert(QStringLiteral("row"), m_items.at(i).row);
        m.insert(QStringLiteral("page"), m_items.at(i).page);
        m_itemsList[i] = m;
    }
    m_positions = positions;
    if (!m_tempPage)
        m_savedPositions = currentLower;
    if (!m_tempPage)
        saveCurrentLayout();
    emit layoutChanged();
    if (paging && (oldPageCount != m_pageCount || oldCurrentPage != m_currentPage))
        emit pageChanged();
}

bool DesktopIconService::pagingEnabled() const
{
    return m_settings ? m_settings->desktopIconsPagingEnabled() : false;
}

void DesktopIconService::setCurrentPage(int page)
{
    if (!pagingEnabled())
        return;
    if (m_tempPage) {
        // Leaving a temporary page without dropping: discard it.
        cancelTemporaryPage(false);
    }
    const int clamped = qBound(0, page, qMax(0, m_pageCount - 1));
    if (clamped == m_currentPage)
        return;
    m_currentPage = clamped;
    saveCurrentLayout();
    emit pageChanged();
}

void DesktopIconService::nextPage()
{
    if (m_currentPage + 1 < m_pageCount)
        setCurrentPage(m_currentPage + 1);
}

void DesktopIconService::prevPage()
{
    if (m_currentPage > 0)
        setCurrentPage(m_currentPage - 1);
}

bool DesktopIconService::ensureAdjacentPage(int direction)
{
    if (!pagingEnabled())
        return false;
    if (direction > 0) {
        if (m_tempPage && !m_tempPrepend)
            return true;
        m_tempPage = false;
        m_tempPrepend = false;
        if (m_currentPage + 1 < m_pageCount) {
            const int next = m_currentPage + 1;
            m_currentPage = next;
            saveCurrentLayout();
            emit pageChanged();
            return true;
        }
        if (m_pageCount >= 12)
            return false;
        m_tempPage = true;
        m_tempPrepend = false;
        m_tempSourcePage = m_currentPage;
        m_pageCount += 1;
        m_currentPage = m_pageCount - 1;
        emit pageChanged();
        emit layoutChanged();
        return true;
    }
    if (m_tempPage && m_tempPrepend)
        return true;
    if (!m_tempPage && m_currentPage > 0) {
        const int prev = m_currentPage - 1;
        m_currentPage = prev;
        saveCurrentLayout();
        emit pageChanged();
        return true;
    }
    if (m_tempPage && !m_tempPrepend) {
        // Leaving a trailing temporary page backwards: drop it and go back.
        cancelTemporaryPage(false);
        if (m_currentPage > 0) {
            m_currentPage -= 1;
            saveCurrentLayout();
            emit pageChanged();
        }
        return true;
    }
    if (m_pageCount >= 12)
        return false;
    m_tempPage = true;
    m_tempPrepend = true;
    m_tempSourcePage = 0;
    relayout();
    if (m_currentPage != 0) {
        m_currentPage = 0;
        emit pageChanged();
    }
    return true;
}

void DesktopIconService::cancelTemporaryPage(bool returnToSource)
{
    if (!m_tempPage)
        return;
    const int source = m_tempSourcePage;
    m_tempPage = false;
    m_tempPrepend = false;
    m_currentPage = returnToSource ? source : qBound(0, m_currentPage, qMax(0, m_pageCount - 1));
    relayout();
    m_currentPage = qBound(0, m_currentPage, qMax(0, m_pageCount - 1));
    emit pageChanged();
}

void DesktopIconService::saveCurrentLayout()
{
    if (!m_persistLayout || m_tempPage)
        return;
    const bool paging = pagingEnabled();
    QVariantMap exact;
    QVariantMap pages;
    for (const Item &it : m_items) {
        QVariantList pair;
        pair << it.col << it.row;
        if (paging) {
            pair << it.page;
            pages.insert(it.key.toLower(), it.page);
        }
        exact.insert(it.key, pair);
    }
    savePositions(desktopIconsJsonPath(), exact, m_columns, m_pageCount, m_currentPage,
                  paging ? pages : m_storedPages, true);
}

void DesktopIconService::migrateSavedPosition(const QString &oldKey, const QString &newKey)
{
    QVariantMap saved = loadPositions(desktopIconsJsonPath());
    const QVariantMap pages = loadPages(desktopIconsJsonPath());
    const QString oldLower = normalizedKey(oldKey).toLower();
    const QString newLower = normalizedKey(newKey).toLower();
    if (saved.contains(oldLower) && m_persistLayout) {
        const QVariant v = saved.take(oldLower);
        saved.insert(newLower, v);
        QVariantMap outPages = pages;
        if (pages.contains(oldLower)) {
            const QVariant p = outPages.take(oldLower);
            outPages.insert(newLower, p);
        }
        savePositions(desktopIconsJsonPath(), saved, currentColumns(), m_pageCount, m_currentPage,
                      outPages, true);
    }
}

void DesktopIconService::onTaskCompleted(const QString &kind, const QStringList &sources,
                                         const QString &destDir, const QString &newName,
                                         bool ok, const QStringList &producedPaths)
{
    Q_UNUSED(destDir);
    if (!ok)
        return;
    if (!m_cutPaths.isEmpty()
        && (kind == QStringLiteral("move") || kind == QStringLiteral("copy")
            || kind == QStringLiteral("delete"))) {
        bool cutChangedFlag = false;
        for (const QString &s : sources) {
            if (m_cutPaths.remove(normalizedKey(s)))
                cutChangedFlag = true;
        }
        if (cutChangedFlag)
            emit cutChanged();
    }
    if (kind == QStringLiteral("rename") && !sources.isEmpty()) {
        const QString oldKey = normalizedKey(sources.first());
        QString newKey = producedPaths.isEmpty() ? QString() : normalizedKey(producedPaths.first());
        if (newKey.isEmpty() && !newName.isEmpty())
            newKey = QDir::toNativeSeparators(
                QDir(QFileInfo(oldKey).absolutePath()).filePath(newName));
        if (!newKey.isEmpty() && newKey.compare(oldKey, Qt::CaseInsensitive) != 0) {
            migrateSavedPosition(oldKey, newKey);
            if (m_selected.contains(oldKey)
                || m_selected.contains(QDir::toNativeSeparators(sources.first()))) {
                QSet<QString> next;
                for (const QString &s : m_selected) {
                    next.insert(s.compare(oldKey, Qt::CaseInsensitive) == 0 ? newKey : s);
                }
                m_selected = next;
                emit selectionChanged();
            }
        }
        refresh();
        return;
    }
    if (m_active)
        refresh();
}

// ---------------- selection ----------------

QStringList DesktopIconService::selectedPaths() const
{
    QStringList out;
    for (const Item &it : m_items) {
        if (m_selected.contains(it.key))
            out.append(it.key);
    }
    return out;
}

int DesktopIconService::indexOfKey(const QString &path) const
{
    const QString needle = normalizedKey(path);
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).key.compare(needle, Qt::CaseInsensitive) == 0)
            return i;
    }
    return -1;
}

const DesktopIconService::Item *DesktopIconService::findItem(const QString &path) const
{
    const int idx = indexOfKey(path);
    return idx >= 0 ? &m_items.at(idx) : nullptr;
}

bool DesktopIconService::isSelected(const QString &path) const
{
    const int idx = indexOfKey(path);
    return idx >= 0 && m_selected.contains(m_items.at(idx).key);
}

QString DesktopIconService::firstSelectedPath() const
{
    for (const Item &it : m_items) {
        if (m_selected.contains(it.key))
            return it.key;
    }
    return {};
}

void DesktopIconService::selectPath(const QString &path, bool ctrl, bool shift)
{
    const int idx = indexOfKey(path);
    if (idx < 0)
        return;
    const QString key = m_items.at(idx).key;
    QSet<QString> next = m_selected;
    if (shift && m_lastSelectedIndex >= 0 && m_lastSelectedIndex < m_items.size()) {
        if (!ctrl)
            next.clear();
        const int a = qMin(m_lastSelectedIndex, idx);
        const int b = qMax(m_lastSelectedIndex, idx);
        for (int i = a; i <= b; ++i)
            next.insert(m_items.at(i).key);
    } else if (ctrl) {
        if (next.contains(key))
            next.remove(key);
        else
            next.insert(key);
        m_lastSelectedIndex = idx;
    } else {
        next = QSet<QString>{key};
        m_lastSelectedIndex = idx;
    }
    if (next != m_selected) {
        m_selected = next;
        emit selectionChanged();
    }
}

void DesktopIconService::deselectPath(const QString &path)
{
    const int idx = indexOfKey(path);
    if (idx < 0)
        return;
    const QString key = m_items.at(idx).key;
    if (m_selected.remove(key))
        emit selectionChanged();
}

void DesktopIconService::clearSelection()
{
    if (m_selected.isEmpty())
        return;
    m_selected.clear();
    m_lastSelectedIndex = -1;
    emit selectionChanged();
}

void DesktopIconService::selectAll()
{
    QSet<QString> next;
    for (const Item &it : m_items)
        next.insert(it.key);
    if (next != m_selected) {
        m_selected = next;
        emit selectionChanged();
    }
}

void DesktopIconService::setSelectedPaths(const QStringList &paths)
{
    QSet<QString> next;
    for (const QString &p : paths) {
        const int idx = indexOfKey(p);
        if (idx >= 0)
            next.insert(m_items.at(idx).key);
    }
    if (next != m_selected) {
        m_selected = next;
        emit selectionChanged();
    }
}

// ---------------- actions ----------------

bool DesktopIconService::isValidNewName(const QString &name) const
{
    QString err;
    return UnlockService::validateName(name.trimmed(), &err);
}

bool DesktopIconService::requestRename(const QString &path, const QString &newName)
{
    const Item *it = findItem(path);
    if (!it || it->isRecycle)
        return false;
    QString name = newName.trimmed();
    if (name.isEmpty())
        return false;
    if (it->isLnk && !name.endsWith(QStringLiteral(".lnk"), Qt::CaseInsensitive))
        name += QStringLiteral(".lnk");
    if (name == it->fileName)
        return false;
    QString err;
    if (!UnlockService::validateName(name, &err)) {
        setError(err);
        return false;
    }
    emit renameRequested(it->key, name);
    return true;
}

bool DesktopIconService::confirmDelete() const
{
    return m_settings ? m_settings->fileManagerConfirmDelete() : true;
}

void DesktopIconService::deleteSelection(bool permanent)
{
    QStringList sources;
    for (const Item &it : m_items) {
        if (m_selected.contains(it.key) && !it.isRecycle)
            sources.append(it.key);
    }
    if (sources.isEmpty())
        return;
    emit transferRequested(QStringLiteral("delete"), sources, QString(), permanent, false);
}

void DesktopIconService::activate(const QString &path)
{
    const Item *it = findItem(path);
    if (!it)
        return;
    if (it->isRecycle) {
        emit openFolderRequested(QStringLiteral("shell:RecycleBinFolder"));
        return;
    }
    if (it->isDir) {
        emit openFolderRequested(it->key);
        return;
    }
    const QString suffix = it->extension.trimmed().toLower();
    if (suffix == QStringLiteral("lnk") || suffix == QStringLiteral("url")) {
        const QString resolved = winutil::resolveShortcutTarget(it->key);
        if (!resolved.isEmpty()) {
            const std::wstring wt = QDir::toNativeSeparators(resolved).toStdWString();
            const DWORD attrs = GetFileAttributesW(wt.c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
                // Folder shortcuts open in Tender's own file window, not Explorer.
                emit openFolderRequested(QDir::toNativeSeparators(resolved));
                return;
            }
        }
    }
    const bool admin = isAdminRun(it->key);
    const std::wstring wpath = QDir::toNativeSeparators(it->key).toStdWString();
    const QString itemName = it->name;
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
    if (!ok)
        setError((admin ? QStringLiteral("无法以管理员身份运行：") : QStringLiteral("无法打开："))
                 + itemName);
}

void DesktopIconService::copyPath(const QString &path)
{
    QString target = path;
    if (target.isEmpty())
        target = firstSelectedPath();
    if (target.isEmpty())
        return;
    QGuiApplication::clipboard()->setText(QDir::toNativeSeparators(target));
}

QStringList DesktopIconService::cutPaths() const
{
    QStringList out;
    for (const Item &it : m_items) {
        if (m_cutPaths.contains(it.key))
            out.append(it.key);
    }
    return out;
}

void DesktopIconService::copySelection()
{
    QStringList paths;
    for (const Item &it : m_items) {
        if (m_selected.contains(it.key) && !it.isRecycle)
            paths.append(it.key);
    }
    if (paths.isEmpty())
        return;
    if (FileManagerService::writeClipboardPaths(paths, false)) {
        if (!m_cutPaths.isEmpty()) {
            m_cutPaths.clear();
            emit cutChanged();
        }
    }
}

void DesktopIconService::cutSelection()
{
    QStringList paths;
    for (const Item &it : m_items) {
        if (m_selected.contains(it.key) && !it.isRecycle)
            paths.append(it.key);
    }
    if (paths.isEmpty())
        return;
    bool allCut = !m_cutPaths.isEmpty();
    for (const QString &p : paths) {
        if (!m_cutPaths.contains(p)) {
            allCut = false;
            break;
        }
    }
    if (allCut) {
        for (const QString &p : paths)
            m_cutPaths.remove(p);
        if (m_cutPaths.isEmpty()) {
            FileManagerService::clearClipboardPaths();
        } else {
            QStringList remaining;
            for (const Item &it : m_items) {
                if (m_cutPaths.contains(it.key))
                    remaining.append(it.key);
            }
            FileManagerService::writeClipboardPaths(remaining, true);
        }
        emit cutChanged();
        return;
    }
    if (FileManagerService::writeClipboardPaths(paths, true)) {
        m_cutPaths = QSet<QString>(paths.begin(), paths.end());
        emit cutChanged();
    }
}

void DesktopIconService::paste()
{
    QStringList paths;
    bool cut = false;
    if (!FileManagerService::readClipboardPaths(&paths, &cut) || paths.isEmpty())
        return;
    QString dest = m_desktopDir;
    if (m_selected.size() == 1) {
        const Item *it = findItem(*m_selected.begin());
        if (it && it->isDir)
            dest = it->key;
    }
    if (dest.isEmpty())
        return;
    emit transferRequested(cut ? QStringLiteral("move") : QStringLiteral("copy"), paths, dest,
                           false, cut);
}

void DesktopIconService::openInExplorer(const QString &path)
{
    QString target = path;
    if (target.isEmpty())
        target = m_desktopDir;
    if (target.isEmpty())
        return;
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
    if (target.compare(QStringLiteral("shell:RecycleBinFolder"), Qt::CaseInsensitive) == 0) {
        launchExplorer(QStringLiteral("shell:RecycleBinFolder"));
        return;
    }
    const QString native = QDir::toNativeSeparators(target);
    const QString params = QFileInfo(native).isDir()
        ? QStringLiteral("\"%1\"").arg(native) : QStringLiteral("/select,\"%1\"").arg(native);
    launchExplorer(params);
}

bool DesktopIconService::isAdminRun(const QString &path) const
{
    if (!m_settings || path.isEmpty())
        return false;
    const QString normalized = normalizedKey(path);
    if (normalized.isEmpty())
        return false;
    for (const QString &p : m_settings->fileManagerAdminRun()) {
        if (normalizedKey(p).compare(normalized, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

void DesktopIconService::toggleAdminRun(const QString &path)
{
    if (!m_settings || path.isEmpty())
        return;
    const QString normalized = normalizedKey(path);
    if (normalized.isEmpty())
        return;
    QStringList out;
    bool removed = false;
    for (const QString &p : m_settings->fileManagerAdminRun()) {
        if (normalizedKey(p).compare(normalized, Qt::CaseInsensitive) == 0) {
            removed = true;
            continue;
        }
        out.append(p);
    }
    if (!removed)
        out.append(normalized);
    m_settings->setFileManagerAdminRun(out);
}

void DesktopIconService::runAsAdminOnce(const QString &path)
{
    const Item *it = findItem(path);
    if (!it || it->isDir)
        return;
    if (!it->isLnk && it->extension.compare(QStringLiteral("exe"), Qt::CaseInsensitive) != 0)
        return;
    const std::wstring wpath = QDir::toNativeSeparators(it->key).toStdWString();
    const QString itemName = it->name;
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
        setError(QStringLiteral("无法以管理员身份运行：") + itemName);
}

void DesktopIconService::toggleHidden(const QString &path)
{
    const Item *it = findItem(path);
    if (!it || it->isRecycle)
        return;
    const std::wstring wpath = QDir::toNativeSeparators(it->key).toStdWString();
    const DWORD attrs = GetFileAttributesW(wpath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        setError(QStringLiteral("找不到该项目：") + it->name);
        return;
    }
    const DWORD next = (attrs & FILE_ATTRIBUTE_HIDDEN)
        ? (attrs & ~DWORD(FILE_ATTRIBUTE_HIDDEN)) : (attrs | FILE_ATTRIBUTE_HIDDEN);
    if (!SetFileAttributesW(wpath.c_str(), next)) {
        setError(QStringLiteral("无法修改隐藏属性：") + it->name);
        return;
    }
    refresh();
}

QString DesktopIconService::localPathFromUrl(const QString &url) const
{
    const QUrl u(url);
    if (!u.isLocalFile())
        return {};
    return QDir::toNativeSeparators(u.toLocalFile());
}

void DesktopIconService::dropPaths(const QVariantList &paths, const QString &targetPath,
                                   const QString &action)
{
    QStringList sources;
    for (const QVariant &v : paths) {
        const QString p = normalizedKey(v.toString());
        if (!p.isEmpty() && !sources.contains(p))
            sources.append(p);
    }
    if (sources.isEmpty())
        return;

    QString target = targetPath;
    if (target.isEmpty())
        target = m_desktopDir;
    const bool recycleTarget =
        target.compare(QStringLiteral("shell:RecycleBinFolder"), Qt::CaseInsensitive) == 0;
    if (recycleTarget) {
        emit transferRequested(QStringLiteral("delete"), sources, QString(), false, false);
        return;
    }

    QString dest;
    if (const Item *it = findItem(target)) {
        if (it->isRecycle) {
            dest = QString();
        } else if (it->isDir) {
            dest = it->key;
        } else if (it->isDirShortcut) {
            dest = resolvedDirShortcutTarget(it->key);
            if (dest.isEmpty())
                return; // target vanished/not a directory: never fall back to the desktop
        } else {
            dest = it->dirPath;
        }
    } else if (!target.isEmpty() && QFileInfo(target).isDir()) {
        dest = QDir::toNativeSeparators(QFileInfo(target).absoluteFilePath());
    }
    if (dest.isEmpty())
        dest = m_desktopDir;
    if (dest.isEmpty())
        return;

    // Dragging a recycle-bin item directly out (to the desktop or a folder)
    // must restore it with its original name instead of moving/copying the
    // internal $R file. Route it through the shell restore + move path.
    const bool recycleSources = std::any_of(
        sources.cbegin(), sources.cend(), [](const QString &src) {
            return FileTransferService::isRecycleItemPath(src);
        });
    if (recycleSources) {
        QStringList filtered;
        for (const QString &src : sources) {
            if (FileTransferService::isDescendantOrSelf(dest, src))
                continue;
            filtered.append(src);
        }
        if (!filtered.isEmpty())
            emit transferRequested(QStringLiteral("restore"), filtered, dest, false, false);
        return;
    }

    if (action.compare(QStringLiteral("link"), Qt::CaseInsensitive) == 0) {
        bool created = false;
        for (const QString &src : sources) {
            if (FileTransferService::isDescendantOrSelf(dest, src))
                continue;
            if (!FileManagerService::createShellShortcut(src, dest).isEmpty())
                created = true;
        }
        if (created
            && (dest.compare(m_desktopDir, Qt::CaseInsensitive) == 0
                || dest.compare(m_publicDir, Qt::CaseInsensitive) == 0))
            refresh();
        return;
    }

    const bool copy = action.compare(QStringLiteral("copy"), Qt::CaseInsensitive) == 0;
    QStringList filtered;
    for (const QString &src : sources) {
        if (FileTransferService::isDescendantOrSelf(dest, src))
            continue;
        if (!copy) {
            const QString parent = normalizedKey(QFileInfo(src).absolutePath());
            if (parent.compare(dest, Qt::CaseInsensitive) == 0)
                continue;
        }
        filtered.append(src);
    }
    if (filtered.isEmpty())
        return;
    emit transferRequested(copy ? QStringLiteral("copy") : QStringLiteral("move"), filtered,
                           dest, false, false);
}

void DesktopIconService::commitLayout(const QVariantList &entries)
{
    const bool paging = pagingEnabled();
    QHash<QString, QVector3D> byLower;
    QSet<QString> seen;
    for (const QVariant &v : entries) {
        const QVariantMap m = v.toMap();
        const QString p = m.value(QStringLiteral("path")).toString();
        if (p.isEmpty())
            continue;
        const QString lower = p.toLower();
        int fallbackPage = m_currentPage;
        for (const Item &it : m_items) {
            if (it.key.toLower() == lower) {
                fallbackPage = it.page;
                break;
            }
        }
        const int page = paging
            ? (m.contains(QStringLiteral("page")) ? qMax(0, m.value(QStringLiteral("page")).toInt())
                                                  : fallbackPage)
            : 0;
        byLower.insert(lower, QVector3D(qMax(0, m.value(QStringLiteral("col")).toInt()),
                                        qMax(0, m.value(QStringLiteral("row")).toInt()), page));
        seen.insert(lower);
    }
    if (byLower.isEmpty())
        return;
    if (m_tempPage) {
        m_tempPage = false;
        m_tempPrepend = false;
    }
    QVariantMap positions;
    QVariantMap currentLower;
    for (Item &it : m_items) {
        const QString lower = it.key.toLower();
        if (seen.contains(lower)) {
            const QVector3D p = byLower.value(lower);
            it.col = int(p.x());
            it.row = int(p.y());
            it.page = paging ? int(p.z()) : 0;
        } else if (!paging) {
            it.page = 0;
        }
        QVariantList pair;
        pair << it.col << it.row;
        if (paging)
            pair << it.page;
        positions.insert(it.key, pair);
        currentLower.insert(lower, pair);
    }
    for (int i = 0; i < m_itemsList.size() && i < m_items.size(); ++i) {
        QVariantMap m = m_itemsList.at(i).toMap();
        m.insert(QStringLiteral("col"), m_items.at(i).col);
        m.insert(QStringLiteral("row"), m_items.at(i).row);
        m.insert(QStringLiteral("page"), m_items.at(i).page);
        m_itemsList[i] = m;
    }
    m_positions = positions;
    m_savedPositions = currentLower;
    if (paging) {
        // Compact pages after an edit (drop pages that became empty and remap
        // the rest to contiguous indices); keep the current page if it still
        // exists, otherwise fall back to the nearest earlier page.
        QList<int> used;
        for (const Item &it : m_items) {
            if (!used.contains(it.page))
                used.append(it.page);
        }
        std::sort(used.begin(), used.end());
        QHash<int, int> remap;
        for (int i = 0; i < used.size(); ++i)
            remap.insert(used.at(i), i);
        const int oldPageCount = m_pageCount;
        const int oldCurrentPage = m_currentPage;
        int mappedCurrent = remap.value(m_currentPage, -1);
        if (mappedCurrent < 0) {
            int fallback = 0;
            for (int i = 0; i < used.size(); ++i) {
                if (used.at(i) <= m_currentPage)
                    fallback = remap.value(used.at(i), i);
            }
            mappedCurrent = qMax(0, fallback);
        }
        if (!used.isEmpty()) {
            m_pageCount = used.size();
            m_currentPage = mappedCurrent;
        } else {
            m_pageCount = 1;
            m_currentPage = 0;
        }
        for (int i = 0; i < m_items.size(); ++i) {
            const int np = remap.value(m_items.at(i).page, 0);
            if (m_items.at(i).page != np) {
                m_items[i].page = np;
                if (i < m_itemsList.size()) {
                    QVariantMap m = m_itemsList.at(i).toMap();
                    m.insert(QStringLiteral("page"), np);
                    m_itemsList[i] = m;
                }
                QVariantList pair;
                pair << m_items.at(i).col << m_items.at(i).row << np;
                positions.insert(m_items.at(i).key, pair);
                currentLower.insert(m_items.at(i).key.toLower(), pair);
            }
        }
        m_positions = positions;
        m_savedPositions = currentLower;
        saveCurrentLayout();
        emit layoutChanged();
        if (oldPageCount != m_pageCount || oldCurrentPage != m_currentPage)
            emit pageChanged();
        return;
    }
    saveCurrentLayout();
    emit layoutChanged();
}

void DesktopIconService::setAutoArrange(bool value)
{
    if (m_settings) {
        m_settings->setDesktopIconsAutoArrange(value);
        return;
    }
    relayout();
}

bool DesktopIconService::autoArrange() const
{
    return m_settings ? m_settings->desktopIconsAutoArrange() : false;
}

bool DesktopIconService::showRecycleBin() const
{
    // Deprecated (round 12): the desktop never shows a recycle-bin icon; the
    // bottom trash drop zone replaces it. Old config/json entries are ignored.
    return false;
}

void DesktopIconService::setError(const QString &error)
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

// ---------------- context menu ----------------

QVariantList DesktopIconService::contextMenuItems(const QString &path, bool backdrop)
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
        add(QStringLiteral("newFolder"), QStringLiteral("新建目录"), QStringLiteral("Ctrl+Shift+N"));
        add(QStringLiteral("refresh"), QStringLiteral("刷新"), QStringLiteral("F5"));
        if (pagingEnabled()) {
            add(QStringLiteral("pagePrev"), QStringLiteral("上一页"), QStringLiteral("Win+PgUp"),
                m_currentPage > 0);
            add(QStringLiteral("pageNext"), QStringLiteral("下一页"), QStringLiteral("Win+PgDn"),
                m_currentPage + 1 < m_pageCount);
        }
        addMore(QStringLiteral("autoArrange"), QStringLiteral("自动排列图标"), QString(), true,
                QVariantList(), autoArrange());
        addMore(QStringLiteral("hideLayer"), QStringLiteral("隐藏桌面图标（恢复 Windows 桌面）"));
        addMore(QStringLiteral("displaySettings"), QStringLiteral("显示设置"));
        addMore(QStringLiteral("backgroundSettings"), QStringLiteral("桌面背景"));
        addMore(QStringLiteral("openInExplorer"),
                QStringLiteral("在资源管理器中打开桌面文件夹"));
        addMoreContainer();
        return items;
    }

    const Item *it = findItem(path);
    if (!it) {
        add(QStringLiteral("refresh"), QStringLiteral("刷新"), QStringLiteral("F5"));
        return items;
    }
    if (it->isRecycle) {
        add(QStringLiteral("open"), QStringLiteral("打开"));
        add(QStringLiteral("emptyRecycle"), QStringLiteral("清空回收站…"));
        add(QStringLiteral("refresh"), QStringLiteral("刷新"), QStringLiteral("F5"));
        addMoreContainer();
        return items;
    }
    add(QStringLiteral("open"), QStringLiteral("打开"));
    if (!it->isDir)
        add(QStringLiteral("openWith"), QStringLiteral("打开方式…"));
    add(QStringLiteral("rename"), QStringLiteral("重命名"), QStringLiteral("F2"));
    if (!it->isDir && FileManagerService::supportsDynWallpaper(it->extension))
        add(QStringLiteral("dyn"), QStringLiteral("动态壁纸…"));
    const bool appLike =
        it->isLnk || it->extension.compare(QStringLiteral("exe"), Qt::CaseInsensitive) == 0;
    if (appLike)
        add(QStringLiteral("openLocation"), QStringLiteral("打开文件所在的位置"));
    add(QStringLiteral("copyPath"), QStringLiteral("复制文件地址"), QStringLiteral("Ctrl+Shift+C"));
    {
        const QStringList selected = selectedPaths();
        const QStringList targets = (isSelected(path) && selected.size() > 1)
            ? selected
            : QStringList{path};
        if (!FileManagerService::winRarExecutable().isEmpty() && !targets.isEmpty()) {
            QVariantList winrarSub;
            const QString rarName = QFileInfo(
                FileManagerService::defaultArchiveName(targets, QStringLiteral("rar"))).fileName();
            const QString zipName = QFileInfo(
                FileManagerService::defaultArchiveName(targets, QStringLiteral("zip"))).fileName();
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
    if (appLike)
        addMore(QStringLiteral("runAsAdmin"), QStringLiteral("保持管理员方式运行"), QString(), true,
                QVariantList(), isAdminRun(it->key));
    addMore(QStringLiteral("pinStart"), QStringLiteral("置顶到启动页"));
    addMore(QStringLiteral("pinTaskbar"), QStringLiteral("固定到任务栏"));
    if (appLike)
        addMore(QStringLiteral("lockApp"), QStringLiteral("设置应用锁"));
    if (it->isDir) {
        bool pinned = false;
        if (m_settings) {
            for (const QString &p : m_settings->fileManagerQuickAccess()) {
                if (normalizedKey(p).compare(it->key, Qt::CaseInsensitive) == 0) {
                    pinned = true;
                    break;
                }
            }
        }
        addMore(QStringLiteral("pinQuick"),
                pinned ? QStringLiteral("取消固定快速访问") : QStringLiteral("固定到快速访问"));
    }
    addMore(QStringLiteral("openInExplorer"), QStringLiteral("在资源管理器中显示"));
    addMoreContainer();
    return items;
}

void DesktopIconService::invokeContextMenu(const QString &action, const QString &path)
{
    if (action == QStringLiteral("open")) {
        activate(path);
    } else if (action == QStringLiteral("openWith")) {
        QStringList targets;
        const QStringList selected = selectedPaths();
        auto eligible = [this](const QString &p) {
            const Item *i = findItem(p);
            return i && !i->isDir && !i->isRecycle;
        };
        if (isSelected(path) && selected.size() > 1) {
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
    } else if (action == QStringLiteral("pinStart")) {
        emit pinRequested(path, QStringLiteral("start"));
    } else if (action == QStringLiteral("pinTaskbar")) {
        emit pinRequested(path, QStringLiteral("taskbar"));
    } else if (action == QStringLiteral("pinQuick")) {
        emit pinRequested(path, QStringLiteral("quick"));
    } else if (action == QStringLiteral("lockApp")) {
        if (!path.isEmpty())
            emit lockAppRequested(path);
    } else if (action == QStringLiteral("openLocation")) {
        if (path.isEmpty())
            return;
        QString target = QDir::toNativeSeparators(path);
        const QFileInfo sourceInfo(target);
        if (sourceInfo.suffix().compare(QStringLiteral("lnk"), Qt::CaseInsensitive) == 0
            || sourceInfo.suffix().compare(QStringLiteral("url"), Qt::CaseInsensitive) == 0) {
            const QString resolved = winutil::resolveShortcutTarget(target);
            if (!resolved.isEmpty())
                target = QDir::toNativeSeparators(resolved);
        }
        const DWORD attrs = GetFileAttributesW(target.toStdWString().c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            setError(QStringLiteral("找不到该项目：") + path);
            return;
        }
        const QFileInfo targetInfo(target);
        const QString parent = normalizedKey(targetInfo.absolutePath());
        const QString name = targetInfo.fileName();
        if (name.isEmpty() || parent.isEmpty()
            || parent.compare(normalizedKey(target), Qt::CaseInsensitive) == 0) {
            if (attrs & FILE_ATTRIBUTE_DIRECTORY)
                emit openFolderRequested(target);
            return;
        }
        emit revealRequested(parent, name);
    } else if (action == QStringLiteral("winrarRar") || action == QStringLiteral("winrarZip")) {
        QStringList targets;
        const QStringList selected = selectedPaths();
        if (isSelected(path) && selected.size() > 1) {
            for (const QString &p : selected) {
                const Item *i = findItem(p);
                if (i && !i->isRecycle)
                    targets.append(i->key);
            }
        } else if (const Item *i = findItem(path); i && !i->isRecycle) {
            targets.append(i->key);
        }
        if (!targets.isEmpty()) {
            QString err;
            const QString ext = action == QStringLiteral("winrarZip")
                ? QStringLiteral("zip") : QStringLiteral("rar");
            if (!FileManagerService::winRarCompress(targets, ext, &err))
                setError(err.isEmpty() ? QStringLiteral("无法运行 WinRAR") : err);
        }
    } else if (action == QStringLiteral("copyPath")) {
        copyPath(path);
    } else if (action == QStringLiteral("newFolder")) {
        m_pendingKnownKeys.clear();
        for (const Item &it : m_items)
            m_pendingKnownKeys.insert(it.key.toLower());
        m_pendingNewFolder = true;
        emit newFolderRequested(m_desktopDir);
    } else if (action == QStringLiteral("refresh")) {
        refresh();
    } else if (action == QStringLiteral("pagePrev")) {
        prevPage();
    } else if (action == QStringLiteral("pageNext")) {
        nextPage();
    } else if (action == QStringLiteral("autoArrange")) {
        setAutoArrange(!autoArrange());
    } else if (action == QStringLiteral("toggleRecycleBin")) {
        if (m_settings)
            m_settings->setDesktopIconsShowRecycleBin(!showRecycleBin());
    } else if (action == QStringLiteral("hideLayer")) {
        emit hideLayerRequested();
    } else if (action == QStringLiteral("displaySettings")) {
        QDesktopServices::openUrl(QUrl(QStringLiteral("ms-settings:display")));
    } else if (action == QStringLiteral("backgroundSettings")) {
        QDesktopServices::openUrl(QUrl(QStringLiteral("ms-settings:personalization-background")));
    } else if (action == QStringLiteral("openInExplorer")) {
        openInExplorer(path);
    } else if (action == QStringLiteral("emptyRecycle")) {
        emit transferRequested(QStringLiteral("emptyRecycle"), QStringList(), QString(), false, false);
    }
}

void DesktopIconService::resolveShellMenuContext(const QString &path, bool backdrop,
                                                 QString *folder, QStringList *paths) const
{
    folder->clear();
    paths->clear();
    if (backdrop) {
        *folder = m_desktopDir;
        return;
    }
    QStringList sel;
    if (isSelected(path))
        sel = selectedPaths();
    if (sel.isEmpty() && !path.isEmpty())
        sel = QStringList{path};
    for (const QString &p : sel) {
        const Item *it = findItem(p);
        if (it && !it->isRecycle)
            paths->append(it->key);
    }
    if (paths->isEmpty())
        return;
    const Item *first = findItem(paths->first());
    *folder = first ? first->dirPath : m_desktopDir;
}

int DesktopIconService::requestShellContextItems(const QString &path, bool backdrop)
{
    if (!m_contextMenu)
        return 0;
    QString folder;
    QStringList paths;
    resolveShellMenuContext(path, backdrop, &folder, &paths);
    if (!backdrop && paths.isEmpty())
        return 0;
    if (folder.isEmpty() || !QDir(folder).exists())
        return 0;
    const int requestId = ++m_shellMenuRequestId;
    m_contextMenu->enumerateAsync(requestId, folder, paths, backdrop, 3000);
    return requestId;
}

void DesktopIconService::invokeShellContext(const QString &itemId, const QString &path,
                                            bool backdrop)
{
    if (!m_contextMenu)
        return;
    QString folder;
    QStringList paths;
    resolveShellMenuContext(path, backdrop, &folder, &paths);
    if (!backdrop && paths.isEmpty())
        return;
    if (folder.isEmpty() || !QDir(folder).exists())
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
