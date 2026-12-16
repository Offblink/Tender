#pragma once

#include <QString>

/// Plays the Windows notification sound (system notification scheme).
class NotificationSound
{
public:
    static QString systemNotificationSoundPath();
    static bool play();
};
