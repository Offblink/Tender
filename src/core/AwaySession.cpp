#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "core/AwaySession.h"

#include "core/NearbyCrypto.h"
#include "core/NearbyProtocol.h"
#include "core/NearbySecureChannel.h"
#include "core/NearbyStore.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSet>
#include <QTcpSocket>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

using namespace NearbyChannel;

namespace {

constexpr quint64 kRequesterFileIdBit = 1ULL << 52;
constexpr quint64 kFileIdMask = (1ULL << 48) - 1ULL;

std::wstring longWinPath(const QString &path)
{
    const QString native = QDir::toNativeSeparators(path);
    if (native.startsWith(QStringLiteral("\\\\?\\")))
        return native.toStdWString();
    if (native.startsWith(QStringLiteral("\\\\")))
        return (QStringLiteral("\\\\?\\UNC\\") + native.mid(2)).toStdWString();
    if (native.size() >= 2 && native.at(0).isLetter() && native.at(1) == QLatin1Char(':'))
        return (QStringLiteral("\\\\?\\") + native).toStdWString();
    return native.toStdWString();
}

bool parseJsonUint64(const QJsonValue &value, quint64 *out)
{
    if (!value.isDouble())
        return false;
    const double raw = value.toDouble();
    if (!std::isfinite(raw) || raw < 0.0 || raw > 9007199254740991.0
        || std::floor(raw) != raw) {
        return false;
    }
    if (out)
        *out = quint64(raw);
    return true;
}

QJsonObject actionToJson(const AwayProtocol::AwayAction &action)
{
    QJsonObject object;
    object.insert(QStringLiteral("op"), action.op);
    object.insert(QStringLiteral("path"), action.path);
    if (!action.backupPath.isEmpty())
        object.insert(QStringLiteral("backupPath"), action.backupPath);
    object.insert(QStringLiteral("ok"), action.ok);
    if (!action.error.isEmpty())
        object.insert(QStringLiteral("error"), action.error);
    return object;
}

AwayProtocol::AwayAction actionFromJson(const QJsonObject &object)
{
    AwayProtocol::AwayAction action;
    action.op = object.value(QStringLiteral("op")).toString();
    action.path = object.value(QStringLiteral("path")).toString();
    action.backupPath = object.value(QStringLiteral("backupPath")).toString();
    action.ok = object.value(QStringLiteral("ok")).toBool(true);
    action.error = object.value(QStringLiteral("error")).toString();
    return action;
}

QJsonObject transferToJson(const AwayProtocol::AwayTransfer &transfer)
{
    QJsonObject object;
    object.insert(QStringLiteral("direction"), transfer.direction);
    object.insert(QStringLiteral("name"), transfer.name);
    object.insert(QStringLiteral("size"), double(transfer.size));
    object.insert(QStringLiteral("sha256"), transfer.sha256);
    object.insert(QStringLiteral("path"), transfer.path);
    object.insert(QStringLiteral("status"), transfer.status);
    return object;
}

} // namespace

AwaySession::AwaySession(NearbyStore &nearbyStore, const AwaySessionOptions &options,
                         const AwaySessionCallbacks &callbacks)
    : m_store(nearbyStore)
    , m_options(options)
    , m_callbacks(callbacks)
{
}

AwaySession::~AwaySession()
{
    if (m_rateLimitHeld && m_options.rateLimiter)
        m_options.rateLimiter->closeExchange(m_peerDeviceId);
}

qint64 AwaySession::nowMs() const
{
    return QDateTime::currentMSecsSinceEpoch();
}

qint64 AwaySession::waitTimeout(qint64 desiredMs) const
{
    qint64 timeout = desiredMs;
    if (m_options.overallDeadlineMs > 0) {
        const qint64 remaining = m_options.overallDeadlineMs - nowMs();
        if (remaining <= 0)
            return 0;
        timeout = std::min(timeout, remaining);
    }
    return timeout;
}

void AwaySession::emitState(const QString &state)
{
    if (m_callbacks.onState)
        m_callbacks.onState(state);
}

bool AwaySession::establish(QTcpSocket *socket, bool requesterSide, QString *error)
{
    m_socket = socket;
    m_requesterSide = requesterSide;
    m_peerTrusted = false;
    m_peerChatStream = false;
    if (!m_socket) {
        if (error)
            *error = QStringLiteral("连接无效");
        m_lastErrorCode = QStringLiteral("no_socket");
        return false;
    }
    m_io = std::make_unique<SocketIo>(m_socket, m_options.cancel);
    HandshakeResult hs = performHandshake(*m_io, m_store, requesterSide);
    if (!hs.ok) {
        m_peerDeviceId = hs.peerDeviceId;
        m_peerName = hs.peerName;
        const bool keyMismatch = !hs.peerDeviceId.isEmpty()
                                 && hs.error.contains(QStringLiteral("公钥"));
        m_lastErrorCode = keyMismatch ? QStringLiteral("untrusted")
                                      : QStringLiteral("handshake_failed");
        const QString message = hs.error.isEmpty() ? QStringLiteral("握手失败") : hs.error;
        if (error)
            *error = message;
        if (m_callbacks.onRejected)
            m_callbacks.onRejected(m_peerDeviceId, m_peerName, m_lastErrorCode, message);
        return false;
    }
    m_peerDeviceId = hs.peerDeviceId;
    m_peerName = hs.peerName;
    m_peerTrusted = hs.peerTrusted;
    m_codec = std::make_unique<FrameCodec>(
        FrameCodec{hs.keyC2S, hs.keyS2C, requesterSide});

    auto rejectEncrypted = [&](const QString &code, const QString &message, const QString &text) {
        QJsonObject notice;
        notice.insert(QStringLiteral("type"), QStringLiteral("error"));
        notice.insert(QStringLiteral("code"), code);
        notice.insert(QStringLiteral("message"), message);
        sendJson(*m_io, *m_codec, notice, 3000);
        // Let the peer's in-flight confirm arrive (or the peer close) before
        // disconnecting. Closing immediately races the peer's confirm write:
        // it can fail the peer's send and/or trigger a TCP reset that discards
        // our error notice, leaving the peer with connection_lost instead of
        // the rejection code.
        QElapsedTimer drainTimer;
        drainTimer.start();
        while (m_socket->state() == QAbstractSocket::ConnectedState
               && drainTimer.elapsed() < 300) {
            if (m_socket->bytesAvailable() > 0) {
                m_socket->readAll();
                break;
            }
            const qint64 remaining = 300 - drainTimer.elapsed();
            m_socket->waitForReadyRead(int(std::min<qint64>(remaining, 50)));
        }
        m_socket->disconnectFromHost();
        if (m_socket->state() != QAbstractSocket::UnconnectedState)
            m_socket->waitForDisconnected(300);
        if (error)
            *error = text;
        m_lastErrorCode = code;
        if (m_callbacks.onRejected)
            m_callbacks.onRejected(m_peerDeviceId, m_peerName, code, text);
    };

    if (!hs.peerTrusted) {
        // Send one best-effort encrypted error before disconnecting. Both sides
        // may abort at once; failure to send is harmless.
        rejectEncrypted(QStringLiteral("untrusted"), QStringLiteral("device is not trusted"),
                        QStringLiteral("对端设备未受信任，已拒绝"));
        return false;
    }
    if (!m_options.expectedPeerDeviceId.isEmpty()
        && m_peerDeviceId != m_options.expectedPeerDeviceId) {
        rejectEncrypted(QStringLiteral("peer_mismatch"), QStringLiteral("peer identity mismatch"),
                        QStringLiteral("目标设备身份不匹配，已拒绝"));
        return false;
    }
    if (m_options.rateLimiter) {
        QString reason;
        if (!m_options.rateLimiter->tryOpenExchange(m_peerDeviceId, nowMs(), &reason)) {
            rejectEncrypted(QStringLiteral("rate_limited"),
                            reason.isEmpty() ? QStringLiteral("rate limited") : reason,
                            reason.isEmpty() ? QStringLiteral("对端请求过于频繁，已限流") : reason);
            return false;
        }
        m_rateLimitHeld = true;
    }

    QJsonObject confirm;
    confirm.insert(QStringLiteral("type"), QStringLiteral("confirm"));
    confirm.insert(QStringLiteral("v"), NearbyProtocol::kVersion);
    confirm.insert(QStringLiteral("sasOk"), true);
    confirm.insert(QStringLiteral("role"),
                   requesterSide ? QStringLiteral("requester") : QStringLiteral("executor"));
    if (m_options.advertiseChatStream) {
        QJsonArray caps;
        caps.append(QStringLiteral("chatStream"));
        confirm.insert(QStringLiteral("caps"), caps);
    }
    const qint64 timeout = waitTimeout(NearbyProtocol::kSasTimeoutMs);
    if (timeout <= 0 || !sendJson(*m_io, *m_codec, confirm, timeout)) {
        if (error)
            *error = QStringLiteral("发送确认失败");
        m_lastErrorCode = QStringLiteral("connection_lost");
        return false;
    }
    QJsonObject peerConfirm;
    QString recvError;
    const RecvStatus st = recvControl(*m_io, *m_codec, &peerConfirm, timeout, &recvError);
    if (st != RecvStatus::Ok) {
        if (error)
            *error = recvError.isEmpty() ? statusText(st) : recvError;
        m_lastErrorCode = st == RecvStatus::Timeout ? QStringLiteral("timeout")
                                                    : QStringLiteral("connection_lost");
        return false;
    }
    const QString replyType = peerConfirm.value(QStringLiteral("type")).toString();
    if (replyType == QLatin1String("error")) {
        const QString code = peerConfirm.value(QStringLiteral("code")).toString();
        if (code == QLatin1String("untrusted")) {
            if (error)
                *error = QStringLiteral("对端未信任本机设备，已拒绝");
            m_lastErrorCode = QStringLiteral("untrusted");
            return false;
        }
        const QString message = peerConfirm.value(QStringLiteral("message")).toString();
        if (error)
            *error = message.isEmpty() ? QStringLiteral("对端拒绝连接") : message;
        m_lastErrorCode = code.isEmpty() ? QStringLiteral("protocol_violation") : code;
        return false;
    }
    if (replyType != QLatin1String("confirm")
        || !peerConfirm.value(QStringLiteral("sasOk")).toBool()) {
        if (error)
            *error = QStringLiteral("对端确认失败");
        m_lastErrorCode = QStringLiteral("protocol_violation");
        return false;
    }
    m_peerChatStream = false;
    const QJsonValue peerCaps = peerConfirm.value(QStringLiteral("caps"));
    if (peerCaps.isArray()) {
        for (const QJsonValue &cap : peerCaps.toArray()) {
            if (cap.toString() == QLatin1String("chatStream"))
                m_peerChatStream = true;
        }
    }
    return true;
}

void AwaySession::beginExchange(const QString &exchangeId, qint64 startedAtMs, bool requesterSide)
{
    m_exchangeId = exchangeId;
    m_startedAtMs = startedAtMs;
    m_requesterSide = requesterSide;
    m_seq = 0;
    m_finalSent = false;
    m_terminalSent = false;
    m_exchangeBegin = true;
    m_fileIdCounter = 0;
    m_offeredFileCount = 0;
    m_receivedOfferFileCount = 0;
    m_deadlineMs = startedAtMs + AwayProtocol::kExchangeWallClockMs;
    if (m_options.overallDeadlineMs > 0 && m_options.overallDeadlineMs < m_deadlineMs)
        m_deadlineMs = m_options.overallDeadlineMs;
    m_guard = std::make_unique<AwayProtocol::ExchangeGuard>(exchangeId, startedAtMs,
                                                           AwayProtocol::BudgetConfig());
}

AwayProtocol::Envelope AwaySession::makeEnvelope(AwayProtocol::MessageKind kind,
                                                 const QJsonObject &body, int hop)
{
    return AwayProtocol::makeMessage(kind, m_exchangeId, ++m_seq, hop, body, m_deadlineMs);
}

bool AwaySession::initializeExchangeFromEnvelope(const AwayProtocol::Envelope &envelope,
                                                 QString *error)
{
    if (m_exchangeBegin)
        return true;
    if (envelope.exchangeId.isEmpty()) {
        if (error)
            *error = QStringLiteral("缺少 exchangeId");
        return false;
    }
    beginExchange(envelope.exchangeId, nowMs(), false);
    if (envelope.deadlineMs > 0 && envelope.deadlineMs < m_deadlineMs)
        m_deadlineMs = envelope.deadlineMs;
    return true;
}

void AwaySession::sendTerminalError(const QString &code, const QString &message)
{
    if (m_terminalSent || m_finalSent || m_exchangeId.isEmpty())
        return;
    m_terminalSent = true;
    m_finalSent = true;
    if (m_guard)
        m_guard->close(QStringLiteral("terminal error sent"));
    if (!m_io || !m_codec)
        return;
    const AwayProtocol::Envelope env = AwayProtocol::makeMessage(
        AwayProtocol::MessageKind::Error, m_exchangeId, ++m_seq, 1,
        AwayProtocol::errorBody(code, message, false), m_deadlineMs);
    const qint64 timeout = std::max<qint64>(1000, waitTimeout(5000));
    sendJson(*m_io, *m_codec, AwayProtocol::envelopeToJson(env), timeout);
}

bool AwaySession::sendEnvelopeChecked(const AwayProtocol::Envelope &envelope, qint64 timeoutMs,
                                      QString *error)
{
    if (!m_io || !m_codec || !m_guard) {
        if (error)
            *error = QStringLiteral("会话未就绪");
        m_lastErrorCode = QStringLiteral("not_ready");
        return false;
    }
    const qint64 timeout = waitTimeout(timeoutMs);
    if (timeout <= 0) {
        if (error)
            *error = QStringLiteral("等待超时");
        m_lastErrorCode = QStringLiteral("timeout");
        return false;
    }
    const AwayProtocol::Admission admission = m_guard->admit(envelope, nowMs());
    if (!admission.accepted) {
        if (admission.shouldReplyError)
            sendTerminalError(admission.errorCode, admission.reason);
        if (error)
            *error = admission.reason.isEmpty() ? QStringLiteral("消息被协议预算拒绝")
                                                : admission.reason;
        m_lastErrorCode = admission.errorCode.isEmpty() ? QStringLiteral("dropped")
                                                        : admission.errorCode;
        return false;
    }
    if (!NearbyChannel::sendJson(*m_io, *m_codec, AwayProtocol::envelopeToJson(envelope),
                                 timeout)) {
        if (error)
            *error = QStringLiteral("发送消息失败");
        m_lastErrorCode = QStringLiteral("connection_lost");
        return false;
    }
    if (envelope.final)
        m_finalSent = true;
    return true;
}

bool AwaySession::admitEnvelope(const AwayProtocol::Envelope &envelope, bool *accepted,
                                QString *error)
{
    if (accepted)
        *accepted = false;
    if (!m_guard) {
        if (!initializeExchangeFromEnvelope(envelope, error))
            return false;
    }
    const AwayProtocol::Admission admission = m_guard->admit(envelope, nowMs());
    if (admission.accepted) {
        if (accepted)
            *accepted = true;
        return true;
    }
    if (admission.action == AwayProtocol::AdmissionAction::DropDuplicate
        || admission.action == AwayProtocol::AdmissionAction::DropTooManyHops) {
        // Dropped but the exchange stays alive.
        return true;
    }
    if (admission.action == AwayProtocol::AdmissionAction::DropClosed) {
        if (m_finalSent || m_terminalSent) {
            if (error)
                *error = QStringLiteral("exchange 已关闭");
            m_lastErrorCode = QStringLiteral("closed");
            return false;
        }
        // A closed guard without our final means another terminal/error closed it.
        if (error)
            *error = admission.reason;
        m_lastErrorCode = QStringLiteral("closed");
        return false;
    }
    if (admission.action == AwayProtocol::AdmissionAction::DropExpired) {
        if (error)
            *error = admission.reason.isEmpty() ? QStringLiteral("exchange 已过期")
                                                : admission.reason;
        m_lastErrorCode = QStringLiteral("expired");
        return false;
    }
    if (admission.shouldReplyError)
        sendTerminalError(admission.errorCode, admission.reason);
    if (error)
        *error = admission.reason.isEmpty() ? QStringLiteral("协议违规") : admission.reason;
    m_lastErrorCode = admission.errorCode.isEmpty() ? QStringLiteral("protocol_violation")
                                                    : admission.errorCode;
    return false;
}

bool AwaySession::receiveEnvelopeFromFrame(const NearbyProtocol::Frame &frame,
                                           AwayProtocol::Envelope *out, bool *accepted,
                                           QString *error)
{
    if (accepted)
        *accepted = false;
    if (frame.type != NearbyProtocol::MessageType::Json) {
        if (error)
            *error = QStringLiteral("非 JSON 控制帧");
        return false;
    }
    QJsonObject object;
    QString decodeError;
    if (!NearbyProtocol::decodeJsonInner(frame.body, &object, &decodeError)) {
        if (error)
            *error = decodeError;
        m_lastErrorCode = QStringLiteral("protocol_violation");
        return false;
    }
    AwayProtocol::Envelope envelope;
    if (!AwayProtocol::validateEnvelope(object, &envelope, &decodeError)) {
        if (error)
            *error = decodeError;
        m_lastErrorCode = QStringLiteral("protocol_violation");
        if (!m_exchangeId.isEmpty())
            sendTerminalError(QStringLiteral("protocol_violation"), decodeError);
        return false;
    }
    if (!admitEnvelope(envelope, accepted, error))
        return false;
    if (accepted && *accepted) {
        const AwayProtocol::MessageKind kind = envelope.kind();
        const bool agentControl = kind == AwayProtocol::MessageKind::Request
                                  || kind == AwayProtocol::MessageKind::Progress
                                  || kind == AwayProtocol::MessageKind::Result
                                  || kind == AwayProtocol::MessageKind::Error
                                  || kind == AwayProtocol::MessageKind::Ack;
        if (agentControl && m_options.rateLimiter && m_rateLimitHeld) {
            QString reason;
            if (!m_options.rateLimiter->allowControl(m_peerDeviceId, nowMs(), &reason)) {
                sendTerminalError(QStringLiteral("rate_limited"),
                                  reason.isEmpty() ? QStringLiteral("对端控制消息过于频繁")
                                                   : reason);
                if (error)
                    *error = reason.isEmpty() ? QStringLiteral("对端控制消息过于频繁") : reason;
                m_lastErrorCode = QStringLiteral("rate_limited");
                return false;
            }
        }
        if (out)
            *out = envelope;
    }
    return true;
}

NearbyChannel::RecvStatus AwaySession::recvFrame(NearbyProtocol::Frame *frame, qint64 timeoutMs,
                                                 QString *error, bool *timedOut)
{
    if (timedOut)
        *timedOut = false;
    const qint64 timeout = waitTimeout(timeoutMs);
    if (timeout <= 0) {
        if (timedOut)
            *timedOut = true;
        if (error)
            *error = QStringLiteral("等待超时");
        m_lastErrorCode = QStringLiteral("timeout");
        return RecvStatus::Timeout;
    }
    QString recvError;
    const RecvStatus st = NearbyChannel::recvMessage(*m_io, *m_codec, frame, timeout, &recvError);
    if (st == RecvStatus::Timeout) {
        if (timedOut)
            *timedOut = true;
        if (error)
            *error = recvError.isEmpty() ? QStringLiteral("等待超时") : recvError;
        m_lastErrorCode = QStringLiteral("timeout");
    } else if (st == RecvStatus::Cancelled) {
        if (error)
            *error = QStringLiteral("已取消");
        m_lastErrorCode = QStringLiteral("cancelled");
    } else if (st == RecvStatus::Closed) {
        if (error)
            *error = recvError.isEmpty() ? QStringLiteral("连接已断开") : recvError;
        m_lastErrorCode = QStringLiteral("connection_lost");
    } else if (st == RecvStatus::ProtocolError) {
        if (error)
            *error = recvError.isEmpty() ? QStringLiteral("协议错误") : recvError;
        m_lastErrorCode = QStringLiteral("protocol_violation");
    }
    return st;
}

bool AwaySession::receiveNextEnvelope(AwayProtocol::Envelope *out, qint64 timeoutMs,
                                      QString *error, bool *timedOut)
{
    if (timedOut)
        *timedOut = false;
    QElapsedTimer timer;
    timer.start();
    while (true) {
        const qint64 remaining = timeoutMs - timer.elapsed();
        if (remaining <= 0) {
            if (timedOut)
                *timedOut = true;
            if (error)
                *error = QStringLiteral("等待超时");
            m_lastErrorCode = QStringLiteral("timeout");
            return false;
        }
        NearbyProtocol::Frame frame;
        QString frameError;
        bool frameTimedOut = false;
        const RecvStatus st = recvFrame(&frame, remaining, &frameError, &frameTimedOut);
        if (st != RecvStatus::Ok) {
            if (frameTimedOut) {
                if (timedOut)
                    *timedOut = true;
                if (error)
                    *error = frameError;
                return false;
            }
            if (error)
                *error = frameError;
            return false;
        }
        if (frame.type == NearbyProtocol::MessageType::Data)
            continue; // ignore stray DATA outside a transfer
        AwayProtocol::Envelope envelope;
        bool accepted = false;
        QString admitError;
        if (!receiveEnvelopeFromFrame(frame, &envelope, &accepted, &admitError)) {
            if (error)
                *error = admitError;
            return false;
        }
        if (accepted) {
            *out = envelope;
            return true;
        }
    }
}

void AwaySession::disconnectGracefully()
{
    if (!m_socket)
        return;
    if (m_socket->state() == QAbstractSocket::ConnectedState) {
        m_socket->waitForBytesWritten(1000);
        m_socket->disconnectFromHost();
        if (m_socket->state() != QAbstractSocket::UnconnectedState)
            m_socket->waitForDisconnected(500);
    }
}

bool AwaySession::sendDataRanges(QFile &file, quint64 fileId,
                                 const QVector<NearbyProtocol::ChunkRange> &ranges,
                                 quint64 *bytesOnWire, NearbyCrypto::Sha256 *hasher,
                                 quint64 *hashedUpTo)
{
    for (const NearbyProtocol::ChunkRange &range : ranges) {
        if (!file.seek(qint64(range.offset))) {
            m_lastErrorCode = QStringLiteral("send_failed");
            return false;
        }
        const QByteArray chunk = file.read(qint32(range.length));
        if (chunk.size() != int(range.length)) {
            m_lastErrorCode = QStringLiteral("send_failed");
            return false;
        }
        if (hasher && hashedUpTo && range.offset == *hashedUpTo) {
            hasher->update(chunk);
            *hashedUpTo += quint64(chunk.size());
        }
        const QByteArray inner = NearbyProtocol::encodeDataInner(fileId, range.offset, chunk);
        if (inner.isEmpty()) {
            m_lastErrorCode = QStringLiteral("protocol_violation");
            return false;
        }
        bool ok = false;
        QString cryptoError;
        const QByteArray wire = m_codec->encryptFrame(inner, &ok, &cryptoError);
        if (!ok) {
            m_lastErrorCode = QStringLiteral("crypto_failed");
            return false;
        }
        const qint64 timeout = std::max<qint64>(1000, waitTimeout(30000));
        if (!m_io->writeAll(wire, timeout)) {
            m_lastErrorCode = QStringLiteral("connection_lost");
            return false;
        }
        if (bytesOnWire)
            *bytesOnWire += quint64(chunk.size());
    }
    return true;
}

void AwaySession::recordTransfer(const AwayProtocol::AwayTransfer &record)
{
    m_transfers.push_back(record);
    if (m_callbacks.onTransferRecord)
        m_callbacks.onTransferRecord(record);
}

bool AwaySession::sendProgress(const QString &text, QString *error)
{
    if (error)
        error->clear();
    if (!exchangeOpen()) {
        if (error)
            *error = QStringLiteral("exchange 未开启或已关闭");
        return false;
    }
    QJsonObject body;
    body.insert(QStringLiteral("text"), text);
    const AwayProtocol::Envelope env = makeEnvelope(AwayProtocol::MessageKind::Progress, body);
    return sendEnvelopeChecked(env, 10000, error);
}

bool AwaySession::sendFiles(const QStringList &paths, QVector<AwayFileTransferResult> *results,
                            QString *error)
{
    if (error)
        error->clear();
    if (!m_io || !m_codec || !m_guard || !exchangeOpen()) {
        if (error)
            *error = QStringLiteral("exchange 未开启或已关闭");
        return false;
    }
    if (paths.isEmpty()) {
        if (error)
            *error = QStringLiteral("没有要发送的文件");
        return false;
    }
    if (m_offeredFileCount + paths.size() > AwayProtocol::kMaxFileOffersPerExchange) {
        sendTerminalError(QStringLiteral("budget_exhausted"),
                          QStringLiteral("单 exchange 文件 offer 数超过上限"));
        if (error)
            *error = QStringLiteral("单 exchange 文件 offer 数超过上限");
        m_lastErrorCode = QStringLiteral("budget_exhausted");
        return false;
    }

    struct Entry {
        quint64 id = 0;
        QString name;
        quint64 size = 0;
        quint64 mtimeMs = 0;
        QString path;
    };
    QVector<Entry> entries;
    quint64 totalBytes = 0;
    for (const QString &rawPath : paths) {
        const QFileInfo info(rawPath);
        if (!info.exists()) {
            if (error)
                *error = QStringLiteral("文件不存在：%1").arg(rawPath);
            m_lastErrorCode = QStringLiteral("not_found");
            return false;
        }
        if (info.isDir()) {
            if (error)
                *error = QStringLiteral("是目录，先列举后逐文件发送：%1").arg(rawPath);
            m_lastErrorCode = QStringLiteral("is_directory");
            return false;
        }
        if (!info.isFile()) {
            if (error)
                *error = QStringLiteral("不是普通文件：%1").arg(rawPath);
            m_lastErrorCode = QStringLiteral("invalid_path");
            return false;
        }
        Entry entry;
        const quint64 direction = m_requesterSide ? kRequesterFileIdBit : 0ULL;
        entry.id = direction | ((++m_fileIdCounter) & kFileIdMask);
        entry.name = info.fileName();
        entry.size = quint64(info.size());
        entry.mtimeMs = quint64(info.lastModified().toMSecsSinceEpoch());
        entry.path = info.absoluteFilePath();
        if (entry.name.isEmpty()) {
            if (error)
                *error = QStringLiteral("文件名为空");
            m_lastErrorCode = QStringLiteral("invalid_path");
            return false;
        }
        if (totalBytes > std::numeric_limits<quint64>::max() - entry.size) {
            if (error)
                *error = QStringLiteral("文件总大小溢出");
            return false;
        }
        totalBytes += entry.size;
        entries.push_back(entry);
    }
    m_offeredFileCount += entries.size();

    QJsonArray filesArray;
    for (const Entry &entry : entries) {
        QJsonObject file;
        file.insert(QStringLiteral("id"), double(entry.id));
        file.insert(QStringLiteral("name"), entry.name);
        file.insert(QStringLiteral("size"), double(entry.size));
        file.insert(QStringLiteral("mtimeMs"), double(entry.mtimeMs));
        filesArray.append(file);
    }
    QJsonObject offerBody;
    offerBody.insert(QStringLiteral("files"), filesArray);
    offerBody.insert(QStringLiteral("totalBytes"), double(totalBytes));
    offerBody.insert(QStringLiteral("senderRole"),
                     m_requesterSide ? QStringLiteral("requester") : QStringLiteral("executor"));
    if (!sendEnvelopeChecked(makeEnvelope(AwayProtocol::MessageKind::Offer, offerBody), 30000,
                             error)) {
        return false;
    }

    QSet<quint64> acceptedIds;
    bool allAccepted = false;
    while (!allAccepted) {
        AwayProtocol::Envelope reply;
        QString receiveError;
        bool timedOut = false;
        if (!receiveNextEnvelope(&reply, NearbyProtocol::kOfferTimeoutMs, &receiveError,
                                 &timedOut)) {
            if (error) {
                *error = receiveError.isEmpty()
                             ? (timedOut ? QStringLiteral("等待对方接受超时")
                                         : QStringLiteral("接收对方响应失败"))
                             : receiveError;
            }
            return false;
        }
        if (reply.kind() == AwayProtocol::MessageKind::Accept) {
            for (const QJsonValue &value : reply.body.value(QStringLiteral("files")).toArray()) {
                quint64 id = 0;
                if (parseJsonUint64(value, &id) && id != 0)
                    acceptedIds.insert(id);
            }
            allAccepted = true;
        } else if (reply.kind() == AwayProtocol::MessageKind::Reject) {
            const QString reason = reply.body.value(QStringLiteral("reason")).toString();
            if (error)
                *error = QStringLiteral("对方拒绝接收（%1）").arg(reason);
            m_lastErrorCode = QStringLiteral("rejected");
            return false;
        } else if (reply.kind() == AwayProtocol::MessageKind::Cancel) {
            if (error)
                *error = QStringLiteral("对方取消传输");
            m_lastErrorCode = QStringLiteral("cancelled");
            return false;
        } else if (reply.kind() == AwayProtocol::MessageKind::Error) {
            if (error)
                *error = reply.body.value(QStringLiteral("message")).toString();
            m_lastErrorCode = reply.body.value(QStringLiteral("code")).toString();
            return false;
        } else if (reply.kind() == AwayProtocol::MessageKind::Progress) {
            if (m_callbacks.onProgress)
                m_callbacks.onProgress(reply);
        }
    }

    QVector<Entry> sendList;
    for (const Entry &entry : entries) {
        if (acceptedIds.contains(entry.id))
            sendList.push_back(entry);
    }
    if (sendList.isEmpty()) {
        if (error)
            *error = QStringLiteral("对方未接受任何文件");
        m_lastErrorCode = QStringLiteral("rejected");
        return false;
    }

    for (int order = 0; order < sendList.size(); ++order) {
        const Entry &entry = sendList.at(order);
        AwayProtocol::Envelope resumeMsg;
        bool gotResume = false;
        while (!gotResume) {
            QString receiveError;
            bool timedOut = false;
            if (!receiveNextEnvelope(&resumeMsg, NearbyProtocol::kOfferTimeoutMs, &receiveError,
                                     &timedOut)) {
                if (error)
                    *error = receiveError;
                return false;
            }
            if (resumeMsg.kind() == AwayProtocol::MessageKind::Resume) {
                quint64 fileId = 0;
                quint64 offset = 0;
                if (!parseJsonUint64(resumeMsg.body.value(QStringLiteral("fileId")), &fileId)
                    || fileId != entry.id
                    || !parseJsonUint64(resumeMsg.body.value(QStringLiteral("offset")), &offset)
                    || offset > entry.size) {
                    if (error)
                        *error = QStringLiteral("续传协商参数非法");
                    m_lastErrorCode = QStringLiteral("protocol_violation");
                    return false;
                }
                gotResume = true;
                // Stored in body for the block below via a local.
                resumeMsg.body.insert(QStringLiteral("_offset"), double(offset));
            } else if (resumeMsg.kind() == AwayProtocol::MessageKind::Cancel) {
                if (error)
                    *error = QStringLiteral("对方取消传输");
                return false;
            } else if (resumeMsg.kind() == AwayProtocol::MessageKind::Error) {
                if (error)
                    *error = resumeMsg.body.value(QStringLiteral("message")).toString();
                return false;
            } else if (resumeMsg.kind() == AwayProtocol::MessageKind::Progress) {
                if (m_callbacks.onProgress)
                    m_callbacks.onProgress(resumeMsg);
            }
        }
        const quint64 startOffset = quint64(resumeMsg.body.value(QStringLiteral("_offset")).toDouble());

        QFile file(entry.path);
        if (!file.open(QIODevice::ReadOnly)) {
            if (error)
                *error = QStringLiteral("无法打开文件：%1").arg(entry.name);
            m_lastErrorCode = QStringLiteral("io_error");
            return false;
        }
        NearbyCrypto::Sha256 hasher;
        quint64 hashedUpTo = 0;
        if (startOffset > 0) {
            QByteArray buffer(1024 * 1024, Qt::Uninitialized);
            quint64 remaining = startOffset;
            while (remaining > 0) {
                const int want = int(std::min<quint64>(remaining, quint64(buffer.size())));
                const qint64 n = file.read(buffer.data(), want);
                if (n <= 0) {
                    if (error)
                        *error = QStringLiteral("读取源文件失败");
                    m_lastErrorCode = QStringLiteral("io_error");
                    return false;
                }
                hasher.update(buffer.left(int(n)));
                remaining -= quint64(n);
            }
            hashedUpTo = startOffset;
        }

        NearbyProtocol::ChunkWindow window(
            entry.size, startOffset, NearbyProtocol::kMaxChunkBytes,
            m_options.failAfterBytes > 0 ? 1 : NearbyProtocol::kSendWindow,
            NearbyProtocol::kMaxRetransmits, NearbyProtocol::kChunkAckTimeoutMs);
        AwayFileTransferResult result;
        result.fileId = entry.id;
        result.name = entry.name;
        result.size = entry.size;
        result.resumedFrom = startOffset;
        result.path = entry.path;
        result.outgoing = true;

        QElapsedTimer clock;
        clock.start();
        qint64 lastProgress = -1000;
        quint64 failRemaining = m_options.failAfterBytes;
        bool interruptPending = false;
        bool fileDone = false;
        while (!fileDone) {
            if (m_options.cancel && m_options.cancel->load()) {
                if (error)
                    *error = QStringLiteral("已取消");
                m_lastErrorCode = QStringLiteral("cancelled");
                return false;
            }
            const QVector<NearbyProtocol::ChunkRange> sendable =
                window.takeSendable(clock.elapsed());
            if (!sendable.isEmpty()) {
                if (!sendDataRanges(file, entry.id, sendable, &result.bytesOnWire, &hasher,
                                    &hashedUpTo)) {
                    if (error)
                        *error = QStringLiteral("发送数据失败");
                    return false;
                }
                if (failRemaining > 0 && result.bytesOnWire >= failRemaining)
                    interruptPending = true;
                if (m_callbacks.onTransferProgress && clock.elapsed() - lastProgress >= 100) {
                    lastProgress = clock.elapsed();
                    AwayTransferProgress progress;
                    progress.fileId = entry.id;
                    progress.name = entry.name;
                    progress.done = startOffset + result.bytesOnWire;
                    progress.total = entry.size;
                    progress.outgoing = true;
                    progress.fileIndex = order;
                    progress.fileCount = int(sendList.size());
                    m_callbacks.onTransferProgress(progress);
                }
            }
            if (window.done())
                break;

            AwayProtocol::Envelope msg;
            QString recvError;
            bool timedOut = false;
            if (receiveNextEnvelope(&msg, 250, &recvError, &timedOut)) {
                if (msg.kind() == AwayProtocol::MessageKind::ChunkAck) {
                    quint64 fileId = 0;
                    quint64 nextOffset = 0;
                    if (!parseJsonUint64(msg.body.value(QStringLiteral("fileId")), &fileId)
                        || fileId != entry.id) {
                        continue;
                    }
                    if (!parseJsonUint64(msg.body.value(QStringLiteral("nextOffset")),
                                         &nextOffset)
                        || !window.applyAck(nextOffset, clock.elapsed())) {
                        if (error)
                            *error = QStringLiteral("确认偏移非法");
                        m_lastErrorCode = QStringLiteral("protocol_violation");
                        return false;
                    }
                    if (interruptPending) {
                        failRemaining = 0;
                        if (m_socket)
                            m_socket->abort();
                        if (error)
                            *error = QStringLiteral("模拟网络中断");
                        m_lastErrorCode = QStringLiteral("connection_lost");
                        return false;
                    }
                } else if (msg.kind() == AwayProtocol::MessageKind::Cancel) {
                    if (error)
                        *error = QStringLiteral("对方取消传输");
                    return false;
                } else if (msg.kind() == AwayProtocol::MessageKind::Error) {
                    if (error)
                        *error = msg.body.value(QStringLiteral("message")).toString();
                    m_lastErrorCode = msg.body.value(QStringLiteral("code")).toString();
                    return false;
                } else if (msg.kind() == AwayProtocol::MessageKind::Progress) {
                    if (m_callbacks.onProgress)
                        m_callbacks.onProgress(msg);
                }
            } else if (timedOut) {
                bool fatal = false;
                const QVector<NearbyProtocol::ChunkRange> retries =
                    window.pollTimeouts(clock.elapsed(), &fatal);
                if (fatal) {
                    if (error)
                        *error = QStringLiteral("等待确认超时");
                    m_lastErrorCode = QStringLiteral("timeout");
                    return false;
                }
                if (!retries.isEmpty()) {
                    if (!sendDataRanges(file, entry.id, retries, &result.bytesOnWire, &hasher,
                                        &hashedUpTo)) {
                        if (error)
                            *error = QStringLiteral("重传数据失败");
                        return false;
                    }
                }
            } else {
                if (error)
                    *error = recvError.isEmpty() ? QStringLiteral("接收确认失败") : recvError;
                return false;
            }
        }
        file.close();

        const QString sha256 = hexOf(hasher.finish());
        result.sha256 = sha256;
        QJsonObject doneBody;
        doneBody.insert(QStringLiteral("fileId"), double(entry.id));
        doneBody.insert(QStringLiteral("sha256"), sha256);
        if (!sendEnvelopeChecked(makeEnvelope(AwayProtocol::MessageKind::Done, doneBody), 30000,
                                 error)) {
            return false;
        }
        if (m_callbacks.onTransferProgress) {
            AwayTransferProgress progress;
            progress.fileId = entry.id;
            progress.name = entry.name;
            progress.done = entry.size;
            progress.total = entry.size;
            progress.outgoing = true;
            progress.fileIndex = order;
            progress.fileCount = int(sendList.size());
            m_callbacks.onTransferProgress(progress);
        }

        AwayProtocol::Envelope completeMsg;
        bool gotComplete = false;
        while (!gotComplete) {
            QString receiveError;
            bool timedOut = false;
            if (!receiveNextEnvelope(&completeMsg, NearbyProtocol::kIdleTimeoutMs, &receiveError,
                                     &timedOut)) {
                if (error)
                    *error = receiveError;
                return false;
            }
            if (completeMsg.kind() == AwayProtocol::MessageKind::Complete) {
                quint64 fileId = 0;
                if (!parseJsonUint64(completeMsg.body.value(QStringLiteral("fileId")), &fileId)
                    || fileId != entry.id) {
                    continue;
                }
                gotComplete = true;
            } else if (completeMsg.kind() == AwayProtocol::MessageKind::Cancel) {
                if (error)
                    *error = QStringLiteral("对方取消传输");
                return false;
            } else if (completeMsg.kind() == AwayProtocol::MessageKind::Error) {
                if (error)
                    *error = completeMsg.body.value(QStringLiteral("message")).toString();
                return false;
            } else if (completeMsg.kind() == AwayProtocol::MessageKind::Progress) {
                if (m_callbacks.onProgress)
                    m_callbacks.onProgress(completeMsg);
            }
        }
        result.ok = completeMsg.body.value(QStringLiteral("ok")).toBool(false);
        result.error = completeMsg.body.value(QStringLiteral("error")).toString();
        m_fileResults.push_back(result);
        if (results)
            results->push_back(result);
        AwayProtocol::AwayTransfer record;
        record.direction = QStringLiteral("out");
        record.name = result.name;
        record.size = result.size;
        record.sha256 = result.sha256;
        record.path = result.path;
        record.status = result.ok ? QStringLiteral("done") : QStringLiteral("failed");
        recordTransfer(record);
        if (m_callbacks.onTransferDone)
            m_callbacks.onTransferDone(result);
        if (!result.ok) {
            if (error)
                *error = QStringLiteral("接收端校验失败：%1").arg(result.error);
            m_lastErrorCode = QStringLiteral("transfer_failed");
            return false;
        }
    }
    return true;
}

bool AwaySession::receiveOffer(const AwayProtocol::Envelope &offer, QString *error)
{
    auto rejectOffer = [&](const QString &reason) -> bool {
        QJsonObject body;
        body.insert(QStringLiteral("reason"), reason);
        QString sendError;
        sendEnvelopeChecked(makeEnvelope(AwayProtocol::MessageKind::Reject, body), 10000,
                            &sendError);
        if (error)
            *error = QStringLiteral("已拒绝接收：%1").arg(reason);
        m_lastErrorCode = QStringLiteral("rejected");
        return true;
    };

    struct Entry {
        quint64 id = 0;
        QString name;
        quint64 size = 0;
        quint64 mtimeMs = 0;
    };
    QVector<Entry> entries;
    QSet<quint64> seenIds;
    quint64 totalBytes = 0;
    const QJsonArray filesArray = offer.body.value(QStringLiteral("files")).toArray();
    if (filesArray.isEmpty())
        return rejectOffer(QStringLiteral("empty"));
    for (const QJsonValue &value : filesArray) {
        if (!value.isObject())
            return rejectOffer(QStringLiteral("invalid-manifest"));
        const QJsonObject object = value.toObject();
        Entry entry;
        if (!parseJsonUint64(object.value(QStringLiteral("id")), &entry.id) || entry.id == 0
            || seenIds.contains(entry.id)) {
            return rejectOffer(QStringLiteral("invalid-manifest"));
        }
        if (!parseJsonUint64(object.value(QStringLiteral("size")), &entry.size))
            return rejectOffer(QStringLiteral("invalid-manifest"));
        parseJsonUint64(object.value(QStringLiteral("mtimeMs")), &entry.mtimeMs);
        entry.name = NearbyProtocol::sanitizeFileName(
            object.value(QStringLiteral("name")).toString());
        if (entry.name.isEmpty())
            return rejectOffer(QStringLiteral("invalid-name"));
        if (totalBytes > std::numeric_limits<quint64>::max() - entry.size)
            return rejectOffer(QStringLiteral("invalid-size"));
        totalBytes += entry.size;
        seenIds.insert(entry.id);
        entries.push_back(entry);
    }
    if (m_receivedOfferFileCount + entries.size() > AwayProtocol::kMaxFileOffersPerExchange)
        return rejectOffer(QStringLiteral("too-many-files"));
    m_receivedOfferFileCount += entries.size();

    const QString dir = m_options.receiveDir;
    if (dir.isEmpty() || !QDir().mkpath(dir))
        return rejectOffer(QStringLiteral("invalid-directory"));
    if (NearbyProtocol::freeDiskBytes(dir) < totalBytes)
        return rejectOffer(QStringLiteral("no-space"));
    if (NearbyProtocol::isFat32Volume(dir)) {
        for (const Entry &entry : entries) {
            if (entry.size > 4ULL * 1024ULL * 1024ULL * 1024ULL)
                return rejectOffer(QStringLiteral("fat32-size-limit"));
        }
    }
    if (!m_options.autoAcceptFiles)
        return rejectOffer(QStringLiteral("user"));

    QJsonArray acceptIds;
    for (const Entry &entry : entries)
        acceptIds.append(double(entry.id));
    QJsonObject acceptBody;
    acceptBody.insert(QStringLiteral("files"), acceptIds);
    if (!sendEnvelopeChecked(makeEnvelope(AwayProtocol::MessageKind::Accept, acceptBody), 30000,
                             error)) {
        return false;
    }

    for (int order = 0; order < entries.size(); ++order) {
        const Entry &entry = entries.at(order);
        const QString partPath = NearbyProtocol::partFilePath(dir, entry.name);
        const quint64 partSize =
            QFileInfo::exists(partPath) ? quint64(QFileInfo(partPath).size()) : 0;
        quint64 offset = NearbyProtocol::resolveResumeOffset(partSize, entry.size);
        if (partSize > 0 && offset == 0)
            QFile::remove(partPath);

        QJsonObject resumeBody;
        resumeBody.insert(QStringLiteral("fileId"), double(entry.id));
        resumeBody.insert(QStringLiteral("offset"), double(offset));
        if (!sendEnvelopeChecked(makeEnvelope(AwayProtocol::MessageKind::Resume, resumeBody),
                                 30000, error)) {
            return false;
        }

        QFile part(partPath);
        if (offset == 0) {
            if (!part.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                if (error)
                    *error = QStringLiteral("无法创建临时文件：%1").arg(entry.name);
                m_lastErrorCode = QStringLiteral("io_error");
                return false;
            }
        } else {
            if (!part.open(QIODevice::ReadWrite)) {
                if (error)
                    *error = QStringLiteral("无法打开续传文件：%1").arg(entry.name);
                m_lastErrorCode = QStringLiteral("io_error");
                return false;
            }
        }

        NearbyCrypto::Sha256 hasher;
        if (offset > 0) {
            part.seek(0);
            QByteArray buffer(1024 * 1024, Qt::Uninitialized);
            quint64 remaining = offset;
            while (remaining > 0) {
                const int want = int(std::min<quint64>(remaining, quint64(buffer.size())));
                const qint64 n = part.read(buffer.data(), want);
                if (n <= 0) {
                    part.close();
                    if (error)
                        *error = QStringLiteral("读取续传文件失败");
                    m_lastErrorCode = QStringLiteral("io_error");
                    return false;
                }
                hasher.update(buffer.left(int(n)));
                remaining -= quint64(n);
            }
            part.seek(qint64(offset));
        }

        AwayFileTransferResult result;
        result.fileId = entry.id;
        result.name = entry.name;
        result.size = entry.size;
        result.resumedFrom = offset;
        result.outgoing = false;
        quint64 written = offset;
        QElapsedTimer clock;
        clock.start();
        qint64 lastProgress = -1000;
        bool fileDone = false;
        while (!fileDone) {
            NearbyProtocol::Frame frame;
            QString frameError;
            bool timedOut = false;
            const RecvStatus st = recvFrame(&frame, m_options.idleTimeoutMs, &frameError,
                                            &timedOut);
            if (st == RecvStatus::Timeout) {
                part.close();
                if (error)
                    *error = QStringLiteral("等待数据超时（已保留临时文件以便续传）");
                m_lastErrorCode = QStringLiteral("timeout");
                return false;
            }
            if (st == RecvStatus::Cancelled) {
                part.close();
                QFile::remove(partPath);
                if (error)
                    *error = QStringLiteral("已取消");
                m_lastErrorCode = QStringLiteral("cancelled");
                return false;
            }
            if (st != RecvStatus::Ok) {
                part.close();
                if (error)
                    *error = frameError.isEmpty() ? statusText(st) : frameError;
                if (m_lastErrorCode.isEmpty())
                    m_lastErrorCode = QStringLiteral("connection_lost");
                return false;
            }
            if (frame.type == NearbyProtocol::MessageType::Data) {
                if (frame.fileId != entry.id) {
                    part.close();
                    if (error)
                        *error = QStringLiteral("数据块文件 ID 不匹配");
                    m_lastErrorCode = QStringLiteral("protocol_violation");
                    return false;
                }
                const quint64 length = quint64(frame.body.size());
                result.bytesOnWire += length;
                if (frame.offset == written) {
                    if (written + length > entry.size) {
                        part.close();
                        QFile::remove(partPath);
                        QJsonObject completeBody;
                        completeBody.insert(QStringLiteral("fileId"), double(entry.id));
                        completeBody.insert(QStringLiteral("ok"), false);
                        completeBody.insert(QStringLiteral("error"), QStringLiteral("size-overflow"));
                        QString ignoreError;
                        sendEnvelopeChecked(makeEnvelope(AwayProtocol::MessageKind::Complete,
                                                         completeBody),
                                            5000, &ignoreError);
                        if (error)
                            *error = QStringLiteral("数据超出文件大小");
                        m_lastErrorCode = QStringLiteral("protocol_violation");
                        return false;
                    }
                    const qint64 n = part.write(frame.body);
                    if (n != frame.body.size()) {
                        part.close();
                        if (error)
                            *error = QStringLiteral("写入磁盘失败（空间不足？）");
                        m_lastErrorCode = QStringLiteral("io_error");
                        return false;
                    }
                    hasher.update(frame.body);
                    written += length;
                    QJsonObject ackBody;
                    ackBody.insert(QStringLiteral("fileId"), double(entry.id));
                    ackBody.insert(QStringLiteral("nextOffset"), double(written));
                    QString ackError;
                    if (!sendEnvelopeChecked(makeEnvelope(AwayProtocol::MessageKind::ChunkAck,
                                                          ackBody),
                                             30000, &ackError)) {
                        part.close();
                        if (error)
                            *error = ackError;
                        return false;
                    }
                    if (m_callbacks.onTransferProgress && clock.elapsed() - lastProgress >= 100) {
                        lastProgress = clock.elapsed();
                        AwayTransferProgress progress;
                        progress.fileId = entry.id;
                        progress.name = entry.name;
                        progress.done = written;
                        progress.total = entry.size;
                        progress.outgoing = false;
                        progress.fileIndex = order;
                        progress.fileCount = int(entries.size());
                        m_callbacks.onTransferProgress(progress);
                    }
                } else {
                    QJsonObject ackBody;
                    ackBody.insert(QStringLiteral("fileId"), double(entry.id));
                    ackBody.insert(QStringLiteral("nextOffset"), double(written));
                    QString ackError;
                    sendEnvelopeChecked(makeEnvelope(AwayProtocol::MessageKind::ChunkAck, ackBody),
                                        30000, &ackError);
                }
                continue;
            }

            // JSON control envelope during file reception.
            QJsonObject object;
            QString decodeError;
            if (!NearbyProtocol::decodeJsonInner(frame.body, &object, &decodeError)) {
                part.close();
                if (error)
                    *error = decodeError;
                m_lastErrorCode = QStringLiteral("protocol_violation");
                return false;
            }
            AwayProtocol::Envelope env;
            if (!AwayProtocol::validateEnvelope(object, &env, &decodeError)) {
                part.close();
                if (error)
                    *error = decodeError;
                m_lastErrorCode = QStringLiteral("protocol_violation");
                sendTerminalError(QStringLiteral("protocol_violation"), decodeError);
                return false;
            }
            bool accepted = false;
            QString admitError;
            if (!admitEnvelope(env, &accepted, &admitError)) {
                part.close();
                if (error)
                    *error = admitError;
                return false;
            }
            if (!accepted)
                continue;
            if (env.kind() == AwayProtocol::MessageKind::Done) {
                quint64 fileId = 0;
                if (!parseJsonUint64(env.body.value(QStringLiteral("fileId")), &fileId)
                    || fileId != entry.id) {
                    part.close();
                    if (error)
                        *error = QStringLiteral("完成消息文件 ID 不匹配");
                    m_lastErrorCode = QStringLiteral("protocol_violation");
                    return false;
                }
                const QString claimed = env.body.value(QStringLiteral("sha256")).toString();
                const bool flushed = part.flush();
                part.close();
                const QString actual = hexOf(hasher.finish());
                bool ok = flushed && written == entry.size
                          && claimed.compare(actual, Qt::CaseInsensitive) == 0;
                QString completeError;
                if (written != entry.size)
                    completeError = QStringLiteral("size-mismatch");
                else if (claimed.compare(actual, Qt::CaseInsensitive) != 0)
                    completeError = QStringLiteral("sha256-mismatch");
                else if (!flushed)
                    completeError = QStringLiteral("flush-failed");
                if (ok) {
                    const QString finalName = NearbyProtocol::keepBothName(dir, entry.name);
                    const QString finalPath = QDir(dir).filePath(finalName);
                    const std::wstring fromW = longWinPath(partPath);
                    const std::wstring toW = longWinPath(finalPath);
                    if (!MoveFileExW(fromW.c_str(), toW.c_str(), MOVEFILE_WRITE_THROUGH)) {
                        ok = false;
                        completeError = QStringLiteral("rename-failed");
                    } else {
                        result.path = finalPath;
                        setFileMtime(finalPath, entry.mtimeMs);
                    }
                }
                if (!ok) {
                    QFile::remove(partPath);
                    result.error = completeError;
                    result.sha256 = actual;
                } else {
                    result.sha256 = actual;
                }
                result.ok = ok;
                m_fileResults.push_back(result);
                AwayProtocol::AwayTransfer record;
                record.direction = QStringLiteral("in");
                record.name = result.name;
                record.size = result.size;
                record.sha256 = result.sha256;
                record.path = result.path;
                record.status = ok ? QStringLiteral("done") : QStringLiteral("failed");
                recordTransfer(record);

                QJsonObject completeBody;
                completeBody.insert(QStringLiteral("fileId"), double(entry.id));
                completeBody.insert(QStringLiteral("ok"), ok);
                if (!ok)
                    completeBody.insert(QStringLiteral("error"), completeError);
                QString completeSendError;
                if (!sendEnvelopeChecked(makeEnvelope(AwayProtocol::MessageKind::Complete,
                                                     completeBody),
                                         30000, &completeSendError)) {
                    if (error)
                        *error = completeSendError;
                    return false;
                }
                if (m_callbacks.onTransferDone)
                    m_callbacks.onTransferDone(result);
                if (!ok) {
                    if (error)
                        *error = QStringLiteral("文件校验失败：%1").arg(completeError);
                    m_lastErrorCode = QStringLiteral("transfer_failed");
                    return false;
                }
                fileDone = true;
            } else if (env.kind() == AwayProtocol::MessageKind::Cancel) {
                const QString reason = env.body.value(QStringLiteral("reason")).toString();
                part.close();
                if (reason == QLatin1String("user"))
                    QFile::remove(partPath);
                if (error)
                    *error = QStringLiteral("对方取消传输");
                m_lastErrorCode = QStringLiteral("cancelled");
                return false;
            } else if (env.kind() == AwayProtocol::MessageKind::Error) {
                part.close();
                if (error)
                    *error = env.body.value(QStringLiteral("message")).toString();
                m_lastErrorCode = env.body.value(QStringLiteral("code")).toString();
                return false;
            } else if (env.kind() == AwayProtocol::MessageKind::Progress) {
                if (m_callbacks.onProgress)
                    m_callbacks.onProgress(env);
            }
        }
    }
    return true;
}

void AwaySession::fillOutcomeFromResult(const QJsonObject &body, AwayRequestOutcome *outcome) const
{
    if (!outcome)
        return;
    outcome->resultBody = body;
    outcome->replyText = body.value(QStringLiteral("reply")).toString();
    outcome->ok = body.value(QStringLiteral("ok")).toBool(false);
    const QJsonValue need = body.value(QStringLiteral("needInput"));
    if (need.isString() && !need.toString().isEmpty()) {
        outcome->needInput = true;
        outcome->needInputText = need.toString();
    } else if (need.isBool() && need.toBool()) {
        outcome->needInput = true;
        if (outcome->needInputText.isEmpty())
            outcome->needInputText = outcome->replyText;
    }
    outcome->actions.clear();
    for (const QJsonValue &value : body.value(QStringLiteral("ops")).toArray())
        outcome->actions.push_back(actionFromJson(value.toObject()));
    if (!outcome->ok) {
        const QString explicitError = body.value(QStringLiteral("error")).toString();
        if (!explicitError.isEmpty())
            outcome->error = explicitError;
        else if (outcome->needInput)
            outcome->error = outcome->needInputText;
        else if (outcome->error.isEmpty())
            outcome->error = outcome->replyText.isEmpty() ? QStringLiteral("请求未成功")
                                                         : outcome->replyText;
        if (outcome->errorCode.isEmpty())
            outcome->errorCode = body.value(QStringLiteral("code")).toString();
    }
}

bool AwaySession::runRequester(QTcpSocket *socket, const QString &text, const QJsonArray &ops,
                               const QStringList &sendFilesBeforeRequest,
                               AwayRequestOutcome *outcome)
{
    if (outcome)
        *outcome = AwayRequestOutcome();
    QElapsedTimer totalTimer;
    totalTimer.start();
    QString error;
    if (!establish(socket, true, &error)) {
        if (outcome) {
            outcome->error = error;
            outcome->errorCode = m_lastErrorCode;
            outcome->peerDeviceId = m_peerDeviceId;
            outcome->peerName = m_peerName;
        }
        disconnectGracefully();
        return false;
    }
    const qint64 started = nowMs();
    const QString exchangeId = AwayProtocol::generateId();
    beginExchange(exchangeId, started, true);
    if (outcome) {
        outcome->exchangeId = exchangeId;
        outcome->peerDeviceId = m_peerDeviceId;
        outcome->peerName = m_peerName;
        outcome->requestText = text;
    }

    if (!sendFilesBeforeRequest.isEmpty()) {
        QString filesError;
        if (!sendFiles(sendFilesBeforeRequest, nullptr, &filesError)) {
            if (outcome) {
                outcome->error = filesError;
                outcome->errorCode = m_lastErrorCode;
                outcome->transfers = m_transfers;
                outcome->fileResults = m_fileResults;
            }
            disconnectGracefully();
            return false;
        }
    }

    QJsonObject requestBody;
    requestBody.insert(QStringLiteral("text"), text);
    if (!ops.isEmpty())
        requestBody.insert(QStringLiteral("ops"), ops);
    if (!sendEnvelopeChecked(makeEnvelope(AwayProtocol::MessageKind::Request, requestBody, 1),
                             30000, &error)) {
        if (outcome) {
            outcome->error = error;
            outcome->errorCode = m_lastErrorCode;
        }
        disconnectGracefully();
        return false;
    }
    emitState(QStringLiteral("waiting_result"));

    while (true) {
        AwayProtocol::Envelope env;
        QString receiveError;
        bool timedOut = false;
        if (!receiveNextEnvelope(&env, m_options.idleTimeoutMs, &receiveError, &timedOut)) {
            if (outcome) {
                outcome->error = receiveError;
                outcome->errorCode = m_lastErrorCode;
                outcome->transfers = m_transfers;
                outcome->fileResults = m_fileResults;
                AwayProtocol::AwayExchange ex;
                ex.id = m_exchangeId;
                ex.peerDeviceId = m_peerDeviceId;
                ex.peerName = m_peerName;
                ex.role = QStringLiteral("requester");
                ex.status = QStringLiteral("interrupted");
                ex.requestText = text;
                ex.actions = outcome->actions;
                ex.transfers = outcome->transfers;
                outcome->summary = AwayProtocol::fallbackSummary(ex);
                outcome->elapsedMs = totalTimer.elapsed();
            }
            disconnectGracefully();
            return false;
        }
        switch (env.kind()) {
        case AwayProtocol::MessageKind::Progress:
            if (outcome)
                outcome->progressTexts.push_back(env.body.value(QStringLiteral("text")).toString());
            if (m_callbacks.onProgress)
                m_callbacks.onProgress(env);
            break;
        case AwayProtocol::MessageKind::Offer: {
            QString offerError;
            if (!receiveOffer(env, &offerError)) {
                if (outcome) {
                    outcome->error = offerError;
                    outcome->errorCode = m_lastErrorCode;
                    outcome->transfers = m_transfers;
                    outcome->fileResults = m_fileResults;
                }
                disconnectGracefully();
                return false;
            }
            break;
        }
        case AwayProtocol::MessageKind::Result: {
            if (outcome) {
                fillOutcomeFromResult(env.body, outcome);
                outcome->transfers = m_transfers;
                outcome->fileResults = m_fileResults;
                AwayProtocol::AwayExchange ex;
                ex.id = m_exchangeId;
                ex.peerDeviceId = m_peerDeviceId;
                ex.peerName = m_peerName;
                ex.role = QStringLiteral("requester");
                ex.status = outcome->ok ? QStringLiteral("closed")
                          : (outcome->needInput ? QStringLiteral("closed")
                                                : QStringLiteral("failed"));
                ex.requestText = text;
                ex.replyText = outcome->replyText;
                ex.actions = outcome->actions;
                ex.transfers = outcome->transfers;
                outcome->summary = AwayProtocol::fallbackSummary(ex);
                outcome->elapsedMs = totalTimer.elapsed();
            }
            disconnectGracefully();
            return true;
        }
        case AwayProtocol::MessageKind::Error: {
            if (outcome) {
                outcome->ok = false;
                outcome->errorCode = env.body.value(QStringLiteral("code")).toString();
                outcome->error = env.body.value(QStringLiteral("message")).toString();
                outcome->resultBody = env.body;
                outcome->transfers = m_transfers;
                outcome->fileResults = m_fileResults;
                AwayProtocol::AwayExchange ex;
                ex.id = m_exchangeId;
                ex.peerDeviceId = m_peerDeviceId;
                ex.peerName = m_peerName;
                ex.role = QStringLiteral("requester");
                ex.status = QStringLiteral("failed");
                ex.requestText = text;
                ex.actions = outcome->actions;
                ex.transfers = outcome->transfers;
                outcome->summary = AwayProtocol::fallbackSummary(ex);
                outcome->elapsedMs = totalTimer.elapsed();
            }
            disconnectGracefully();
            return true;
        }
        case AwayProtocol::MessageKind::Cancel:
            if (outcome) {
                outcome->ok = false;
                outcome->errorCode = QStringLiteral("cancelled");
                outcome->error = QStringLiteral("对端取消");
            }
            disconnectGracefully();
            return false;
        default:
            break;
        }
    }
}

namespace {
QJsonArray encodeChatActions(const QVector<AwayProtocol::AwayAction> &actions, int first)
{
    QJsonArray array;
    for (int i = first; i < actions.size(); ++i) {
        const AwayProtocol::AwayAction &action = actions.at(i);
        QJsonObject item;
        item.insert(QStringLiteral("op"), action.op.left(64));
        item.insert(QStringLiteral("path"), action.path.left(300));
        if (!action.backupPath.isEmpty())
            item.insert(QStringLiteral("backupPath"), action.backupPath.left(300));
        item.insert(QStringLiteral("ok"), action.ok);
        if (!action.error.isEmpty())
            item.insert(QStringLiteral("error"), action.error.left(300));
        const QString callId = action.extra.value(QStringLiteral("callId")).toString();
        if (!callId.isEmpty())
            item.insert(QStringLiteral("callId"), callId.left(64));
        const QString argsText = action.extra.value(QStringLiteral("argsText")).toString();
        if (!argsText.isEmpty())
            item.insert(QStringLiteral("argsText"), argsText.left(400));
        const QString resultText = action.extra.value(QStringLiteral("resultText")).toString();
        if (!resultText.isEmpty())
            item.insert(QStringLiteral("resultText"), resultText.left(900));
        item.insert(QStringLiteral("elapsedMs"),
                    action.extra.value(QStringLiteral("elapsedMs")).toDouble());
        array.append(item);
    }
    return array;
}

QJsonObject chatMessageBody(const AwayChatPacket &packet, bool includeMessageId)
{
    QJsonObject body;
    body.insert(QStringLiteral("sessionId"), packet.sessionId);
    if (!packet.sessionCreatedAt.isEmpty())
        body.insert(QStringLiteral("sessionCreatedAt"), packet.sessionCreatedAt);
    body.insert(QStringLiteral("via"),
                packet.via.isEmpty() ? QStringLiteral("human") : packet.via);
    if (includeMessageId)
        body.insert(QStringLiteral("messageId"), packet.messageId);
    body.insert(QStringLiteral("text"), packet.text);
    if (!packet.reasoning.isEmpty())
        body.insert(QStringLiteral("reasoning"), packet.reasoning.left(6000));
    if (!packet.actions.isEmpty()) {
        int firstAction = 0;
        const QJsonArray encoded = encodeChatActions(packet.actions, firstAction);
        if (!encoded.isEmpty())
            body.insert(QStringLiteral("actions"), encoded);
    }
    return body;
}

/// Builds a chat/chatDelta envelope whose compact JSON fits the 64 KiB cap:
/// drops the oldest tool cards, then shrinks/drops the reasoning, then shrinks
/// the text. Returns false only when nothing reasonable fits.
bool buildFittedChatEnvelope(AwayProtocol::MessageKind kind, const AwayChatPacket &packet,
                             bool includeMessageId, const QString &exchangeId, qint64 seq,
                             qint64 deadlineMs, const QString &msgId,
                             AwayProtocol::Envelope *out)
{
    QJsonObject body = chatMessageBody(packet, includeMessageId);
    int firstAction = 0;
    auto make = [&]() {
        return AwayProtocol::makeMessage(kind, exchangeId, seq, 1, body, deadlineMs, msgId);
    };
    AwayProtocol::Envelope envelope = make();
    while (AwayProtocol::encodeEnvelope(envelope).isEmpty()) {
        if (body.contains(QStringLiteral("actions"))) {
            const int count = packet.actions.size();
            const int shown = body.value(QStringLiteral("actions")).toArray().size();
            firstAction = count - shown + 1;
            if (firstAction < count)
                body.insert(QStringLiteral("actions"),
                            encodeChatActions(packet.actions, firstAction));
            else
                body.remove(QStringLiteral("actions"));
            envelope = make();
            continue;
        }
        if (body.contains(QStringLiteral("reasoning"))) {
            const QString reasoning = body.value(QStringLiteral("reasoning")).toString();
            if (reasoning.size() > 256)
                body.insert(QStringLiteral("reasoning"),
                            reasoning.left(reasoning.size() / 2) + QChar(0x2026));
            else
                body.remove(QStringLiteral("reasoning"));
            envelope = make();
            continue;
        }
        if (body.contains(QStringLiteral("text"))) {
            const QString text = body.value(QStringLiteral("text")).toString();
            if (text.size() > 64) {
                body.insert(QStringLiteral("text"),
                            text.left(text.size() * 3 / 4) + QChar(0x2026));
                envelope = make();
                continue;
            }
        }
        break;
    }
    if (AwayProtocol::encodeEnvelope(envelope).isEmpty())
        return false;
    if (out)
        *out = envelope;
    return true;
}

QVector<AwayProtocol::AwayAction> parseChatActions(const QJsonArray &array)
{
    QVector<AwayProtocol::AwayAction> actions;
    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        AwayProtocol::AwayAction action;
        action.op = object.value(QStringLiteral("op")).toString();
        action.path = object.value(QStringLiteral("path")).toString();
        action.backupPath = object.value(QStringLiteral("backupPath")).toString();
        action.ok = object.value(QStringLiteral("ok")).toBool(true);
        action.error = object.value(QStringLiteral("error")).toString();
        action.extra.insert(QStringLiteral("callId"),
                            object.value(QStringLiteral("callId")).toString());
        action.extra.insert(QStringLiteral("argsText"),
                            object.value(QStringLiteral("argsText")).toString());
        action.extra.insert(QStringLiteral("resultText"),
                            object.value(QStringLiteral("resultText")).toString());
        action.extra.insert(QStringLiteral("elapsedMs"),
                            object.value(QStringLiteral("elapsedMs")).toDouble());
        actions.append(action);
    }
    return actions;
}

AwayChatPacket chatPacketFromEnvelope(const AwayProtocol::Envelope &env,
                                      const QString &peerDeviceId, const QString &peerName)
{
    AwayChatPacket packet;
    packet.sessionId = env.body.value(QStringLiteral("sessionId")).toString();
    packet.messageId = env.msgId;
    packet.sessionCreatedAt = env.body.value(QStringLiteral("sessionCreatedAt")).toString();
    packet.via = env.body.value(QStringLiteral("via")).toString();
    packet.text = env.body.value(QStringLiteral("text")).toString();
    packet.reasoning = env.body.value(QStringLiteral("reasoning")).toString();
    packet.actions = parseChatActions(env.body.value(QStringLiteral("actions")).toArray());
    packet.peerDeviceId = peerDeviceId;
    packet.peerName = peerName;
    return packet;
}

/// State of the last incremental chatDelta frame sent on this connection.
struct ChatDeltaSenderState {
    QString text;
    QString reasoning;
    int actionCount = 0;
};

/// Builds an incremental chatDelta body from a cumulative snapshot and the
/// last state sent on this connection: text/reasoning are prefix-diffed
/// (reset flag when the new value is not a prefix extension); actions are
/// sent in full only when the action count changed.
QJsonObject makeChatDeltaBody(const AwayChatPacket &snapshot,
                              const ChatDeltaSenderState &last,
                              ChatDeltaSenderState *next)
{
    *next = last;
    QJsonObject body;
    body.insert(QStringLiteral("sessionId"), snapshot.sessionId);
    body.insert(QStringLiteral("messageId"), snapshot.messageId);
    body.insert(QStringLiteral("via"),
                snapshot.via.isEmpty() ? QStringLiteral("courier") : snapshot.via);
    if (!snapshot.sessionCreatedAt.isEmpty())
        body.insert(QStringLiteral("sessionCreatedAt"), snapshot.sessionCreatedAt);
    if (!snapshot.text.startsWith(last.text)) {
        body.insert(QStringLiteral("textReset"), true);
        if (!snapshot.text.isEmpty())
            body.insert(QStringLiteral("textDelta"), snapshot.text);
        next->text = snapshot.text;
    } else if (snapshot.text.size() > last.text.size()) {
        body.insert(QStringLiteral("textDelta"), snapshot.text.mid(last.text.size()));
        next->text = snapshot.text;
    }
    if (!snapshot.reasoning.startsWith(last.reasoning)) {
        body.insert(QStringLiteral("reasoningReset"), true);
        if (!snapshot.reasoning.isEmpty())
            body.insert(QStringLiteral("reasoningDelta"), snapshot.reasoning);
        next->reasoning = snapshot.reasoning;
    } else if (snapshot.reasoning.size() > last.reasoning.size()) {
        body.insert(QStringLiteral("reasoningDelta"),
                    snapshot.reasoning.mid(last.reasoning.size()));
        next->reasoning = snapshot.reasoning;
    }
    if (snapshot.actions.size() != last.actionCount) {
        int firstAction = 0;
        body.insert(QStringLiteral("actions"), encodeChatActions(snapshot.actions, firstAction));
        next->actionCount = snapshot.actions.size();
    }
    return body;
}

/// Builds one incremental chatDelta envelope under the 64 KiB cap: drops the
/// oldest tool cards first, then halves text/reasoning deltas as a last resort.
bool buildFittedChatDeltaEnvelope(const AwayChatPacket &snapshot,
                                  const ChatDeltaSenderState &last,
                                  ChatDeltaSenderState *next, const QString &exchangeId,
                                  qint64 seq, qint64 deadlineMs, AwayProtocol::Envelope *out)
{
    QJsonObject body = makeChatDeltaBody(snapshot, last, next);
    auto make = [&]() {
        return AwayProtocol::makeMessage(AwayProtocol::MessageKind::ChatDelta, exchangeId, seq,
                                         1, body, deadlineMs, QString());
    };
    AwayProtocol::Envelope envelope = make();
    while (AwayProtocol::encodeEnvelope(envelope).isEmpty()) {
        if (body.contains(QStringLiteral("actions"))) {
            QJsonArray actions = body.value(QStringLiteral("actions")).toArray();
            if (actions.isEmpty()) {
                body.remove(QStringLiteral("actions"));
            } else {
                actions.removeAt(0);
                body.insert(QStringLiteral("actions"), actions);
            }
            envelope = make();
            continue;
        }
        bool trimmed = false;
        const QStringList deltaKeys = {QStringLiteral("textDelta"),
                                       QStringLiteral("reasoningDelta")};
        for (const QString &key : deltaKeys) {
            if (!body.contains(key))
                continue;
            const QString value = body.value(key).toString();
            if (value.size() > 256)
                body.insert(key, value.left(value.size() / 2) + QChar(0x2026));
            else
                body.remove(key);
            trimmed = true;
        }
        if (!trimmed)
            break;
        envelope = make();
    }
    if (AwayProtocol::encodeEnvelope(envelope).isEmpty())
        return false;
    if (out)
        *out = envelope;
    return true;
}

/// Applies one incremental chatDelta envelope onto the connection's
/// accumulated snapshot (text/reasoning resets + appends, full actions).
void applyChatDelta(const AwayProtocol::Envelope &env, AwayChatPacket *accumulated,
                    const QString &peerDeviceId, const QString &peerName)
{
    const QJsonObject &body = env.body;
    const QString sessionId = body.value(QStringLiteral("sessionId")).toString();
    const QString messageId = body.value(QStringLiteral("messageId")).toString();
    if (accumulated->messageId != messageId || accumulated->sessionId != sessionId) {
        accumulated->sessionId = sessionId;
        accumulated->messageId = messageId;
        accumulated->text.clear();
        accumulated->reasoning.clear();
        accumulated->actions.clear();
    }
    const QString via = body.value(QStringLiteral("via")).toString();
    if (!via.isEmpty())
        accumulated->via = via;
    if (accumulated->via.isEmpty())
        accumulated->via = QStringLiteral("courier");
    if (body.contains(QStringLiteral("sessionCreatedAt")))
        accumulated->sessionCreatedAt = body.value(QStringLiteral("sessionCreatedAt")).toString();
    if (body.value(QStringLiteral("textReset")).toBool())
        accumulated->text.clear();
    if (body.contains(QStringLiteral("textDelta")))
        accumulated->text += body.value(QStringLiteral("textDelta")).toString();
    if (body.value(QStringLiteral("reasoningReset")).toBool())
        accumulated->reasoning.clear();
    if (body.contains(QStringLiteral("reasoningDelta")))
        accumulated->reasoning += body.value(QStringLiteral("reasoningDelta")).toString();
    if (body.contains(QStringLiteral("actions")))
        accumulated->actions = parseChatActions(body.value(QStringLiteral("actions")).toArray());
    accumulated->peerDeviceId = peerDeviceId;
    accumulated->peerName = peerName;
}
} // namespace

bool AwaySession::runChatSend(QTcpSocket *socket, const AwayChatPacket &packet,
                              const QStringList &attachFiles, AwayChatPacket *sentOut,
                              QString *error)
{
    if (sentOut)
        *sentOut = AwayChatPacket();
    QString err;
    if (!establish(socket, true, &err)) {
        if (error)
            *error = err;
        disconnectGracefully();
        return false;
    }
    const QString exchangeId = AwayProtocol::generateId();
    beginExchange(exchangeId, nowMs(), true);
    const QString msgId = packet.messageId.isEmpty() ? AwayProtocol::generateId() : packet.messageId;
    if (sentOut) {
        *sentOut = packet;
        sentOut->messageId = msgId;
        sentOut->peerDeviceId = m_peerDeviceId;
        sentOut->peerName = m_peerName;
    }
    if (!attachFiles.isEmpty()) {
        QString filesError;
        if (!sendFiles(attachFiles, nullptr, &filesError)) {
            if (error)
                *error = filesError.isEmpty() ? QStringLiteral("发送文件失败") : filesError;
            if (sentOut) {
                sentOut->transfers = m_transfers;
                sentOut->fileResults = m_fileResults;
            }
            disconnectGracefully();
            return false;
        }
        if (sentOut) {
            sentOut->transfers = m_transfers;
            sentOut->fileResults = m_fileResults;
        }
    }
    AwayProtocol::Envelope chatEnvelope;
    if (!buildFittedChatEnvelope(AwayProtocol::MessageKind::Chat, packet, false, m_exchangeId,
                                 ++m_seq, m_deadlineMs, msgId, &chatEnvelope)) {
        if (error)
            *error = QStringLiteral("消息过大");
        disconnectGracefully();
        return false;
    }
    if (!sendEnvelopeChecked(chatEnvelope, 30000, &err)) {
        if (error)
            *error = err;
        disconnectGracefully();
        return false;
    }
    emitState(QStringLiteral("waiting_result"));
    while (true) {
        AwayProtocol::Envelope reply;
        QString recvError;
        bool timedOut = false;
        if (!receiveNextEnvelope(&reply, m_options.idleTimeoutMs, &recvError, &timedOut)) {
            if (error)
                *error = recvError.isEmpty() ? QStringLiteral("等待对方确认超时") : recvError;
            disconnectGracefully();
            return false;
        }
        if (reply.kind() == AwayProtocol::MessageKind::Ack) {
            disconnectGracefully();
            return true;
        }
        if (reply.kind() == AwayProtocol::MessageKind::Error) {
            if (error) {
                const QString message = reply.body.value(QStringLiteral("message")).toString();
                *error = message.isEmpty() ? QStringLiteral("对端拒绝消息") : message;
            }
            m_lastErrorCode = reply.body.value(QStringLiteral("code")).toString();
            disconnectGracefully();
            return false;
        }
        if (reply.kind() == AwayProtocol::MessageKind::Progress
            || reply.kind() == AwayProtocol::MessageKind::ChatDelta)
            continue;
        if (reply.kind() == AwayProtocol::MessageKind::Cancel) {
            if (error)
                *error = QStringLiteral("对方取消");
            disconnectGracefully();
            return false;
        }
    }
}

bool AwaySession::runChatStreamSend(QTcpSocket *socket, const AwayChatStreamPuller &puller,
                                    AwayChatPacket *sentOut, QString *error)
{
    if (sentOut)
        *sentOut = AwayChatPacket();
    QString err;
    if (!establish(socket, true, &err)) {
        if (error)
            *error = err;
        disconnectGracefully();
        return false;
    }
    const QString exchangeId = AwayProtocol::generateId();
    beginExchange(exchangeId, nowMs(), true);
    if (!m_peerChatStream) {
        if (error)
            *error = QStringLiteral("对端不支持流式消息");
        m_lastErrorCode = QStringLiteral("peer_no_stream");
        disconnectGracefully();
        return false;
    }
    AwayChatPacket finalPacket;
    QStringList attachFiles;
    ChatDeltaSenderState sentState;
    while (true) {
        AwayChatPacket snapshot;
        QStringList unusedFiles;
        const AwayChatStreamPull pull =
            puller ? puller(60, &snapshot, &unusedFiles) : AwayChatStreamPull::Done;
        if (pull == AwayChatStreamPull::Timeout)
            continue;
        if (pull == AwayChatStreamPull::Done) {
            finalPacket = snapshot;
            attachFiles = unusedFiles;
            break;
        }
        if (snapshot.sessionId.isEmpty() || snapshot.messageId.isEmpty()) {
            if (error)
                *error = QStringLiteral("流式快照缺少会话标识");
            m_lastErrorCode = QStringLiteral("protocol_violation");
            disconnectGracefully();
            return false;
        }
        if (snapshot.via.isEmpty())
            snapshot.via = QStringLiteral("courier");
        if (snapshot.text.size() > 8000)
            snapshot.text = snapshot.text.left(7999) + QChar(0x2026);
        if (snapshot.reasoning.size() > 8000)
            snapshot.reasoning = snapshot.reasoning.left(7999) + QChar(0x2026);
        ChatDeltaSenderState nextState;
        AwayProtocol::Envelope deltaEnvelope;
        if (!buildFittedChatDeltaEnvelope(snapshot, sentState, &nextState, m_exchangeId,
                                          ++m_seq, m_deadlineMs, &deltaEnvelope)) {
            if (error)
                *error = QStringLiteral("流式消息过大");
            m_lastErrorCode = QStringLiteral("message_too_large");
            disconnectGracefully();
            return false;
        }
        if (!sendEnvelopeChecked(deltaEnvelope, 10000, &err)) {
            if (error)
                *error = err;
            disconnectGracefully();
            return false;
        }
        sentState = nextState;
    }
    const QString msgId =
        finalPacket.messageId.isEmpty() ? AwayProtocol::generateId() : finalPacket.messageId;
    if (sentOut) {
        *sentOut = finalPacket;
        sentOut->messageId = msgId;
        sentOut->peerDeviceId = m_peerDeviceId;
        sentOut->peerName = m_peerName;
    }
    if (!attachFiles.isEmpty()) {
        QString filesError;
        if (!sendFiles(attachFiles, nullptr, &filesError)) {
            if (error)
                *error = filesError.isEmpty() ? QStringLiteral("发送文件失败") : filesError;
            if (sentOut) {
                sentOut->transfers = m_transfers;
                sentOut->fileResults = m_fileResults;
            }
            disconnectGracefully();
            return false;
        }
        if (sentOut) {
            sentOut->transfers = m_transfers;
            sentOut->fileResults = m_fileResults;
        }
    }
    AwayProtocol::Envelope chatEnvelope;
    if (!buildFittedChatEnvelope(AwayProtocol::MessageKind::Chat, finalPacket, false,
                                 m_exchangeId, ++m_seq, m_deadlineMs, msgId, &chatEnvelope)) {
        if (error)
            *error = QStringLiteral("消息过大");
        disconnectGracefully();
        return false;
    }
    if (!sendEnvelopeChecked(chatEnvelope, 30000, &err)) {
        if (error)
            *error = err;
        disconnectGracefully();
        return false;
    }
    emitState(QStringLiteral("waiting_result"));
    while (true) {
        AwayProtocol::Envelope reply;
        QString recvError;
        bool timedOut = false;
        if (!receiveNextEnvelope(&reply, m_options.idleTimeoutMs, &recvError, &timedOut)) {
            if (error)
                *error = recvError.isEmpty() ? QStringLiteral("等待对方确认超时") : recvError;
            disconnectGracefully();
            return false;
        }
        if (reply.kind() == AwayProtocol::MessageKind::Ack) {
            disconnectGracefully();
            return true;
        }
        if (reply.kind() == AwayProtocol::MessageKind::Error) {
            if (error) {
                const QString message = reply.body.value(QStringLiteral("message")).toString();
                *error = message.isEmpty() ? QStringLiteral("对端拒绝消息") : message;
            }
            m_lastErrorCode = reply.body.value(QStringLiteral("code")).toString();
            disconnectGracefully();
            return false;
        }
        if (reply.kind() == AwayProtocol::MessageKind::Progress
            || reply.kind() == AwayProtocol::MessageKind::ChatDelta)
            continue;
        if (reply.kind() == AwayProtocol::MessageKind::Cancel) {
            if (error)
                *error = QStringLiteral("对方取消");
            disconnectGracefully();
            return false;
        }
    }
}

bool AwaySession::runExecutor(QTcpSocket *socket, const AwayRequestHandler &handler,
                              AwayListenOutcome *outcome)
{
    if (outcome)
        *outcome = AwayListenOutcome();
    QElapsedTimer totalTimer;
    totalTimer.start();
    QString error;
    if (!establish(socket, false, &error)) {
        if (outcome) {
            outcome->error = error;
            outcome->errorCode = m_lastErrorCode;
        }
        disconnectGracefully();
        return false;
    }
    emitState(QStringLiteral("awaiting_request"));

    AwayProtocol::Envelope request;
    bool gotRequest = false;
    AwayChatPacket streamAccumulated;
    while (!gotRequest) {
        AwayProtocol::Envelope env;
        QString receiveError;
        bool timedOut = false;
        if (!receiveNextEnvelope(&env, m_options.idleTimeoutMs, &receiveError, &timedOut)) {
            if (outcome) {
                outcome->error = receiveError;
                outcome->errorCode = m_lastErrorCode;
            }
            disconnectGracefully();
            return false;
        }
        switch (env.kind()) {
        case AwayProtocol::MessageKind::Request:
            request = env;
            gotRequest = true;
            break;
        case AwayProtocol::MessageKind::ChatDelta: {
            applyChatDelta(env, &streamAccumulated, m_peerDeviceId, m_peerName);
            if (m_callbacks.onChatDelta)
                m_callbacks.onChatDelta(streamAccumulated);
            break;
        }
        case AwayProtocol::MessageKind::Chat: {
            AwayChatPacket packet =
                chatPacketFromEnvelope(env, m_peerDeviceId, m_peerName);
            packet.transfers = m_transfers;
            packet.fileResults = m_fileResults;
            QJsonObject ackBody;
            ackBody.insert(QStringLiteral("ok"), true);
            ackBody.insert(QStringLiteral("msgId"), env.msgId);
            QString ackError;
            sendEnvelopeChecked(makeEnvelope(AwayProtocol::MessageKind::Ack, ackBody, 1),
                                10000, &ackError);
            if (outcome) {
                outcome->ok = true;
                outcome->chatReceived = true;
                outcome->chat = packet;
            }
            disconnectGracefully();
            return true;
        }
        case AwayProtocol::MessageKind::Offer: {
            QString offerError;
            if (!receiveOffer(env, &offerError)) {
                if (outcome) {
                    outcome->error = offerError;
                    outcome->errorCode = m_lastErrorCode;
                }
                disconnectGracefully();
                return false;
            }
            break;
        }
        case AwayProtocol::MessageKind::Progress:
        case AwayProtocol::MessageKind::Ack:
            break;
        case AwayProtocol::MessageKind::Cancel:
            if (outcome) {
                outcome->error = QStringLiteral("对方取消");
                outcome->errorCode = QStringLiteral("cancelled");
            }
            disconnectGracefully();
            return false;
        default:
            sendTerminalError(QStringLiteral("protocol_violation"),
                              QStringLiteral("未收到 request 前出现非法消息"));
            if (outcome) {
                outcome->error = QStringLiteral("协议违规：未收到 request");
                outcome->errorCode = QStringLiteral("protocol_violation");
            }
            disconnectGracefully();
            return false;
        }
    }

    emitState(QStringLiteral("handling_request"));
    AwayHandlerReply reply;
    try {
        if (handler) {
            reply = handler(request, *this);
        } else {
            reply.ok = true;
            reply.reply = QStringLiteral("已收到请求：%1")
                              .arg(request.body.value(QStringLiteral("text")).toString());
        }
    } catch (const std::exception &ex) {
        reply.ok = false;
        reply.reply = QString::fromUtf8(ex.what());
        reply.errorCode = QStringLiteral("handler_error");
        reply.errorMessage = reply.reply;
    } catch (...) {
        reply.ok = false;
        reply.reply = QStringLiteral("handler exception");
        reply.errorCode = QStringLiteral("handler_error");
        reply.errorMessage = reply.reply;
    }

    AwayRequestOutcome reqOutcome;
    reqOutcome.exchangeId = m_exchangeId;
    reqOutcome.peerDeviceId = m_peerDeviceId;
    reqOutcome.peerName = m_peerName;
    reqOutcome.requestText = request.body.value(QStringLiteral("text")).toString();
    reqOutcome.actions = reply.actions;
    reqOutcome.transfers = m_transfers;
    reqOutcome.fileResults = m_fileResults;
    reqOutcome.needInput = reply.needInput;
    reqOutcome.needInputText = reply.needInputText;

    QString finalError;
    bool sentFinal = false;
    if (!m_guard || m_guard->isClosed() || m_finalSent) {
        finalError = m_lastErrorCode.isEmpty() ? QStringLiteral("exchange 已关闭") : m_lastErrorCode;
        reqOutcome.error = finalError;
        reqOutcome.errorCode = m_lastErrorCode;
    } else if (!reply.ok && !reply.errorCode.isEmpty()) {
        AwayProtocol::Envelope env = makeEnvelope(
            AwayProtocol::MessageKind::Error,
            AwayProtocol::errorBody(reply.errorCode,
                                    reply.errorMessage.isEmpty() ? reply.reply : reply.errorMessage,
                                    reply.retryable),
            1);
        sentFinal = sendEnvelopeChecked(env, 30000, &finalError);
        reqOutcome.ok = false;
        reqOutcome.errorCode = reply.errorCode;
        reqOutcome.error = reply.errorMessage.isEmpty() ? reply.reply : reply.errorMessage;
        reqOutcome.replyText = reply.reply;
    } else {
        QJsonObject body;
        const bool resultOk = reply.ok && !reply.needInput;
        body.insert(QStringLiteral("ok"), resultOk);
        body.insert(QStringLiteral("reply"), reply.reply);
        QJsonArray opsArray;
        for (const AwayProtocol::AwayAction &action : reply.actions)
            opsArray.append(actionToJson(action));
        body.insert(QStringLiteral("ops"), opsArray);
        if (!m_transfers.isEmpty()) {
            QJsonArray transfersArray;
            for (const AwayProtocol::AwayTransfer &transfer : m_transfers)
                transfersArray.append(transferToJson(transfer));
            body.insert(QStringLiteral("transfers"), transfersArray);
        }
        if (reply.needInput) {
            body.insert(QStringLiteral("needInput"),
                        reply.needInputText.isEmpty() ? QStringLiteral("需要更多信息")
                                                      : reply.needInputText);
            reqOutcome.needInput = true;
            reqOutcome.needInputText = body.value(QStringLiteral("needInput")).toString();
            reqOutcome.error = reqOutcome.needInputText;
        } else if (!resultOk) {
            reqOutcome.error = reply.errorMessage.isEmpty()
                                   ? (reply.reply.isEmpty() ? QStringLiteral("请求未成功") : reply.reply)
                                   : reply.errorMessage;
            reqOutcome.errorCode = reply.errorCode;
        }
        AwayProtocol::Envelope env = makeEnvelope(AwayProtocol::MessageKind::Result, body, 1);
        sentFinal = sendEnvelopeChecked(env, 30000, &finalError);
        reqOutcome.resultBody = body;
        reqOutcome.ok = resultOk;
        reqOutcome.replyText = reply.reply;
    }

    AwayProtocol::AwayExchange ex;
    ex.id = m_exchangeId;
    ex.peerDeviceId = m_peerDeviceId;
    ex.peerName = m_peerName;
    ex.role = QStringLiteral("executor");
    ex.status = reqOutcome.ok ? QStringLiteral("closed")
              : (reqOutcome.needInput ? QStringLiteral("closed") : QStringLiteral("failed"));
    ex.requestText = reqOutcome.requestText;
    ex.replyText = reqOutcome.replyText;
    ex.actions = reqOutcome.actions;
    ex.transfers = reqOutcome.transfers;
    reqOutcome.summary = AwayProtocol::fallbackSummary(ex);
    reqOutcome.elapsedMs = totalTimer.elapsed();

    if (outcome) {
        outcome->ok = sentFinal;
        outcome->request = reqOutcome;
        outcome->handledCount = sentFinal ? 1 : 0;
        if (!sentFinal) {
            outcome->error = finalError;
            outcome->errorCode = m_lastErrorCode;
        }
    }
    disconnectGracefully();
    return sentFinal;
}
