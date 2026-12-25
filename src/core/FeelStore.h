#pragma once

#include <QHash>
#include <QPair>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <QVariantList>

/// SQLite store for Feel (feel.db): favorites / bookmarks / rotation / OCR cache.
/// Schema matches the standalone Feel app so data can be imported read-only.
class FeelStore
{
public:
    explicit FeelStore(QString dbPath);
    ~FeelStore();

    bool open(QString *error = nullptr);
    void close();
    bool isOpen() const;
    QString dbPath() const;

    bool isFavorite(const QString &path) const;
    bool setFavorite(const QString &path, bool favorite);
    QStringList favoritePaths() const;

    int rotation(const QString &path) const;
    bool setRotation(const QString &path, int degrees);
    /// Content-keyed rotation ("sha1:<sig>" rows inside the same rotation table)
    /// so a file keeps its rotation after moving to another folder/location.
    int rotationByContent(const QString &signature) const;
    bool setRotationByContent(const QString &signature, int degrees);

    QVariantList bookmarks(const QString &path) const;
    qint64 addBookmark(const QString &path, qint64 posMs, const QString &label);
    bool removeBookmark(qint64 id);

    bool hasOcrEntry(const QString &path, qint64 mtimeMs, qint64 size) const;
    /// Bulk snapshot of ocr_cache stamps (lower-cased path -> mtime,size) so
    /// directory scans don't issue one SQLite query per image on the UI thread.
    QHash<QString, QPair<qint64, qint64>> ocrEntries() const;
    QString ocrText(const QString &path, qint64 mtimeMs, qint64 size) const;
    bool setOcrText(const QString &path, qint64 mtimeMs, qint64 size, const QString &text);
    bool clearOcrCache();

    bool renamePath(const QString &oldPath, const QString &newPath);
    bool renamePathPrefix(const QString &oldDir, const QString &newDir);
    bool removePath(const QString &path);

    /// One-time import from the standalone Feel database (read-only source).
    bool importLegacyIfNeeded(const QString &legacyPath, const QString &markerPath);

private:
    static QString keyFor(const QString &path);
    bool ensureSchema(QString *error);
    bool hasTable(const QString &connection, const QString &table) const;

    QString m_dbPath;
    QString m_connectionName;
    QSqlDatabase m_db;
};
