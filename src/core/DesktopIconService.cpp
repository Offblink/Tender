#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "core/DesktopIconService.h"

#include "core/DesktopShellHost.h"
#include "core/FileContextMenuClient.h"
#include "core/FileIconTheme.h"
#include "core/FileManagerService.h"
#include "core/FileTransferService.h"
#include "core/Settings.h"
#include "core/UnlockService.h"
#include "core/Win32Util.h"

#include <windows.h>
#include <knownfolders.h>
#include <shellapi.h>
#include <shlobj.h>

#include <QClipboard>
#include <QCollator>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QScreen>
#include <QTimer>
#include <QUrl>

#include <algorithm>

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

} // namespace

DesktopIconService::DesktopIconService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    m_columns = currentColumns();

    m_watcher = new QFileSystemWatcher(this);
    m_watchTimer = new QTimer(this);
    m_watchTimer->setSingleShot(true);
    m_watchTimer->setInterval(150);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &) {
        if (m_active && m_watchEnabled)
            m_watchTimer->start();
    });
    connect(m_watchTimer, &QTimer::timeout, this, [this]() {
        if (m_active && m_watchEnabled)
            refresh();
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
    const int cols = qMax(1, columns);
    QVariantList out;
    out.reserve(keys.size());
    if (autoArrange) {
        for (int i = 0; i < keys.size(); ++i) {
            QVariantMap m;
            m.insert(QStringLiteral("path"), keys.at(i));
            m.insert(QStringLiteral("col"), i % cols);
            m.insert(QStringLiteral("row"), i / cols);
            out.append(m);
        }
        return out;
    }
    QSet<int> occupied;
    QHash<QString, QPoint> placed;
    for (const QString &key : keys) {
        const QVariant v = savedPositionsLower.value(key.toLower());
        if (!v.isValid())
            continue;
        const QVariantList pair = v.toList();
        if (pair.size() != 2)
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
        out.append(m);
    }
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

bool DesktopIconService::savePositions(const QString &file, const QVariantMap &positionsByPath,
                                       int columns)
{
    QJsonObject itemsObj;
    for (auto it = positionsByPath.constBegin(); it != positionsByPath.constEnd(); ++it) {
        const QVariantList pair = it.value().toList();
        if (pair.size() != 2)
            continue;
        QJsonObject obj;
        obj.insert(QStringLiteral("col"), pair.at(0).toInt());
        obj.insert(QStringLiteral("row"), pair.at(1).toInt());
        itemsObj.insert(it.key(), obj);
    }
    QJsonObject grid;
    grid.insert(QStringLiteral("cols"), qMax(1, columns));
    grid.insert(QStringLiteral("cellW"), kCellW);
    grid.insert(QStringLiteral("cellH"), kCellH);
    grid.insert(QStringLiteral("padding"), kPadding);
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("grid"), grid);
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
    root.insert(QStringLiteral("showRecycleBin"), settings.desktopIconsShowRecycleBin());
    root.insert(QStringLiteral("columns"), svc.columns());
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
        o.insert(QStringLiteral("isDir"), it.isDir);
        o.insert(QStringLiteral("isLnk"), it.isLnk);
        o.insert(QStringLiteral("isRecycle"), it.isRecycle);
        o.insert(QStringLiteral("isPublic"), it.isPublic);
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
    updateWatch();
    refresh();
}

void DesktopIconService::stop()
{
    m_active = false;
    if (m_watchTimer)
        m_watchTimer->stop();
    if (m_watcher && !m_watchedDirs.isEmpty()) {
        m_watcher->removePaths(m_watchedDirs);
        m_watchedDirs.clear();
    }
    m_watchEnabled = true;
}

void DesktopIconService::setWatching(bool enabled)
{
    m_watchEnabled = enabled;
    if (!enabled && m_watchTimer)
        m_watchTimer->stop();
}

void DesktopIconService::updateWatch()
{
    const QStringList dirs = desktopDirectories();
    QStringList want;
    for (const QString &d : dirs) {
        if (!d.isEmpty() && QDir(d).exists())
            want.append(d);
    }
    if (want == m_watchedDirs)
        return;
    if (m_watcher && !m_watchedDirs.isEmpty())
        m_watcher->removePaths(m_watchedDirs);
    m_watchedDirs.clear();
    for (const QString &d : want) {
        if (m_watcher && m_watcher->addPath(d))
            m_watchedDirs.append(d);
    }
}

void DesktopIconService::refresh()
{
    const QStringList dirs = desktopDirectories();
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
            it.extension = e.extension;
            it.isLnk = !e.isDir && e.extension.compare(QStringLiteral("lnk"), Qt::CaseInsensitive) == 0;
            it.isPublic = isPublic;
            it.iconKind = FileIconTheme::kindFor(it.name, e.isDir, e.extension, it.isLnk);
            merged.insert(it.fileName.toLower(), it);
        }
    };
    scanInto(publicDir, true);
    scanInto(userDir, false);

    QVector<Item> items;
    if (showRecycleBin()) {
        Item rec;
        rec.key = QStringLiteral("shell:RecycleBinFolder");
        rec.name = QStringLiteral("回收站");
        rec.isDir = true;
        rec.isRecycle = true;
        rec.iconKind = QStringLiteral("recycle");
        items.append(rec);
    }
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
    QStringList keys;
    keys.reserve(items.size());
    for (const Item &it : items)
        keys.append(it.key);
    const QVariantMap saved = loadPositions(desktopIconsJsonPath());
    const QVariantList layout = computeLayout(keys, saved, cols, autoArrange());
    QHash<QString, QPoint> slotByLower;
    for (const QVariant &v : layout) {
        const QVariantMap m = v.toMap();
        slotByLower.insert(m.value(QStringLiteral("path")).toString().toLower(),
                           QPoint(m.value(QStringLiteral("col")).toInt(),
                                  m.value(QStringLiteral("row")).toInt()));
    }
    for (Item &it : items) {
        const QPoint p = slotByLower.value(it.key.toLower());
        it.col = p.x();
        it.row = p.y();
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
            + (it.isDir ? QLatin1Char('1') : QLatin1Char('0')) + QChar(0x1e);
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
        m.insert(QStringLiteral("isLnk"), it.isLnk);
        m.insert(QStringLiteral("isRecycle"), it.isRecycle);
        m.insert(QStringLiteral("isPublic"), it.isPublic);
        m.insert(QStringLiteral("iconKind"), it.iconKind);
        m.insert(QStringLiteral("extension"), it.extension);
        m.insert(QStringLiteral("col"), it.col);
        m.insert(QStringLiteral("row"), it.row);
        itemList.append(m);
        QVariantList pair;
        pair << it.col << it.row;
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

    if (currentLower != saved)
        saveCurrentLayout();
    if (itemsDiffer)
        emit itemsChanged();
    if (positionsDiffer)
        emit layoutChanged();
    if (selectionChangedNow)
        emit selectionChanged();
    if (m_active)
        updateWatch();
    if (!newFolderKey.isEmpty()) {
        emit startRenameRequested(newFolderKey);
    }
}

void DesktopIconService::relayout()
{
    if (m_items.isEmpty()) {
        const int cols = currentColumns();
        if (cols != m_columns) {
            m_columns = cols;
            emit layoutChanged();
        }
        return;
    }
    const int cols = currentColumns();
    m_columns = cols;
    QStringList keys;
    keys.reserve(m_items.size());
    for (const Item &it : m_items)
        keys.append(it.key);
    const QVariantMap saved = m_savedPositions.isEmpty()
        ? loadPositions(desktopIconsJsonPath()) : m_savedPositions;
    const QVariantList layout = computeLayout(keys, saved, cols, autoArrange());
    QVariantMap positions;
    QVariantMap currentLower;
    for (const QVariant &v : layout) {
        const QVariantMap m = v.toMap();
        const QString key = m.value(QStringLiteral("path")).toString();
        const int col = m.value(QStringLiteral("col")).toInt();
        const int row = m.value(QStringLiteral("row")).toInt();
        QVariantList pair;
        pair << col << row;
        positions.insert(key, pair);
        currentLower.insert(key.toLower(), pair);
        for (Item &it : m_items) {
            if (it.key == key) {
                it.col = col;
                it.row = row;
                break;
            }
        }
    }
    for (int i = 0; i < m_itemsList.size() && i < m_items.size(); ++i) {
        QVariantMap m = m_itemsList.at(i).toMap();
        m.insert(QStringLiteral("col"), m_items.at(i).col);
        m.insert(QStringLiteral("row"), m_items.at(i).row);
        m_itemsList[i] = m;
    }
    m_positions = positions;
    m_savedPositions = currentLower;
    if (currentLower != loadPositions(desktopIconsJsonPath()) || autoArrange())
        saveCurrentLayout();
    emit layoutChanged();
}

void DesktopIconService::saveCurrentLayout()
{
    if (!m_persistLayout)
        return;
    QVariantMap exact;
    for (const Item &it : m_items) {
        QVariantList pair;
        pair << it.col << it.row;
        exact.insert(it.key, pair);
    }
    savePositions(desktopIconsJsonPath(), exact, m_columns);
}

void DesktopIconService::migrateSavedPosition(const QString &oldKey, const QString &newKey)
{
    QVariantMap saved = loadPositions(desktopIconsJsonPath());
    const QString oldLower = normalizedKey(oldKey).toLower();
    const QString newLower = normalizedKey(newKey).toLower();
    if (saved.contains(oldLower) && m_persistLayout) {
        const QVariant v = saved.take(oldLower);
        saved.insert(newLower, v);
        savePositions(desktopIconsJsonPath(), saved, currentColumns());
    }
}

void DesktopIconService::onTaskCompleted(const QString &kind, const QStringList &sources,
                                         const QString &destDir, const QString &newName,
                                         bool ok, const QStringList &producedPaths)
{
    Q_UNUSED(destDir);
    if (!ok)
        return;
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
    emit transferRequested(QStringLiteral("delete"), sources, QString(), permanent);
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
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_INVOKEIDLIST;
    sei.nShow = SW_SHOWNORMAL;
    const bool admin = isAdminRun(it->key);
    sei.lpVerb = admin ? L"runas" : L"open";
    const std::wstring wpath = QDir::toNativeSeparators(it->key).toStdWString();
    sei.lpFile = wpath.c_str();
    if (!ShellExecuteExW(&sei))
        setError((admin ? QStringLiteral("无法以管理员身份运行：") : QStringLiteral("无法打开："))
                 + it->name);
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

void DesktopIconService::openInExplorer(const QString &path)
{
    QString target = path;
    if (target.isEmpty())
        target = m_desktopDir;
    if (target.isEmpty())
        return;
    if (target.compare(QStringLiteral("shell:RecycleBinFolder"), Qt::CaseInsensitive) == 0) {
        ShellExecuteW(nullptr, L"open", L"explorer.exe", L"shell:RecycleBinFolder", nullptr,
                      SW_SHOWNORMAL);
        return;
    }
    const QString native = QDir::toNativeSeparators(target);
    const QString params = QFileInfo(native).isDir()
        ? QStringLiteral("\"%1\"").arg(native) : QStringLiteral("/select,\"%1\"").arg(native);
    ShellExecuteW(nullptr, L"open", L"explorer.exe", params.toStdWString().c_str(), nullptr,
                  SW_SHOWNORMAL);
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
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_INVOKEIDLIST;
    sei.lpVerb = L"runas";
    sei.lpFile = wpath.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei))
        setError(QStringLiteral("无法以管理员身份运行：") + it->name);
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
        emit transferRequested(QStringLiteral("delete"), sources, QString(), false);
        return;
    }

    QString dest;
    if (const Item *it = findItem(target)) {
        dest = it->isRecycle ? QString() : (it->isDir ? it->key : it->dirPath);
    } else if (!target.isEmpty() && QFileInfo(target).isDir()) {
        dest = QDir::toNativeSeparators(QFileInfo(target).absoluteFilePath());
    }
    if (dest.isEmpty())
        dest = m_desktopDir;
    if (dest.isEmpty())
        return;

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
                           dest, false);
}

void DesktopIconService::commitLayout(const QVariantList &entries)
{
    QHash<QString, QPoint> byLower;
    for (const QVariant &v : entries) {
        const QVariantMap m = v.toMap();
        const QString p = m.value(QStringLiteral("path")).toString();
        if (p.isEmpty())
            continue;
        byLower.insert(p.toLower(),
                       QPoint(qMax(0, m.value(QStringLiteral("col")).toInt()),
                              qMax(0, m.value(QStringLiteral("row")).toInt())));
    }
    if (byLower.isEmpty())
        return;
    QVariantMap positions;
    QVariantMap currentLower;
    for (Item &it : m_items) {
        const QPoint p = byLower.value(it.key.toLower(), QPoint(it.col, it.row));
        it.col = p.x();
        it.row = p.y();
        QVariantList pair;
        pair << it.col << it.row;
        positions.insert(it.key, pair);
        currentLower.insert(it.key.toLower(), pair);
    }
    for (int i = 0; i < m_itemsList.size() && i < m_items.size(); ++i) {
        QVariantMap m = m_itemsList.at(i).toMap();
        m.insert(QStringLiteral("col"), m_items.at(i).col);
        m.insert(QStringLiteral("row"), m_items.at(i).row);
        m_itemsList[i] = m;
    }
    m_positions = positions;
    m_savedPositions = currentLower;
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
    return m_settings ? m_settings->desktopIconsShowRecycleBin() : true;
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
    auto makeSub = [](const QString &id, const QString &label) {
        QVariantMap map;
        map.insert(QStringLiteral("id"), id);
        map.insert(QStringLiteral("label"), label);
        map.insert(QStringLiteral("shortcut"), QString());
        map.insert(QStringLiteral("enabled"), true);
        map.insert(QStringLiteral("separator"), false);
        map.insert(QStringLiteral("submenu"), QVariantList());
        map.insert(QStringLiteral("checked"), false);
        return map;
    };
    auto unlockSubmenu = [&makeSub]() {
        QVariantList sub;
        sub.append(makeSub(QStringLiteral("unlockMove"), QStringLiteral("强制移动到…")));
        sub.append(makeSub(QStringLiteral("unlockDelete"), QStringLiteral("强制删除")));
        sub.append(makeSub(QStringLiteral("unlockRename"), QStringLiteral("强制重命名…")));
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
        add(QStringLiteral("newFolder"), QStringLiteral("新建目录"), QStringLiteral("Ctrl+Shift+N"));
        add(QStringLiteral("autoArrange"), QStringLiteral("自动排列图标"), QString(), true,
            QVariantList(), autoArrange());
        add(QStringLiteral("toggleRecycleBin"),
            showRecycleBin() ? QStringLiteral("隐藏回收站图标") : QStringLiteral("显示回收站图标"),
            QString(), true, QVariantList(), showRecycleBin());
        add(QStringLiteral("refresh"), QStringLiteral("刷新"), QStringLiteral("F5"));
        addSeparator();
        add(QStringLiteral("hideLayer"), QStringLiteral("隐藏桌面图标（恢复 Windows 桌面）"));
        add(QStringLiteral("displaySettings"), QStringLiteral("显示设置"));
        add(QStringLiteral("backgroundSettings"), QStringLiteral("桌面背景"));
        add(QStringLiteral("openInExplorer"), QStringLiteral("在资源管理器中打开桌面文件夹"));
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
        addSeparator();
        add(QStringLiteral("refresh"), QStringLiteral("刷新"), QStringLiteral("F5"));
        return items;
    }
    add(QStringLiteral("open"), QStringLiteral("打开"));
    if (!it->isDir)
        add(QStringLiteral("openWith"), QStringLiteral("打开方式…"));
    add(QStringLiteral("rename"), QStringLiteral("重命名"), QStringLiteral("F2"));
    if (it->isLnk || it->extension.compare(QStringLiteral("exe"), Qt::CaseInsensitive) == 0) {
        add(QStringLiteral("runAsAdmin"), QStringLiteral("保持管理员方式运行"), QString(), true,
            QVariantList(), isAdminRun(it->key));
        add(QStringLiteral("pinStart"), QStringLiteral("置顶到启动页"));
        add(QStringLiteral("pinTaskbar"), QStringLiteral("固定到任务栏"));
        add(QStringLiteral("lockApp"), QStringLiteral("设置应用锁"));
        add(QStringLiteral("openLocation"), QStringLiteral("打开文件所在的位置"));
    }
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
        add(QStringLiteral("pinQuick"),
            pinned ? QStringLiteral("取消固定快速访问") : QStringLiteral("固定到快速访问"));
    }
    add(QStringLiteral("copyPath"), QStringLiteral("复制文件地址"), QStringLiteral("Ctrl+Shift+C"));
    addSeparator();
    add(QStringLiteral("unlock"), QStringLiteral("Unlock"), QString(), true, unlockSubmenu());
    addSeparator();
    add(QStringLiteral("openInExplorer"), QStringLiteral("在资源管理器中显示"));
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
        if (sourceInfo.suffix().compare(QStringLiteral("lnk"), Qt::CaseInsensitive) == 0) {
            const QString resolved = winutil::resolveShortcutTarget(target);
            if (!resolved.isEmpty())
                target = QDir::toNativeSeparators(resolved);
        }
        const DWORD attrs = GetFileAttributesW(target.toStdWString().c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            setError(QStringLiteral("找不到该项目：") + path);
            return;
        }
        if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
            emit openFolderRequested(target);
            return;
        }
        emit revealRequested(target);
    } else if (action == QStringLiteral("copyPath")) {
        copyPath(path);
    } else if (action == QStringLiteral("unlockMove")) {
        emit unlockRequested(path, QStringLiteral("move"));
    } else if (action == QStringLiteral("unlockDelete")) {
        emit unlockRequested(path, QStringLiteral("delete"));
    } else if (action == QStringLiteral("unlockRename")) {
        emit unlockRequested(path, QStringLiteral("rename"));
    } else if (action == QStringLiteral("newFolder")) {
        m_pendingKnownKeys.clear();
        for (const Item &it : m_items)
            m_pendingKnownKeys.insert(it.key.toLower());
        m_pendingNewFolder = true;
        emit newFolderRequested(m_desktopDir);
    } else if (action == QStringLiteral("refresh")) {
        refresh();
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
        emit transferRequested(QStringLiteral("emptyRecycle"), QStringList(), QString(), false);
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
