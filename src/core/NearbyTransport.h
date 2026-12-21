#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <functional>

class QTcpSocket;
class NearbyStore;

struct NearbyFileEntry {
    quint32 id = 0;
    QString name;
    quint64 size = 0;
    quint64 mtimeMs = 0;
};

struct NearbyOffer {
    QString sessionId;
    QString peerDeviceId;
    QString peerName;
    bool peerTrusted = false;
    QString sas;
    QVector<NearbyFileEntry> files;
    quint64 totalBytes = 0;
};

struct NearbyFileResult {
    quint32 id = 0;
    QString name;
    quint64 size = 0;
    quint64 bytesOnWire = 0;
    quint64 resumedFrom = 0;
    QString sha256;
    QString path;
    bool ok = false;
    QString error;
};

struct NearbyCallbacks {
    /// Both sides: validate the peer and its 6-digit SAS. Return false to abort.
    std::function<bool(const QString &deviceId, const QString &name,
                       const QByteArray &identityPublicKey, bool trusted,
                       const QString &sas)> onPeer;
    /// Receiver: accept or reject the offered file list.
    std::function<bool(const NearbyOffer &offer)> onOffer;
    /// Progress of a single file (done bytes include the resumed prefix).
    std::function<void(quint32 fileId, const QString &name, quint64 done, quint64 total,
                       int fileIndex, int fileCount)> onProgress;
    /// Human-readable phase changes ("发现接收端", "正在入网", ...).
    std::function<void(const QString &state)> onState;
};

struct NearbySenderOptions {
    QString host;
    quint16 port = 47654;
    QStringList files;
    bool autoConfirm = false;
    bool resumeEnabled = true;
    int connectTimeoutMs = 10000;
    int reconnectAttempts = 3;
    int reconnectDelayMs = 2000;
    /// Test hook: drop the connection abruptly after N DATA bytes once.
    quint64 failAfterBytes = 0;
};

struct NearbyReceiverOptions {
    QString directory;
    bool autoAccept = false;
    int idleTimeoutMs = 120000;
};

struct NearbyLoopbackResult {
    bool ok = false;
    QString error;
    quint64 fileSize = 0;
    QString sha256;
    quint64 bytesOnWire = 0;
    quint64 resumedFrom = 0;
    qint64 elapsedMs = 0;
    QString destPath;
};

/// TCP transport for nearby transfer v1: HELLO/ECDH/ECDSA handshake, SAS,
/// AES-256-GCM framing, offer/accept/resume chunks with ACK windowing,
/// streaming SHA-256, atomic rename and resume via .tender-part files.
class NearbyTransport
{
public:
    static bool sendFiles(NearbyStore &store, const NearbySenderOptions &options,
                          const NearbyCallbacks &callbacks, QVector<NearbyFileResult> *results,
                          QString *error, std::atomic<bool> *cancel = nullptr);

    static bool receiveSession(NearbyStore &store, QTcpSocket *socket,
                               const NearbyReceiverOptions &options,
                               const NearbyCallbacks &callbacks,
                               QVector<NearbyFileResult> *results, QString *error,
                               std::atomic<bool> *cancel = nullptr);

    /// In-process loopback test (QTcpServer on 127.0.0.1): runs a real
    /// sender+receiver session without Wi-Fi/hotspot. When interruptOnce is
    /// true the first attempt aborts mid-transfer and the sender reconnects
    /// to resume from the .tender-part offset.
    static NearbyLoopbackResult runLoopbackTest(const QString &baseDir, quint64 fileSize,
                                                bool interruptOnce);

    // Handshake helpers (exposed for unit tests).
    static QByteArray canonicalJson(const QJsonValue &value);
    static QJsonObject makeHello(const NearbyStore &store, const QByteArray &ephPublic,
                                 const QByteArray &nonce, bool ble, bool resume);
    static bool verifyHello(const QJsonObject &hello, QByteArray *identityPublic,
                            QString *error = nullptr);
    static QByteArray helloSignPayload(const QJsonObject &hello);
    static bool deriveKeys(const QByteArray &shared, const QByteArray &ephPubA,
                           const QByteArray &ephPubB, const QByteArray &nonceA,
                           const QByteArray &nonceB, QByteArray *keyC2S, QByteArray *keyS2C,
                           QString *sas);
};
