#include "core/AwayProtocol.h"

#include "core/NearbyCrypto.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>

#include <algorithm>
#include <cmath>

namespace AwayProtocol {

namespace {

bool readIntegerField(const QJsonObject &object, const char *key, qint64 minValue,
                      qint64 maxValue, qint64 *out, QString *error)
{
    const QJsonValue value = object.value(QLatin1String(key));
    if (!value.isDouble()) {
        if (error)
            *error = QStringLiteral("信封字段 %1 缺失或不是整数").arg(QLatin1String(key));
        return false;
    }
    const double raw = value.toDouble();
    if (!std::isfinite(raw) || std::floor(raw) != raw) {
        if (error)
            *error = QStringLiteral("信封字段 %1 不是整数").arg(QLatin1String(key));
        return false;
    }
    if (raw < double(minValue) || raw > double(maxValue)) {
        if (error)
            *error = QStringLiteral("信封字段 %1 超出范围").arg(QLatin1String(key));
        return false;
    }
    *out = qint64(raw);
    return true;
}

bool readBoolField(const QJsonObject &object, const char *key, bool *out, QString *error)
{
    const QJsonValue value = object.value(QLatin1String(key));
    if (!value.isBool()) {
        if (error)
            *error = QStringLiteral("信封字段 %1 缺失或不是布尔值").arg(QLatin1String(key));
        return false;
    }
    *out = value.toBool();
    return true;
}

QString friendlyList(const QStringList &items, int maxItems = 2)
{
    if (items.isEmpty())
        return {};
    QStringList shown;
    const int count = qMin(items.size(), maxItems);
    for (int i = 0; i < count; ++i)
        shown.push_back(items.at(i));
    QString text = shown.join(QStringLiteral("、"));
    if (items.size() > maxItems)
        text += QStringLiteral(" 等");
    return text;
}

} // namespace

QString messageKindName(MessageKind kind)
{
    switch (kind) {
    case MessageKind::Request: return QStringLiteral("request");
    case MessageKind::Progress: return QStringLiteral("progress");
    case MessageKind::Result: return QStringLiteral("result");
    case MessageKind::Error: return QStringLiteral("error");
    case MessageKind::Chat: return QStringLiteral("chat");
    case MessageKind::ChatDelta: return QStringLiteral("chatDelta");
    case MessageKind::Offer: return QStringLiteral("offer");
    case MessageKind::Accept: return QStringLiteral("accept");
    case MessageKind::Reject: return QStringLiteral("reject");
    case MessageKind::Resume: return QStringLiteral("resume");
    case MessageKind::ChunkAck: return QStringLiteral("chunkAck");
    case MessageKind::Done: return QStringLiteral("done");
    case MessageKind::Complete: return QStringLiteral("complete");
    case MessageKind::Cancel: return QStringLiteral("cancel");
    case MessageKind::Ack: return QStringLiteral("ack");
    case MessageKind::Unknown: break;
    }
    return QStringLiteral("unknown");
}

MessageKind parseMessageKind(const QString &name)
{
    if (name == QLatin1String("request"))
        return MessageKind::Request;
    if (name == QLatin1String("progress"))
        return MessageKind::Progress;
    if (name == QLatin1String("result"))
        return MessageKind::Result;
    if (name == QLatin1String("error"))
        return MessageKind::Error;
    if (name == QLatin1String("chat"))
        return MessageKind::Chat;
    if (name == QLatin1String("chatDelta"))
        return MessageKind::ChatDelta;
    if (name == QLatin1String("offer"))
        return MessageKind::Offer;
    if (name == QLatin1String("accept"))
        return MessageKind::Accept;
    if (name == QLatin1String("reject"))
        return MessageKind::Reject;
    if (name == QLatin1String("resume"))
        return MessageKind::Resume;
    if (name == QLatin1String("chunkAck"))
        return MessageKind::ChunkAck;
    if (name == QLatin1String("done"))
        return MessageKind::Done;
    if (name == QLatin1String("complete"))
        return MessageKind::Complete;
    if (name == QLatin1String("cancel"))
        return MessageKind::Cancel;
    if (name == QLatin1String("ack"))
        return MessageKind::Ack;
    return MessageKind::Unknown;
}

bool triggersTurn(MessageKind kind)
{
    return kind == MessageKind::Request;
}

bool isFinalKind(MessageKind kind)
{
    return kind == MessageKind::Result || kind == MessageKind::Error;
}

bool isFileControl(MessageKind kind)
{
    switch (kind) {
    case MessageKind::Offer:
    case MessageKind::Accept:
    case MessageKind::Reject:
    case MessageKind::Resume:
    case MessageKind::ChunkAck:
    case MessageKind::Done:
    case MessageKind::Complete:
    case MessageKind::Cancel:
        return true;
    default:
        return false;
    }
}

QString generateId()
{
    return QString::fromLatin1(NearbyCrypto::randomBytes(kIdLength / 2).toHex());
}

bool isValidId(const QString &id)
{
    if (id.size() != kIdLength)
        return false;
    for (const QChar ch : id) {
        const ushort u = ch.unicode();
        const bool hex = (u >= '0' && u <= '9') || (u >= 'a' && u <= 'f')
                         || (u >= 'A' && u <= 'F');
        if (!hex)
            return false;
    }
    return true;
}

QJsonObject envelopeToJson(const Envelope &envelope)
{
    QJsonObject object;
    object.insert(QStringLiteral("v"), envelope.v);
    object.insert(QStringLiteral("type"), envelope.type);
    object.insert(QStringLiteral("exchangeId"), envelope.exchangeId);
    object.insert(QStringLiteral("msgId"), envelope.msgId);
    object.insert(QStringLiteral("seq"), double(envelope.seq));
    object.insert(QStringLiteral("hop"), envelope.hop);
    object.insert(QStringLiteral("maxHops"), envelope.maxHops);
    object.insert(QStringLiteral("turnsLeft"), envelope.turnsLeft);
    object.insert(QStringLiteral("deadlineMs"), double(envelope.deadlineMs));
    object.insert(QStringLiteral("replyExpected"), envelope.replyExpected);
    object.insert(QStringLiteral("final"), envelope.final);
    object.insert(QStringLiteral("body"), envelope.body);
    return object;
}

bool validateEnvelope(const QJsonObject &object, Envelope *out, QString *error)
{
    Envelope env;
    qint64 value = 0;

    if (!readIntegerField(object, "v", kVersion, kVersion, &value, error))
        return false;
    env.v = int(value);

    const QJsonValue typeValue = object.value(QStringLiteral("type"));
    if (!typeValue.isString()) {
        if (error)
            *error = QStringLiteral("信封字段 type 缺失或不是字符串");
        return false;
    }
    env.type = typeValue.toString();
    const MessageKind kind = parseMessageKind(env.type);
    if (kind == MessageKind::Unknown) {
        if (error)
            *error = QStringLiteral("未知消息类型 %1").arg(env.type);
        return false;
    }

    const QJsonValue exchangeValue = object.value(QStringLiteral("exchangeId"));
    if (!exchangeValue.isString() || !isValidId(exchangeValue.toString())) {
        if (error)
            *error = QStringLiteral("信封字段 exchangeId 必须是 16 位十六进制");
        return false;
    }
    env.exchangeId = exchangeValue.toString();

    const QJsonValue msgValue = object.value(QStringLiteral("msgId"));
    if (!msgValue.isString() || !isValidId(msgValue.toString())) {
        if (error)
            *error = QStringLiteral("信封字段 msgId 必须是 16 位十六进制");
        return false;
    }
    env.msgId = msgValue.toString();

    if (!readIntegerField(object, "seq", 1, 1000000000, &value, error))
        return false;
    env.seq = value;

    if (!readIntegerField(object, "hop", 1, kMaxHops, &value, error))
        return false;
    env.hop = int(value);

    if (!readIntegerField(object, "maxHops", 1, kMaxHops, &value, error))
        return false;
    env.maxHops = int(value);

    if (!readIntegerField(object, "turnsLeft", 0, kMaxHops, &value, error))
        return false;
    env.turnsLeft = int(value);

    if (!readIntegerField(object, "deadlineMs", 1, 9000000000000000LL, &value, error))
        return false;
    env.deadlineMs = value;

    if (!readBoolField(object, "replyExpected", &env.replyExpected, error))
        return false;
    if (!readBoolField(object, "final", &env.final, error))
        return false;

    const QJsonValue bodyValue = object.value(QStringLiteral("body"));
    if (!bodyValue.isObject()) {
        if (error)
            *error = QStringLiteral("信封字段 body 必须是对象");
        return false;
    }
    env.body = bodyValue.toObject();

    // Semantic flag consistency and basic body validation.
    if (kind == MessageKind::Request) {
        if (!env.replyExpected || env.final || env.turnsLeft < 1) {
            if (error)
                *error = QStringLiteral("request 必须 replyExpected=true, final=false, turnsLeft>=1");
            return false;
        }
        const QJsonValue text = env.body.value(QStringLiteral("text"));
        if (!text.isString() || text.toString().trimmed().isEmpty()) {
            if (error)
                *error = QStringLiteral("request.body.text 必填且不能为空");
            return false;
        }
        if (env.body.contains(QStringLiteral("ops"))
            && !env.body.value(QStringLiteral("ops")).isArray()) {
            if (error)
                *error = QStringLiteral("request.body.ops 必须是数组");
            return false;
        }
    } else if (kind == MessageKind::Result || kind == MessageKind::Error) {
        if (env.replyExpected || !env.final) {
            if (error)
                *error = QStringLiteral("%1 必须 final=true, replyExpected=false").arg(env.type);
            return false;
        }
        if (kind == MessageKind::Error) {
            const QJsonValue code = env.body.value(QStringLiteral("code"));
            if (!code.isString() || code.toString().isEmpty()) {
                if (error)
                    *error = QStringLiteral("error.body.code 必填");
                return false;
            }
            if (env.body.contains(QStringLiteral("message"))
                && !env.body.value(QStringLiteral("message")).isString()) {
                if (error)
                    *error = QStringLiteral("error.body.message 必须是字符串");
                return false;
            }
            if (env.body.contains(QStringLiteral("retryable"))
                && !env.body.value(QStringLiteral("retryable")).isBool()) {
                if (error)
                    *error = QStringLiteral("error.body.retryable 必须是布尔值");
                return false;
            }
        } else {
            const QJsonValue ok = env.body.value(QStringLiteral("ok"));
            if (!ok.isBool()) {
                if (error)
                    *error = QStringLiteral("result.body.ok 必填且必须是布尔值");
                return false;
            }
        }
    } else if (kind == MessageKind::Chat) {
        if (env.replyExpected || env.final) {
            if (error)
                *error = QStringLiteral("chat 必须 replyExpected=false, final=false");
            return false;
        }
        const QJsonValue sessionId = env.body.value(QStringLiteral("sessionId"));
        if (!sessionId.isString() || !isValidId(sessionId.toString())) {
            if (error)
                *error = QStringLiteral("chat.body.sessionId 必须是 16 位十六进制");
            return false;
        }
        const QJsonValue via = env.body.value(QStringLiteral("via"));
        if (!via.isString()
            || (via.toString() != QLatin1String("human")
                && via.toString() != QLatin1String("courier"))) {
            if (error)
                *error = QStringLiteral("chat.body.via 必须是 human 或 courier");
            return false;
        }
        const QJsonValue text = env.body.value(QStringLiteral("text"));
        if (!text.isString() || text.toString().trimmed().isEmpty()) {
            if (error)
                *error = QStringLiteral("chat.body.text 必填且不能为空");
            return false;
        }
        if (env.body.contains(QStringLiteral("sessionCreatedAt"))
            && !env.body.value(QStringLiteral("sessionCreatedAt")).isString()) {
            if (error)
                *error = QStringLiteral("chat.body.sessionCreatedAt 必须是字符串");
            return false;
        }
        if (env.body.contains(QStringLiteral("reasoning"))
            && !env.body.value(QStringLiteral("reasoning")).isString()) {
            if (error)
                *error = QStringLiteral("chat.body.reasoning 必须是字符串");
            return false;
        }
        if (env.body.contains(QStringLiteral("actions"))
            && !env.body.value(QStringLiteral("actions")).isArray()) {
            if (error)
                *error = QStringLiteral("chat.body.actions 必须是数组");
            return false;
        }
    } else if (kind == MessageKind::ChatDelta) {
        if (env.replyExpected || env.final) {
            if (error)
                *error = QStringLiteral("chatDelta 必须 replyExpected=false, final=false");
            return false;
        }
        const QJsonValue sessionId = env.body.value(QStringLiteral("sessionId"));
        if (!sessionId.isString() || !isValidId(sessionId.toString())) {
            if (error)
                *error = QStringLiteral("chatDelta.body.sessionId 必须是 16 位十六进制");
            return false;
        }
        const QJsonValue messageId = env.body.value(QStringLiteral("messageId"));
        if (!messageId.isString() || !isValidId(messageId.toString())) {
            if (error)
                *error = QStringLiteral("chatDelta.body.messageId 必须是 16 位十六进制");
            return false;
        }
        if (env.body.contains(QStringLiteral("via"))) {
            const QJsonValue via = env.body.value(QStringLiteral("via"));
            if (!via.isString()
                || (via.toString() != QLatin1String("human")
                    && via.toString() != QLatin1String("courier"))) {
                if (error)
                    *error = QStringLiteral("chatDelta.body.via 必须是 human 或 courier");
                return false;
            }
        }
        if (env.body.contains(QStringLiteral("textDelta"))
            && !env.body.value(QStringLiteral("textDelta")).isString()) {
            if (error)
                *error = QStringLiteral("chatDelta.body.textDelta 必须是字符串");
            return false;
        }
        if (env.body.contains(QStringLiteral("reasoningDelta"))
            && !env.body.value(QStringLiteral("reasoningDelta")).isString()) {
            if (error)
                *error = QStringLiteral("chatDelta.body.reasoningDelta 必须是字符串");
            return false;
        }
        if (env.body.contains(QStringLiteral("textReset"))
            && !env.body.value(QStringLiteral("textReset")).isBool()) {
            if (error)
                *error = QStringLiteral("chatDelta.body.textReset 必须是布尔值");
            return false;
        }
        if (env.body.contains(QStringLiteral("reasoningReset"))
            && !env.body.value(QStringLiteral("reasoningReset")).isBool()) {
            if (error)
                *error = QStringLiteral("chatDelta.body.reasoningReset 必须是布尔值");
            return false;
        }
        if (env.body.contains(QStringLiteral("sessionCreatedAt"))
            && !env.body.value(QStringLiteral("sessionCreatedAt")).isString()) {
            if (error)
                *error = QStringLiteral("chatDelta.body.sessionCreatedAt 必须是字符串");
            return false;
        }
        if (env.body.contains(QStringLiteral("actions"))
            && !env.body.value(QStringLiteral("actions")).isArray()) {
            if (error)
                *error = QStringLiteral("chatDelta.body.actions 必须是数组");
            return false;
        }
    } else if (env.final) {
        if (error)
            *error = QStringLiteral("%1 不能标记为 final").arg(env.type);
        return false;
    }

    if (out)
        *out = env;
    return true;
}

bool decodeEnvelope(const QByteArray &json, Envelope *out, QString *error)
{
    if (json.isEmpty() || json.size() > kMaxEnvelopeBytes) {
        if (error)
            *error = QStringLiteral("信封大小非法（上限 64 KiB）");
        return false;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("信封不是合法 JSON 对象");
        return false;
    }
    return validateEnvelope(doc.object(), out, error);
}

QByteArray encodeEnvelope(const Envelope &envelope)
{
    const QByteArray bytes = QJsonDocument(envelopeToJson(envelope)).toJson(QJsonDocument::Compact);
    if (bytes.size() > kMaxEnvelopeBytes)
        return {};
    return bytes;
}

Envelope makeMessage(MessageKind kind, const QString &exchangeId, qint64 seq, int hop,
                     const QJsonObject &body, qint64 deadlineMs, const QString &msgId)
{
    Envelope env;
    env.v = kVersion;
    env.type = messageKindName(kind);
    env.exchangeId = exchangeId;
    env.msgId = msgId.isEmpty() ? generateId() : msgId;
    env.seq = seq;
    env.hop = hop;
    env.maxHops = kMaxHops;
    env.deadlineMs = deadlineMs > 0
                         ? deadlineMs
                         : QDateTime::currentMSecsSinceEpoch() + kExchangeWallClockMs;
    env.body = body;
    if (kind == MessageKind::Request) {
        env.replyExpected = true;
        env.final = false;
        env.turnsLeft = 1;
    } else if (isFinalKind(kind)) {
        env.replyExpected = false;
        env.final = true;
        env.turnsLeft = 0;
    } else {
        env.replyExpected = false;
        env.final = false;
        env.turnsLeft = 0;
    }
    return env;
}

QJsonObject errorBody(const QString &code, const QString &message, bool retryable)
{
    QJsonObject body;
    body.insert(QStringLiteral("code"), code);
    body.insert(QStringLiteral("message"), message);
    body.insert(QStringLiteral("retryable"), retryable);
    return body;
}

ExchangeGuard::ExchangeGuard(const QString &exchangeId, qint64 startedAtMs,
                             const BudgetConfig &config)
    : m_exchangeId(exchangeId)
    , m_startedAtMs(startedAtMs)
    , m_config(config)
{
}

Admission ExchangeGuard::reject(AdmissionAction action, const QString &code,
                                const QString &reason, bool replyError)
{
    Admission result;
    result.action = action;
    result.errorCode = code;
    result.reason = reason;
    result.shouldReplyError = replyError;
    if (action == AdmissionAction::BudgetExhausted
        || action == AdmissionAction::ProtocolViolation
        || action == AdmissionAction::DropExpired) {
        m_closed = true;
        result.shouldClose = true;
    }
    return result;
}

Admission ExchangeGuard::admit(const Envelope &envelope, qint64 nowMs)
{
    if (m_closed) {
        Admission result;
        result.action = AdmissionAction::DropClosed;
        result.reason = QStringLiteral("exchange 已关闭，丢弃迟到消息");
        return result;
    }

    const MessageKind kind = envelope.kind();
    if (kind == MessageKind::Unknown) {
        return reject(AdmissionAction::ProtocolViolation, QStringLiteral("protocol_violation"),
                      QStringLiteral("未知消息类型"), true);
    }
    if (envelope.exchangeId != m_exchangeId) {
        return reject(AdmissionAction::ProtocolViolation, QStringLiteral("protocol_violation"),
                      QStringLiteral("exchangeId 不匹配"), true);
    }
    if (m_seenMsgIds.contains(envelope.msgId)) {
        Admission result;
        result.action = AdmissionAction::DropDuplicate;
        result.reason = QStringLiteral("重复 msgId，已去重丢弃");
        return result;
    }
    if (envelope.hop > envelope.maxHops || envelope.hop > m_config.maxHops) {
        Admission result;
        result.action = AdmissionAction::DropTooManyHops;
        result.reason = QStringLiteral("hop 超过 maxHops，丢弃");
        return result;
    }
    if (nowMs > m_startedAtMs + m_config.wallClockMs
        || (envelope.deadlineMs > 0 && nowMs > envelope.deadlineMs)) {
        return reject(AdmissionAction::DropExpired, QStringLiteral("expired"),
                      QStringLiteral("消息已过 deadline，关闭 exchange"), false);
    }
    // The 64-message control budget covers agent-loop messages; file-transfer
    // control messages (offer/accept/resume/chunkAck/done/complete) are bounded
    // separately by the offer cap and by the transport, because a >=1 GiB
    // transfer legitimately produces hundreds of chunkAck messages.
    const bool countsAsAgentControl = kind == MessageKind::Request || kind == MessageKind::Progress
                                      || kind == MessageKind::Result || kind == MessageKind::Error
                                      || kind == MessageKind::Ack;
    if (countsAsAgentControl && m_controlCount + 1 > m_config.maxControlMessages) {
        return reject(AdmissionAction::BudgetExhausted, QStringLiteral("budget_exhausted"),
                      QStringLiteral("控制消息数超过上限"), true);
    }
    if (isFinalKind(kind) && m_finalCount + 1 > m_config.maxFinals) {
        Admission result;
        result.action = AdmissionAction::DropClosed;
        result.reason = QStringLiteral("终局消息超过上限，丢弃");
        return result;
    }
    if (isFinalKind(kind) && m_requestCount == 0) {
        return reject(AdmissionAction::ProtocolViolation, QStringLiteral("protocol_violation"),
                      QStringLiteral("未收到 request 就出现终局消息"), true);
    }
    if (kind == MessageKind::Request && m_requestCount + 1 > m_config.maxRequests) {
        return reject(AdmissionAction::BudgetExhausted, QStringLiteral("budget_exhausted"),
                      QStringLiteral("单 exchange 只允许一个 request"), true);
    }
    if (kind == MessageKind::Progress
        && m_progressCount + 1 > m_config.maxProgressMessages) {
        return reject(AdmissionAction::BudgetExhausted, QStringLiteral("budget_exhausted"),
                      QStringLiteral("progress 消息数超过上限"), true);
    }
    if (kind == MessageKind::Offer
        && m_offerCount + 1 > m_config.maxFileOffers) {
        return reject(AdmissionAction::BudgetExhausted, QStringLiteral("budget_exhausted"),
                      QStringLiteral("文件 offer 数超过上限"), true);
    }

    // Accept.
    m_seenMsgIds.insert(envelope.msgId);
    if (countsAsAgentControl)
        ++m_controlCount;
    if (kind == MessageKind::Request)
        ++m_requestCount;
    else if (kind == MessageKind::Progress)
        ++m_progressCount;
    else if (kind == MessageKind::Offer)
        ++m_offerCount;
    if (isFinalKind(kind)) {
        ++m_finalCount;
        m_closed = true;
    }

    Admission result;
    result.action = AdmissionAction::Accept;
    result.accepted = true;
    result.triggersTurn = triggersTurn(kind);
    result.isFinal = isFinalKind(kind);
    result.shouldClose = isFinalKind(kind);
    return result;
}

bool ExchangeGuard::checkWallClock(qint64 nowMs, QString *reason)
{
    if (m_closed)
        return false;
    if (nowMs > m_startedAtMs + m_config.wallClockMs) {
        m_closed = true;
        if (reason)
            *reason = QStringLiteral("exchange 超过墙钟上限");
        return true;
    }
    return false;
}

void ExchangeGuard::close(const QString &reason)
{
    Q_UNUSED(reason);
    m_closed = true;
}

PeerRateLimiter::PeerRateLimiter(int maxExchangesPerMinute, int maxControlPerMinute,
                                 int maxConcurrentPerPeer, qint64 windowMs)
    : m_maxExchangesPerMinute(qMax(1, maxExchangesPerMinute))
    , m_maxControlPerMinute(qMax(1, maxControlPerMinute))
    , m_maxConcurrentPerPeer(qMax(1, maxConcurrentPerPeer))
    , m_windowMs(qMax<qint64>(1, windowMs))
{
}

void PeerRateLimiter::prune(QVector<qint64> &stamps, qint64 nowMs, qint64 windowMs)
{
    const qint64 cutoff = nowMs - windowMs;
    int removeCount = 0;
    while (removeCount < stamps.size() && stamps.at(removeCount) <= cutoff)
        ++removeCount;
    if (removeCount > 0)
        stamps.remove(0, removeCount);
}

bool PeerRateLimiter::tryOpenExchange(const QString &peerId, qint64 nowMs, QString *reason)
{
    QVector<qint64> &exchanges = m_exchangeStarts[peerId];
    QVector<qint64> &controls = m_controlStarts[peerId];
    prune(exchanges, nowMs, m_windowMs);
    prune(controls, nowMs, m_windowMs);

    const int active = m_active.value(peerId, 0);
    if (active >= m_maxConcurrentPerPeer) {
        if (reason)
            *reason = QStringLiteral("该对端已有进行中的 exchange");
        return false;
    }
    if (exchanges.size() >= m_maxExchangesPerMinute) {
        if (reason)
            *reason = QStringLiteral("该对端每分钟新 exchange 数超过上限");
        return false;
    }
    if (controls.size() >= m_maxControlPerMinute) {
        if (reason)
            *reason = QStringLiteral("该对端每分钟控制消息数超过上限");
        return false;
    }
    exchanges.push_back(nowMs);
    controls.push_back(nowMs);
    m_active.insert(peerId, active + 1);
    return true;
}

bool PeerRateLimiter::allowControl(const QString &peerId, qint64 nowMs, QString *reason)
{
    QVector<qint64> &controls = m_controlStarts[peerId];
    prune(controls, nowMs, m_windowMs);
    if (controls.size() >= m_maxControlPerMinute) {
        if (reason)
            *reason = QStringLiteral("该对端每分钟控制消息数超过上限");
        return false;
    }
    controls.push_back(nowMs);
    return true;
}

bool PeerRateLimiter::closeExchange(const QString &peerId)
{
    const int active = m_active.value(peerId, 0);
    if (active <= 0)
        return false;
    if (active == 1)
        m_active.remove(peerId);
    else
        m_active.insert(peerId, active - 1);
    return true;
}

bool PeerRateLimiter::hasActiveExchange(const QString &peerId) const
{
    return m_active.value(peerId, 0) > 0;
}

int PeerRateLimiter::activeExchanges(const QString &peerId) const
{
    return m_active.value(peerId, 0);
}

int PeerRateLimiter::exchangeCountInWindow(const QString &peerId, qint64 nowMs)
{
    auto it = m_exchangeStarts.find(peerId);
    if (it == m_exchangeStarts.end())
        return 0;
    prune(it.value(), nowMs, m_windowMs);
    return it.value().size();
}

int PeerRateLimiter::controlCountInWindow(const QString &peerId, qint64 nowMs)
{
    auto it = m_controlStarts.find(peerId);
    if (it == m_controlStarts.end())
        return 0;
    prune(it.value(), nowMs, m_windowMs);
    return it.value().size();
}

QString exchangeStatusName(ExchangeStatus status)
{
    switch (status) {
    case ExchangeStatus::Open: return QStringLiteral("open");
    case ExchangeStatus::Closed: return QStringLiteral("closed");
    case ExchangeStatus::Failed: return QStringLiteral("failed");
    case ExchangeStatus::Interrupted: return QStringLiteral("interrupted");
    case ExchangeStatus::Aborted: return QStringLiteral("aborted");
    }
    return QStringLiteral("failed");
}

ExchangeStatus parseExchangeStatus(const QString &status, bool *ok)
{
    if (status == QLatin1String("open")) {
        if (ok)
            *ok = true;
        return ExchangeStatus::Open;
    }
    if (status == QLatin1String("closed")) {
        if (ok)
            *ok = true;
        return ExchangeStatus::Closed;
    }
    if (status == QLatin1String("failed")) {
        if (ok)
            *ok = true;
        return ExchangeStatus::Failed;
    }
    if (status == QLatin1String("interrupted")) {
        if (ok)
            *ok = true;
        return ExchangeStatus::Interrupted;
    }
    if (status == QLatin1String("aborted")) {
        if (ok)
            *ok = true;
        return ExchangeStatus::Aborted;
    }
    if (ok)
        *ok = false;
    return ExchangeStatus::Failed;
}

bool isTerminalStatus(const QString &status)
{
    return status == QLatin1String("closed") || status == QLatin1String("failed")
           || status == QLatin1String("interrupted") || status == QLatin1String("aborted");
}

QString fallbackSummary(const AwayExchange &exchange)
{
    const QString peer = !exchange.peerName.isEmpty()
                             ? exchange.peerName
                             : (!exchange.peerDeviceId.isEmpty() ? exchange.peerDeviceId
                                                                 : QStringLiteral("对方"));
    const QString status = exchange.status.isEmpty() ? QStringLiteral("closed") : exchange.status;

    QStringList actionPaths;
    for (const AwayAction &action : exchange.actions) {
        if (!action.path.isEmpty() && !actionPaths.contains(action.path))
            actionPaths.push_back(action.path);
    }
    QString actionPart = QStringLiteral("执行 %1 项操作").arg(exchange.actions.size());
    if (!actionPaths.isEmpty())
        actionPart += QStringLiteral("（%1）").arg(friendlyList(actionPaths));

    QStringList transferNames;
    for (const AwayTransfer &transfer : exchange.transfers) {
        if (!transfer.name.isEmpty() && !transferNames.contains(transfer.name))
            transferNames.push_back(transfer.name);
    }
    QString transferPart = QStringLiteral("发送/接收 %1 个文件").arg(exchange.transfers.size());
    if (!transferNames.isEmpty())
        transferPart += QStringLiteral("（%1）").arg(friendlyList(transferNames));

    QString summary = QStringLiteral("%1 · %2 · %3 · %4")
                          .arg(peer, status, actionPart, transferPart);
    if (summary.size() > 120)
        summary = summary.left(119) + QChar(0x2026);
    return summary;
}

} // namespace AwayProtocol
