#pragma once

#include "core/NearbyStore.h"
#include "core/NearbyTransport.h"

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

class Settings;

/// GUI-thread facade for nearby transfer. Owns the worker thread that runs the
/// hotspot/Wi-Fi/TCP session and exposes state, SAS/offer prompts and progress
/// to QML. Also hosts the headless CLI entry points (--nearby-host/send/...).
class NearbyTransferService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString role READ role NOTIFY stateChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QString summaryText READ summaryText NOTIFY stateChanged)
    Q_PROPERTY(QString deviceName READ deviceName WRITE setDeviceName NOTIFY configChanged)
    Q_PROPERTY(QString deviceId READ deviceId NOTIFY stateChanged)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY configChanged)
    Q_PROPERTY(bool bleRendezvous READ bleRendezvous WRITE setBleRendezvous NOTIFY configChanged)
    Q_PROPERTY(bool autoAcceptTrusted READ autoAcceptTrusted WRITE setAutoAcceptTrusted NOTIFY configChanged)
    Q_PROPERTY(QString lastDir READ lastDir WRITE setLastDir NOTIFY configChanged)
    Q_PROPERTY(QString receiveDir READ receiveDir WRITE setReceiveDir NOTIFY configChanged)
    Q_PROPERTY(QString hotspotSsid READ hotspotSsid NOTIFY stateChanged)
    Q_PROPERTY(QString hostIp READ hostIp NOTIFY stateChanged)
    Q_PROPERTY(QString peerName READ peerName NOTIFY stateChanged)
    Q_PROPERTY(QString peerId READ peerId NOTIFY stateChanged)
    Q_PROPERTY(QString sasCode READ sasCode NOTIFY sasChanged)
    Q_PROPERTY(bool sasPending READ sasPending NOTIFY sasChanged)
    Q_PROPERTY(bool offerPending READ offerPending NOTIFY offerChanged)
    Q_PROPERTY(QString offerSummary READ offerSummary NOTIFY offerChanged)
    Q_PROPERTY(QVariantList offerFiles READ offerFiles NOTIFY offerChanged)
    Q_PROPERTY(QVariantList transfers READ transfers NOTIFY transfersChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(QVariantList trustedPeers READ trustedPeers NOTIFY peersChanged)
    Q_PROPERTY(QVariantList sendFiles READ sendFiles NOTIFY sendFilesChanged)
    Q_PROPERTY(QString sendSummary READ sendSummary NOTIFY sendFilesChanged)
    Q_PROPERTY(QString sendTargetId READ sendTargetId NOTIFY targetChanged)
    Q_PROPERTY(QString sendTargetName READ sendTargetName NOTIFY targetChanged)
    Q_PROPERTY(bool wifiRestored READ wifiRestored NOTIFY stateChanged)
    Q_PROPERTY(bool bleActive READ bleActive NOTIFY stateChanged)
    Q_PROPERTY(bool presenceActive READ presenceActive NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)

public:
    explicit NearbyTransferService(Settings *settings, QObject *parent = nullptr);
    ~NearbyTransferService() override;

    void setLockChecker(std::function<bool()> checker) { m_lockChecker = std::move(checker); }
    bool isLocked() const { return m_lockChecker && m_lockChecker(); }
    /// Returns true when Away currently owns/uses the mobile hotspot.
    void setHotspotBusyChecker(std::function<bool()> checker)
    {
        m_hotspotBusyChecker = std::move(checker);
    }
    bool hotspotInUse() const { return m_hotspotInUse.load(); }

    QString state() const { return m_state; }
    QString role() const { return m_role; }
    QString statusText() const { return m_status; }
    QString error() const { return m_error; }
    QString summaryText() const { return m_summary; }
    QString deviceName() const;
    void setDeviceName(const QString &name);
    QString deviceId() const { return m_store.deviceId(); }
    bool enabled() const;
    void setEnabled(bool value);
    bool bleRendezvous() const;
    void setBleRendezvous(bool value);
    bool autoAcceptTrusted() const;
    void setAutoAcceptTrusted(bool value);
    QString lastDir() const;
    void setLastDir(const QString &dir);
    QString receiveDir() const;
    void setReceiveDir(const QString &dir);
    QString hotspotSsid() const { return m_hotspotSsid; }
    QString hostIp() const { return m_hostIp; }
    QString peerName() const { return m_peerName; }
    QString peerId() const { return m_peerId; }
    QString sasCode() const { return m_sasCode; }
    bool sasPending() const { return m_sasPending; }
    bool offerPending() const { return m_offerPending; }
    QString offerSummary() const { return m_offerSummary; }
    QVariantList offerFiles() const { return m_offerFiles; }
    QVariantList transfers() const { return m_transfers; }
    QVariantList devices() const { return m_devices; }
    QVariantList trustedPeers() const;
    QVariantList sendFiles() const;
    QString sendSummary() const;
    QString sendTargetId() const { return m_sendTargetId; }
    QString sendTargetName() const { return m_sendTargetName; }
    bool wifiRestored() const { return m_wifiRestored; }
    bool bleActive() const { return m_bleActive; }
    bool presenceActive() const { return m_presenceActive.load(); }
    bool busy() const { return m_active.load(); }

    NearbyStore &store() { return m_store; }
    Settings *settings() const { return m_settings; }
    QString defaultReceiveDir() const;

    Q_INVOKABLE void startReceive(const QString &directory = QString());
    Q_INVOKABLE void stopReceive();
    Q_INVOKABLE void startSend(const QStringList &files);
    Q_INVOKABLE void stopSend();
    Q_INVOKABLE void cancelCurrent();
    Q_INVOKABLE void confirmSas(bool ok);
    Q_INVOKABLE void respondOffer(bool accept);
    Q_INVOKABLE void addSendFile(const QString &path);
    Q_INVOKABLE void removeSendFile(const QString &path);
    Q_INVOKABLE void clearSendFiles();
    Q_INVOKABLE void startSendQueue();
    Q_INVOKABLE void setSendTarget(const QString &deviceId, const QString &name = QString(),
                                   const QString &address = QString());
    Q_INVOKABLE void clearSendTarget();
    Q_INVOKABLE void forgetPeer(const QString &deviceId);
    Q_INVOKABLE void clearError();
    Q_INVOKABLE void retry();
    void shutdown();

    // ---- Headless CLI entry points ----
    struct CliResult {
        bool ok = false;
        QString error;
        QJsonObject json;
    };
    static CliResult runHostCli(const QString &directory, int seconds, bool autoAccept,
                                const QString &outFile);
    static CliResult runSendCli(const QStringList &files, const QString &device, int seconds,
                                bool autoConfirm, const QString &outFile, quint64 failAfterBytes);
    static QJsonObject probeJson(Settings &settings);
    static int runLoopbackCli(const QString &outFile, int sizeMb, bool interrupt);
    static bool recoverHotspotBackup(NearbyStore &store, QString *error = nullptr);

signals:
    void stateChanged();
    void configChanged();
    void sasChanged();
    void offerChanged();
    void transfersChanged();
    void devicesChanged();
    void peersChanged();
    void sendFilesChanged();
    void targetChanged();
    void activeChanged();
    /// Emitted on the GUI thread once a send/receive session finishes (after
    /// `transfers` is updated). `results` entries: name, size, done, ok,
    /// status, path, sha256, error. `errorText` is the session-level error.
    void transferFinished(bool senderSide, const QString &peerId, const QString &peerName,
                          const QVariantList &results, const QString &errorText);

private:
    void receiveWorker(QString dir, const QString &localName, bool autoAccept, int listenSeconds,
                       bool bleEnabled, bool autoAcceptTrusted);
    void sendWorker(QStringList files, bool bleEnabled, bool autoAcceptTrusted,
                    const QString &targetDeviceId, const QString &targetAddress);
    void presenceWorker(QString localName, QString deviceId);
    void syncPresence();
    void stopPresence();
    bool waitForDecision(int kind, const QString &sas, const NearbyOffer &offer);
    void postState(const QString &state, const QString &status, const QString &error = QString());
    void postProgress(quint32 fileId, const QString &name, quint64 done, quint64 total);
    void postResults(const QVector<NearbyFileResult> &results, bool senderSide,
                     const QString &errorText, const QString &peerId = QString(),
                     const QString &peerName = QString());
    void postDevices(const QVariantList &devices);
    void resetSessionUi();
    void joinWorker();

    Settings *m_settings = nullptr;
    NearbyStore m_store;
    std::function<bool()> m_lockChecker;
    std::function<bool()> m_hotspotBusyChecker;
    std::thread m_worker;
    std::thread m_presenceThread;
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_active{false};
    std::atomic<bool> m_hotspotInUse{false};
    std::atomic<bool> m_presenceCancel{false};
    std::atomic<bool> m_presenceActive{false};
    class QTimer *m_syncTimer = nullptr;

    mutable std::mutex m_storeMutex;
    std::mutex m_waitMutex;
    std::condition_variable m_waitCv;
    int m_waitKind = 0;
    bool m_waitAnswered = false;
    bool m_waitValue = false;

    QString m_state = QStringLiteral("idle");
    QString m_role;
    QString m_status;
    QString m_error;
    QString m_summary;
    QString m_hotspotSsid;
    QString m_hostIp;
    QString m_peerName;
    QString m_peerId;
    QString m_sasCode;
    bool m_sasPending = false;
    bool m_offerPending = false;
    QString m_offerSummary;
    QVariantList m_offerFiles;
    QVariantList m_transfers;
    QVariantList m_devices;
    QVariantList m_pendingSendFiles;
    QString m_sendTargetId;
    QString m_sendTargetName;
    QString m_sendTargetAddress;
    bool m_wifiRestored = true;
    bool m_bleActive = false;
};
