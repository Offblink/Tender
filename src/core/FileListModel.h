#pragma once

#include <QAbstractListModel>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

struct FileEntry {
    QString name;
    QString path;
    QString typeName;
    QString iconKey;
    QString iconKind;
    QString iconFile;
    QString extension;
    QString originalPath;
    bool isDir = false;
    bool isDirShortcut = false;
    bool hidden = false;
    bool customIcon = false;
    qint64 size = 0;
    qint64 modified = 0;
    qint64 created = 0;
    qint64 deletedAt = 0;
};

/// Flat directory listing model for the Tender file window.
///
/// Selection lives in the model (keyed by full path), never in QML delegates:
/// delegates are recycled by ListView, so per-delegate state would vanish or
/// bleed across rows.
class FileListModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        PathRole,
        IsDirRole,
        SizeRole,
        SizeTextRole,
        ModifiedRole,
        ModifiedTextRole,
        TypeNameRole,
        IconKeyRole,
        SelectedRole,
        HiddenRole,
        ExtensionRole,
        OriginalPathRole,
        DeletedAtRole,
        DeletedTextRole,
        CreatedRole,
        CreatedTextRole,
        IconKindRole,
        IconFileRole,
        CutRole,
    };

    explicit FileListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    static QString formatSize(qint64 bytes);
    static QString formatModified(qint64 ms);

    int count() const { return m_entries.size(); }
    const QVector<FileEntry> &entries() const { return m_entries; }
    const FileEntry *entryAt(int row) const;
    void setEntries(QVector<FileEntry> entries);
    void clear();

    QSet<QString> selectedPaths() const { return m_selected; }
    int selectedCount() const { return m_selected.size(); }
    bool isSelected(int row) const;

    void clearSelection();
    void selectOnly(int row);
    void toggleSelection(int row);
    void addSelection(int row);
    void selectRange(int fromRow, int toRow, bool add);
    void selectAll();
    void selectPaths(const QStringList &names);
    void applyMarquee(const QVector<int> &rows, bool add);
    void restoreSelection(const QSet<QString> &paths);
    void setCutPaths(const QSet<QString> &paths);
    QSet<QString> cutPaths() const { return m_cutPaths; }
    /// Update one row's iconKey in place (async video thumbnails) without a
    /// full directory rescan.
    bool setIconKeyForPath(const QString &path, const QString &key);

signals:
    void countChanged();
    void selectionChanged();

private:
    void emitSelectionDiff(const QSet<QString> &before);

    QVector<FileEntry> m_entries;
    QSet<QString> m_selected;
    QSet<QString> m_cutPaths;
};
