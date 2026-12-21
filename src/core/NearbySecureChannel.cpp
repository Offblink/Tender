#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "core/NearbyCrypto.h"
#include "core/NearbyProtocol.h"
#include "core/NearbySecureChannel.h"
#include "core/NearbyStore.h"
#include "core/NearbyTransport.h"

#include <QDir>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QTcpSocket>

#include <algorithm>
#include <string>

namespace NearbyChannel {

bool isCancelled(const std::atomic<bool> *flag)
{
    return flag && flag->load();
}

bool sleepCancelable(int ms, const std::atomic<bool> *cancel)
{
    int waited = 0;
    while (waited < ms) {
        if (isCancelled(cancel))
            return false;
        const int step = std::min(100, ms - waited);
        Sleep(DWORD(step));
        waited += step;
    }
    return !isCancelled(cancel);
}

QString statusText(RecvStatus status)
{
    switch (status) {
    case RecvStatus::Ok:
        return QStringLiteral("ok");
    case RecvStatus::Timeout:
        return QStringLiteral("等待超时");
    case RecvStatus::Closed:
        return QStringLiteral("连接已断开");
    case RecvStatus::Cancelled:
        return QStringLiteral("已取消");
    case RecvStatus::ProtocolError:
        return QStringLiteral("协议错误");
    }
    return QStringLiteral("错误");
}

SocketIo::SocketIo(QTcpSocket *socket, const std::atomic<bool> *cancel)
    : m_socket(socket)
    , m_cancel(cancel)
{
}

bool SocketIo::writeAll(const QByteArray &data, qint64 timeoutMs)
{
    if (!m_socket)
        return false;
    QElapsedTimer timer;
    timer.start();
    qint64 offset = 0;
    while (offset < data.size()) {
        if (isCancelled(m_cancel))
            return false;
        if (m_socket->state() != QAbstractSocket::ConnectedState)
            return false;
        const qint64 written = m_socket->write(data.constData() + offset, data.size() - offset);
        if (written < 0)
            return false;
        offset += written;
        while (m_socket->bytesToWrite() > 0) {
            if (isCancelled(m_cancel))
                return false;
            if (timer.elapsed() > timeoutMs)
                return false;
            if (!m_socket->waitForBytesWritten(100)) {
                if (m_socket->state() != QAbstractSocket::ConnectedState)
                    return false;
            }
        }
    }
    return true;
}

RecvStatus SocketIo::readExact(int count, QByteArray *out, qint64 timeoutMs)
{
    if (count <= 0) {
        if (out)
            out->clear();
        return RecvStatus::Ok;
    }
    QElapsedTimer timer;
    timer.start();
    while (m_buffer.size() < count) {
        if (isCancelled(m_cancel))
            return RecvStatus::Cancelled;
        if (!m_socket)
            return RecvStatus::Closed;
        if (m_socket->bytesAvailable() == 0) {
            if (m_socket->state() != QAbstractSocket::ConnectedState)
                return RecvStatus::Closed;
            const qint64 remaining = timeoutMs - timer.elapsed();
            if (remaining <= 0)
                return RecvStatus::Timeout;
            const int waitMs = int(std::min<qint64>(100, remaining));
            if (!m_socket->waitForReadyRead(waitMs)) {
                if (m_socket->state() != QAbstractSocket::ConnectedState)
                    return RecvStatus::Closed;
                continue;
            }
        }
        const QByteArray chunk = m_socket->read(count - m_buffer.size());
        if (!chunk.isEmpty())
            m_buffer.append(chunk);
    }
    if (out) {
        *out = m_buffer.left(count);
        m_buffer.remove(0, count);
    }
    return RecvStatus::Ok;
}

QByteArray FrameCodec::encryptFrame(const QByteArray &plain, bool *ok, QString *error)
{
    const QByteArray nonce = NearbyProtocol::nonceForCounter(sendCounter);
    const QByteArray aad = NearbyProtocol::frameAad(sendIsC2S());
    const QByteArray cipher = NearbyCrypto::aesGcmEncrypt(sendKey(), nonce, plain, aad, ok, error);
    if (!ok || !*ok)
        return {};
    QByteArray payload;
    payload.reserve(nonce.size() + cipher.size());
    payload.append(nonce);
    payload.append(cipher);
    QByteArray wire;
    NearbyProtocol::appendU32(wire, quint32(payload.size()));
    wire.append(payload);
    ++sendCounter;
    return wire;
}

bool FrameCodec::decryptPayload(const QByteArray &payload, QByteArray *plain, QString *error)
{
    if (payload.size() < 12 + 16) {
        if (error)
            *error = QStringLiteral("加密帧过短");
        return false;
    }
    if (quint32(payload.size()) > NearbyProtocol::kMaxFrameBytes + 12 + 16) {
        if (error)
            *error = QStringLiteral("加密帧过长");
        return false;
    }
    const QByteArray expectedNonce = NearbyProtocol::nonceForCounter(recvCounter);
    if (payload.left(12) != expectedNonce) {
        if (error)
            *error = QStringLiteral("帧序号不匹配（疑似重放）");
        return false;
    }
    const QByteArray cipherAndTag = payload.mid(12);
    const QByteArray aad = NearbyProtocol::frameAad(recvIsC2S());
    bool ok = false;
    QByteArray result = NearbyCrypto::aesGcmDecrypt(recvKey(), expectedNonce, cipherAndTag, aad,
                                                    &ok, error);
    if (!ok) {
        if (error && error->isEmpty())
            *error = QStringLiteral("AES-GCM 校验失败");
        return false;
    }
    ++recvCounter;
    if (plain)
        *plain = result;
    return true;
}

RecvStatus recvMessage(SocketIo &io, FrameCodec &codec, NearbyProtocol::Frame *frame,
                       qint64 timeoutMs, QString *error)
{
    QElapsedTimer timer;
    timer.start();
    QByteArray header;
    while (true) {
        const qint64 remaining = timeoutMs - timer.elapsed();
        if (remaining <= 0)
            return RecvStatus::Timeout;
        const RecvStatus st = io.readExact(4, &header, std::min<qint64>(remaining, 300));
        if (st == RecvStatus::Timeout)
            continue;
        if (st != RecvStatus::Ok)
            return st;
        break;
    }
    int pos = 0;
    quint32 length = 0;
    NearbyProtocol::readU32(header, pos, &length);
    if (length > NearbyProtocol::kMaxFrameBytes + 12 + 16 || length < 12 + 16 + 1) {
        if (error)
            *error = QStringLiteral("帧长度非法");
        return RecvStatus::ProtocolError;
    }
    QByteArray payload;
    while (true) {
        const qint64 remaining = timeoutMs - timer.elapsed();
        if (remaining <= 0) {
            if (error)
                *error = QStringLiteral("读取帧超时");
            return RecvStatus::Closed;
        }
        const RecvStatus st = io.readExact(int(length), &payload, std::min<qint64>(remaining, 300));
        if (st == RecvStatus::Timeout)
            continue;
        if (st != RecvStatus::Ok)
            return st;
        break;
    }
    QByteArray plain;
    if (!codec.decryptPayload(payload, &plain, error))
        return RecvStatus::ProtocolError;
    if (!NearbyProtocol::decodeInner(plain, frame, error))
        return RecvStatus::ProtocolError;
    return RecvStatus::Ok;
}

bool sendJson(SocketIo &io, FrameCodec &codec, const QJsonObject &object, qint64 timeoutMs)
{
    const QByteArray inner = NearbyProtocol::encodeJsonInner(object);
    if (inner.isEmpty())
        return false;
    bool ok = false;
    QString error;
    const QByteArray wire = codec.encryptFrame(inner, &ok, &error);
    if (!ok)
        return false;
    return io.writeAll(wire, timeoutMs);
}

RecvStatus recvControl(SocketIo &io, FrameCodec &codec, QJsonObject *object, qint64 timeoutMs,
                       QString *error)
{
    QElapsedTimer timer;
    timer.start();
    while (true) {
        const qint64 remaining = timeoutMs - timer.elapsed();
        if (remaining <= 0)
            return RecvStatus::Timeout;
        NearbyProtocol::Frame frame;
        const RecvStatus st = recvMessage(io, codec, &frame, remaining, error);
        if (st != RecvStatus::Ok)
            return st;
        if (frame.type != NearbyProtocol::MessageType::Json)
            continue;
        if (!NearbyProtocol::decodeJsonInner(frame.body, object, error))
            return RecvStatus::ProtocolError;
        return RecvStatus::Ok;
    }
}

RecvStatus sendPlain(SocketIo &io, const QJsonObject &object, qint64 timeoutMs)
{
    const QByteArray wire = NearbyProtocol::encodePlainFrame(object);
    if (wire.isEmpty())
        return RecvStatus::ProtocolError;
    return io.writeAll(wire, timeoutMs) ? RecvStatus::Ok : RecvStatus::Closed;
}

RecvStatus recvPlain(SocketIo &io, QJsonObject *object, qint64 timeoutMs, QString *error)
{
    QByteArray header;
    QElapsedTimer timer;
    timer.start();
    while (true) {
        const qint64 remaining = timeoutMs - timer.elapsed();
        if (remaining <= 0)
            return RecvStatus::Timeout;
        const RecvStatus st = io.readExact(4, &header, std::min<qint64>(remaining, 300));
        if (st == RecvStatus::Timeout)
            continue;
        if (st != RecvStatus::Ok)
            return st;
        break;
    }
    int pos = 0;
    quint32 length = 0;
    NearbyProtocol::readU32(header, pos, &length);
    if (length > quint32(NearbyProtocol::kMaxJsonBytes)) {
        if (error)
            *error = QStringLiteral("握手消息过长");
        return RecvStatus::ProtocolError;
    }
    QByteArray body;
    while (true) {
        const qint64 remaining = timeoutMs - timer.elapsed();
        if (remaining <= 0)
            return RecvStatus::Timeout;
        const RecvStatus st = io.readExact(int(length), &body, std::min<qint64>(remaining, 300));
        if (st == RecvStatus::Timeout)
            continue;
        if (st != RecvStatus::Ok)
            return st;
        break;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("握手消息解析失败");
        return RecvStatus::ProtocolError;
    }
    if (object)
        *object = doc.object();
    return RecvStatus::Ok;
}

HandshakeResult performHandshake(SocketIo &io, NearbyStore &store, bool senderSide)
{
    HandshakeResult out;
    NearbyCrypto::KeyPair eph;
    QString error;
    if (!NearbyCrypto::generateEcdhP256(&eph, &error)) {
        out.error = error.isEmpty() ? QStringLiteral("生成临时密钥失败") : error;
        return out;
    }
    const QByteArray nonce = NearbyCrypto::randomBytes(16);
    if (nonce.size() != 16) {
        out.error = QStringLiteral("随机数生成失败");
        return out;
    }
    const QJsonObject ourHello =
        NearbyTransport::makeHello(store, eph.publicBlob, nonce, false, true);
    if (ourHello.isEmpty()) {
        out.error = QStringLiteral("无法构造握手消息");
        return out;
    }
    const RecvStatus sendStatus = sendPlain(io, ourHello, NearbyProtocol::kHandshakeTimeoutMs);
    if (sendStatus != RecvStatus::Ok) {
        out.error = QStringLiteral("发送握手失败（%1）").arg(statusText(sendStatus));
        out.retryable = sendStatus == RecvStatus::Closed || sendStatus == RecvStatus::Timeout;
        return out;
    }
    QJsonObject peerHello;
    const RecvStatus recvStatus =
        recvPlain(io, &peerHello, NearbyProtocol::kHandshakeTimeoutMs, &error);
    if (recvStatus != RecvStatus::Ok) {
        out.error = error.isEmpty() ? statusText(recvStatus) : error;
        out.retryable = recvStatus == RecvStatus::Closed || recvStatus == RecvStatus::Timeout;
        return out;
    }
    QByteArray peerIdentityPub;
    QString verifyError;
    if (!NearbyTransport::verifyHello(peerHello, &peerIdentityPub, &verifyError)) {
        out.error = verifyError;
        return out;
    }
    const QString peerDeviceId = peerHello.value(QStringLiteral("deviceId")).toString();
    const QString peerName = peerHello.value(QStringLiteral("name")).toString();
    const QByteArray peerEphPub =
        QByteArray::fromBase64(peerHello.value(QStringLiteral("ephPub")).toString().toLatin1());
    const QByteArray peerNonce =
        QByteArray::fromBase64(peerHello.value(QStringLiteral("nonce")).toString().toLatin1());
    const bool known = store.hasPeer(peerDeviceId);
    const bool trusted = store.isTrusted(peerDeviceId, peerIdentityPub);
    if (known && !trusted) {
        out.error = QStringLiteral("设备公钥与信任记录不一致，已拒绝");
        return out;
    }
    QByteArray shared = NearbyCrypto::ecdhDerive(eph.privateBlob, peerEphPub, &error);
    if (shared.isEmpty()) {
        out.error = error.isEmpty() ? QStringLiteral("ECDH 协商失败") : error;
        return out;
    }
    QByteArray keyC2S;
    QByteArray keyS2C;
    QString sas;
    if (!NearbyTransport::deriveKeys(shared, eph.publicBlob, peerEphPub, nonce, peerNonce, &keyC2S,
                                     &keyS2C, &sas)) {
        out.error = QStringLiteral("密钥派生失败");
        return out;
    }
    out.peerDeviceId = peerDeviceId;
    out.peerName = peerName;
    out.peerIdentityPub = peerIdentityPub;
    out.peerTrusted = trusted;
    out.keyC2S = keyC2S;
    out.keyS2C = keyS2C;
    out.sas = sas;
    out.ok = true;
    Q_UNUSED(senderSide);
    return out;
}

QString hexOf(const QByteArray &bytes)
{
    return QString::fromLatin1(bytes.toHex());
}

bool setFileMtime(const QString &path, quint64 mtimeMs)
{
    if (mtimeMs == 0)
        return true;
    const std::wstring wide = QDir::toNativeSeparators(path).toStdWString();
    HANDLE handle = CreateFileW(wide.c_str(), FILE_WRITE_ATTRIBUTES,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return false;
    const quint64 intervals = (mtimeMs + 11644473600000ULL) * 10000ULL;
    FILETIME ft{};
    ft.dwLowDateTime = DWORD(intervals & 0xFFFFFFFFULL);
    ft.dwHighDateTime = DWORD(intervals >> 32);
    const BOOL ok = SetFileTime(handle, nullptr, nullptr, &ft);
    CloseHandle(handle);
    return ok != FALSE;
}

} // namespace NearbyChannel
