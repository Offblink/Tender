#include "core/FileListModel.h"

#include <QDateTime>
#include <QFileInfo>
#include <QUrl>

FileListModel::FileListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int FileListModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return m_visible.size();
}

void FileListModel::rebuildVisible()
{
    m_visible.clear();
    m_visible.reserve(m_entries.size());
    const QString query = m_filter.trimmed();
    for (int i = 0; i < m_entries.size(); ++i) {
        if (query.isEmpty() || m_entries.at(i).name.contains(query, Qt::CaseInsensitive))
            m_visible.append(i);
    }
}

int FileListModel::visibleRowForEntry(int entryIndex) const
{
    for (int r = 0; r < m_visible.size(); ++r) {
        if (m_visible.at(r) == entryIndex)
            return r;
    }
    return -1;
}

void FileListModel::setFilter(const QString &query)
{
    const QString next = query.trimmed();
    if (m_filter == next)
        return;
    m_filter = next;
    beginResetModel();
    rebuildVisible();
    endResetModel();

    // Hidden rows must not stay selected: operations on the selection (copy /
    // delete / drag) would otherwise touch items the user cannot see.
    QSet<QString> visiblePaths;
    visiblePaths.reserve(m_visible.size());
    for (int r = 0; r < m_visible.size(); ++r)
        visiblePaths.insert(m_entries.at(m_visible.at(r)).path);
    const QSet<QString> before = m_selected;
    for (auto it = m_selected.begin(); it != m_selected.end();) {
        if (visiblePaths.contains(*it))
            ++it;
        else
            it = m_selected.erase(it);
    }
    emit countChanged();
    emit filterChanged();
    if (before != m_selected)
        emit selectionChanged();
}

QString FileListModel::formatSize(qint64 bytes)
{
    if (bytes < 0)
        return {};
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    const double kb = bytes / 1024.0;
    if (kb < 1024.0)
        return QStringLiteral("%1 KB").arg(qRound64(kb));
    const double mb = kb / 1024.0;
    if (mb < 1024.0)
        return QStringLiteral("%1 MB").arg(mb, 0, 'f', mb < 10.0 ? 1 : 0);
    const double gb = mb / 1024.0;
    return QStringLiteral("%1 GB").arg(gb, 0, 'f', gb < 10.0 ? 2 : 1);
}

QString FileListModel::formatModified(qint64 ms)
{
    if (ms <= 0)
        return {};
    return QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

QVariant FileListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visible.size())
        return {};
    const FileEntry &e = m_entries.at(m_visible.at(index.row()));
    switch (role) {
    case NameRole:
        return e.name;
    case PathRole:
        return e.path;
    case IsDirRole:
        return e.isDir;
    case SizeRole:
        return e.isDir ? QVariant(0) : QVariant(e.size);
    case SizeTextRole:
        return e.isDir ? QString() : formatSize(e.size);
    case ModifiedRole:
        return e.modified;
    case ModifiedTextRole:
        return formatModified(e.modified);
    case TypeNameRole:
        return e.typeName;
    case IconKeyRole:
        return e.iconKey;
    case SelectedRole:
        return m_selected.contains(e.path);
    case HiddenRole:
        return e.hidden;
    case ExtensionRole:
        return e.extension;
    case OriginalPathRole:
        return e.originalPath;
    case DeletedAtRole:
        return e.deletedAt;
    case DeletedTextRole:
        return formatModified(e.deletedAt);
    case CreatedRole:
        return e.created;
    case CreatedTextRole:
        return formatModified(e.created);
    case IconKindRole:
        return e.iconKind;
    case IconFileRole:
        return e.iconFile.isEmpty() ? QString() : QUrl::fromLocalFile(e.iconFile).toString();
    case CutRole:
        return m_cutPaths.contains(e.path);
    default:
        return {};
    }
}

QHash<int, QByteArray> FileListModel::roleNames() const
{
    return {
        {NameRole, "name"},
        {PathRole, "path"},
        {IsDirRole, "isDir"},
        {SizeRole, "size"},
        {SizeTextRole, "sizeText"},
        {ModifiedRole, "modified"},
        {ModifiedTextRole, "modifiedText"},
        {TypeNameRole, "typeName"},
        {IconKeyRole, "iconKey"},
        {SelectedRole, "selected"},
        {HiddenRole, "hidden"},
        {ExtensionRole, "extension"},
        {OriginalPathRole, "originalPath"},
        {DeletedAtRole, "deletedAt"},
        {DeletedTextRole, "deletedText"},
        {CreatedRole, "created"},
        {CreatedTextRole, "createdText"},
        {IconKindRole, "iconKind"},
        {IconFileRole, "iconFile"},
        {CutRole, "cut"},
    };
}

const FileEntry *FileListModel::entryAt(int row) const
{
    if (row < 0 || row >= m_visible.size())
        return nullptr;
    return &m_entries.at(m_visible.at(row));
}

void FileListModel::setEntries(QVector<FileEntry> entries)
{
    // Keep selection for paths that still exist (refresh) and drop the rest
    // (navigation to another directory).
    QSet<QString> present;
    present.reserve(entries.size());
    for (const FileEntry &e : entries)
        present.insert(e.path);
    const QSet<QString> before = m_selected;
    for (auto it = m_selected.begin(); it != m_selected.end();) {
        if (present.contains(*it))
            ++it;
        else
            it = m_selected.erase(it);
    }
    const bool selectionChangedNow = (before != m_selected);

    beginResetModel();
    m_entries = std::move(entries);
    rebuildVisible();
    endResetModel();
    emit countChanged();
    if (selectionChangedNow)
        emit selectionChanged();
}

void FileListModel::clear()
{
    const bool hadSelection = !m_selected.isEmpty();
    beginResetModel();
    m_entries.clear();
    m_visible.clear();
    m_selected.clear();
    endResetModel();
    emit countChanged();
    if (hadSelection)
        emit selectionChanged();
}

bool FileListModel::setIconKeyForPath(const QString &path, const QString &key)
{
    if (path.isEmpty() || key.isEmpty())
        return false;
    for (int i = 0; i < m_entries.size(); ++i) {
        FileEntry &e = m_entries[i];
        if (e.path.compare(path, Qt::CaseInsensitive) != 0)
            continue;
        if (e.iconKey == key)
            return true;
        e.iconKey = key;
        const int row = visibleRowForEntry(i);
        if (row >= 0) {
            const QModelIndex idx = createIndex(row, 0);
            emit dataChanged(idx, idx, {IconKeyRole});
        }
        return true;
    }
    return false;
}

bool FileListModel::isSelected(int row) const
{
    const FileEntry *e = entryAt(row);
    return e && m_selected.contains(e->path);
}

void FileListModel::emitSelectionDiff(const QSet<QString> &before)
{
    for (int r = 0; r < m_visible.size(); ++r) {
        const QString &path = m_entries.at(m_visible.at(r)).path;
        const bool was = before.contains(path);
        const bool now = m_selected.contains(path);
        if (was != now) {
            const QModelIndex idx = createIndex(r, 0);
            emit dataChanged(idx, idx, {SelectedRole});
        }
    }
    emit selectionChanged();
}

void FileListModel::clearSelection()
{
    if (m_selected.isEmpty())
        return;
    const QSet<QString> before = m_selected;
    m_selected.clear();
    emitSelectionDiff(before);
}

void FileListModel::selectOnly(int row)
{
    const FileEntry *e = entryAt(row);
    if (!e)
        return;
    const QSet<QString> before = m_selected;
    m_selected.clear();
    m_selected.insert(e->path);
    emitSelectionDiff(before);
}

void FileListModel::toggleSelection(int row)
{
    const FileEntry *e = entryAt(row);
    if (!e)
        return;
    const QSet<QString> before = m_selected;
    if (m_selected.contains(e->path))
        m_selected.remove(e->path);
    else
        m_selected.insert(e->path);
    emitSelectionDiff(before);
}

void FileListModel::addSelection(int row)
{
    const FileEntry *e = entryAt(row);
    if (!e || m_selected.contains(e->path))
        return;
    const QSet<QString> before = m_selected;
    m_selected.insert(e->path);
    emitSelectionDiff(before);
}

void FileListModel::selectRange(int fromRow, int toRow, bool add)
{
    if (m_visible.isEmpty())
        return;
    const int lo = qBound(0, qMin(fromRow, toRow), m_visible.size() - 1);
    const int hi = qBound(0, qMax(fromRow, toRow), m_visible.size() - 1);
    const QSet<QString> before = m_selected;
    if (!add)
        m_selected.clear();
    for (int r = lo; r <= hi; ++r)
        m_selected.insert(m_entries.at(m_visible.at(r)).path);
    emitSelectionDiff(before);
}

void FileListModel::selectAll()
{
    if (m_visible.isEmpty())
        return;
    const QSet<QString> before = m_selected;
    m_selected.reserve(m_visible.size());
    for (int r = 0; r < m_visible.size(); ++r)
        m_selected.insert(m_entries.at(m_visible.at(r)).path);
    emitSelectionDiff(before);
}

void FileListModel::selectPaths(const QStringList &names)
{
    if (names.isEmpty())
        return;
    const QSet<QString> before = m_selected;
    m_selected.clear();
    for (int r = 0; r < m_visible.size(); ++r) {
        const FileEntry &e = m_entries.at(m_visible.at(r));
        const QString fileName = QFileInfo(e.path).fileName();
        for (const QString &name : names) {
            // Shell display names hide .lnk extensions, so match the real
            // path basename and full path as well as the display name.
            if (e.name.compare(name, Qt::CaseInsensitive) == 0
                || fileName.compare(name, Qt::CaseInsensitive) == 0
                || e.path.compare(name, Qt::CaseInsensitive) == 0) {
                m_selected.insert(e.path);
                break;
            }
        }
    }
    emitSelectionDiff(before);
}

void FileListModel::applyMarquee(const QVector<int> &rows, bool add)
{
    const QSet<QString> before = m_selected;
    if (!add)
        m_selected.clear();
    for (int row : rows) {
        if (row >= 0 && row < m_visible.size())
            m_selected.insert(m_entries.at(m_visible.at(row)).path);
    }
    emitSelectionDiff(before);
}

void FileListModel::setCutPaths(const QSet<QString> &paths)
{
    if (m_cutPaths == paths)
        return;
    const QSet<QString> before = m_cutPaths;
    m_cutPaths = paths;
    for (int r = 0; r < m_visible.size(); ++r) {
        const QString &path = m_entries.at(m_visible.at(r)).path;
        if (before.contains(path) != m_cutPaths.contains(path)) {
            const QModelIndex idx = createIndex(r, 0);
            emit dataChanged(idx, idx, {CutRole});
        }
    }
}

void FileListModel::restoreSelection(const QSet<QString> &paths)
{
    if (m_selected == paths)
        return;
    const QSet<QString> before = m_selected;
    QSet<QString> valid;
    for (int r = 0; r < m_visible.size(); ++r) {
        const FileEntry &e = m_entries.at(m_visible.at(r));
        if (paths.contains(e.path))
            valid.insert(e.path);
    }
    m_selected = valid;
    emitSelectionDiff(before);
}
