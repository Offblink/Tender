#pragma once

#include <QString>

/// Tender notification ringtones. WAV files are embedded under :/sounds/ and
/// played asynchronously through WinMM PlaySound.
class SoundService
{
public:
    enum class Kind {
        Reminder,
        Transfer,
        Capture,
        CaptureError,
        BatteryLow,
    };

    /// qrc path for a kind, e.g. ":/sounds/reminder.wav".
    static QString resourcePath(Kind kind);

    /// Play a ringtone asynchronously. Returns false when the resource is
    /// missing or the audio call failed.
    static bool play(Kind kind);

    /// CLI / QML helper: "reminder" | "transfer" | "capture" | "capture-error".
    static bool playByName(const QString &name);
};
