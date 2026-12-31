#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

/// Pure (non-network, non-Windows-service) protocol v1 helpers for Tender
/// "Away" mode: ports, message envelope validation, anti-ping-pong budgets,
/// peer rate limiting, tool-loop limits and deterministic summary fallback.
namespace AwayProtocol {

// ---- Fixed protocol / budget constants (see docs/SPEC-AWAY.md §3/§4) ----
inline constexpr quint16 kTcpPort = 47656;
inline constexpr quint16 kUdpPort = 47657;
inline constexpr int kVersion = 1;

inline constexpr int kMaxHops = 3;
inline constexpr int kMaxControlMessages = 64;
inline constexpr int kMaxProgressMessages = 50;
inline constexpr qint64 kExchangeWallClockMs = 10 * 60 * 1000;
inline constexpr qint64 kLlmTimeoutMs = 60 * 1000;
inline constexpr qint64 kSummaryTimeoutMs = 20 * 1000;
inline constexpr int kMaxToolRounds = 8;
inline constexpr int kMaxToolCalls = 16;
inline constexpr int kMaxDuplicateToolCalls = 2;
inline constexpr int kMaxRequestsPerExchange = 1;
inline constexpr int kMaxFinalsPerExchange = 1;
inline constexpr int kMaxFileOffersPerExchange = 100;

inline constexpr int kMaxExchangesPerMinute = 6;
inline constexpr int kMaxControlPerMinute = 30;
inline constexpr int kMaxConcurrentExchangesPerPeer = 1;
inline constexpr qint64 kRateWindowMs = 60 * 1000;

inline constexpr int kHistoryLimit = 200;
inline constexpr int kIdLength = 16; // 16 hex chars
inline constexpr int kMaxEnvelopeBytes = 64 * 1024;

inline constexpr const char *kApiKeyDescription = "TenderAwayApiKey";

// ---- Message kinds -----------------------------------------------------
enum class MessageKind {
    Request,
    Progress,
    Result,
    Error,
    Chat,
    Offer,
    Accept,
    Reject,
    Resume,
    ChunkAck,
    Done,
    Complete,
    Cancel,
    Ack,
    Unknown,
};

QString messageKindName(MessageKind kind);
MessageKind parseMessageKind(const QString &name);

/// Only an accepted `request` may start an agent turn. `result`/`error`/
/// `progress`/`ack` and all file-transfer control messages never do.
bool triggersTurn(MessageKind kind);
bool isFinalKind(MessageKind kind);
bool isFileControl(MessageKind kind);

// ---- Envelope ----------------------------------------------------------
struct Envelope {
    int v = kVersion;
    QString type;
    QString exchangeId;
    QString msgId;
    qint64 seq = 0;
    int hop = 1;
    int maxHops = kMaxHops;
    int turnsLeft = 0;
    qint64 deadlineMs = 0;
    bool replyExpected = false;
    bool final = false;
    QJsonObject body;

    MessageKind kind() const { return parseMessageKind(type); }
};

QString generateId();
bool isValidId(const QString &id);

QJsonObject envelopeToJson(const Envelope &envelope);

/// Validate an already parsed JSON object. Checks required fields, types,
/// id shapes, version, message-kind flag consistency and basic body fields.
bool validateEnvelope(const QJsonObject &object, Envelope *out = nullptr,
                      QString *error = nullptr);
bool decodeEnvelope(const QByteArray &json, Envelope *out, QString *error = nullptr);
/// Compact JSON encoding; returns empty when serialized size exceeds 64 KiB.
QByteArray encodeEnvelope(const Envelope &envelope);

/// Builds an envelope with protocol-default flags for `kind` and a fresh
/// 16-hex `msgId` unless one is supplied. `deadlineMs == 0` means now + wall clock.
Envelope makeMessage(MessageKind kind, const QString &exchangeId, qint64 seq, int hop,
                     const QJsonObject &body, qint64 deadlineMs = 0,
                     const QString &msgId = QString());

QJsonObject errorBody(const QString &code, const QString &message, bool retryable = false);

// ---- Exchange guard (anti-ping-pong hard limits) ----------------------
struct BudgetConfig {
    int maxHops = kMaxHops;
    int maxControlMessages = kMaxControlMessages;
    int maxProgressMessages = kMaxProgressMessages;
    qint64 wallClockMs = kExchangeWallClockMs;
    int maxRequests = kMaxRequestsPerExchange;
    int maxFinals = kMaxFinalsPerExchange;
    int maxFileOffers = kMaxFileOffersPerExchange;
};

enum class AdmissionAction {
    Accept,
    DropDuplicate,
    DropClosed,
    DropExpired,
    DropTooManyHops,
    BudgetExhausted,
    ProtocolViolation,
};

struct Admission {
    AdmissionAction action = AdmissionAction::DropClosed;
    bool accepted = false;
    bool triggersTurn = false;
    bool isFinal = false;
    bool shouldClose = false;
    bool shouldReplyError = false;
    QString errorCode;
    QString reason;
};

/// Tracks one exchange: dedupe by msgId, hop/deadline/control/progress/offer
/// limits, single request + single final, and post-final drop. A rejected
/// budget/protocol admission closes the guard and asks the caller to send at
/// most one final error and close the connection.
class ExchangeGuard
{
public:
    ExchangeGuard(const QString &exchangeId, qint64 startedAtMs,
                  const BudgetConfig &config = BudgetConfig());

    Admission admit(const Envelope &envelope, qint64 nowMs);
    /// Returns true when the wall clock budget expired (and closes the guard).
    bool checkWallClock(qint64 nowMs, QString *reason = nullptr);
    void close(const QString &reason = QString());

    bool isClosed() const { return m_closed; }
    bool hasFinal() const { return m_finalCount > 0; }
    int acceptedControlCount() const { return m_controlCount; }
    int progressCount() const { return m_progressCount; }
    int requestCount() const { return m_requestCount; }
    int finalCount() const { return m_finalCount; }
    int offerCount() const { return m_offerCount; }
    qint64 startedAtMs() const { return m_startedAtMs; }
    const BudgetConfig &config() const { return m_config; }
    QString exchangeId() const { return m_exchangeId; }

private:
    Admission reject(AdmissionAction action, const QString &code,
                     const QString &reason, bool replyError);

    QString m_exchangeId;
    qint64 m_startedAtMs = 0;
    BudgetConfig m_config;
    QSet<QString> m_seenMsgIds;
    int m_controlCount = 0;
    int m_progressCount = 0;
    int m_requestCount = 0;
    int m_finalCount = 0;
    int m_offerCount = 0;
    bool m_closed = false;
};

// ---- Per-peer rate limits ---------------------------------------------
/// Sliding window limits per peer: <=6 new exchanges/minute, <=30 control
/// messages/minute, <=1 concurrent exchange. `tryOpenExchange` consumes both
/// an exchange slot and a control slot (the opening request is a control
/// message); later messages use `allowControl`.
class PeerRateLimiter
{
public:
    explicit PeerRateLimiter(int maxExchangesPerMinute = kMaxExchangesPerMinute,
                             int maxControlPerMinute = kMaxControlPerMinute,
                             int maxConcurrentPerPeer = kMaxConcurrentExchangesPerPeer,
                             qint64 windowMs = kRateWindowMs);

    bool tryOpenExchange(const QString &peerId, qint64 nowMs,
                         QString *reason = nullptr);
    bool allowControl(const QString &peerId, qint64 nowMs,
                      QString *reason = nullptr);
    bool closeExchange(const QString &peerId);
    bool hasActiveExchange(const QString &peerId) const;
    int activeExchanges(const QString &peerId) const;
    int exchangeCountInWindow(const QString &peerId, qint64 nowMs);
    int controlCountInWindow(const QString &peerId, qint64 nowMs);

private:
    static void prune(QVector<qint64> &stamps, qint64 nowMs, qint64 windowMs);

    int m_maxExchangesPerMinute;
    int m_maxControlPerMinute;
    int m_maxConcurrentPerPeer;
    qint64 m_windowMs;
    QHash<QString, QVector<qint64>> m_exchangeStarts;
    QHash<QString, QVector<qint64>> m_controlStarts;
    QHash<QString, int> m_active;
};

// ---- LLM tool loop guard ----------------------------------------------
/// Hard limits per exchange: <=8 tool rounds, <=16 tool calls, and the same
/// tool name + canonical arguments may occur at most 2 times (the 3rd call,
/// i.e. two repeats after the first, is rejected).
class ToolLoopGuard
{
public:
    explicit ToolLoopGuard(int maxRounds = kMaxToolRounds, int maxCalls = kMaxToolCalls,
                           int maxDuplicateOccurrences = kMaxDuplicateToolCalls);

    bool beginRound();
    bool recordToolCall(const QString &toolName, const QString &canonicalArgs);
    void reset();

    int rounds() const { return m_rounds; }
    int toolCalls() const { return m_calls; }
    QString errorCode() const { return m_errorCode; }
    QString lastError() const { return m_lastError; }

private:
    int m_maxRounds;
    int m_maxCalls;
    int m_maxDuplicateOccurrences;
    int m_rounds = 0;
    int m_calls = 0;
    QHash<QString, int> m_callCounts;
    QString m_errorCode;
    QString m_lastError;
};

// ---- Exchange records (storage shape, see SPEC-AWAY §5.5) ---------------
struct AwayMessage {
    QString msgId;
    QString type;
    QString at;
    QString text;
    bool final = false;
    QJsonObject extra;
};

struct AwayAction {
    QString op;
    QString path;
    QString backupPath;
    bool ok = true;
    QString error;
    QJsonObject extra;
};

struct AwayTransfer {
    QString direction; // "in" | "out"
    QString name;
    quint64 size = 0;
    QString sha256;
    QString path;
    QString status;
    QJsonObject extra;
};

struct AwayExchange {
    QString id;
    QString peerDeviceId;
    QString peerName;
    QString role; // "requester" | "executor"
    QString createdAt;
    QString closedAt;
    QString status; // open|closed|failed|interrupted|aborted
    QString summary;
    QString requestText;
    QString replyText;
    QVector<AwayMessage> messages;
    QVector<AwayAction> actions;
    QVector<AwayTransfer> transfers;
    QJsonObject extra;
};

// ---- Chat sessions (Away as a messenger; courier is optional) -----------
struct AwayChatMessage {
    QString id;      // 16-hex; also used as the wire envelope msgId (dedupe key)
    QString sender;  // "me" | "peer" (local perspective)
    QString via;     // "human" | "courier"
    QString text;
    QString at;
    QString status;  // "delivered" | "sending" | "failed" (outgoing messages)
    bool unread = false;
    QVector<AwayAction> actions;
    QVector<AwayTransfer> transfers;
    QJsonObject extra;
};

struct AwayChatSession {
    QString id; // 16-hex; shared by both peers
    QString peerDeviceId;
    QString peerName;
    QString createdAt;
    QString updatedAt;
    QVector<AwayChatMessage> messages;
    QJsonObject extra;
};

enum class ExchangeStatus {
    Open,
    Closed,
    Failed,
    Interrupted,
    Aborted,
};

QString exchangeStatusName(ExchangeStatus status);
ExchangeStatus parseExchangeStatus(const QString &status, bool *ok = nullptr);
bool isTerminalStatus(const QString &status);

/// Deterministic fallback summary:
/// `对方 · 状态 · 执行 N 项操作（path…）· 发送/接收 M 个文件（名字）`
QString fallbackSummary(const AwayExchange &exchange);

} // namespace AwayProtocol
