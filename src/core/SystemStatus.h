#pragma once

#include "ConnectivityGlyph.h"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QTimer>

class VolumeNotifySink;

/// Wi-Fi / Bluetooth / battery status for the taskbar tray and flyout.
/// Wi-Fi networks are enumerated through the native WLAN API; radio on/off is
/// driven by Windows.Devices.Radios (C++/WinRT); Bluetooth devices come from
/// BluetoothFindFirstDevice (remembered / authenticated / connected).
class SystemStatus : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool wifiEnabled READ wifiEnabled NOTIFY wifiChanged)
    Q_PROPERTY(bool networkConnected READ networkConnected NOTIFY wifiChanged)
    Q_PROPERTY(bool internetConnected READ internetConnected NOTIFY wifiChanged)
    Q_PROPERTY(QString connectivityGlyph READ connectivityGlyph NOTIFY wifiChanged)
    Q_PROPERTY(bool wifiBusy READ wifiBusy NOTIFY wifiChanged)
    Q_PROPERTY(QString wifiSsid READ wifiSsid NOTIFY wifiChanged)
    Q_PROPERTY(QString wifiMessage READ wifiMessage NOTIFY wifiChanged)
    Q_PROPERTY(QVariantList wifiNetworks READ wifiNetworks NOTIFY wifiChanged)
    Q_PROPERTY(bool bluetoothEnabled READ bluetoothEnabled NOTIFY bluetoothChanged)
    Q_PROPERTY(bool bluetoothBusy READ bluetoothBusy NOTIFY bluetoothChanged)
    Q_PROPERTY(QString bluetoothMessage READ bluetoothMessage NOTIFY bluetoothChanged)
    Q_PROPERTY(QVariantList bluetoothDevices READ bluetoothDevices NOTIFY bluetoothChanged)
    Q_PROPERTY(int batteryPercent READ batteryPercent NOTIFY batteryChanged)
    Q_PROPERTY(bool batteryCharging READ batteryCharging NOTIFY batteryChanged)
    Q_PROPERTY(bool batteryAcConnected READ batteryAcConnected NOTIFY batteryChanged)
    Q_PROPERTY(bool batteryPresent READ batteryPresent NOTIFY batteryChanged)
    Q_PROPERTY(QString batteryStatus READ batteryStatus NOTIFY batteryChanged)
    Q_PROPERTY(int volume READ volume NOTIFY volumeChanged)
    Q_PROPERTY(bool volumeMuted READ volumeMuted NOTIFY volumeChanged)
    Q_PROPERTY(bool volumeAvailable READ volumeAvailable NOTIFY volumeChanged)
    Q_PROPERTY(int brightness READ brightness NOTIFY brightnessChanged)
    Q_PROPERTY(bool brightnessSupported READ brightnessSupported NOTIFY brightnessChanged)
    Q_PROPERTY(bool hotspotAvailable READ hotspotAvailable NOTIFY hotspotChanged)
    Q_PROPERTY(bool hotspotEnabled READ hotspotEnabled NOTIFY hotspotChanged)
    Q_PROPERTY(bool hotspotBusy READ hotspotBusy NOTIFY hotspotChanged)
    Q_PROPERTY(int hotspotClients READ hotspotClients NOTIFY hotspotChanged)
    Q_PROPERTY(QString hotspotSsid READ hotspotSsid NOTIFY hotspotChanged)
    Q_PROPERTY(QString hotspotPassphrase READ hotspotPassphrase NOTIFY hotspotChanged)
    Q_PROPERTY(QString hotspotMessage READ hotspotMessage NOTIFY hotspotChanged)

public:
    explicit SystemStatus(QObject *parent = nullptr);
    ~SystemStatus() override;

    void start();
    /// Thread-safe: schedule a connectivity refresh after an IP change event.
    void notifyConnectivityChanged();

    bool wifiEnabled() const { return m_wifiEnabled; }
    bool networkConnected() const { return m_networkConnected; }
    bool internetConnected() const { return m_internetConnected; }
    QString connectivityGlyph() const
    {
        return connectivityTrayGlyph(m_internetConnected, !m_wifiSsid.isEmpty());
    }
    bool wifiBusy() const { return m_wifiBusy; }
    QString wifiSsid() const { return m_wifiSsid; }
    QString wifiMessage() const { return m_wifiMessage; }
    QVariantList wifiNetworks() const { return m_wifiNetworks; }
    bool bluetoothEnabled() const { return m_bluetoothEnabled; }
    bool bluetoothBusy() const { return m_bluetoothBusy; }
    QString bluetoothMessage() const { return m_bluetoothMessage; }
    QVariantList bluetoothDevices() const { return m_bluetoothDevices; }
    int batteryPercent() const { return m_batteryPercent; }
    bool batteryCharging() const { return m_batteryCharging; }
    bool batteryAcConnected() const { return m_batteryAcConnected; }
    bool batteryPresent() const { return m_batteryPresent; }
    QString batteryStatus() const { return m_batteryStatus; }
    int volume() const { return m_volume; }
    bool volumeMuted() const { return m_volumeMuted; }
    bool volumeAvailable() const { return m_volumeAvailable; }
    int brightness() const { return m_brightness; }
    bool brightnessSupported() const { return m_brightnessSupported; }
    bool hotspotAvailable() const { return m_hotspotAvailable; }
    bool hotspotEnabled() const { return m_hotspotEnabled; }
    bool hotspotBusy() const { return m_hotspotBusy; }
    int hotspotClients() const { return m_hotspotClients; }
    QString hotspotSsid() const { return m_hotspotSsid; }
    QString hotspotPassphrase() const { return m_hotspotPassphrase; }
    QString hotspotMessage() const { return m_hotspotMessage; }

    Q_INVOKABLE void refreshAll();
    Q_INVOKABLE void refreshWifi();
    Q_INVOKABLE void scanWifi();
    Q_INVOKABLE void setWifiEnabled(bool enabled);
    Q_INVOKABLE void connectWifi(const QString &ssid);
    Q_INVOKABLE void openWifiSettings();
    Q_INVOKABLE void refreshBluetooth();
    Q_INVOKABLE void setBluetoothEnabled(bool enabled);
    Q_INVOKABLE void openBluetoothSettings();
    Q_INVOKABLE void refreshBattery();
    Q_INVOKABLE void openPowerSettings();
    Q_INVOKABLE void refreshVolume();
    Q_INVOKABLE void setVolume(int percent);
    Q_INVOKABLE void stepVolume(int delta);
    Q_INVOKABLE void toggleMute();
    Q_INVOKABLE void openSoundSettings();
    Q_INVOKABLE void refreshBrightness();
    Q_INVOKABLE void setBrightness(int percent);
    Q_INVOKABLE void stepBrightness(int delta);
    Q_INVOKABLE void openDisplaySettings();
    Q_INVOKABLE void refreshHotspot();
    Q_INVOKABLE void setHotspotEnabled(bool enabled);
    Q_INVOKABLE void toggleHotspot();
    Q_INVOKABLE void openHotspotSettings();
    void setHotspotExternalBusy(bool busy);

    QString dumpJson() const;

signals:
    void wifiChanged();
    void bluetoothChanged();
    void batteryChanged();
    void volumeChanged();
    void brightnessChanged();
    void hotspotChanged();

private:
    friend class VolumeNotifySink;
    void refreshConnectivity();
    void applyVolumeNotification(int percent, bool muted);
    void startVolumeNotifications();
    void stopVolumeNotifications();
    void applyWifi(bool enabled, bool busy, const QString &ssid, const QString &message,
                   const QVariantList &networks, bool networkConnected, bool internetConnected);
    void applyBluetooth(bool enabled, bool busy, const QString &message, const QVariantList &devices);

    bool m_wifiEnabled = false;
    bool m_wifiBusy = false;
    bool m_networkConnected = false;
    bool m_internetConnected = false;
    QString m_wifiSsid;
    QString m_wifiMessage;
    QVariantList m_wifiNetworks;

    bool m_bluetoothEnabled = false;
    bool m_bluetoothBusy = false;
    QString m_bluetoothMessage;
    QVariantList m_bluetoothDevices;

    int m_batteryPercent = -1;
    bool m_batteryCharging = false;
    bool m_batteryAcConnected = false;
    bool m_batteryPresent = false;
    QString m_batteryStatus;

    int m_volume = 0;
    bool m_volumeMuted = false;
    bool m_volumeAvailable = false;
    int m_brightness = -1;
    bool m_brightnessSupported = false;

    bool m_hotspotAvailable = false;
    bool m_hotspotEnabled = false;
    bool m_hotspotBusy = false;
    bool m_hotspotExternalBusy = false;
    int m_hotspotClients = 0;
    QString m_hotspotSsid;
    QString m_hotspotPassphrase;
    QString m_hotspotMessage;

    QTimer m_wifiTimer;
    QTimer m_batteryTimer;
    void *m_ipNotifyHandle = nullptr;
    VolumeNotifySink *m_volumeSink = nullptr;
};
