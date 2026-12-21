#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

struct NearbyWifiNetwork {
    QString ssid;
    int signal = 0;
    bool secure = false;
    bool connected = false;
};

struct NearbyWifiSaved {
    bool valid = false;
    QByteArray interfaceGuid;
    QString interfaceName;
    QString profileName;
    QByteArray ssid; // raw 802.11 SSID bytes
    quint32 bssType = 0;
    bool sameSsid(const NearbyWifiSaved &other) const { return ssid == other.ssid; }
    QString ssidText() const { return QString::fromUtf8(ssid); }
};

struct NearbyJoinResult {
    bool ok = false;
    QString error;
    int status = -1; // WinRT WiFiConnectionStatus (1 = Success)
    QString ipv4;
    QString gateway;
};

struct NearbyBleDevice {
    quint64 address = 0;
    QString addressString;
    QString name;
    int rssi = -127;
};

/// WinRT/WLAN discovery helpers for nearby transfer. Callers on fresh worker
/// threads must initialize WinRT/COM (winrt::init_apartment) first.
class NearbyDiscovery
{
public:
    static QVector<NearbyWifiNetwork> scanWifi(int waitMs = 1500);
    static QVector<NearbyWifiNetwork> scanTenderNetworks(int waitMs = 1500);

    static NearbyWifiSaved captureCurrentWifi();
    static bool isWifiConnectedTo(const NearbyWifiSaved &saved);
    static bool reconnectSavedWifi(const NearbyWifiSaved &saved, int timeoutMs = 6000,
                                   QString *error = nullptr);

    static NearbyJoinResult joinWifi(const QString &ssid, const QString &passphrase,
                                     int timeoutMs = 15000);

    static QString ipv4ForPrefix(const QString &prefix);
    static QString gatewayForPrefix(const QString &prefix);
};

/// BLE GATT server advertising the nearby service (Read | Write | Notify).
class NearbyBleAdvertiser
{
public:
    NearbyBleAdvertiser();
    ~NearbyBleAdvertiser();
    NearbyBleAdvertiser(const NearbyBleAdvertiser &) = delete;
    NearbyBleAdvertiser &operator=(const NearbyBleAdvertiser &) = delete;

    bool start(const QByteArray &payload, QString *error = nullptr);
    void setPayload(const QByteArray &payload);
    void stop();
    bool running() const;
    QByteArray lastWritten() const;

private:
    struct Impl;
    Impl *d = nullptr;
};

/// BLE scanner filtering for the nearby service UUID.
class NearbyBleScanner
{
public:
    NearbyBleScanner();
    ~NearbyBleScanner();
    NearbyBleScanner(const NearbyBleScanner &) = delete;
    NearbyBleScanner &operator=(const NearbyBleScanner &) = delete;

    bool start(QString *error = nullptr);
    void stop();
    QVector<NearbyBleDevice> devices() const;

private:
    struct Impl;
    Impl *d = nullptr;
};

/// GATT client helpers (Uncached discovery).
bool nearbyBleReadInfo(quint64 address, QByteArray *infoJson, QString *error = nullptr);
bool nearbyBleWrite(quint64 address, const QByteArray &data, QString *error = nullptr);
