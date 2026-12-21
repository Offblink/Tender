#pragma once

#include "core/NearbyProtocol.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <atomic>

class QTcpSocket;
class NearbyStore;

/// Shared transport primitives extracted from NearbyTransport so that the
/// Nearby transfer protocol and Away sessions use the exact same handshake,
/// AES-256-GCM frame codec and socket I/O implementation.
namespace NearbyChannel {

bool isCancelled(const std::atomic<bool> *flag);
bool sleepCancelable(int ms, const std::atomic<bool> *cancel);

enum class RecvStatus {
    Ok,
    Timeout,
    Closed,
    Cancelled,
    ProtocolError,
};

QString statusText(RecvStatus status);

class SocketIo
{
public:
    SocketIo(QTcpSocket *socket, const std::atomic<bool> *cancel);

    bool writeAll(const QByteArray &data, qint64 timeoutMs);
    RecvStatus readExact(int count, QByteArray *out, qint64 timeoutMs);

private:
    QTcpSocket *m_socket = nullptr;
    const std::atomic<bool> *m_cancel = nullptr;
    QByteArray m_buffer;
};

struct FrameCodec {
    QByteArray keyC2S;
    QByteArray keyS2C;
    bool senderSide = false;
    quint64 sendCounter = 0;
    quint64 recvCounter = 0;

    QByteArray sendKey() const { return senderSide ? keyC2S : keyS2C; }
    QByteArray recvKey() const { return senderSide ? keyS2C : keyC2S; }
    bool sendIsC2S() const { return senderSide; }
    bool recvIsC2S() const { return !senderSide; }

    QByteArray encryptFrame(const QByteArray &plain, bool *ok, QString *error);
    bool decryptPayload(const QByteArray &payload, QByteArray *plain, QString *error);
};

struct HandshakeResult {
    bool ok = false;
    bool retryable = false;
    QString error;
    QString peerDeviceId;
    QString peerName;
    QByteArray peerIdentityPub;
    bool peerTrusted = false;
    QByteArray keyC2S;
    QByteArray keyS2C;
    QString sas;
};

RecvStatus recvMessage(SocketIo &io, FrameCodec &codec, NearbyProtocol::Frame *frame,
                       qint64 timeoutMs, QString *error);
bool sendJson(SocketIo &io, FrameCodec &codec, const QJsonObject &object, qint64 timeoutMs);
RecvStatus recvControl(SocketIo &io, FrameCodec &codec, QJsonObject *object, qint64 timeoutMs,
                       QString *error);
RecvStatus sendPlain(SocketIo &io, const QJsonObject &object, qint64 timeoutMs);
RecvStatus recvPlain(SocketIo &io, QJsonObject *object, qint64 timeoutMs, QString *error);
HandshakeResult performHandshake(SocketIo &io, NearbyStore &store, bool senderSide);

QString hexOf(const QByteArray &bytes);
bool setFileMtime(const QString &path, quint64 mtimeMs);

} // namespace NearbyChannel
