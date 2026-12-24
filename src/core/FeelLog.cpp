#include "core/FeelLog.h"

#include "core/Settings.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>

namespace {
constexpr qint64 kMaxLogBytes = 1024LL * 1024LL;
constexpr int kMaxLogFiles = 3; // feel.log + feel.log.1 + feel.log.2
QMutex g_logMutex;
} // namespace

QString FeelLog::logDir()
{
    return QDir(Settings::configDir()).filePath(QStringLiteral("logs"));
}

QString FeelLog::logFile()
{
    return QDir(logDir()).filePath(QStringLiteral("feel.log"));
}

void FeelLog::rotateIfNeeded(qint64 incomingBytes)
{
    const QString path = logFile();
    QFileInfo fi(path);
    if (!fi.exists() || fi.size() + incomingBytes <= kMaxLogBytes)
        return;
    const QString base = path;
    // Shift: .1 -> .2, log -> .1 (drop oldest .2)
    QFile::remove(base + QStringLiteral(".2"));
    if (QFileInfo::exists(base + QStringLiteral(".1")))
        QFile::rename(base + QStringLiteral(".1"), base + QStringLiteral(".2"));
    if (QFileInfo::exists(base))
        QFile::rename(base, base + QStringLiteral(".1"));
}

void FeelLog::write(const QString &message)
{
    const QByteArray line = (QStringLiteral("[")
                             + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
                             + QStringLiteral("] ") + message + QLatin1Char('\n'))
                                .toUtf8();
    QMutexLocker locker(&g_logMutex);
    const QString dir = logDir();
    if (!QDir().mkpath(dir))
        return;
    rotateIfNeeded(line.size());
    QFile file(logFile());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append))
        return;
    file.write(line);
    file.close();
    Q_UNUSED(kMaxLogFiles);
}

int FeelLog::pruneThumbCache(const QString &dirPath, int keep, int maxAgeDays)
{
    if (dirPath.isEmpty())
        return 0;
    QDir dir(dirPath);
    if (!dir.exists())
        return 0;
    const QDateTime cutoff = QDateTime::currentDateTime().addDays(-qMax(0, maxAgeDays));
    QList<QFileInfo> files;
    const QFileInfoList infos = dir.entryInfoList({QStringLiteral("*.png")}, QDir::Files);
    for (const QFileInfo &fi : infos)
        files.append(fi);
    std::sort(files.begin(), files.end(), [](const QFileInfo &a, const QFileInfo &b) {
        return a.lastModified() > b.lastModified();
    });
    int removed = 0;
    for (int i = 0; i < files.size(); ++i) {
        const bool beyondKeep = i >= qMax(0, keep);
        const bool tooOld = maxAgeDays > 0 && files.at(i).lastModified() < cutoff;
        if (!beyondKeep && !tooOld)
            continue;
        if (QFile::remove(files.at(i).absoluteFilePath()))
            ++removed;
    }
    return removed;
}
