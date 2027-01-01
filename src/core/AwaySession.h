#pragma once

#include "core/AwayProtocol.h"
#include "core/NearbyCrypto.h"
#include "core/NearbySecureChannel.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <functional>
#include <memory>

class QTcpSocket;
class QFile;
class NearbyStore;
class AwaySession;

struct AwaySessionOptions {
    QString receiveDir;
    bool autoAcceptFiles = true;
    qint64 connectTimeoutMs = 10000;
    qint64 idleTimeoutMs = 120000;
    /// Absolute wall-clock cap (epoch ms) for the whole CLI run; 0 = exchange default.
    qint64 overallDeadlineMs = 0;
    std::atomic<bool> *cancel = nullptr;
    /// Requester-side hardening: reject any peer whose authenticated deviceId
    /// differs from this value before sending a request.
    QString expectedPeerDeviceId;
    /// Optional per-peer rate limiter (listener side). When set, the session
    /// opens an exchange slot after authentication and consumes control slots
    /// for inbound agent messages; the slot is released on destruction.
    AwayProtocol::PeerRateLimiter *rateLimiter = nullptr;
    /// Test hook: abort the connection abruptly after N DATA bytes once.
    quint64 failAfterBytes = 0;
    /// Advertise the `chatStream` capability in the encrypted `confirm` frame
    /// (tests set false to simulate an older peer).
    bool advertiseChatStream = true;
};

struct AwayTransferProgress {
    quint64 fileId = 0;
    QString name;
    quint64 done = 0;
    quint64 total = 0;
    bool outgoing = false;
    int fileIndex = 0;
    int fileCount = 0;
};

struct AwayFileTransferResult {
    quint64 fileId = 0;
    QString name;
    quint64 size = 0;
    quint64 bytesOnWire = 0;
    quint64 resumedFrom = 0;
    QString sha256;
    QString path;
    bool ok = false;
    bool outgoing = false;
    QString error;
};

/// One chat message carried by a `chat` envelope (Away messenger).
struct AwayChatPacket {
    QString sessionId;
    QString messageId;
    QString sessionCreatedAt;
    QString via; // "human" | "courier"
    QString text;
    QString reasoning; // optional chain-of-thought from a courier model
    QVector<AwayProtocol::AwayAction> actions; // optional courier tool calls
    QString peerDeviceId;
    QString peerName;
    QVector<AwayProtocol::AwayTransfer> transfers;
    QVector<AwayFileTransferResult> fileResults;
};

struct AwayHandlerReply {
    bool ok = true;
    QString reply;
    QString reasoning;
    bool needInput = false;
    QString needInputText;
    QVector<AwayProtocol::AwayAction> actions;
    /// When non-empty and ok is false, the executor sends a terminal `error`
    /// envelope with this code instead of a `result`.
    QString errorCode;
    QString errorMessage;
    bool retryable = false;
};

using AwayRequestHandler =
    std::function<AwayHandlerReply(const AwayProtocol::Envelope &request, AwaySession &session)>;

struct AwaySessionCallbacks {
    std::function<void(const QString &state)> onState;
    std::function<void(const AwayProtocol::Envelope &progress)> onProgress;
    std::function<void(const AwayTransferProgress &progress)> onTransferProgress;
    std::function<void(const AwayFileTransferResult &result)> onTransferDone;
    std::function<void(const AwayProtocol::AwayTransfer &transfer)> onTransferRecord;
    /// Called when a connection is rejected before any request is handled:
    /// untrusted device, public key mismatch, wrong expected peer, rate limit.
    std::function<void(const QString &peerDeviceId, const QString &peerName,
                       const QString &errorCode, const QString &errorMessage)>
        onRejected;
    /// Streaming chat snapshot received on an inbound connection (`chatDelta`).
    /// Delivered before the final `chat` envelope on the same connection.
    std::function<void(const AwayChatPacket &delta)> onChatDelta;
};

enum class AwayChatStreamPull {
    Delta,
    Done,
    Timeout,
};

/// Puller used by runChatStreamSend: returns the next snapshot to push
/// (`Delta`, fills `out`), the final chat packet + attached files (`Done`,
/// fills `out` and `attachFilesOut`), or `Timeout` when nothing new arrived.
using AwayChatStreamPuller = std::function<AwayChatStreamPull(
    int waitMs, AwayChatPacket *out, QStringList *attachFilesOut)>;

struct AwayRequestOutcome {
    bool ok = false;
    QString error;
    QString errorCode;
    QString exchangeId;
    QString peerDeviceId;
    QString peerName;
    QString requestText;
    QString replyText;
    bool needInput = false;
    QString needInputText;
    QJsonObject resultBody;
    QVector<AwayProtocol::AwayAction> actions;
    QVector<AwayProtocol::AwayTransfer> transfers;
    QVector<AwayFileTransferResult> fileResults;
    QStringList progressTexts;
    QString summary;
    qint64 elapsedMs = 0;
};

struct AwayListenOutcome {
    bool ok = false;
    QString error;
    QString errorCode;
    AwayRequestOutcome request;
    int handledCount = 0;
    bool chatReceived = false;
    AwayChatPacket chat;
};

/// One authenticated Away TCP session (one connection, one exchange).
///
/// Reuses NearbyTransport's handshake/key derivation/frame codec through
/// NearbyChannel, adds the Away envelope layer and anti-ping-pong guard, and
/// implements bidirectional offer/accept/resume/chunkAck/done/complete file
/// transfer inside the same connection.
class AwaySession
{
public:
    AwaySession(NearbyStore &nearbyStore, const AwaySessionOptions &options,
                const AwaySessionCallbacks &callbacks = AwaySessionCallbacks());
    ~AwaySession();

    AwaySession(const AwaySession &) = delete;
    AwaySession &operator=(const AwaySession &) = delete;

    /// Requester (B) side: handshake (trusted auto-confirm), optional files to
    /// send to the executor, then one request -> progress/offers -> final.
    bool runRequester(QTcpSocket *socket, const QString &text, const QJsonArray &ops,
                      const QStringList &sendFilesBeforeRequest, AwayRequestOutcome *outcome);

    /// Executor (A) side: handshake (trusted auto-confirm), receive optional
    /// pre-request offers, one request, run `handler`, send one terminal
    /// result/error. Also accepts one `chat` envelope: stores it in
    /// `outcome->chat`, ACKs it and returns without invoking `handler`.
    bool runExecutor(QTcpSocket *socket, const AwayRequestHandler &handler,
                     AwayListenOutcome *outcome);

    /// Messenger send: handshake, optional attached files, one `chat`
    /// envelope (msgId = packet.messageId) and wait for the peer's `ack`.
    bool runChatSend(QTcpSocket *socket, const AwayChatPacket &packet,
                     const QStringList &attachFiles, AwayChatPacket *sentOut,
                     QString *error = nullptr);

    /// Messenger streaming send: handshake (advertising chatStream and checking
    /// the peer's capability), push `chatDelta` snapshots pulled from `puller`,
    /// then send the final `chat` envelope (msgId = Done packet's messageId)
    /// plus attached files and wait for the peer's `ack`. Fails with
    /// lastErrorCode() == "peer_no_stream" when the peer did not advertise
    /// chatStream; callers then fall back to runChatSend.
    bool runChatStreamSend(QTcpSocket *socket, const AwayChatStreamPuller &puller,
                           AwayChatPacket *sentOut, QString *error = nullptr);
    bool peerSupportsChatStream() const { return m_peerChatStream; }
    QString lastErrorCode() const { return m_lastErrorCode; }

    /// Available while handling a request (executor/requester tools).
    bool sendProgress(const QString &text, QString *error = nullptr);
    bool sendFiles(const QStringList &paths, QVector<AwayFileTransferResult> *results = nullptr,
                   QString *error = nullptr);

    QString exchangeId() const { return m_exchangeId; }
    QString peerDeviceId() const { return m_peerDeviceId; }
    QString peerName() const { return m_peerName; }
    bool peerTrusted() const { return m_peerTrusted; }
    bool exchangeOpen() const { return m_guard && !m_guard->isClosed() && !m_finalSent; }
    const QVector<AwayProtocol::AwayTransfer> &transfers() const { return m_transfers; }
    const QVector<AwayFileTransferResult> &fileResults() const { return m_fileResults; }

private:
    void emitState(const QString &state);
    bool establish(QTcpSocket *socket, bool requesterSide, QString *error);
    void beginExchange(const QString &exchangeId, qint64 startedAtMs, bool requesterSide);
    qint64 nowMs() const;
    qint64 waitTimeout(qint64 desiredMs) const;
    AwayProtocol::Envelope makeEnvelope(AwayProtocol::MessageKind kind, const QJsonObject &body,
                                        int hop = 1);
    bool sendEnvelopeChecked(const AwayProtocol::Envelope &envelope, qint64 timeoutMs,
                             QString *error);
    void sendTerminalError(const QString &code, const QString &message);
    bool initializeExchangeFromEnvelope(const AwayProtocol::Envelope &envelope, QString *error);
    bool admitEnvelope(const AwayProtocol::Envelope &envelope, bool *accepted, QString *error);
    NearbyChannel::RecvStatus recvFrame(NearbyProtocol::Frame *frame, qint64 timeoutMs,
                                        QString *error, bool *timedOut = nullptr);
    bool receiveNextEnvelope(AwayProtocol::Envelope *out, qint64 timeoutMs, QString *error,
                             bool *timedOut = nullptr);
    bool receiveEnvelopeFromFrame(const NearbyProtocol::Frame &frame,
                                  AwayProtocol::Envelope *out, bool *accepted, QString *error);
    bool sendDataRanges(QFile &file, quint64 fileId,
                        const QVector<NearbyProtocol::ChunkRange> &ranges, quint64 *bytesOnWire,
                        NearbyCrypto::Sha256 *hasher, quint64 *hashedUpTo);
    bool receiveOffer(const AwayProtocol::Envelope &offer, QString *error);
    void recordTransfer(const AwayProtocol::AwayTransfer &record);
    void fillOutcomeFromResult(const QJsonObject &body, AwayRequestOutcome *outcome) const;
    void disconnectGracefully();

    NearbyStore &m_store;
    AwaySessionOptions m_options;
    AwaySessionCallbacks m_callbacks;

    QTcpSocket *m_socket = nullptr;
    std::unique_ptr<NearbyChannel::SocketIo> m_io;
    std::unique_ptr<NearbyChannel::FrameCodec> m_codec;

    QString m_exchangeId;
    QString m_peerDeviceId;
    QString m_peerName;
    bool m_peerTrusted = false;
    bool m_peerChatStream = false;
    bool m_requesterSide = false;
    qint64 m_deadlineMs = 0;
    qint64 m_startedAtMs = 0;
    qint64 m_seq = 0;
    bool m_finalSent = false;
    bool m_terminalSent = false;
    bool m_exchangeBegin = false;
    bool m_rateLimitHeld = false;
    QString m_lastErrorCode;

    std::unique_ptr<AwayProtocol::ExchangeGuard> m_guard;
    QVector<AwayProtocol::AwayTransfer> m_transfers;
    QVector<AwayFileTransferResult> m_fileResults;
    quint64 m_fileIdCounter = 0;
    int m_offeredFileCount = 0;
    int m_receivedOfferFileCount = 0;
};
