#pragma once

#include <QString>

/// Shared mobile-hotspot helper (C++/WinRT NetworkOperatorTetheringManager).
/// Extracted from SystemStatus so both the tray hotspot toggle and the nearby
/// transfer receiver use the same code paths. All calls are synchronous and
/// must run on a thread with COM initialized (STA main thread or a worker
/// thread that called winrt::init_apartment).
class HotspotController
{
public:
    struct State {
        bool available = false;
        bool enabled = false;
        bool busy = false;
        int clients = 0;
        QString ssid;
        QString passphrase;
        QString message;
    };

    /// Snapshot of the user's own hotspot configuration, used to restore it
    /// after a nearby-transfer hotspot session (including crash recovery).
    struct Backup {
        bool valid = false;
        bool wasOn = false;
        QString ssid;
        QString passphrase;
    };

    static State queryState();
    static bool setEnabled(bool enabled, QString *message = nullptr);
    static bool isCapabilityAvailable(QString *message = nullptr);

    static Backup captureBackup(QString *error = nullptr);
    static bool configureAccessPoint(const QString &ssid, const QString &passphrase,
                                     QString *error = nullptr);
    static bool startTethering(QString *error = nullptr);
    static bool stopTethering(QString *error = nullptr);
    static bool waitForState(bool enabled, int timeoutMs, QString *error = nullptr);
    static bool restoreAccessPoint(const Backup &backup, QString *error = nullptr);

    /// IPv4 address of the hotspot's virtual adapter (usually 192.168.137.1).
    static QString hotspotIpv4();
};
