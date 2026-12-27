#pragma once

#include <QString>

/// Capture (screenshot/recording) diagnostic log.
/// Log: <configDir>/logs/capture.log, rotated at 1 MiB, 3 files total.
/// Thread-safe: ScreenRecorder's worker thread and the Qt main thread both write.
class CaptureLog
{
public:
    static QString logDir();
    static QString logFile();
    static void write(const QString &message);

private:
    static void rotateIfNeeded(qint64 incomingBytes);
};
