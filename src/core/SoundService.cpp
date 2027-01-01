#include "core/SoundService.h"

#include <QByteArray>
#include <QFile>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#endif

namespace {

const char *resourceFor(SoundService::Kind kind)
{
    switch (kind) {
    case SoundService::Kind::Reminder:
        return ":/sounds/reminder.wav";
    case SoundService::Kind::Transfer:
        return ":/sounds/transfer.wav";
    case SoundService::Kind::Capture:
        return ":/sounds/capture.wav";
    case SoundService::Kind::CaptureError:
        return ":/sounds/capture-error.wav";
    case SoundService::Kind::BatteryLow:
        return ":/sounds/battery-low.wav";
    case SoundService::Kind::AwayMessage:
        return ":/sounds/away-message.wav";
    }
    return ":/sounds/reminder.wav";
}

/// PlaySoundW(SND_MEMORY) keeps reading the buffer until playback ends, so the
/// decoded bytes must live for the whole process. One static buffer per kind
/// keeps the address stable across calls.
const QByteArray &wavBytes(SoundService::Kind kind)
{
    static QByteArray reminder;
    static QByteArray transfer;
    static QByteArray capture;
    static QByteArray captureError;
    static QByteArray batteryLow;
    static QByteArray awayMessage;
    QByteArray *slot = &reminder;
    switch (kind) {
    case SoundService::Kind::Reminder:
        slot = &reminder;
        break;
    case SoundService::Kind::Transfer:
        slot = &transfer;
        break;
    case SoundService::Kind::Capture:
        slot = &capture;
        break;
    case SoundService::Kind::CaptureError:
        slot = &captureError;
        break;
    case SoundService::Kind::BatteryLow:
        slot = &batteryLow;
        break;
    case SoundService::Kind::AwayMessage:
        slot = &awayMessage;
        break;
    }
    if (slot->isEmpty()) {
        QFile file(QString::fromLatin1(resourceFor(kind)));
        if (file.open(QIODevice::ReadOnly))
            *slot = file.readAll();
    }
    return *slot;
}

} // namespace

QString SoundService::resourcePath(Kind kind)
{
    return QString::fromLatin1(resourceFor(kind));
}

bool SoundService::play(Kind kind)
{
    const QByteArray &wav = wavBytes(kind);
    if (wav.isEmpty())
        return false;
#ifdef Q_OS_WIN
    return ::PlaySoundW(reinterpret_cast<LPCWSTR>(wav.constData()), nullptr,
                        SND_MEMORY | SND_ASYNC | SND_NODEFAULT)
           != FALSE;
#else
    return false;
#endif
}

bool SoundService::playByName(const QString &name)
{
    const QString key = name.trimmed().toLower();
    if (key == QStringLiteral("reminder"))
        return play(Kind::Reminder);
    if (key == QStringLiteral("transfer"))
        return play(Kind::Transfer);
    if (key == QStringLiteral("capture"))
        return play(Kind::Capture);
    if (key == QStringLiteral("capture-error") || key == QStringLiteral("error"))
        return play(Kind::CaptureError);
    if (key == QStringLiteral("battery-low") || key == QStringLiteral("battery"))
        return play(Kind::BatteryLow);
    if (key == QStringLiteral("away-message") || key == QStringLiteral("away"))
        return play(Kind::AwayMessage);
    return false;
}
