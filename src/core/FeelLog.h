#pragma once

#include <QString>

/// Feel local log + thumbnail cache housekeeping helpers.
/// Log: <configDir>/logs/feel.log, rotated at 1 MiB, 3 files total.
class FeelLog
{
public:
    static QString logDir();
    static QString logFile();
    /// Thread-safe append with 1 MiB x 3 rotation.
    static void write(const QString &message);
    /// Remove thumbnails beyond `keep` newest or older than `maxAgeDays` days.
    /// Returns number of files removed.
    static int pruneThumbCache(const QString &dirPath, int keep = 500, int maxAgeDays = 30);

private:
    static void rotateIfNeeded(qint64 incomingBytes);
};
