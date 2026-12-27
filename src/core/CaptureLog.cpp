#include "core/CaptureLog.h"

#include "core/Settings.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>

namespace {
constexpr qint64 kMaxLogBytes = 1024LL * 1024LL;
constexpr int kMaxLogFiles = 3; // capture.log + capture.log.1 + capture.log.2
QMutex g_logMutex;
} // namespace

QString CaptureLog::logDir()
{
    return QDir(Settings::configDir()).filePath(QStringLiteral("logs"));
}

QString CaptureLog::logFile()
{
    return QDir(logDir()).filePath(QStringLiteral("capture.log"));
}

void CaptureLog::rotateIfNeeded(qint64 incomingBytes)
{
    const QString path = logFile();
    QFileInfo fi(path);
    if (!fi.exists() || fi.size() + incomingBytes <= kMaxLogBytes)
        return;
    QFile::remove(path + QStringLiteral(".2"));
    if (QFileInfo::exists(path + QStringLiteral(".1")))
        QFile::rename(path + QStringLiteral(".1"), path + QStringLiteral(".2"));
    if (QFileInfo::exists(path))
        QFile::rename(path, path + QStringLiteral(".1"));
}

void CaptureLog::write(const QString &message)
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
