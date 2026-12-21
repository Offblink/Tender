#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

/// Pre-write backup for Away mode: copies a file or directory into
/// <configDir>/away-backup/<yyyyMMdd-HHmmss>[-N]/ (original file name kept)
/// and writes a manifest.json with {ts, exchangeId, op, originalPath,
/// backupPath, size}. Callers must abort the destructive operation when
/// backup() returns false.
class AwayBackupItem
{
public:
    QString ts;
    QString exchangeId;
    QString op;
    QString originalPath;
    QString backupPath;
    quint64 size = 0;

    QJsonObject toJson() const;
};

class AwayBackup
{
public:
    explicit AwayBackup(const QString &configDir = QString());

    QString configDir() const { return m_dir; }
    QString rootDir() const;

    /// Backs up `sourcePath` (file or directory) before a destructive op.
    /// On failure returns false, sets `error`, and removes any partial backup.
    bool backup(const QString &sourcePath, const QString &op, const QString &exchangeId,
                AwayBackupItem *item = nullptr, QString *error = nullptr);

    /// Deletes backup directories older than maxAgeDays, then deletes the
    /// oldest remaining directories until total size <= maxTotalBytes.
    /// Returns the number of directories removed and optionally lists them.
    int cleanup(qint64 nowMs = 0, int maxAgeDays = 7,
                quint64 maxTotalBytes = 2ULL * 1024 * 1024 * 1024,
                QStringList *removed = nullptr);

    quint64 totalBytes() const;
    /// Absolute paths of backup directories, sorted oldest -> newest by name.
    QStringList backupDirs() const;

    static QString manifestFileName();
    static bool readManifest(const QString &backupDirPath, AwayBackupItem *item,
                             QString *error = nullptr);

private:
    QString m_dir;
};
