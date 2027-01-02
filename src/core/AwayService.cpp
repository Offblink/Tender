#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winrt/base.h>

#include "core/AwayService.h"
#include "core/MarkdownRenderer.h"

#include "core/AwayAgent.h"
#include "core/AwayDiscovery.h"
#include "core/AwaySession.h"
#include "core/AwayTools.h"
#include "core/HotspotController.h"
#include "core/NearbyCrypto.h"
#include "core/NearbyDiscovery.h"
#include "core/NearbyProtocol.h"
#include "core/IntendProtocol.h"
#include "core/IntendStore.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QNetworkProxy>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>

#include <algorithm>
#include <chrono>
#include <memory>
#include <mutex>

namespace {

void awayShutdownTrace(const QString &line)
{
    const QByteArray path = qgetenv("TENDER_SHUTDOWN_TRACE").trimmed();
    if (path.isEmpty())
        return;
    QFile f(QString::fromLocal8Bit(path));
    if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        f.write((QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"))
                 + QStringLiteral(" [away] ") + line + QLatin1Char('\n'))
                    .toUtf8());
}

struct ApartmentScope {
    ApartmentScope()
    {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (...) {
        }
    }
};

/// Keeps the system awake while Away is listening or a request is in flight.
/// ES_CONTINUOUS is per-thread; the destructor (and OS thread exit) clears it.
struct ExecutionStateGuard {
    bool held = false;
    ExecutionStateGuard()
    {
        if (SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED) != 0)
            held = true;
    }
    ~ExecutionStateGuard()
    {
        if (held)
            SetThreadExecutionState(ES_CONTINUOUS);
    }
    ExecutionStateGuard(const ExecutionStateGuard &) = delete;
    ExecutionStateGuard &operator=(const ExecutionStateGuard &) = delete;
};

struct ScopeExit {
    std::function<void()> fn;
    ~ScopeExit()
    {
        if (fn)
            fn();
    }
};

QVariantMap actionToVariantMap(const AwayProtocol::AwayAction &action)
{
    QVariantMap map;
    map.insert(QStringLiteral("op"), action.op);
    map.insert(QStringLiteral("path"), action.path);
    map.insert(QStringLiteral("backupPath"), action.backupPath);
    map.insert(QStringLiteral("ok"), action.ok);
    map.insert(QStringLiteral("error"), action.error);
    map.insert(QStringLiteral("callId"), action.extra.value(QStringLiteral("callId")).toString());
    map.insert(QStringLiteral("arguments"),
               action.extra.value(QStringLiteral("arguments")).toString());
    map.insert(QStringLiteral("result"), action.extra.value(QStringLiteral("result")).toString());
    map.insert(QStringLiteral("argsText"),
               action.extra.value(QStringLiteral("argsText")).toString());
    map.insert(QStringLiteral("resultText"),
               action.extra.value(QStringLiteral("resultText")).toString());
    map.insert(QStringLiteral("elapsedMs"),
               action.extra.value(QStringLiteral("elapsedMs")).toDouble());
    return map;
}

QString isoNowUtc()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

/// Serializes read-modify-write of away.json across GUI, listener, courier
/// and outbox threads (sessions + legacy exchanges live in the same file).
QMutex &awayFileMutex()
{
    static QMutex mutex;
    return mutex;
}

int chatUnreadCount(const AwayStore &store)
{
    int count = 0;
    for (const AwayChatSession &session : store.sessions()) {
        for (const AwayChatMessage &message : session.messages) {
            if (message.unread)
                ++count;
        }
    }
    return count;
}

const AwayChatMessage *findMessage(const AwayChatSession &session, const QString &id)
{
    for (const AwayChatMessage &message : session.messages) {
        if (message.id == id)
            return &message;
    }
    return nullptr;
}

AwayChatMessage *findMutableMessage(AwayChatSession *session, const QString &id)
{
    if (!session)
        return nullptr;
    for (AwayChatMessage &message : session->messages) {
        if (message.id == id)
            return &message;
    }
    return nullptr;
}

/// Scans for `Tender-*` networks until one is found or the deadline passes.
QVector<NearbyWifiNetwork> scanAwayHotspotNetworks(qint64 deadlineMs,
                                                   const std::atomic<bool> *cancel,
                                                   const QStringList &exclude)
{
    QVector<NearbyWifiNetwork> out;
    do {
        if (cancel && cancel->load())
            break;
        const QVector<NearbyWifiNetwork> networks = NearbyDiscovery::scanTenderNetworks(1800);
        for (const NearbyWifiNetwork &network : networks) {
            if (exclude.contains(network.ssid))
                continue;
            if (NearbyProtocol::tokenFromSsid(network.ssid).isEmpty())
                continue;
            out.push_back(network);
        }
        if (!out.isEmpty())
            break;
        if (QDateTime::currentMSecsSinceEpoch() >= deadlineMs)
            break;
        QThread::msleep(200);
    } while (true);
    std::sort(out.begin(), out.end(),
              [](const NearbyWifiNetwork &a, const NearbyWifiNetwork &b) {
                  return a.signal > b.signal;
              });
    return out;
}

QString resolveAwayReceiveDir()
{
    const QString configuredRecv =
        QSettings(Settings::configFile(), QSettings::IniFormat)
            .value(QStringLiteral("away.receiveDir"))
            .toString()
            .trimmed();
    const QString recvDir =
        configuredRecv.isEmpty() ? AwayService::defaultReceiveDir() : configuredRecv;
    QDir().mkpath(recvDir);
    return recvDir;
}

/// Reaches a trusted peer: LAN UDP discovery first, then Tender-* hotspot
/// fallback. `attempt(host, port, err)` does the actual handshake/send; the
/// first successful attempt wins. A failed LAN attempt does not fall through
/// to the hotspot scan (matches the original delivery behaviour).
bool withPeerTransport(NearbyStore &nearby, const QString &peerDeviceId,
                       const std::atomic<bool> *cancel, QString *error,
                       const std::function<bool(const QString &, quint16, QString *)> &attempt)
{
    bool trusted = false;
    for (const NearbyPeer &peer : nearby.trustedPeers()) {
        if (peer.deviceId == peerDeviceId) {
            trusted = true;
            break;
        }
    }
    if (!trusted) {
        if (error)
            *error = QStringLiteral("目标设备不在信任列表中");
        return false;
    }

    const QVector<AwayDiscoveredPeer> peers = AwayDiscovery::findPeers(
        nearby.deviceId(), 1500, 2, cancel, AwayProtocol::kUdpPort, true);
    for (const AwayDiscoveredPeer &candidate : peers) {
        if (candidate.deviceId != peerDeviceId)
            continue;
        QString attemptError;
        if (attempt(candidate.host, candidate.tcpPort, &attemptError))
            return true;
        if (error)
            *error = attemptError;
        return false;
    }

    QString lastError;
    const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + 8000;
    const NearbyWifiSaved savedWifi = NearbyDiscovery::captureCurrentWifi();
    bool wifiSwitched = false;
    ScopeExit wifiGuard{[&]() {
        if (wifiSwitched && savedWifi.valid) {
            QString restoreError;
            NearbyDiscovery::reconnectSavedWifi(savedWifi, 6000, &restoreError);
        }
    }};
    QStringList tried;
    while (!(cancel && cancel->load()) && QDateTime::currentMSecsSinceEpoch() < deadline) {
        const QVector<NearbyWifiNetwork> networks =
            scanAwayHotspotNetworks(deadline, cancel, tried);
        if (networks.isEmpty())
            break;
        const NearbyWifiNetwork chosen = networks.first();
        tried.push_back(chosen.ssid);
        const QString token = NearbyProtocol::tokenFromSsid(chosen.ssid);
        if (token.isEmpty())
            continue;
        const QString passphrase = NearbyProtocol::deriveHotspotPassphrase(token);
        const qint64 remaining =
            qMax<qint64>(3000, deadline - QDateTime::currentMSecsSinceEpoch());
        const NearbyJoinResult join =
            NearbyDiscovery::joinWifi(chosen.ssid, passphrase, int(qMin<qint64>(remaining, 15000)));
        if (!join.ok) {
            lastError = join.error;
            continue;
        }
        wifiSwitched = true;
        const QString host =
            join.gateway.isEmpty() ? QStringLiteral("192.168.137.1") : join.gateway;
        QString attemptError;
        if (attempt(host, AwayProtocol::kTcpPort, &attemptError))
            return true;
        lastError = attemptError;
        break;
    }
    if (error) {
        *error = lastError.isEmpty()
                     ? QStringLiteral("未在局域网或 Tender 热点发现目标设备（对方可能未在线）")
                     : lastError;
    }
    return false;
}

/// Delivers one chat message (optionally with attached files) to a trusted
/// peer: LAN UDP discovery first, then Tender-* hotspot fallback. Blocking;
/// run from the chat worker thread. Returns true once the peer ACKed.
bool deliverChatPacket(const QString &configDir, const QString &peerDeviceId,
                       const QString &sessionId, const QString &sessionCreatedAt,
                       const QString &messageId, const QString &via, const QString &text,
                       const QString &reasoning,
                       const QVector<AwayProtocol::AwayAction> &actions,
                       const QStringList &attachFiles, const std::atomic<bool> *cancel,
                       QVector<AwayProtocol::AwayTransfer> *transfersOut, QString *error)
{
    NearbyStore nearby(configDir);
    QString warning;
    nearby.load(&warning);
    const QString recvDir = resolveAwayReceiveDir();

    AwayChatPacket packet;
    packet.sessionId = sessionId;
    packet.messageId = messageId;
    packet.sessionCreatedAt = sessionCreatedAt;
    packet.via = via;
    packet.text = text;
    packet.reasoning = reasoning;
    packet.actions = actions;

    QVector<AwayProtocol::AwayTransfer> transfers;
    const bool ok = withPeerTransport(
        nearby, peerDeviceId, cancel, error,
        [&](const QString &host, quint16 port, QString *attemptError) -> bool {
            QTcpSocket socket;
            socket.setProxy(QNetworkProxy::NoProxy);
            socket.connectToHost(host, port);
            if (!socket.waitForConnected(8000)) {
                const QString message =
                    QStringLiteral("连接对端失败：%1").arg(socket.errorString());
                if (attemptError)
                    *attemptError = message;
                return false;
            }
            AwaySessionOptions options;
            options.receiveDir = recvDir;
            options.autoAcceptFiles = true;
            options.connectTimeoutMs = 8000;
            options.idleTimeoutMs = 30000;
            options.cancel = const_cast<std::atomic<bool> *>(cancel);
            options.expectedPeerDeviceId = peerDeviceId;
            AwaySession session(nearby, options);
            QString err;
            AwayChatPacket sent;
            const bool sentOk = session.runChatSend(&socket, packet, attachFiles, &sent, &err);
            if (!sentOk) {
                if (attemptError)
                    *attemptError = err.isEmpty() ? QStringLiteral("发送失败") : err;
                return false;
            }
            transfers = sent.transfers;
            return true;
        });
    if (ok && transfersOut)
        *transfersOut = transfers;
    return ok;
}

/// Shared state between the courier worker (producing snapshots) and the
/// streaming thread (pushing `chatDelta` frames to the peer).
struct ChatStreamShared {
    std::mutex mutex;
    std::condition_variable cv;
    AwayChatPacket latest;
    quint64 version = 0;
    bool finished = false;
    AwayChatPacket finalPacket;
    QStringList attachFiles;
};

struct ChatStreamResult {
    bool delivered = false;
    bool unsupported = false;
    QString error;
    QVector<AwayProtocol::AwayTransfer> transfers;
};

/// Streams one courier reply over a single long-lived chat connection:
/// `chatDelta` snapshots as they are produced, then the final `chat` envelope
/// with the peer's ACK. Blocking; runs on its own thread so the courier worker
/// keeps generating. Any failure leaves final delivery to the caller's
/// reliable deliverOutgoingMessage fallback.
ChatStreamResult deliverChatStream(const QString &configDir, const QString &peerDeviceId,
                                   const std::shared_ptr<ChatStreamShared> &state,
                                   const std::atomic<bool> *cancel)
{
    ChatStreamResult result;
    NearbyStore nearby(configDir);
    QString warning;
    nearby.load(&warning);
    const QString recvDir = resolveAwayReceiveDir();
    const bool ok = withPeerTransport(
        nearby, peerDeviceId, cancel, &result.error,
        [&](const QString &host, quint16 port, QString *attemptError) -> bool {
            QTcpSocket socket;
            socket.setProxy(QNetworkProxy::NoProxy);
            socket.connectToHost(host, port);
            if (!socket.waitForConnected(8000)) {
                const QString message =
                    QStringLiteral("连接对端失败：%1").arg(socket.errorString());
                if (attemptError)
                    *attemptError = message;
                result.error = message;
                return false;
            }
            AwaySessionOptions options;
            options.receiveDir = recvDir;
            options.autoAcceptFiles = true;
            options.connectTimeoutMs = 8000;
            options.idleTimeoutMs = 30000;
            options.cancel = const_cast<std::atomic<bool> *>(cancel);
            options.expectedPeerDeviceId = peerDeviceId;
            AwaySession session(nearby, options);
            quint64 seenVersion = 0;
            bool firstPull = true;
            const AwayChatStreamPuller puller =
                [state, &seenVersion, &firstPull](int waitMs, AwayChatPacket *out,
                                                  QStringList *attachFilesOut) -> AwayChatStreamPull {
                std::unique_lock<std::mutex> lock(state->mutex);
                if (firstPull) {
                    firstPull = false;
                    if (!state->finished && state->version == seenVersion) {
                        // Open the stream with an empty snapshot so the peer
                        // shows "generating…" before the first token arrives.
                        if (out)
                            *out = state->latest;
                        return AwayChatStreamPull::Delta;
                    }
                }
                state->cv.wait_for(lock, std::chrono::milliseconds(waitMs), [&]() {
                    return state->finished || state->version != seenVersion;
                });
                if (state->version != seenVersion) {
                    seenVersion = state->version;
                    if (out)
                        *out = state->latest;
                    return AwayChatStreamPull::Delta;
                }
                if (state->finished) {
                    if (out)
                        *out = state->finalPacket;
                    if (attachFilesOut)
                        *attachFilesOut = state->attachFiles;
                    return AwayChatStreamPull::Done;
                }
                return AwayChatStreamPull::Timeout;
            };
            AwayChatPacket sent;
            QString err;
            const bool delivered = session.runChatStreamSend(&socket, puller, &sent, &err);
            if (!delivered) {
                result.error = err.isEmpty() ? QStringLiteral("流式发送失败") : err;
                if (attemptError)
                    *attemptError = result.error;
                if (session.lastErrorCode() == QLatin1String("peer_no_stream"))
                    result.unsupported = true;
                return false;
            }
            result.delivered = true;
            result.transfers = sent.transfers;
            return true;
        });
    if (!ok && result.error.isEmpty())
        result.error = QStringLiteral("流式发送失败");
    return result;
}

bool writeJsonOut(const QString &path, const QJsonObject &object, QString *error)
{
    if (path.isEmpty())
        return true;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = QStringLiteral("无法写入 %1").arg(path);
        return false;
    }
    const QByteArray bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    const bool ok = file.write(bytes) == bytes.size();
    file.close();
    if (!ok && error)
        *error = QStringLiteral("写入 %1 失败").arg(path);
    return ok;
}

QJsonObject actionJson(const AwayProtocol::AwayAction &action)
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

QJsonObject transferJson(const AwayProtocol::AwayTransfer &transfer)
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

QJsonObject fileResultJson(const AwayFileTransferResult &result)
{
    QJsonObject object;
    object.insert(QStringLiteral("fileId"), double(result.fileId));
    object.insert(QStringLiteral("name"), result.name);
    object.insert(QStringLiteral("size"), double(result.size));
    object.insert(QStringLiteral("bytesOnWire"), double(result.bytesOnWire));
    object.insert(QStringLiteral("resumedFrom"), double(result.resumedFrom));
    object.insert(QStringLiteral("sha256"), result.sha256);
    object.insert(QStringLiteral("path"), result.path);
    object.insert(QStringLiteral("ok"), result.ok);
    object.insert(QStringLiteral("outgoing"), result.outgoing);
    if (!result.error.isEmpty())
        object.insert(QStringLiteral("error"), result.error);
    return object;
}

QJsonObject outcomeToJson(const AwayRequestOutcome &outcome)
{
    QJsonObject object;
    object.insert(QStringLiteral("ok"), outcome.ok);
    object.insert(QStringLiteral("error"), outcome.error);
    object.insert(QStringLiteral("code"), outcome.errorCode);
    object.insert(QStringLiteral("exchangeId"), outcome.exchangeId);
    object.insert(QStringLiteral("peerDeviceId"), outcome.peerDeviceId);
    object.insert(QStringLiteral("peerName"), outcome.peerName);
    object.insert(QStringLiteral("requestText"), outcome.requestText);
    object.insert(QStringLiteral("reply"), outcome.replyText);
    object.insert(QStringLiteral("needInput"), outcome.needInput);
    if (outcome.needInput)
        object.insert(QStringLiteral("needInputText"), outcome.needInputText);
    QJsonArray progress;
    for (const QString &line : outcome.progressTexts)
        progress.append(line);
    object.insert(QStringLiteral("progress"), progress);
    QJsonArray actions;
    for (const AwayProtocol::AwayAction &action : outcome.actions)
        actions.append(actionJson(action));
    object.insert(QStringLiteral("actions"), actions);
    QJsonArray transfers;
    for (const AwayProtocol::AwayTransfer &transfer : outcome.transfers)
        transfers.append(transferJson(transfer));
    object.insert(QStringLiteral("transfers"), transfers);
    QJsonArray files;
    for (const AwayFileTransferResult &file : outcome.fileResults)
        files.append(fileResultJson(file));
    object.insert(QStringLiteral("files"), files);
    object.insert(QStringLiteral("summary"), outcome.summary);
    object.insert(QStringLiteral("elapsedMs"), double(outcome.elapsedMs));
    return object;
}

AwayExchange makeExchangeRecord(const AwayRequestOutcome &outcome, const QString &role,
                                const AwayAgentConfig &summaryConfig = AwayAgentConfig())
{
    AwayExchange exchange;
    exchange.id = outcome.exchangeId.isEmpty() ? AwayProtocol::generateId() : outcome.exchangeId;
    exchange.peerDeviceId = outcome.peerDeviceId;
    exchange.peerName = outcome.peerName;
    exchange.role = role;
    const QDateTime closed = QDateTime::currentDateTimeUtc();
    const QDateTime created = closed.addMSecs(-qMax<qint64>(0, outcome.elapsedMs));
    exchange.createdAt = created.toString(Qt::ISODate);
    exchange.closedAt = closed.toString(Qt::ISODate);
    exchange.status = outcome.ok
                          ? QStringLiteral("closed")
                          : (outcome.errorCode == QLatin1String("cancelled")
                                 ? QStringLiteral("aborted")
                                 : QStringLiteral("failed"));
    exchange.requestText = outcome.requestText;
    exchange.replyText = outcome.replyText;
    exchange.actions = outcome.actions;
    exchange.transfers = outcome.transfers;
    exchange.summary = outcome.summary;

    AwayProtocol::AwayMessage requestMessage;
    requestMessage.msgId = AwayProtocol::generateId();
    requestMessage.type = QStringLiteral("request");
    requestMessage.at = exchange.createdAt;
    requestMessage.text = outcome.requestText;
    requestMessage.final = false;
    exchange.messages.push_back(requestMessage);
    for (const QString &text : outcome.progressTexts) {
        AwayProtocol::AwayMessage progress;
        progress.msgId = AwayProtocol::generateId();
        progress.type = QStringLiteral("progress");
        progress.at = exchange.closedAt;
        progress.text = text;
        progress.final = false;
        exchange.messages.push_back(progress);
    }
    AwayProtocol::AwayMessage finalMessage;
    finalMessage.msgId = AwayProtocol::generateId();
    finalMessage.type = outcome.errorCode.isEmpty() ? QStringLiteral("result") : QStringLiteral("error");
    finalMessage.at = exchange.closedAt;
    finalMessage.text = outcome.ok ? outcome.replyText
                                   : (outcome.error.isEmpty() ? outcome.replyText : outcome.error);
    finalMessage.final = true;
    exchange.messages.push_back(finalMessage);
    exchange.summary = AwayAgent::summarize(exchange, summaryConfig, nullptr);
    return exchange;
}

bool saveExchangeRecord(AwayStore &store, const AwayExchange &exchange)
{
    if (exchange.id.isEmpty())
        return false;
    QMutexLocker lock(&awayFileMutex());
    QString warning;
    store.load(&warning);
    if (!store.upsertExchange(exchange))
        return false;
    return store.save();
}

struct FakeEntry {
    QString content;
    QJsonArray toolCalls;
};

struct FakeScript {
    bool alwaysReply = false;
    QVector<FakeEntry> entries;
    int nextIndex = 0;
    int nextCallId = 0;
    std::shared_ptr<std::mutex> mutex = std::make_shared<std::mutex>();
};

bool loadFakeScript(const QString &path, FakeScript *out, QString *error)
{
    if (out)
        *out = FakeScript();
    if (path.trimmed().isEmpty())
        return true;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("无法读取 fake LLM 脚本：%1").arg(path);
        return false;
    }
    const QByteArray bytes = file.readAll();
    file.close();
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        if (error)
            *error = QStringLiteral("fake LLM 脚本不是合法 JSON");
        return false;
    }
    FakeScript script;
    auto appendEntry = [&script](const QJsonObject &object) {
        FakeEntry entry;
        entry.content = object.value(QStringLiteral("content")).toString();
        entry.toolCalls = object.value(QStringLiteral("tool_calls")).toArray();
        if (entry.toolCalls.isEmpty() && object.contains(QStringLiteral("toolCalls")))
            entry.toolCalls = object.value(QStringLiteral("toolCalls")).toArray();
        script.entries.push_back(entry);
    };
    if (doc.isArray()) {
        for (const QJsonValue &value : doc.array()) {
            if (!value.isObject()) {
                if (error)
                    *error = QStringLiteral("fake LLM 数组元素必须是对象");
                return false;
            }
            appendEntry(value.toObject());
        }
    } else if (doc.isObject()) {
        const QJsonObject object = doc.object();
        script.alwaysReply = object.value(QStringLiteral("alwaysReply")).toBool(false);
        const QJsonArray replies = object.value(QStringLiteral("replies")).toArray();
        for (const QJsonValue &value : replies) {
            if (value.isObject())
                appendEntry(value.toObject());
        }
    } else {
        if (error)
            *error = QStringLiteral("fake LLM 脚本必须是数组或对象");
        return false;
    }
    if (out)
        *out = script;
    return true;
}

QJsonArray normalizeFakeToolCalls(const QJsonArray &rawCalls, int *callCounter)
{
    QJsonArray out;
    for (const QJsonValue &value : rawCalls) {
        const QJsonObject toolCall = value.toObject();
        QString name;
        QJsonValue rawArgs;
        if (toolCall.contains(QStringLiteral("function"))) {
            const QJsonObject fn = toolCall.value(QStringLiteral("function")).toObject();
            name = fn.value(QStringLiteral("name")).toString();
            rawArgs = fn.value(QStringLiteral("arguments"));
        } else {
            name = toolCall.value(QStringLiteral("name")).toString();
            rawArgs = toolCall.value(QStringLiteral("arguments"));
        }
        name = name.trimmed();
        if (name.isEmpty())
            continue;
        QString argString;
        if (rawArgs.isString()) {
            argString = rawArgs.toString();
        } else if (rawArgs.isObject()) {
            argString = QString::fromUtf8(
                QJsonDocument(rawArgs.toObject()).toJson(QJsonDocument::Compact));
        } else if (rawArgs.isArray()) {
            argString = QString::fromUtf8(
                QJsonDocument(rawArgs.toArray()).toJson(QJsonDocument::Compact));
        } else {
            argString = QStringLiteral("{}");
        }
        QString id = toolCall.value(QStringLiteral("id")).toString().trimmed();
        if (id.isEmpty() && callCounter)
            id = QStringLiteral("fake_call_%1").arg(++(*callCounter));
        QJsonObject normalizedFn;
        normalizedFn.insert(QStringLiteral("name"), name);
        normalizedFn.insert(QStringLiteral("arguments"), argString);
        QJsonObject normalized;
        normalized.insert(QStringLiteral("id"), id);
        normalized.insert(QStringLiteral("type"), QStringLiteral("function"));
        normalized.insert(QStringLiteral("function"), normalizedFn);
        out.append(normalized);
    }
    return out;
}

bool bodyToolsAskPeer(const QJsonObject &body)
{
    const QJsonArray tools = body.value(QStringLiteral("tools")).toArray();
    for (const QJsonValue &value : tools) {
        const QJsonObject fn = value.toObject().value(QStringLiteral("function")).toObject();
        if (fn.value(QStringLiteral("name")).toString() == QLatin1String("ask_peer"))
            return true;
    }
    return false;
}

QString fakeAlwaysReplyText(const QJsonObject &body)
{
    const QJsonArray messages = body.value(QStringLiteral("messages")).toArray();
    for (int i = messages.size() - 1; i >= 0; --i) {
        const QJsonObject message = messages.at(i).toObject();
        if (message.value(QStringLiteral("role")).toString() != QLatin1String("user"))
            continue;
        QString content = message.value(QStringLiteral("content")).toString();
        const int marker = content.indexOf(QStringLiteral("用户消息："));
        if (marker >= 0)
            content = content.mid(marker + 5);
        content = content.trimmed();
        if (!content.isEmpty())
            return content;
    }
    return QStringLiteral("请回复我。");
}

AwayLlmTransport makeFakeTransport(const std::shared_ptr<FakeScript> &script)
{
    return [script](const QJsonObject &body) -> AwayLlmResponse {
        AwayLlmResponse response;
        response.ok = true;
        response.httpStatus = 200;
        if (!script) {
            response.content = QStringLiteral("已收到请求");
            return response;
        }
        std::lock_guard<std::mutex> lock(*script->mutex);
        if (script->alwaysReply) {
            if (bodyToolsAskPeer(body)) {
                const QString text = fakeAlwaysReplyText(body);
                QJsonObject args;
                args.insert(QStringLiteral("peer"), QString());
                args.insert(QStringLiteral("text"), text);
                QJsonObject fn;
                fn.insert(QStringLiteral("name"), QStringLiteral("ask_peer"));
                fn.insert(QStringLiteral("arguments"),
                          QString::fromUtf8(
                              QJsonDocument(args).toJson(QJsonDocument::Compact)));
                QJsonObject call;
                call.insert(QStringLiteral("id"),
                            QStringLiteral("fake_call_%1").arg(++script->nextCallId));
                call.insert(QStringLiteral("type"), QStringLiteral("function"));
                call.insert(QStringLiteral("function"), fn);
                response.toolCalls.append(call);
                return response;
            }
            response.content = QStringLiteral("收到，请继续回复。");
            return response;
        }
        if (!script->entries.isEmpty() && script->nextIndex < script->entries.size()) {
            const FakeEntry &entry = script->entries.at(script->nextIndex++);
            response.content = entry.content;
            response.toolCalls = normalizeFakeToolCalls(entry.toolCalls, &script->nextCallId);
            return response;
        }
        // Script exhausted after tool_calls: behave like the previous fake
        // handler by returning the latest tool result(s) as the final content.
        QJsonArray trailing;
        const QJsonArray messages = body.value(QStringLiteral("messages")).toArray();
        for (int i = messages.size() - 1; i >= 0; --i) {
            const QJsonObject message = messages.at(i).toObject();
            if (message.value(QStringLiteral("role")).toString() != QLatin1String("tool"))
                break;
            trailing.prepend(message.value(QStringLiteral("content")).toString());
        }
        if (!trailing.isEmpty()) {
            if (trailing.size() == 1) {
                response.content = trailing.first().toString();
            } else {
                QJsonArray results;
                for (const QJsonValue &value : trailing) {
                    const QJsonDocument parsed =
                        QJsonDocument::fromJson(value.toString().toUtf8());
                    results.append(parsed.isObject() ? QJsonValue(parsed.object())
                                                     : QJsonValue(value.toString()));
                }
                response.content = QString::fromUtf8(
                    QJsonDocument(results).toJson(QJsonDocument::Compact));
            }
            return response;
        }
        if (!script->entries.isEmpty())
            response.content = script->entries.last().content;
        if (response.content.trimmed().isEmpty())
            response.content = QStringLiteral("已收到请求");
        return response;
    };
}

AwayRequestHandler makeAgentHandler(const AwayAgentConfig &config, const QString &configDir)
{
    return [config, configDir](const AwayProtocol::Envelope &request,
                               AwaySession &session) -> AwayHandlerReply {
        AwayToolContext ctx;
        ctx.configDir = configDir;
        ctx.exchangeId = session.exchangeId();
        ctx.peer = session.peerName().isEmpty() ? session.peerDeviceId() : session.peerName();
        ctx.session = &session;
        ctx.backupBeforeWrite = config.backupBeforeWrite;
        const QString requestText = request.body.value(QStringLiteral("text")).toString();
        const QJsonArray ops = request.body.value(QStringLiteral("ops")).toArray();
        return AwayAgent::handleRequest(requestText, ops, ctx, config, &session);
    };
}

QJsonObject intendActionJson(const AwayProtocol::AwayAction &action)
{
    QJsonObject object = action.extra;
    object.insert(QStringLiteral("op"), action.op);
    object.insert(QStringLiteral("path"), action.path);
    object.insert(QStringLiteral("backupPath"), action.backupPath);
    object.insert(QStringLiteral("ok"), action.ok);
    object.insert(QStringLiteral("error"), action.error);
    return object;
}

/// Computes a ticket's sha256 off the critical path; the ticket card stays
/// sha256:null until the background thread writes the digest.
void intendHashTicketAsync(const QString &configDir, const QString &ticketId, const QString &path)
{
    std::thread([configDir, ticketId, path]() {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return;
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!hash.addData(&file))
            return;
        file.close();
        IntendStore(configDir).setTicketSha256(ticketId,
                                               QString::fromLatin1(hash.result().toHex()));
    }).detach();
}

} // namespace

bool AwayService::recoverHotspotBackup(NearbyStore &store, QString *error)
{
    NearbyHotspotBackup backup;
    if (!store.loadHotspotBackup(&backup) || !backup.active)
        return false;
    HotspotController::Backup original;
    original.valid = true;
    original.wasOn = backup.wasOn;
    original.ssid = backup.ssid;
    original.passphrase = backup.passphrase;
    QString message;
    const bool ok = HotspotController::restoreAccessPoint(original, &message);
    store.clearHotspotBackup();
    if (!ok && error)
        *error = message;
    return true;
}

AwayService::AwayService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_nearbyStore(Settings::configDir())
    , m_store(Settings::configDir())
{
    QString warning;
    {
        QMutexLocker lock(&awayFileMutex());
        m_nearbyStore.load(&warning);
        m_store.load(&warning);
        bool storeChanged = m_store.markOpenExchangesInterrupted() > 0;
        // Messages left "sending" by a previous run are not retried
        // automatically; surface them as failed so the user can retry.
        for (const AwayChatSession &session : m_store.sessions()) {
            AwayChatSession *mutableSession = m_store.findSessionMutable(session.id);
            if (!mutableSession)
                continue;
            for (AwayChatMessage &message : mutableSession->messages) {
                if (message.sender == QLatin1String("me")
                    && message.status == QLatin1String("sending")) {
                    message.status = QStringLiteral("failed");
                    storeChanged = true;
                }
            }
        }
        if (storeChanged)
            m_store.save();
    }
    // Crash recovery order: restore any leftover hotspot snapshot before the
    // Away listener (and any hotspot fallback) starts.
    if (m_nearbyStore.hasActiveHotspotBackup())
        recoverHotspotBackup(m_nearbyStore, nullptr);
    m_unread = chatUnreadCount(m_store);
    // The receive channel is always on while Tender runs; `away.enabled` is
    // only the optional courier (auto-handling agent) switch.
    QMetaObject::invokeMethod(
        this,
        [this]() {
            const bool hasDevice = !trustedPeers().isEmpty()
                                   || IntendStore(Settings::configDir()).hasPairedPhone();
            if (enabled() && (!hasDevice || !apiConfigured())) {
                persistEnabled(false);
                m_error = !hasDevice
                              ? QStringLiteral("没有已信任设备，信使未恢复")
                              : QStringLiteral("API 配置不完整，信使未恢复");
            }
            // Test seam: skip the TCP/UDP listener (and hotspot fallback)
            // while keeping the courier worker alive for InTend tests.
            if (qEnvironmentVariableIsSet("TENDER_AWAY_NO_LISTEN"))
                startChatWorker();
            else
                startListening();
            emit stateChanged();
        },
        Qt::QueuedConnection);
}

AwayService::~AwayService()
{
    shutdown();
}

QString AwayService::defaultReceiveDir()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (base.trimmed().isEmpty()) {
        const QString profile = qEnvironmentVariable("USERPROFILE");
        base = profile.isEmpty() ? QDir::homePath() + QStringLiteral("/Downloads")
                                 : QDir(profile).filePath(QStringLiteral("Downloads"));
    }
    return QDir(base).filePath(QStringLiteral("TenderAway"));
}

bool AwayService::enabled() const
{
    if (m_settings)
        return m_settings->awayEnabled();
    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    return ini.value(QStringLiteral("away.enabled"), false).toBool();
}

void AwayService::persistEnabled(bool value)
{
    if (m_settings)
        m_settings->setAwayEnabled(value);
    else {
        QSettings ini(Settings::configFile(), QSettings::IniFormat);
        ini.setValue(QStringLiteral("away.enabled"), value);
        ini.sync();
    }
}

void AwayService::setEnabled(bool value)
{
    if (value == enabled()) {
        emit stateChanged();
        return;
    }
    if (value) {
        if (isLocked()) {
            m_error = QStringLiteral("锁定时不能开启离开一下");
            emit stateChanged();
            return;
        }
        if (trustedPeers().isEmpty()
            && !IntendStore(Settings::configDir()).hasPairedPhone()) {
            m_error = QStringLiteral("需要先通过「附近」配对至少一个信任设备，或完成 InTend 手机配对");
            emit stateChanged();
            return;
        }
        if (!apiConfigured()) {
            m_error = QStringLiteral("请先配置 API 地址、模型和 API Key");
            emit stateChanged();
            return;
        }
        persistEnabled(true);
        m_error.clear();
        emit stateChanged();
    } else {
        persistEnabled(false);
        m_error.clear();
        emit stateChanged();
    }
}

QString AwayService::apiUrl() const
{
    if (m_settings)
        return m_settings->awayApiUrl();
    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    return ini.value(QStringLiteral("away.apiUrl")).toString();
}

void AwayService::setApiUrl(const QString &value)
{
    if (m_settings)
        m_settings->setAwayApiUrl(value);
    else {
        QSettings ini(Settings::configFile(), QSettings::IniFormat);
        ini.setValue(QStringLiteral("away.apiUrl"), value.trimmed());
        ini.sync();
    }
    emit configChanged();
}

QString AwayService::model() const
{
    if (m_settings)
        return m_settings->awayModel();
    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    return ini.value(QStringLiteral("away.model")).toString();
}

void AwayService::setModel(const QString &value)
{
    if (m_settings)
        m_settings->setAwayModel(value);
    else {
        QSettings ini(Settings::configFile(), QSettings::IniFormat);
        ini.setValue(QStringLiteral("away.model"), value.trimmed());
        ini.sync();
    }
    emit configChanged();
}

bool AwayService::apiConfigured() const
{
    return !apiUrl().trimmed().isEmpty() && !model().trimmed().isEmpty() && m_store.hasApiKey();
}

bool AwayService::apiKeySaved() const
{
    return m_store.hasApiKey();
}

bool AwayService::backupBeforeWrite() const
{
    if (m_settings)
        return m_settings->awayBackupBeforeWrite();
    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    return ini.value(QStringLiteral("away.backupBeforeWrite"), true).toBool();
}

void AwayService::setBackupBeforeWrite(bool value)
{
    if (m_settings)
        m_settings->setAwayBackupBeforeWrite(value);
    else {
        QSettings ini(Settings::configFile(), QSettings::IniFormat);
        ini.setValue(QStringLiteral("away.backupBeforeWrite"), value);
        ini.sync();
    }
    emit configChanged();
}

bool AwayService::hotspotFallback() const
{
    if (m_settings)
        return m_settings->awayHotspotFallback();
    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    return ini.value(QStringLiteral("away.hotspotFallback"), true).toBool();
}

void AwayService::setHotspotFallback(bool value)
{
    if (m_settings)
        m_settings->setAwayHotspotFallback(value);
    else {
        QSettings ini(Settings::configFile(), QSettings::IniFormat);
        ini.setValue(QStringLiteral("away.hotspotFallback"), value);
        ini.sync();
    }
    emit configChanged();
}

QString AwayService::receiveDir() const
{
    const QString configured = m_settings
        ? m_settings->awayReceiveDir()
        : QSettings(Settings::configFile(), QSettings::IniFormat)
              .value(QStringLiteral("away.receiveDir"))
              .toString()
              .trimmed();
    return configured.isEmpty() ? defaultReceiveDir() : configured;
}

void AwayService::setReceiveDir(const QString &value)
{
    if (m_settings)
        m_settings->setAwayReceiveDir(value);
    else {
        QSettings ini(Settings::configFile(), QSettings::IniFormat);
        ini.setValue(QStringLiteral("away.receiveDir"), value.trimmed());
        ini.sync();
    }
    emit configChanged();
}

QString AwayService::lastPeerId() const
{
    if (m_settings)
        return m_settings->awayLastPeerId();
    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    return ini.value(QStringLiteral("away.lastPeerId")).toString();
}

void AwayService::setLastPeerId(const QString &value)
{
    if (m_settings)
        m_settings->setAwayLastPeerId(value);
    else {
        QSettings ini(Settings::configFile(), QSettings::IniFormat);
        ini.setValue(QStringLiteral("away.lastPeerId"), value.trimmed());
        ini.sync();
    }
    emit configChanged();
}

QVariantList AwayService::trustedPeers() const
{
    QVariantList list;
    for (const NearbyPeer &peer : m_nearbyStore.trustedPeers()) {
        QVariantMap map;
        map.insert(QStringLiteral("deviceId"), peer.deviceId);
        map.insert(QStringLiteral("name"), peer.name);
        map.insert(QStringLiteral("lastSeen"), peer.lastSeen);
        list.push_back(map);
    }
    return list;
}

QVariantList AwayService::exchanges() const
{
    QVariantList list;
    const auto &items = m_store.exchanges();
    for (int i = items.size() - 1; i >= 0; --i) {
        const AwayExchange &exchange = items.at(i);
        QVariantMap map;
        map.insert(QStringLiteral("id"), exchange.id);
        map.insert(QStringLiteral("peerDeviceId"), exchange.peerDeviceId);
        map.insert(QStringLiteral("peerName"), exchange.peerName);
        map.insert(QStringLiteral("role"), exchange.role);
        map.insert(QStringLiteral("createdAt"), exchange.createdAt);
        map.insert(QStringLiteral("closedAt"), exchange.closedAt);
        map.insert(QStringLiteral("status"), exchange.status);
        map.insert(QStringLiteral("summary"), exchange.summary);
        map.insert(QStringLiteral("requestText"), exchange.requestText);
        map.insert(QStringLiteral("replyText"), exchange.replyText);
        map.insert(QStringLiteral("unread"), m_unreadExchangeIds.contains(exchange.id));
        QVariantList actions;
        for (const AwayProtocol::AwayAction &action : exchange.actions) {
            QVariantMap am;
            am.insert(QStringLiteral("op"), action.op);
            am.insert(QStringLiteral("path"), action.path);
            am.insert(QStringLiteral("backupPath"), action.backupPath);
            am.insert(QStringLiteral("ok"), action.ok);
            am.insert(QStringLiteral("error"), action.error);
            actions.push_back(am);
        }
        map.insert(QStringLiteral("actions"), actions);
        QVariantList transfers;
        for (const AwayProtocol::AwayTransfer &transfer : exchange.transfers) {
            QVariantMap tm;
            tm.insert(QStringLiteral("direction"), transfer.direction);
            tm.insert(QStringLiteral("name"), transfer.name);
            tm.insert(QStringLiteral("size"), double(transfer.size));
            tm.insert(QStringLiteral("sha256"), transfer.sha256);
            tm.insert(QStringLiteral("path"), transfer.path);
            tm.insert(QStringLiteral("status"), transfer.status);
            transfers.push_back(tm);
        }
        map.insert(QStringLiteral("transfers"), transfers);
        QVariantList messages;
        for (const AwayProtocol::AwayMessage &message : exchange.messages) {
            QVariantMap mm;
            mm.insert(QStringLiteral("msgId"), message.msgId);
            mm.insert(QStringLiteral("type"), message.type);
            mm.insert(QStringLiteral("at"), message.at);
            mm.insert(QStringLiteral("text"), message.text);
            mm.insert(QStringLiteral("final"), message.final);
            messages.push_back(mm);
        }
        map.insert(QStringLiteral("messages"), messages);
        list.push_back(map);
    }
    return list;
}

QVariantList AwayService::sessions() const
{
    QVariantList list;
    const auto &items = m_store.sessions();
    for (int i = items.size() - 1; i >= 0; --i) {
        const AwayChatSession &session = items.at(i);
        QVariantMap map;
        map.insert(QStringLiteral("id"), session.id);
        map.insert(QStringLiteral("peerDeviceId"), session.peerDeviceId);
        map.insert(QStringLiteral("peerName"), session.peerName);
        map.insert(QStringLiteral("favorite"), session.favorite);
        map.insert(QStringLiteral("title"), session.title);
        map.insert(QStringLiteral("createdAt"), session.createdAt);
        map.insert(QStringLiteral("updatedAt"), session.updatedAt);
        QVariantList messages;
        int unreadCount = 0;
        QString lastText;
        QString lastAt;
        QString lastSender;
        QString lastVia;
        for (const AwayChatMessage &message : session.messages) {
            QVariantMap mm;
            mm.insert(QStringLiteral("id"), message.id);
            mm.insert(QStringLiteral("sender"), message.sender);
            mm.insert(QStringLiteral("via"), message.via);
            mm.insert(QStringLiteral("text"), message.text);
            mm.insert(QStringLiteral("at"), message.at);
            mm.insert(QStringLiteral("status"), message.status);
            mm.insert(QStringLiteral("unread"), message.unread);
            mm.insert(QStringLiteral("reasoning"),
                      message.extra.value(QStringLiteral("reasoning")).toString());
            QVariantList actions;
            for (const AwayProtocol::AwayAction &action : message.actions)
                actions.push_back(actionToVariantMap(action));
            mm.insert(QStringLiteral("actions"), actions);
            QVariantList transfers;
            for (const AwayProtocol::AwayTransfer &transfer : message.transfers) {
                QVariantMap tm;
                tm.insert(QStringLiteral("direction"), transfer.direction);
                tm.insert(QStringLiteral("name"), transfer.name);
                tm.insert(QStringLiteral("size"), double(transfer.size));
                tm.insert(QStringLiteral("sha256"), transfer.sha256);
                tm.insert(QStringLiteral("path"), transfer.path);
                tm.insert(QStringLiteral("status"), transfer.status);
                tm.insert(QStringLiteral("error"),
                          transfer.extra.value(QStringLiteral("error")).toString());
                transfers.push_back(tm);
            }
            mm.insert(QStringLiteral("transfers"), transfers);
            messages.push_back(mm);
            if (message.unread)
                ++unreadCount;
            lastText = message.text;
            if (lastText.isEmpty() && !message.transfers.isEmpty()) {
                const QString first = message.transfers.first().name;
                lastText = (message.sender == QLatin1String("me")
                                ? QStringLiteral("发送文件：")
                                : QStringLiteral("发来文件："))
                           + first
                           + (message.transfers.size() > 1
                                  ? QStringLiteral(" 等 %1 个").arg(message.transfers.size())
                                  : QString());
            }
            lastAt = message.at;
            lastSender = message.sender;
            lastVia = message.via;
        }
        map.insert(QStringLiteral("messages"), messages);
        map.insert(QStringLiteral("unreadCount"), unreadCount);
        map.insert(QStringLiteral("lastText"), lastText);
        map.insert(QStringLiteral("lastAt"), lastAt);
        map.insert(QStringLiteral("lastSender"), lastSender);
        map.insert(QStringLiteral("lastVia"), lastVia);
        map.insert(QStringLiteral("messageCount"), messages.size());
        list.push_back(map);
    }
    return list;
}

QString AwayService::lastSummary() const
{
    const auto &items = m_store.exchanges();
    for (int i = items.size() - 1; i >= 0; --i) {
        if (!items.at(i).summary.isEmpty())
            return items.at(i).summary;
    }
    return {};
}

bool AwayService::saveApiKey(const QString &key)
{
    QString error;
    QMutexLocker lock(&awayFileMutex());
    QString warning;
    m_store.load(&warning);
    if (!m_store.setApiKey(key, &error)) {
        m_error = error.isEmpty() ? QStringLiteral("保存 API Key 失败") : error;
        emit stateChanged();
        emit configChanged();
        return false;
    }
    if (!m_store.save(&error)) {
        m_error = error;
        emit stateChanged();
        emit configChanged();
        return false;
    }
    m_error.clear();
    emit configChanged();
    emit stateChanged();
    return true;
}

void AwayService::clearApiKey()
{
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        m_store.clearApiKey();
        m_store.save();
    }
    emit configChanged();
    emit stateChanged();
}

void AwayService::clearHistory()
{
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        m_store.clearExchanges();
        m_store.clearSessions();
        m_pendingFileSends.clear();
        m_store.save();
    }
    m_unreadExchangeIds.clear();
    m_unread = 0;
    m_notice.clear();
    emit exchangesChanged();
    emit sessionsChanged();
    emit stateChanged();
}

void AwayService::clearHistoryForPeer(const QString &peerDeviceId)
{
    const QString target = peerDeviceId.trimmed();
    if (target.isEmpty())
        return;
    bool changed = false;
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        QVector<QString> removedIds;
        for (const AwayExchange &exchange : m_store.exchanges()) {
            if (exchange.peerDeviceId == target)
                removedIds.push_back(exchange.id);
        }
        for (const QString &id : removedIds) {
            m_store.removeExchange(id);
            m_unreadExchangeIds.remove(id);
            changed = true;
        }
        if (m_store.removeSessionsForPeer(target) > 0)
            changed = true;
        for (int i = m_pendingFileSends.size() - 1; i >= 0; --i) {
            if (m_pendingFileSends.at(i).peerDeviceId == target)
                m_pendingFileSends.removeAt(i);
        }
        if (changed) {
            m_store.save();
            m_unread = chatUnreadCount(m_store);
        }
    }
    if (!changed)
        return;
    emit exchangesChanged();
    emit sessionsChanged();
    emit stateChanged();
}

QString AwayService::sendMessage(const QString &peerDeviceId, const QString &sessionId,
                                 const QString &text)
{
    const QString targetPeer = peerDeviceId.trimmed();
    const QString body = text.trimmed();
    if (targetPeer.isEmpty() || body.isEmpty())
        return QString();

    const bool phonePeer = IntendProtocol::isPhonePeerId(targetPeer);
    QString peerName;
    {
        QMutexLocker lock(&awayFileMutex());
        m_nearbyStore.load(nullptr);
        bool trusted = phonePeer;
        if (!phonePeer) {
            for (const NearbyPeer &peer : m_nearbyStore.trustedPeers()) {
                if (peer.deviceId == targetPeer) {
                    trusted = true;
                    peerName = peer.name;
                    break;
                }
            }
        }
        if (!trusted) {
            m_error = QStringLiteral("目标设备不在信任列表中，无法发送消息");
            emit stateChanged();
            return QString();
        }
    }
    if (phonePeer && peerName.isEmpty())
        peerName = IntendProtocol::defaultPhoneName();

    const QString now = isoNowUtc();
    const QString messageId = AwayProtocol::generateId();
    QString resolvedSessionId = sessionId.trimmed();
    if (!AwayProtocol::isValidId(resolvedSessionId))
        resolvedSessionId = AwayProtocol::generateId();
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        AwayChatSession *session = m_store.findSessionMutable(resolvedSessionId);
        if (!session) {
            AwayChatSession created;
            created.id = resolvedSessionId;
            created.peerDeviceId = targetPeer;
            created.peerName = peerName;
            created.createdAt = now;
            created.updatedAt = now;
            m_store.upsertSession(created);
            session = m_store.findSessionMutable(resolvedSessionId);
        }
        if (session) {
            if (session->peerName.isEmpty())
                session->peerName = peerName;
            AwayChatMessage message;
            message.id = messageId;
            message.sender = QStringLiteral("me");
            message.via = QStringLiteral("human");
            message.text = body;
            message.at = now;
            // HTTP phone sessions have no TCP delivery: store as delivered.
            message.status = phonePeer ? QStringLiteral("delivered") : QStringLiteral("sending");
            message.unread = false;
            if (phonePeer)
                message.extra.insert(QStringLiteral("channel"), QStringLiteral("http"));
            session->messages.push_back(message);
            session->updatedAt = now;
        }
        m_store.save();
        m_unread = chatUnreadCount(m_store);
    }
    m_error.clear();
    emit sessionsChanged();
    emit exchangesChanged();
    emit stateChanged();
    if (!phonePeer)
        enqueueSend(resolvedSessionId, messageId);
    return resolvedSessionId;
}

void AwayService::retryMessage(const QString &sessionId, const QString &messageId)
{
    if (sessionId.isEmpty() || messageId.isEmpty())
        return;
    bool found = false;
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        AwayChatSession *session = m_store.findSessionMutable(sessionId);
        AwayChatMessage *message = findMutableMessage(session, messageId);
        if (!message || message->sender != QLatin1String("me"))
            return;
        if (message->status == QLatin1String("sending"))
            return;
        message->status = QStringLiteral("sending");
        if (session)
            session->updatedAt = isoNowUtc();
        m_store.save();
        found = true;
    }
    if (!found)
        return;
    emit sessionsChanged();
    emit exchangesChanged();
    emit stateChanged();
    enqueueSend(sessionId, messageId);
}

QString AwayService::beginFileSend(const QString &peerDeviceId, const QString &sessionId,
                                   const QStringList &paths)
{
    const QString targetPeer = peerDeviceId.trimmed();
    if (targetPeer.isEmpty() || paths.isEmpty())
        return QString();
    if (IntendProtocol::isPhonePeerId(targetPeer)) {
        m_error = QStringLiteral("手机会话暂不支持发送文件");
        emit stateChanged();
        return QString();
    }

    QVector<AwayProtocol::AwayTransfer> transfers;
    QStringList absolutePaths;
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!info.exists() || !info.isFile()) {
            m_error = QStringLiteral("文件不存在：%1").arg(path);
            emit stateChanged();
            return QString();
        }
        AwayProtocol::AwayTransfer transfer;
        transfer.direction = QStringLiteral("out");
        transfer.name = info.fileName();
        transfer.size = quint64(info.size());
        transfer.path = QDir::toNativeSeparators(info.absoluteFilePath());
        transfer.status = QStringLiteral("sending");
        transfers.push_back(transfer);
        absolutePaths.push_back(info.absoluteFilePath());
    }

    QString peerName;
    {
        QMutexLocker lock(&awayFileMutex());
        m_nearbyStore.load(nullptr);
        bool trusted = false;
        for (const NearbyPeer &peer : m_nearbyStore.trustedPeers()) {
            if (peer.deviceId == targetPeer) {
                trusted = true;
                peerName = peer.name;
                break;
            }
        }
        if (!trusted) {
            m_error = QStringLiteral("目标设备不在信任列表中，无法发送文件");
            emit stateChanged();
            return QString();
        }
    }

    const QString now = isoNowUtc();
    const QString messageId = AwayProtocol::generateId();
    QString resolvedSessionId = sessionId.trimmed();
    if (!AwayProtocol::isValidId(resolvedSessionId))
        resolvedSessionId = AwayProtocol::generateId();
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        AwayChatSession *session = m_store.findSessionMutable(resolvedSessionId);
        if (!session) {
            AwayChatSession created;
            created.id = resolvedSessionId;
            created.peerDeviceId = targetPeer;
            created.peerName = peerName;
            created.createdAt = now;
            created.updatedAt = now;
            m_store.upsertSession(created);
            session = m_store.findSessionMutable(resolvedSessionId);
        }
        if (session) {
            if (session->peerName.isEmpty())
                session->peerName = peerName;
            AwayChatMessage message;
            message.id = messageId;
            message.sender = QStringLiteral("me");
            message.via = QStringLiteral("human");
            message.text = QString();
            message.at = now;
            message.status = QStringLiteral("sending");
            message.unread = false;
            message.transfers = transfers;
            session->messages.push_back(message);
            session->updatedAt = now;
        }
        m_store.save();
        m_unread = chatUnreadCount(m_store);
        m_pendingFileSends.append(PendingFileSend{resolvedSessionId, messageId, targetPeer});
    }
    m_error.clear();
    emit sessionsChanged();
    emit exchangesChanged();
    emit stateChanged();
    emit fileSendRequested(resolvedSessionId, messageId, targetPeer, peerName, absolutePaths);
    return resolvedSessionId;
}

void AwayService::retryFileSend(const QString &sessionId, const QString &messageId)
{
    if (sessionId.isEmpty() || messageId.isEmpty())
        return;
    QString peerId;
    QString peerName;
    QStringList paths;
    bool queued = false;
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        AwayChatSession *session = m_store.findSessionMutable(sessionId);
        AwayChatMessage *message = findMutableMessage(session, messageId);
        if (!session || !message || message->sender != QLatin1String("me"))
            return;
        if (message->status == QLatin1String("sending"))
            return;
        for (AwayProtocol::AwayTransfer &transfer : message->transfers) {
            if (transfer.status == QLatin1String("done"))
                continue;
            const QFileInfo info(transfer.path);
            if (!info.exists() || !info.isFile()) {
                m_error = QStringLiteral("原文件已不存在：%1").arg(transfer.path);
                emit stateChanged();
                return;
            }
            transfer.status = QStringLiteral("sending");
            transfer.extra.remove(QStringLiteral("error"));
            paths.push_back(info.absoluteFilePath());
        }
        if (paths.isEmpty())
            return;
        message->status = QStringLiteral("sending");
        session->updatedAt = isoNowUtc();
        peerId = session->peerDeviceId;
        peerName = session->peerName;
        m_store.save();
        m_pendingFileSends.append(PendingFileSend{sessionId, messageId, peerId});
        queued = true;
    }
    if (!queued)
        return;
    emit sessionsChanged();
    emit exchangesChanged();
    emit stateChanged();
    emit fileSendRequested(sessionId, messageId, peerId, peerName, paths);
}

void AwayService::finishFileSend(const QString &peerDeviceId, const QVariantList &results,
                                 const QString &errorText)
{
    PendingFileSend pending;
    bool found = false;
    {
        QMutexLocker lock(&awayFileMutex());
        for (int i = 0; i < m_pendingFileSends.size(); ++i) {
            if (m_pendingFileSends.at(i).peerDeviceId == peerDeviceId) {
                pending = m_pendingFileSends.takeAt(i);
                found = true;
                break;
            }
        }
    }
    if (!found)
        return;
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        AwayChatSession *session = m_store.findSessionMutable(pending.sessionId);
        AwayChatMessage *message = findMutableMessage(session, pending.messageId);
        if (!session || !message)
            return;
        bool anyError = false;
        bool anyPending = false;
        for (const QVariant &value : results) {
            const QVariantMap result = value.toMap();
            const QString name = result.value(QStringLiteral("name")).toString();
            const bool ok = result.value(QStringLiteral("ok")).toBool();
            for (AwayProtocol::AwayTransfer &transfer : message->transfers) {
                if (transfer.direction != QLatin1String("out") || transfer.name != name)
                    continue;
                if (transfer.status == QLatin1String("done"))
                    continue;
                transfer.status = ok ? QStringLiteral("done") : QStringLiteral("error");
                const QString sha = result.value(QStringLiteral("sha256")).toString();
                if (!sha.isEmpty())
                    transfer.sha256 = sha;
                if (!ok) {
                    const QString err = result.value(QStringLiteral("error")).toString();
                    transfer.extra.insert(QStringLiteral("error"),
                                          err.isEmpty() ? QStringLiteral("发送失败") : err);
                }
                break;
            }
        }
        if (!errorText.isEmpty()) {
            for (AwayProtocol::AwayTransfer &transfer : message->transfers) {
                if (transfer.direction != QLatin1String("out"))
                    continue;
                if (transfer.status != QLatin1String("done")) {
                    transfer.status = QStringLiteral("error");
                    if (!transfer.extra.contains(QStringLiteral("error")))
                        transfer.extra.insert(QStringLiteral("error"), errorText);
                }
            }
        }
        for (AwayProtocol::AwayTransfer &transfer : message->transfers) {
            if (transfer.status == QLatin1String("done"))
                continue;
            if (transfer.status == QLatin1String("error")) {
                anyError = true;
            } else if (transfer.status == QLatin1String("sending")) {
                // No result mentioned this file: treat as failed so it never
                // stays stuck in "sending" after the session finished.
                transfer.extra.insert(QStringLiteral("error"),
                                      errorText.isEmpty() ? QStringLiteral("未完成") : errorText);
                transfer.status = QStringLiteral("error");
                anyError = true;
            } else {
                anyPending = true;
            }
        }
        message->status = anyError ? QStringLiteral("failed")
                                   : (anyPending ? QStringLiteral("sending")
                                                 : QStringLiteral("delivered"));
        session->updatedAt = isoNowUtc();
        m_store.save();
        m_unread = chatUnreadCount(m_store);
    }
    emit sessionsChanged();
    emit exchangesChanged();
    emit stateChanged();
}

void AwayService::failFileSend(const QString &peerDeviceId, const QString &errorText)
{
    finishFileSend(peerDeviceId, QVariantList(), errorText);
}

void AwayService::recordIncomingFiles(const QString &peerDeviceId, const QString &peerName,
                                      const QVariantList &results)
{
    if (results.isEmpty())
        return;
    QVector<AwayProtocol::AwayTransfer> transfers;
    QStringList names;
    for (const QVariant &value : results) {
        const QVariantMap result = value.toMap();
        AwayProtocol::AwayTransfer transfer;
        transfer.direction = QStringLiteral("in");
        transfer.name = result.value(QStringLiteral("name")).toString();
        transfer.size = quint64(result.value(QStringLiteral("size")).toDouble());
        transfer.sha256 = result.value(QStringLiteral("sha256")).toString();
        transfer.path = QDir::toNativeSeparators(result.value(QStringLiteral("path")).toString());
        transfer.status = result.value(QStringLiteral("ok")).toBool() ? QStringLiteral("done")
                                                                      : QStringLiteral("error");
        if (transfer.status == QLatin1String("error")) {
            QString err = result.value(QStringLiteral("error")).toString();
            if (err.isEmpty())
                err = QStringLiteral("接收失败");
            transfer.extra.insert(QStringLiteral("error"), err);
        }
        if (!transfer.name.isEmpty())
            names.push_back(transfer.name);
        transfers.push_back(transfer);
    }
    if (transfers.isEmpty())
        return;
    const QString now = isoNowUtc();
    const QString messageId = AwayProtocol::generateId();
    QString sessionId;
    QString resolvedPeerName = peerName;
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        QString targetId;
        QString latestUpdated;
        for (const AwayChatSession &session : m_store.sessions()) {
            if (session.peerDeviceId != peerDeviceId)
                continue;
            if (targetId.isEmpty() || session.updatedAt > latestUpdated) {
                targetId = session.id;
                latestUpdated = session.updatedAt;
            }
        }
        AwayChatSession *target = targetId.isEmpty() ? nullptr
                                                     : m_store.findSessionMutable(targetId);
        if (!target) {
            AwayChatSession created;
            created.id = AwayProtocol::generateId();
            created.peerDeviceId = peerDeviceId;
            created.peerName = resolvedPeerName;
            created.createdAt = now;
            created.updatedAt = now;
            m_store.upsertSession(created);
            target = m_store.findSessionMutable(created.id);
        }
        if (!target)
            return;
        sessionId = target->id;
        if (resolvedPeerName.isEmpty())
            resolvedPeerName = target->peerName;
        if (target->peerName.isEmpty())
            target->peerName = resolvedPeerName;
        AwayChatMessage message;
        message.id = messageId;
        message.sender = QStringLiteral("peer");
        message.via = QStringLiteral("human");
        message.text = QString();
        message.at = now;
        message.status = QStringLiteral("delivered");
        message.unread = true;
        message.transfers = transfers;
        target->messages.push_back(message);
        target->updatedAt = now;
        m_store.save();
        m_unread = chatUnreadCount(m_store);
    }
    emit sessionsChanged();
    emit exchangesChanged();
    emit stateChanged();
    QString preview = QStringLiteral("发来文件：%1").arg(names.first());
    if (names.size() > 1)
        preview += QStringLiteral(" 等 %1 个文件").arg(names.size());
    emit peerMessageReceived(sessionId, messageId, peerDeviceId, resolvedPeerName, preview,
                             QStringLiteral("file"));
}

void AwayService::markSessionRead(const QString &sessionId)
{
    if (sessionId.isEmpty())
        return;
    bool changed = false;
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        AwayChatSession *session = m_store.findSessionMutable(sessionId);
        if (!session)
            return;
        for (AwayChatMessage &message : session->messages) {
            if (message.unread) {
                message.unread = false;
                changed = true;
            }
        }
        if (changed) {
            m_store.save();
            m_unread = chatUnreadCount(m_store);
        }
    }
    if (!changed)
        return;
    emit sessionsChanged();
    emit exchangesChanged();
}

void AwayService::requestOpenSession(const QString &sessionId, const QString &peerDeviceId)
{
    const QString sid = sessionId.trimmed();
    if (sid.isEmpty())
        return;
    m_openRequest = QVariantMap{
        {QStringLiteral("sessionId"), sid},
        {QStringLiteral("peerDeviceId"), peerDeviceId.trimmed()},
        {QStringLiteral("serial"), ++m_openRequestSerial},
    };
    emit openRequestChanged();
}

void AwayService::clearOpenRequest()
{
    if (m_openRequest.isEmpty())
        return;
    m_openRequest.clear();
    emit openRequestChanged();
}

void AwayService::clearSessionsForPeer(const QString &peerDeviceId)
{
    const QString target = peerDeviceId.trimmed();
    if (target.isEmpty())
        return;
    bool changed = false;
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        if (m_store.removeSessionsForPeer(target) > 0) {
            changed = true;
        }
        for (int i = m_pendingFileSends.size() - 1; i >= 0; --i) {
            if (m_pendingFileSends.at(i).peerDeviceId == target)
                m_pendingFileSends.removeAt(i);
        }
        // Legacy request/result records for the same device are cleared too.
        QVector<QString> removedIds;
        for (const AwayExchange &exchange : m_store.exchanges()) {
            if (exchange.peerDeviceId == target)
                removedIds.push_back(exchange.id);
        }
        for (const QString &id : removedIds) {
            m_store.removeExchange(id);
            m_unreadExchangeIds.remove(id);
            changed = true;
        }
        if (changed) {
            m_store.save();
            m_unread = chatUnreadCount(m_store);
        }
    }
    if (!changed)
        return;
    emit sessionsChanged();
    emit exchangesChanged();
    emit stateChanged();
}

bool AwayService::setSessionFavorite(const QString &sessionId, bool favorite)
{
    if (sessionId.isEmpty())
        return false;
    bool changed = false;
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        AwayChatSession *session = m_store.findSessionMutable(sessionId);
        if (!session)
            return false;
        if (session->favorite != favorite) {
            session->favorite = favorite;
            changed = m_store.save();
        }
    }
    if (changed) {
        emit sessionsChanged();
        emit exchangesChanged();
        emit stateChanged();
    }
    return changed;
}

bool AwayService::renameSession(const QString &sessionId, const QString &title)
{
    if (sessionId.isEmpty())
        return false;
    const QString normalized = title.trimmed().left(64);
    bool changed = false;
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        AwayChatSession *session = m_store.findSessionMutable(sessionId);
        if (!session)
            return false;
        if (session->title != normalized) {
            session->title = normalized;
            changed = m_store.save();
        }
    }
    if (changed) {
        emit sessionsChanged();
        emit exchangesChanged();
        emit stateChanged();
    }
    return changed;
}

bool AwayService::deleteSession(const QString &sessionId)
{
    if (sessionId.isEmpty())
        return false;
    bool changed = false;
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        if (m_store.removeSession(sessionId)) {
            for (int i = m_pendingFileSends.size() - 1; i >= 0; --i) {
                if (m_pendingFileSends.at(i).sessionId == sessionId)
                    m_pendingFileSends.removeAt(i);
            }
            changed = m_store.save();
            m_unread = chatUnreadCount(m_store);
        }
    }
    if (!changed)
        return false;
    emit sessionsChanged();
    emit exchangesChanged();
    emit stateChanged();
    return true;
}

void AwayService::markExchangeRead(const QString &exchangeId)
{
    if (exchangeId.isEmpty() || !m_unreadExchangeIds.remove(exchangeId))
        return;
    m_unread = m_unreadExchangeIds.size();
    emit exchangesChanged();
}

void AwayService::clearError()
{
    m_error.clear();
    emit stateChanged();
}

void AwayService::clearNotice()
{
    if (m_notice.isEmpty())
        return;
    m_notice.clear();
    emit stateChanged();
}

void AwayService::markRead()
{
    if (m_unread == 0 && m_unreadExchangeIds.isEmpty())
        return;
    {
        QMutexLocker lock(&awayFileMutex());
        QString warning;
        m_store.load(&warning);
        bool changed = false;
        QVector<QString> sessionIds;
        for (const AwayChatSession &session : m_store.sessions())
            sessionIds.push_back(session.id);
        for (const QString &id : sessionIds) {
            AwayChatSession *session = m_store.findSessionMutable(id);
            if (!session)
                continue;
            for (AwayChatMessage &message : session->messages) {
                if (message.unread) {
                    message.unread = false;
                    changed = true;
                }
            }
        }
        if (changed)
            m_store.save();
        m_unread = chatUnreadCount(m_store);
    }
    m_unreadExchangeIds.clear();
    emit exchangesChanged();
    emit sessionsChanged();
}

QString AwayService::renderMarkdown(const QString &markdown, const QString &codeColor,
                                    const QString &codeBackground, const QString &quoteColor,
                                    const QString &linkColor) const
{
    MarkdownRenderer::Style style;
    style.codeColor = codeColor;
    style.codeBackground = codeBackground;
    style.quoteColor = quoteColor;
    style.linkColor = linkColor;
    style.baseFontSize = 14;
    return MarkdownRenderer::toHtml(markdown, style);
}

QString AwayService::renderMarkdownPreview(const QString &markdown) const
{
    return MarkdownRenderer::toPreviewText(markdown);
}

void AwayService::refresh()
{
    QString warning;
    {
        QMutexLocker lock(&awayFileMutex());
        m_nearbyStore.load(&warning);
        m_store.load(&warning);
    }
    QSet<QString> alive;
    for (const AwayExchange &exchange : m_store.exchanges())
        alive.insert(exchange.id);
    for (auto it = m_unreadExchangeIds.begin(); it != m_unreadExchangeIds.end();) {
        if (alive.contains(*it))
            ++it;
        else
            it = m_unreadExchangeIds.erase(it);
    }
    m_unread = chatUnreadCount(m_store) + m_unreadExchangeIds.size();
    emit peersChanged();
    emit sessionsChanged();
    emit exchangesChanged();
}

void AwayService::testConnection()
{
    if (m_testing.exchange(true))
        return;
    m_testStatus = QStringLiteral("正在测试连接…");
    emit configChanged();
    if (m_testThread.joinable())
        m_testThread.join();
    m_testThread = std::thread([this]() {
        AwayAgentConfig config = AwayAgent::loadConfig(Settings::configDir());
        config.timeoutMs = 10000;
        config.maxRetries = 0;
        QString error;
        QString status;
        if (!AwayAgent::isConfigured(config, &error)) {
            status = error;
        } else {
            QJsonObject body;
            body.insert(QStringLiteral("model"), config.model);
            QJsonArray messages;
            QJsonObject message;
            message.insert(QStringLiteral("role"), QStringLiteral("user"));
            message.insert(QStringLiteral("content"), QStringLiteral("ping"));
            messages.append(message);
            body.insert(QStringLiteral("messages"), messages);
            body.insert(QStringLiteral("stream"), false);
            body.insert(QStringLiteral("max_tokens"), 16);
            const AwayLlmResponse response = AwayAgent::callLlm(config, body);
            if (response.ok) {
                status = QStringLiteral("连接成功（HTTP %1，%2 ms）")
                             .arg(response.httpStatus)
                             .arg(response.elapsedMs);
            } else {
                status = response.errorMessage.isEmpty() ? QStringLiteral("连接失败")
                                                         : QStringLiteral("连接失败：%1").arg(response.errorMessage);
            }
        }
        QMetaObject::invokeMethod(
            this,
            [this, status]() {
                m_testing.store(false);
                m_testStatus = status;
                emit configChanged();
            },
            Qt::QueuedConnection);
    });
}

void AwayService::stopAndCancel()
{
    m_requestCancel.store(true);
    if (enabled())
        setEnabled(false);
}

void AwayService::shutdown()
{
    QElapsedTimer traceTimer;
    traceTimer.start();
    awayShutdownTrace(QStringLiteral("shutdown begin"));
    m_requestCancel.store(true);
    m_listenStop.store(true);
    if (m_listenThread.joinable())
        m_listenThread.join();
    awayShutdownTrace(QStringLiteral("shutdown listenJoined +%1ms").arg(traceTimer.elapsed()));
    stopChatWorker();
    awayShutdownTrace(QStringLiteral("shutdown chatStopped +%1ms").arg(traceTimer.elapsed()));
    m_listenActive.store(false);
    m_listening = false;
    if (m_requestThread.joinable())
        m_requestThread.join();
    m_requestBusy.store(false);
    awayShutdownTrace(QStringLiteral("shutdown requestJoined +%1ms").arg(traceTimer.elapsed()));
    if (m_testThread.joinable())
        m_testThread.join();
    m_testing.store(false);
    awayShutdownTrace(QStringLiteral("shutdown end +%1ms").arg(traceTimer.elapsed()));
}

void AwayService::postState(const QString &state, const QString &status, const QString &error)
{
    QMetaObject::invokeMethod(
        this,
        [this, state, status, error]() {
            m_state = state;
            m_status = status;
            m_error = error;
            m_listening = (state == QLatin1String("listening"));
            if (state == QLatin1String("stopped") || state == QLatin1String("error")
                || state == QLatin1String("starting")) {
                m_hotspotActive = false;
                m_hotspotSsid.clear();
            }
            emit stateChanged();
        },
        Qt::QueuedConnection);
}

void AwayService::startListening()
{
    if (m_listenThread.joinable()) {
        if (m_listenActive.load())
            return;
        m_listenThread.join();
    }
    startChatWorker();
    m_listenStop.store(false);
    m_state = QStringLiteral("starting");
    m_status = QStringLiteral("正在开启消息接收…");
    m_error.clear();
    m_listening = false;
    m_hotspotActive = false;
    m_hotspotSsid.clear();
    emit stateChanged();
    m_listenThread = std::thread([this]() { listenWorker(); });
}

void AwayService::stopListening()
{
    m_listenStop.store(true);
    if (m_listenThread.joinable())
        m_listenThread.join();
    stopChatWorker();
    m_listenActive.store(false);
    m_listening = false;
    m_hotspotActive = false;
    m_hotspotSsid.clear();
}

void AwayService::startChatWorker()
{
    if (m_chatThread.joinable())
        return;
    m_chatStop.store(false);
    m_chatThread = std::thread([this]() { chatWorker(); });
}

void AwayService::stopChatWorker()
{
    m_chatStop.store(true);
    {
        std::lock_guard<std::mutex> lock(m_chatMutex);
        m_chatWake = true;
    }
    m_chatCv.notify_all();
    if (m_chatThread.joinable())
        m_chatThread.join();
}

void AwayService::notifyChatWorker()
{
    {
        std::lock_guard<std::mutex> lock(m_chatMutex);
        m_chatWake = true;
    }
    m_chatCv.notify_all();
}

void AwayService::enqueueCourier(const CourierTask &task)
{
    {
        std::lock_guard<std::mutex> lock(m_chatMutex);
        m_courierQueue.push_back(task);
        m_chatWake = true;
    }
    m_chatCv.notify_all();
}

void AwayService::emitChatUpdated()
{
    QMetaObject::invokeMethod(
        this,
        [this]() {
            {
                QMutexLocker lock(&awayFileMutex());
                QString warning;
                m_store.load(&warning);
            }
            m_unread = chatUnreadCount(m_store);
            emit sessionsChanged();
            emit exchangesChanged();
            emit stateChanged();
        },
        Qt::QueuedConnection);
}

void AwayService::enqueueSend(const QString &sessionId, const QString &messageId)
{
    {
        std::lock_guard<std::mutex> lock(m_chatMutex);
        m_sendQueue.emplace_back(sessionId, messageId);
        m_chatWake = true;
    }
    m_chatCv.notify_all();
}

void AwayService::chatWorker()
{
    ApartmentScope apartment;
    ExecutionStateGuard powerGuard;
    while (!m_chatStop.load()) {
        CourierTask courierTask;
        bool hasCourier = false;
        std::pair<QString, QString> sendTask;
        bool hasSend = false;
        {
            std::unique_lock<std::mutex> lock(m_chatMutex);
            if (m_courierQueue.empty() && m_sendQueue.empty()) {
                m_chatCv.wait(lock, [this]() {
                    return m_chatStop.load() || m_chatWake || !m_courierQueue.empty()
                           || !m_sendQueue.empty();
                });
                m_chatWake = false;
            }
            if (m_chatStop.load())
                break;
            if (!m_courierQueue.empty()) {
                courierTask = m_courierQueue.front();
                m_courierQueue.pop_front();
                hasCourier = true;
            } else if (!m_sendQueue.empty()) {
                sendTask = m_sendQueue.front();
                m_sendQueue.pop_front();
                hasSend = true;
            }
        }
        if (hasCourier)
            runCourierTask(courierTask);
        else if (hasSend)
            deliverOutgoingMessage(sendTask.first, sendTask.second);
    }
}

bool AwayService::deliverOutgoingMessage(const QString &sessionId, const QString &messageId)
{
    const QString configDir = Settings::configDir();
    AwayChatSession session;
    AwayChatMessage message;
    bool found = false;
    {
        QMutexLocker lock(&awayFileMutex());
        AwayStore store(configDir);
        QString warning;
        store.load(&warning);
        const AwayChatSession *s = store.findSession(sessionId);
        if (!s)
            return false;
        const AwayChatMessage *m = findMessage(*s, messageId);
        if (!m || m->sender != QLatin1String("me") || m->status == QLatin1String("delivered"))
            return false;
        session = *s;
        message = *m;
        found = true;
    }
    if (!found)
        return false;
    QStringList attachFiles;
    for (const QJsonValue &value : message.extra.value(QStringLiteral("pendingFiles")).toArray()) {
        if (value.isString() && !value.toString().trimmed().isEmpty())
            attachFiles.push_back(value.toString());
    }
    QVector<AwayProtocol::AwayTransfer> transfers;
    QString error;
    const QString reasoning = message.extra.value(QStringLiteral("reasoning")).toString();
    const bool ok = deliverChatPacket(configDir, session.peerDeviceId, session.id,
                                      session.createdAt, message.id, message.via, message.text,
                                      reasoning, message.actions, attachFiles, &m_chatStop,
                                      &transfers, &error);
    {
        QMutexLocker lock(&awayFileMutex());
        AwayStore store(configDir);
        QString warning;
        store.load(&warning);
        AwayChatSession *s = store.findSessionMutable(sessionId);
        AwayChatMessage *m = findMutableMessage(s, messageId);
        if (m) {
            m->status = ok ? QStringLiteral("delivered") : QStringLiteral("failed");
            if (ok) {
                m->transfers = transfers;
                m->extra.remove(QStringLiteral("pendingFiles"));
            }
            if (s)
                s->updatedAt = isoNowUtc();
            store.save();
        }
    }
    emitChatUpdated();
    return ok;
}

void AwayService::runCourierTask(const CourierTask &task)
{
    // Ends the /events tape even when an early return happens (no-op for
    // sessions without a tape, i.e. PC peers).
    ScopeExit intendTapeGuard{[this, sessionId = task.sessionId]() { intendTapeDone(sessionId); }};
    const QString configDir = Settings::configDir();
    const bool courierOn =
        QSettings(Settings::configFile(), QSettings::IniFormat)
            .value(QStringLiteral("away.enabled"), false)
            .toBool();
    if (!courierOn)
        return;
    AwayAgentConfig config = AwayAgent::loadConfig(configDir);
    if (m_testTransport)
        config.transport = m_testTransport;
    if (!config.transport && !AwayAgent::isConfigured(config, nullptr))
        return;

    AwayChatSession snapshot;
    bool found = false;
    {
        QMutexLocker lock(&awayFileMutex());
        AwayStore store(configDir);
        QString warning;
        store.load(&warning);
        const AwayChatSession *s = store.findSession(task.sessionId);
        if (s) {
            snapshot = *s;
            found = true;
        }
    }
    if (!found)
        return;
    const bool httpChannel =
        snapshot.extra.value(QStringLiteral("channel")).toString() == QLatin1String("http")
        || IntendProtocol::isPhonePeerId(snapshot.peerDeviceId);
    QVector<AwayChatMessage> history;
    bool included = false;
    for (const AwayChatMessage &message : snapshot.messages) {
        history.push_back(message);
        if (message.id == task.messageId) {
            included = true;
            break;
        }
    }
    if (!included || history.isEmpty())
        return;
    const AwayChatMessage &last = history.last();
    if (last.sender != QLatin1String("peer") || last.via != QLatin1String("human"))
        return;

    QStringList queuedFiles;
    AwayToolContext context;
    context.configDir = configDir;
    context.exchangeId = task.sessionId;
    context.peer = snapshot.peerName.isEmpty() ? snapshot.peerDeviceId : snapshot.peerName;
    context.backupBeforeWrite = config.backupBeforeWrite;
    context.queueSendFiles = [&queuedFiles](const QStringList &paths) -> QString {
        queuedFiles.append(paths);
        return QString();
    };

    const QString now = isoNowUtc();
    const QString replyId = AwayProtocol::generateId();
    // Peer streaming: publish a snapshot state for the streaming thread that
    // opens a chatStream connection to the peer and pushes `chatDelta` frames
    // while the model generates; the same connection then carries the final
    // `chat` envelope (ACKed) and replaces the peer's live bubble. Any stream
    // failure falls back to the existing reliable deliverOutgoingMessage path.
    std::shared_ptr<ChatStreamShared> streamState = std::make_shared<ChatStreamShared>();
    streamState->latest.sessionId = task.sessionId;
    streamState->latest.messageId = replyId;
    streamState->latest.sessionCreatedAt = snapshot.createdAt;
    streamState->latest.via = QStringLiteral("courier");
    ChatStreamResult streamResult;
    std::thread streamThread;
    if (!config.transport && !httpChannel) {
        streamThread = std::thread([configDir, peerDeviceId = snapshot.peerDeviceId, streamState,
                                    &streamResult, this]() {
            streamResult = deliverChatStream(configDir, peerDeviceId, streamState, &m_chatStop);
        });
    }
    auto finishStream = [&streamThread]() {
        if (streamThread.joinable())
            streamThread.join();
    };
    ScopeExit streamJoinGuard{finishStream};

    // Local streaming: publish a live bubble while the model streams.
    QMetaObject::invokeMethod(
        this,
        [this, sessionId = task.sessionId, replyId, now]() {
            m_liveReply.clear();
            m_liveReply.insert(QStringLiteral("sessionId"), sessionId);
            m_liveReply.insert(QStringLiteral("messageId"), replyId);
            m_liveReply.insert(QStringLiteral("text"), QString());
            m_liveReply.insert(QStringLiteral("reasoning"), QString());
            m_liveReply.insert(QStringLiteral("actions"), QVariantList());
            m_liveReply.insert(QStringLiteral("at"), now);
            emit liveReplyChanged();
        },
        Qt::QueuedConnection);
    if (httpChannel) {
        QJsonObject live;
        live.insert(QStringLiteral("type"), QStringLiteral("live"));
        QJsonObject content;
        content.insert(QStringLiteral("messageId"), replyId);
        content.insert(QStringLiteral("text"), QString());
        content.insert(QStringLiteral("reasoning"), QString());
        content.insert(QStringLiteral("actions"), QJsonArray());
        content.insert(QStringLiteral("at"), now);
        live.insert(QStringLiteral("content"), content);
        intendTapeAppend(task.sessionId, live);
    }
    config.onStream = [this, replyId, streamState, httpChannel,
                       tapeSession = task.sessionId](const AwayStreamSnapshot &snapshot) {
        {
            std::lock_guard<std::mutex> lock(streamState->mutex);
            streamState->latest.text = snapshot.content;
            streamState->latest.reasoning = snapshot.reasoning;
            streamState->latest.actions = snapshot.actions;
            ++streamState->version;
        }
        streamState->cv.notify_all();
        if (httpChannel) {
            QJsonObject live;
            live.insert(QStringLiteral("type"), QStringLiteral("live"));
            QJsonObject content;
            content.insert(QStringLiteral("messageId"), replyId);
            content.insert(QStringLiteral("text"), snapshot.content);
            content.insert(QStringLiteral("reasoning"), snapshot.reasoning);
            QJsonArray tapeActions;
            for (const AwayProtocol::AwayAction &action : snapshot.actions)
                tapeActions.append(intendActionJson(action));
            content.insert(QStringLiteral("actions"), tapeActions);
            content.insert(QStringLiteral("at"), isoNowUtc());
            live.insert(QStringLiteral("content"), content);
            intendTapeAppend(tapeSession, live);
        }
        QVariantList actionList;
        actionList.reserve(snapshot.actions.size());
        for (const AwayProtocol::AwayAction &action : snapshot.actions)
            actionList.push_back(actionToVariantMap(action));
        QMetaObject::invokeMethod(
            this,
            [this, replyId, text = snapshot.content, reasoning = snapshot.reasoning,
             actionList]() {
                if (m_liveReply.value(QStringLiteral("messageId")).toString() != replyId)
                    return;
                m_liveReply.insert(QStringLiteral("text"), text);
                m_liveReply.insert(QStringLiteral("reasoning"), reasoning);
                m_liveReply.insert(QStringLiteral("actions"), actionList);
                emit liveReplyChanged();
            },
            Qt::QueuedConnection);
    };
    const AwayHandlerReply reply = AwayAgent::handleChat(history, context, config);
    QMetaObject::invokeMethod(
        this,
        [this, replyId]() {
            if (m_liveReply.value(QStringLiteral("messageId")).toString() != replyId)
                return;
            m_liveReply.clear();
            emit liveReplyChanged();
        },
        Qt::QueuedConnection);
    QString replyText = reply.reply.trimmed();
    if (replyText.isEmpty()) {
        if (!reply.ok)
            replyText = reply.errorMessage.trimmed();
        if (replyText.isEmpty())
            replyText = QStringLiteral("信使处理失败");
    }
    if (replyText.size() > 8000)
        replyText = replyText.left(7999) + QChar(0x2026);
    const QVector<AwayProtocol::AwayAction> finalActions =
        reply.actions.size() > 200 ? reply.actions.mid(reply.actions.size() - 200)
                                   : reply.actions;
    const QString finalReasoning = reply.reasoning.trimmed().left(8000);
    {
        std::lock_guard<std::mutex> lock(streamState->mutex);
        streamState->finalPacket.sessionId = task.sessionId;
        streamState->finalPacket.messageId = replyId;
        streamState->finalPacket.sessionCreatedAt = snapshot.createdAt;
        streamState->finalPacket.via = QStringLiteral("courier");
        streamState->finalPacket.text = replyText;
        streamState->finalPacket.reasoning = finalReasoning;
        streamState->finalPacket.actions = finalActions;
        streamState->attachFiles = queuedFiles;
        streamState->finished = true;
    }
    streamState->cv.notify_all();
    finishStream();
    const bool streamDelivered = streamResult.delivered;

    // HTTP phone sessions: send_files becomes tickets + cards on the final
    // message (no Away offer/DATA delivery; transfers are recorded when the
    // phone actually downloads the ticket).
    QJsonArray ticketCards;
    if (httpChannel) {
        IntendStore intend(configDir);
        for (const QString &path : queuedFiles) {
            QString ticketError;
            const IntendTicket ticket =
                intend.createTicket(task.sessionId, replyId, path, &ticketError);
            if (ticket.id.isEmpty())
                continue;
            QJsonObject card;
            card.insert(QStringLiteral("id"), ticket.id);
            card.insert(QStringLiteral("name"), ticket.name);
            card.insert(QStringLiteral("size"), double(ticket.size));
            card.insert(QStringLiteral("sha256"), QJsonValue());
            ticketCards.append(card);
            intend.appendAudit(QStringLiteral("ticket_create"), QStringLiteral("ok"),
                               ticket.name, ticket.path, ticket.size);
            intendHashTicketAsync(configDir, ticket.id, ticket.path);
        }
    }

    QJsonObject finalMessageJson;
    {
        QMutexLocker lock(&awayFileMutex());
        AwayStore store(configDir);
        QString warning;
        store.load(&warning);
        AwayChatSession *s = store.findSessionMutable(task.sessionId);
        if (!s)
            return;
        AwayChatMessage message;
        message.id = replyId;
        message.sender = QStringLiteral("me");
        message.via = QStringLiteral("courier");
        message.text = replyText;
        message.at = now;
        message.status = httpChannel
                             ? QStringLiteral("delivered")
                             : (streamDelivered ? QStringLiteral("delivered")
                                                : QStringLiteral("sending"));
        message.unread = false;
        message.actions = finalActions;
        if (!finalReasoning.isEmpty())
            message.extra.insert(QStringLiteral("reasoning"), finalReasoning);
        if (httpChannel) {
            message.extra.insert(QStringLiteral("channel"), QStringLiteral("http"));
            if (!ticketCards.isEmpty())
                message.extra.insert(QStringLiteral("tickets"), ticketCards);
        } else if (streamDelivered) {
            message.transfers = streamResult.transfers;
        } else if (!queuedFiles.isEmpty()) {
            QJsonArray files;
            for (const QString &path : queuedFiles)
                files.append(path);
            message.extra.insert(QStringLiteral("pendingFiles"), files);
        }
        s->messages.push_back(message);
        s->updatedAt = now;
        store.save();
        finalMessageJson = AwayStore::chatMessageToJson(message);
    }
    emitChatUpdated();
    if (httpChannel) {
        QJsonObject event;
        event.insert(QStringLiteral("type"), QStringLiteral("message"));
        event.insert(QStringLiteral("content"), finalMessageJson);
        intendTapeAppend(task.sessionId, event);
        return; // intendTapeGuard appends the done event
    }
    if (!streamDelivered)
        deliverOutgoingMessage(task.sessionId, replyId);
}

void AwayService::listenWorker()
{
    m_listenActive.store(true);
    ScopeExit aliveGuard{[this]() { m_listenActive.store(false); }};
    ApartmentScope apartment;
    ExecutionStateGuard powerGuard;
    const QString configDir = Settings::configDir();
    NearbyStore nearby(configDir);
    QString warning;
    nearby.load(&warning);
    AwayStore store(configDir);
    store.load(&warning);
    if (store.markOpenExchangesInterrupted() > 0)
        store.save();
    // Crash recovery first: never start listening/hotspot on top of a stale
    // hotspot snapshot left by an earlier killed process.
    {
        QString recoverError;
        if (recoverHotspotBackup(nearby, &recoverError)) {
            store.appendAudit(QStringLiteral("local"), QString(), QStringLiteral("hotspot_recover"),
                              QString(), recoverError.isEmpty(), 0, recoverError);
        }
    }

    const QString configuredRecv =
        QSettings(Settings::configFile(), QSettings::IniFormat)
            .value(QStringLiteral("away.receiveDir"))
            .toString()
            .trimmed();
    const QString recvDir = configuredRecv.isEmpty() ? defaultReceiveDir() : configuredRecv;
    QDir().mkpath(recvDir);

    const bool hotspotRequested =
        m_settings ? m_settings->awayHotspotFallback()
                   : QSettings(Settings::configFile(), QSettings::IniFormat)
                         .value(QStringLiteral("away.hotspotFallback"), true)
                         .toBool();

    HotspotController::Backup original;
    bool originalCaptured = false;
    bool backupSaved = false;
    bool hotspotStarted = false;
    NearbyBleAdvertiser ble;
    bool bleRunning = false;
    QString hotspotToken;
    QString hotspotSsid;
    QString hotspotIp;
    QString hotspotError;
    bool cleaned = false;
    auto cleanupHotspot = [&]() {
        if (cleaned)
            return;
        cleaned = true;
        awayShutdownTrace(QStringLiteral("cleanupHotspot begin hotspotStarted=%1 ble=%2 origValid=%3 wasOn=%4")
                              .arg(hotspotStarted ? 1 : 0)
                              .arg(bleRunning ? 1 : 0)
                              .arg(originalCaptured && original.valid ? 1 : 0)
                              .arg(originalCaptured && original.wasOn ? 1 : 0));
        QElapsedTimer cleanupTimer;
        cleanupTimer.start();
        if (bleRunning) {
            ble.stop();
            bleRunning = false;
            awayShutdownTrace(QStringLiteral("cleanupHotspot bleStop +%1ms").arg(cleanupTimer.elapsed()));
        }
        if (originalCaptured && original.valid) {
            HotspotController::restoreAccessPoint(original, nullptr);
            awayShutdownTrace(QStringLiteral("cleanupHotspot restoreAp +%1ms").arg(cleanupTimer.elapsed()));
            originalCaptured = false;
        }
        if (backupSaved) {
            nearby.clearHotspotBackup();
            backupSaved = false;
        }
        QMetaObject::invokeMethod(
            this,
            [this]() {
                m_hotspotActive = false;
                m_hotspotSsid.clear();
                emit stateChanged();
            },
            Qt::QueuedConnection);
    };
    ScopeExit hotspotGuard{cleanupHotspot};

    if (hotspotRequested) {
        if (m_nearbyBusyChecker && m_nearbyBusyChecker()) {
            hotspotError = QStringLiteral("附近传输正在使用移动热点，热点兜底未启动");
        } else {
            QString capError;
            original = HotspotController::captureBackup(&capError);
            if (!original.valid) {
                hotspotError = capError.isEmpty()
                                   ? QStringLiteral("当前设备不支持移动热点或没有可用的网络连接")
                                   : capError;
            } else {
                originalCaptured = true;
                NearbyHotspotBackup backup;
                backup.active = true;
                backup.wasOn = original.wasOn;
                backup.ssid = original.ssid;
                backup.passphrase = original.passphrase;
                if (!nearby.saveHotspotBackup(backup, &capError)) {
                    originalCaptured = false;
                    hotspotError = capError.isEmpty()
                                       ? QStringLiteral("无法写入 nearby-hotspot-backup.json")
                                       : capError;
                } else {
                    backupSaved = true;
                    hotspotToken =
                        NearbyCrypto::generateToken(NearbyProtocol::kSsidTokenLength);
                    hotspotSsid = NearbyProtocol::makeSsid(hotspotToken);
                    const QString passphrase =
                        NearbyProtocol::deriveHotspotPassphrase(hotspotToken);
                    if (hotspotToken.isEmpty()
                        || !HotspotController::configureAccessPoint(hotspotSsid, passphrase,
                                                                    &capError)
                        || !HotspotController::startTethering(&capError)) {
                        hotspotError = capError.isEmpty() ? QStringLiteral("启动移动热点失败")
                                                          : capError;
                    } else {
                        hotspotStarted = true;
                        HotspotController::waitForState(true, 10000, nullptr);
                        hotspotIp = HotspotController::hotspotIpv4();
                        const bool bleEnabled =
                            QSettings(Settings::configFile(), QSettings::IniFormat)
                                .value(QStringLiteral("nearby.bleRendezvous"), true)
                                .toBool();
                        if (bleEnabled) {
                            QJsonObject payload;
                            payload.insert(QStringLiteral("v"), NearbyProtocol::kVersion);
                            payload.insert(QStringLiteral("deviceId"), nearby.deviceId());
                            payload.insert(QStringLiteral("name"), nearby.name());
                            payload.insert(QStringLiteral("token"), hotspotToken);
                            payload.insert(QStringLiteral("ssid"), hotspotSsid);
                            payload.insert(QStringLiteral("pass"), passphrase);
                            payload.insert(QStringLiteral("host"), hotspotIp);
                            payload.insert(QStringLiteral("port"),
                                           int(AwayProtocol::kTcpPort));
                            payload.insert(QStringLiteral("state"),
                                           QStringLiteral("listening"));
                            QString bleError;
                            bleRunning = ble.start(
                                QJsonDocument(payload).toJson(QJsonDocument::Compact), &bleError);
                        }
                        QMetaObject::invokeMethod(
                            this,
                            [this, ssid = hotspotSsid]() {
                                m_hotspotActive = true;
                                m_hotspotSsid = ssid;
                                emit stateChanged();
                            },
                            Qt::QueuedConnection);
                    }
                }
                if (!hotspotStarted) {
                    if (originalCaptured && original.valid) {
                        HotspotController::restoreAccessPoint(original, nullptr);
                        originalCaptured = false;
                    }
                    if (backupSaved) {
                        nearby.clearHotspotBackup();
                        backupSaved = false;
                    }
                }
            }
        }
        if (!hotspotError.isEmpty()) {
            store.appendAudit(QStringLiteral("local"), QString(), QStringLiteral("hotspot_fallback"),
                              QString(), false, 0, hotspotError);
        }
    }

    QTcpServer server;
    // The receive channel is always on while Tender runs, so a transient bind
    // failure (previous instance lingering, TIME_WAIT) must not kill it until
    // the next restart. Keep retrying with capped backoff until stopped.
    bool listenFailureReported = false;
    int listenAttempts = 0;
    while (!m_listenStop.load()) {
        if (server.listen(QHostAddress::AnyIPv4, AwayProtocol::kTcpPort))
            break;
        ++listenAttempts;
        if (!listenFailureReported) {
            listenFailureReported = true;
            postState(QStringLiteral("error"), QStringLiteral("监听失败"),
                      QStringLiteral("端口 %1 被占用或无法监听，正在重试…")
                          .arg(AwayProtocol::kTcpPort));
        }
        const int delayMs = std::min(2000, 250 << std::min(listenAttempts - 1, 3));
        QElapsedTimer backoff;
        backoff.start();
        while (!m_listenStop.load() && backoff.elapsed() < delayMs)
            QThread::msleep(50);
    }
    if (!server.isListening()) {
        if (m_listenStop.load())
            postState(QStringLiteral("stopped"), QStringLiteral("已关闭"));
        return;
    }
    if (hotspotStarted) {
        QMetaObject::invokeMethod(
            this,
            [this, ssid = hotspotSsid]() {
                m_hotspotActive = true;
                m_hotspotSsid = ssid;
                emit stateChanged();
            },
            Qt::QueuedConnection);
    }
    AwayDiscovery::Responder responder;
    QString discoveryError;
    responder.start(nearby.deviceId(), nearby.name(), server.serverPort(), &discoveryError);
    const QString listeningStatus =
        hotspotStarted
            ? QStringLiteral("可接收消息 · 热点 %1 · 等待已信任设备").arg(hotspotSsid)
            : QStringLiteral("可接收消息 · 等待已信任设备");
    postState(QStringLiteral("listening"), listeningStatus, hotspotError);

    AwayProtocol::PeerRateLimiter rateLimiter(60, 600, 4);
    while (!m_listenStop.load()) {
        if (!server.waitForNewConnection(300))
            continue;
        QTcpSocket *socket = server.nextPendingConnection();
        if (!socket)
            continue;
        if (m_listenStop.load()) {
            delete socket;
            break;
        }
        AwaySessionOptions options;
        options.receiveDir = recvDir;
        options.autoAcceptFiles = true;
        options.cancel = &m_listenStop;
        options.rateLimiter = &rateLimiter;
        AwaySession *sessionPtr = nullptr;
        AwaySessionCallbacks callbacks;
        callbacks.onRejected = [&store](const QString &peerDeviceId, const QString &,
                                        const QString &errorCode, const QString &errorMessage) {
            store.appendAudit(peerDeviceId.isEmpty() ? QStringLiteral("unknown") : peerDeviceId,
                              QString(), QStringLiteral("reject"), QString(), false, 0,
                              errorMessage.isEmpty() ? errorCode
                                                     : errorCode + QStringLiteral("：")
                                                           + errorMessage);
        };
        callbacks.onState = [this, &sessionPtr](const QString &state) {
            if (!sessionPtr)
                return;
            const QString peer = sessionPtr->peerName().isEmpty() ? sessionPtr->peerDeviceId()
                                                                 : sessionPtr->peerName();
            QString phase;
            if (state == QLatin1String("awaiting_request"))
                phase = QStringLiteral("已连接");
            else if (state == QLatin1String("handling_request"))
                phase = QStringLiteral("执行中");
            else if (state == QLatin1String("waiting_result"))
                phase = QStringLiteral("等待结果");
            if (phase.isEmpty())
                return;
            QMetaObject::invokeMethod(
                this,
                [this, peer, phase]() {
                    m_activePeer = peer;
                    m_status = QStringLiteral("处理中 · %1 · %2").arg(peer, phase);
                    emit stateChanged();
                },
                Qt::QueuedConnection);
        };
        callbacks.onProgress = [this](const AwayProtocol::Envelope &envelope) {
            const QString text =
                envelope.body.value(QStringLiteral("text")).toString().left(60);
            if (text.isEmpty())
                return;
            QMetaObject::invokeMethod(
                this,
                [this, text]() {
                    const QString peer =
                        m_activePeer.isEmpty() ? QStringLiteral("对端") : m_activePeer;
                    m_status = QStringLiteral("处理中 · %1 · %2").arg(peer, text);
                    emit stateChanged();
                },
                Qt::QueuedConnection);
        };
        QString streamMessageId;
        callbacks.onChatDelta = [this, &streamMessageId](const AwayChatPacket &delta) {
            streamMessageId = delta.messageId;
            QVariantList actionList;
            actionList.reserve(delta.actions.size());
            for (const AwayProtocol::AwayAction &action : delta.actions)
                actionList.push_back(actionToVariantMap(action));
            const QString at = isoNowUtc();
            QMetaObject::invokeMethod(
                this,
                [this, sessionId = delta.sessionId, messageId = delta.messageId,
                 peerDeviceId = delta.peerDeviceId, peerName = delta.peerName, text = delta.text,
                 reasoning = delta.reasoning, actionList, at]() {
                    m_remoteLiveReply.clear();
                    m_remoteLiveReply.insert(QStringLiteral("sessionId"), sessionId);
                    m_remoteLiveReply.insert(QStringLiteral("messageId"), messageId);
                    m_remoteLiveReply.insert(QStringLiteral("peerDeviceId"), peerDeviceId);
                    m_remoteLiveReply.insert(QStringLiteral("peerName"), peerName);
                    m_remoteLiveReply.insert(QStringLiteral("text"), text);
                    m_remoteLiveReply.insert(QStringLiteral("reasoning"), reasoning);
                    m_remoteLiveReply.insert(QStringLiteral("actions"), actionList);
                    m_remoteLiveReply.insert(QStringLiteral("at"), at);
                    emit remoteLiveReplyChanged();
                },
                Qt::QueuedConnection);
        };
        AwaySession session(nearby, options, callbacks);
        sessionPtr = &session;
        AwayListenOutcome outcome;
        const AwayAgentConfig agentConfig = AwayAgent::loadConfig(configDir);
        const bool ok = session.runExecutor(
            socket, makeAgentHandler(agentConfig, configDir), &outcome);
        sessionPtr = nullptr;
        delete socket;
        if (!streamMessageId.isEmpty()) {
            QMetaObject::invokeMethod(
                this,
                [this, messageId = streamMessageId]() {
                    if (m_remoteLiveReply.value(QStringLiteral("messageId")).toString()
                        != messageId)
                        return;
                    m_remoteLiveReply.clear();
                    emit remoteLiveReplyChanged();
                },
                Qt::QueuedConnection);
        }
        if (outcome.chatReceived) {
            const AwayChatPacket packet = outcome.chat;
            bool isNew = false;
            {
                QMutexLocker lock(&awayFileMutex());
                AwayStore chatStore(configDir);
                QString w;
                chatStore.load(&w);
                AwayChatSession *sess = chatStore.findSessionMutable(packet.sessionId);
                if (!sess) {
                    AwayChatSession created;
                    created.id = packet.sessionId;
                    created.peerDeviceId = packet.peerDeviceId;
                    created.peerName = packet.peerName;
                    created.createdAt = packet.sessionCreatedAt.isEmpty()
                                            ? isoNowUtc()
                                            : packet.sessionCreatedAt;
                    created.updatedAt = isoNowUtc();
                    chatStore.upsertSession(created);
                    sess = chatStore.findSessionMutable(packet.sessionId);
                }
                if (sess) {
                    bool exists = false;
                    for (const AwayChatMessage &message : sess->messages) {
                        if (message.id == packet.messageId) {
                            exists = true;
                            break;
                        }
                    }
                    if (!exists) {
                        AwayChatMessage message;
                        message.id = packet.messageId;
                        message.sender = QStringLiteral("peer");
                        message.via = packet.via;
                        message.text = packet.text;
                        message.at = isoNowUtc();
                        message.status = QStringLiteral("delivered");
                        message.unread = true;
                        message.transfers = packet.transfers;
                        message.actions = packet.actions;
                        if (!packet.reasoning.isEmpty())
                            message.extra.insert(QStringLiteral("reasoning"),
                                                 packet.reasoning);
                        sess->messages.push_back(message);
                        isNew = true;
                    }
                    if (!packet.peerName.isEmpty())
                        sess->peerName = packet.peerName;
                    sess->updatedAt = isoNowUtc();
                    chatStore.enforceSessionLimit();
                    chatStore.save();
                }
            }
            QMetaObject::invokeMethod(
                this,
                [this]() {
                    m_activePeer.clear();
                    if (m_state == QLatin1String("listening") && !m_listenStop.load()) {
                        m_status = (m_hotspotActive && !m_hotspotSsid.isEmpty())
                                       ? QStringLiteral("可接收消息 · 热点 %1").arg(m_hotspotSsid)
                                       : QStringLiteral("可接收消息 · 等待已信任设备");
                    }
                    emit stateChanged();
                },
                Qt::QueuedConnection);
            if (isNew) {
                emitChatUpdated();
                QMetaObject::invokeMethod(
                    this,
                    [this, sessionId = packet.sessionId, messageId = packet.messageId,
                     peerDeviceId = packet.peerDeviceId, peerName = packet.peerName,
                     text = packet.text, via = packet.via]() {
                        emit peerMessageReceived(sessionId, messageId, peerDeviceId,
                                                 peerName, text, via);
                    },
                    Qt::QueuedConnection);
                acceptIncomingHumanChat(packet.sessionId, packet.messageId, packet.peerDeviceId,
                                        packet.peerName, packet.text, packet.via, false);
            }
            continue;
        }
        const bool recorded = ok && outcome.handledCount > 0;
        QString summary;
        QString peer;
        QString exchangeId;
        if (recorded) {
            const AwayExchange exchange =
                makeExchangeRecord(outcome.request, QStringLiteral("executor"), agentConfig);
            saveExchangeRecord(store, exchange);
            exchangeId = exchange.id;
            summary = exchange.summary;
            peer = exchange.peerName.isEmpty() ? exchange.peerDeviceId : exchange.peerName;
        }
        const bool stopped = m_listenStop.load();
        QMetaObject::invokeMethod(
            this,
            [this, recorded, stopped, summary, peer, exchangeId, hotspotStarted, hotspotSsid]() {
                m_activePeer.clear();
                {
                    QMutexLocker lock(&awayFileMutex());
                    QString w;
                    m_store.load(&w);
                }
                if (recorded) {
                    if (!exchangeId.isEmpty())
                        m_unreadExchangeIds.insert(exchangeId);
                    m_unread = m_unreadExchangeIds.size();
                    if (!stopped)
                        m_status = QStringLiteral("可接收消息 · 最后：%1 · %2").arg(peer, summary);
                } else if (!stopped && m_state == QLatin1String("listening")) {
                    m_status = hotspotStarted
                                   ? QStringLiteral("可接收消息 · 热点 %1 · 等待已信任设备")
                                         .arg(hotspotSsid)
                                   : QStringLiteral("可接收消息 · 等待已信任设备");
                }
                emit exchangesChanged();
                emit sessionsChanged();
                emit stateChanged();
            },
            Qt::QueuedConnection);
    }
    responder.stop();
    server.close();
    cleanupHotspot();
    postState(QStringLiteral("stopped"), QStringLiteral("已关闭"));
}

void AwayService::sendRequest(const QString &peerIdOrName, const QString &text)
{
    bool expected = false;
    if (!m_requestBusy.compare_exchange_strong(expected, true)) {
        m_error = QStringLiteral("已有请求进行中");
        emit stateChanged();
        return;
    }
    if (m_requestThread.joinable())
        m_requestThread.join();
    m_requestCancel.store(false);
    m_error.clear();
    m_notice.clear();
    m_activePeer = peerIdOrName;
    m_status = QStringLiteral("请求中 · %1").arg(peerIdOrName);
    emit stateChanged();
    m_requestThread = std::thread([this, peerIdOrName, text]() {
        requestWorker(peerIdOrName, text);
    });
}

void AwayService::requestWorker(QString peer, QString text, bool intendMode)
{
    ApartmentScope apartment;
    ExecutionStateGuard powerGuard;
    auto finish = [this, intendMode](bool ok, const QString &error, const QString &summary,
                                     bool recorded, const QString &exchangeId) {
        QMetaObject::invokeMethod(
            this,
            [this, ok, error, summary, recorded, exchangeId, intendMode]() {
                m_requestBusy.store(false);
                m_activePeer.clear();
                m_error = error;
                m_status = ok
                    ? summary
                    : (error.isEmpty() ? QStringLiteral("请求失败") : error);
                if (ok && !recorded && !summary.trimmed().isEmpty())
                    m_notice = summary.trimmed();
                else
                    m_notice.clear();
                QString w;
                m_store.load(&w);
                if (recorded && !exchangeId.isEmpty())
                    m_unreadExchangeIds.insert(exchangeId);
                m_unread = m_unreadExchangeIds.size();
                emit exchangesChanged();
                emit stateChanged();
                if (intendMode) {
                    intendRequestPushStatus(m_status);
                    std::lock_guard<std::mutex> jobLock(m_intendReqMutex);
                    m_intendReqJob.done = true;
                    QJsonObject result;
                    result.insert(QStringLiteral("ok"), ok);
                    result.insert(QStringLiteral("summary"), summary);
                    result.insert(QStringLiteral("error"), error);
                    result.insert(QStringLiteral("exchangeId"), exchangeId);
                    m_intendReqJob.result = result;
                }
            },
            Qt::QueuedConnection);
    };

    const QString configDir = Settings::configDir();
    NearbyStore nearby(configDir);
    QString warning;
    nearby.load(&warning);
    AwayStore store(configDir);
    store.load(&warning);
    AwayAgentConfig agentConfig = AwayAgent::loadConfig(configDir);
    if (m_testTransport)
        agentConfig.transport = m_testTransport;

    auto performRequest = [&](const QString &peerSpec, const QString &requestText,
                              AwayRequestOutcome *outcome, bool *ranOut, QString *errorOut,
                              QString *errorCodeOut) {
        if (ranOut)
            *ranOut = false;
        if (outcome)
            *outcome = AwayRequestOutcome();
        if (errorOut)
            errorOut->clear();
        if (errorCodeOut)
            errorCodeOut->clear();
        const QString requested = peerSpec.trimmed().isEmpty() ? peer : peerSpec.trimmed();
        QString targetDeviceId;
        for (const NearbyPeer &item : nearby.trustedPeers()) {
            if (item.deviceId == requested
                || item.name.compare(requested, Qt::CaseInsensitive) == 0) {
                targetDeviceId = item.deviceId;
                break;
            }
        }
        if (targetDeviceId.isEmpty()) {
            if (errorOut)
                *errorOut = QStringLiteral("目标设备不在信任列表中");
            if (errorCodeOut)
                *errorCodeOut = QStringLiteral("target_not_trusted");
            return;
        }

        auto sessionWithHost = [&](const QString &host, quint16 port,
                                   AwayRequestOutcome *out, bool *ranOut2, QString *errorOut2,
                                   QString *codeOut2) {
            if (ranOut2)
                *ranOut2 = false;
            if (out)
                *out = AwayRequestOutcome();
            if (errorOut2)
                errorOut2->clear();
            if (codeOut2)
                codeOut2->clear();
            QTcpSocket socket;
            socket.setProxy(QNetworkProxy::NoProxy);
            socket.connectToHost(host, port);
            if (!socket.waitForConnected(8000)) {
                if (errorOut2)
                    *errorOut2 = QStringLiteral("连接对端失败：%1").arg(socket.errorString());
                if (codeOut2)
                    *codeOut2 = QStringLiteral("connect_failed");
                return;
            }
            AwaySessionOptions options;
            const QSettings recvIni(Settings::configFile(), QSettings::IniFormat);
            const QString configuredRecvDir =
                recvIni.value(QStringLiteral("away.receiveDir")).toString().trimmed();
            options.receiveDir =
                configuredRecvDir.isEmpty() ? defaultReceiveDir() : configuredRecvDir;
            QDir().mkpath(options.receiveDir);
            options.autoAcceptFiles = true;
            options.connectTimeoutMs = 8000;
            options.cancel = &m_requestCancel;
            options.expectedPeerDeviceId = targetDeviceId;
            AwaySessionCallbacks callbacks;
            callbacks.onState = [this, requested, intendMode](const QString &state) {
                QString phase;
                if (state == QLatin1String("waiting_result"))
                    phase = QStringLiteral("等待结果");
                else if (state == QLatin1String("handling_request"))
                    phase = QStringLiteral("对端执行中");
                if (phase.isEmpty())
                    return;
                QMetaObject::invokeMethod(
                    this,
                    [this, requested, phase, intendMode]() {
                        if (!m_requestBusy.load())
                            return;
                        m_status = QStringLiteral("请求中 · %1 · %2").arg(requested, phase);
                        if (intendMode)
                            intendRequestPushStatus(m_status);
                        emit stateChanged();
                    },
                    Qt::QueuedConnection);
            };
            callbacks.onProgress = [this, requested, intendMode](const AwayProtocol::Envelope &envelope) {
                const QString text =
                    envelope.body.value(QStringLiteral("text")).toString().left(60);
                if (text.isEmpty())
                    return;
                QMetaObject::invokeMethod(
                    this,
                    [this, requested, text, intendMode]() {
                        if (!m_requestBusy.load())
                            return;
                        m_status = QStringLiteral("请求中 · %1 · %2").arg(requested, text);
                        if (intendMode)
                            intendRequestPushStatus(m_status);
                        emit stateChanged();
                    },
                    Qt::QueuedConnection);
            };
            AwaySession session(nearby, options, callbacks);
            AwayRequestOutcome localOutcome;
            const bool ran = session.runRequester(&socket, requestText, QJsonArray(),
                                                  QStringList(), &localOutcome);
            if (ran) {
                const AwayExchange exchange =
                    makeExchangeRecord(localOutcome, QStringLiteral("requester"), agentConfig);
                saveExchangeRecord(store, exchange);
            } else {
                localOutcome.error = localOutcome.error.isEmpty()
                                         ? QStringLiteral("请求失败")
                                         : localOutcome.error;
                const QString rejectCode = localOutcome.errorCode;
                if (rejectCode == QStringLiteral("untrusted")
                    || rejectCode == QStringLiteral("peer_mismatch")
                    || rejectCode == QStringLiteral("handshake_failed")
                    || rejectCode == QStringLiteral("rate_limited")) {
                    store.appendAudit(targetDeviceId, QString(), QStringLiteral("reject"),
                                      QString(), false, 0,
                                      rejectCode + QStringLiteral("：") + localOutcome.error);
                }
                if (errorOut2)
                    *errorOut2 = localOutcome.error;
                if (codeOut2)
                    *codeOut2 = localOutcome.errorCode;
            }
            if (out)
                *out = localOutcome;
            if (ranOut2)
                *ranOut2 = ran;
        };

        const QVector<AwayDiscoveredPeer> peers = AwayDiscovery::findPeers(
            nearby.deviceId(), 1500, 2, &m_requestCancel, AwayProtocol::kUdpPort, true);
        for (const AwayDiscoveredPeer &candidate : peers) {
            if (candidate.deviceId != targetDeviceId)
                continue;
            sessionWithHost(candidate.host, candidate.tcpPort, outcome, ranOut, errorOut,
                            errorCodeOut);
            return;
        }

        // Same-LAN discovery failed: fall back to joining a Tender-* hotspot
        // (Away listener with hotspot fallback enabled), verify the peer
        // identity inside the handshake, and restore the original Wi-Fi after.
        const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + 8000;
        const NearbyWifiSaved savedWifi = NearbyDiscovery::captureCurrentWifi();
        bool wifiSwitched = false;
        ScopeExit wifiGuard{[&]() {
            if (wifiSwitched && savedWifi.valid) {
                QString restoreError;
                NearbyDiscovery::reconnectSavedWifi(savedWifi, 6000, &restoreError);
            }
        }};
        QStringList tried;
        QString lastError;
        QString lastCode = QStringLiteral("peer_not_found");
        while (!m_requestCancel.load() && QDateTime::currentMSecsSinceEpoch() < deadline) {
            const QVector<NearbyWifiNetwork> networks =
                scanAwayHotspotNetworks(deadline, &m_requestCancel, tried);
            if (networks.isEmpty())
                break;
            const NearbyWifiNetwork chosen = networks.first();
            tried.push_back(chosen.ssid);
            const QString token = NearbyProtocol::tokenFromSsid(chosen.ssid);
            if (token.isEmpty())
                continue;
            const QString passphrase = NearbyProtocol::deriveHotspotPassphrase(token);
            const qint64 remaining =
                qMax<qint64>(3000, deadline - QDateTime::currentMSecsSinceEpoch());
            const NearbyJoinResult join = NearbyDiscovery::joinWifi(
                chosen.ssid, passphrase, int(qMin<qint64>(remaining, 15000)));
            if (!join.ok) {
                lastError = join.error;
                lastCode = QStringLiteral("hotspot_join_failed");
                continue;
            }
            wifiSwitched = true;
            const QString host =
                join.gateway.isEmpty() ? QStringLiteral("192.168.137.1") : join.gateway;
            AwayRequestOutcome localOutcome;
            bool ran = false;
            QString err;
            QString code;
            sessionWithHost(host, AwayProtocol::kTcpPort, &localOutcome, &ran, &err, &code);
            if (ran) {
                if (outcome)
                    *outcome = localOutcome;
                if (ranOut)
                    *ranOut = true;
                if (errorOut)
                    *errorOut = err;
                if (errorCodeOut)
                    *errorCodeOut = code;
                return;
            }
            lastError = err;
            lastCode = code;
            if (code != QStringLiteral("peer_mismatch")
                && code != QStringLiteral("untrusted")
                && code != QStringLiteral("handshake_failed")
                && code != QStringLiteral("connect_failed")
                && code != QStringLiteral("rate_limited")) {
                break;
            }
        }
        if (errorOut) {
            *errorOut = lastError.isEmpty()
                            ? QStringLiteral("未在局域网或 Tender 热点发现目标设备（可在对方设置开启移动热点兜底）")
                            : lastError;
        }
        if (errorCodeOut)
            *errorCodeOut = lastCode.isEmpty() ? QStringLiteral("peer_not_found") : lastCode;
    };

    if (agentConfig.transport || AwayAgent::isConfigured(agentConfig, nullptr)) {
        bool recordedAny = false;
        const AwayAgent::AskPeerCallback askPeer =
            [&](const QString &peerArg, const QString &requestText) -> AwayRequestOutcome {
            AwayRequestOutcome outcome;
            bool ran = false;
            QString error;
            QString code;
            performRequest(peerArg, requestText, &outcome, &ran, &error, &code);
            if (ran)
                recordedAny = true;
            if (!ran) {
                outcome.ok = false;
                outcome.error = error;
                outcome.errorCode = code;
            }
            return outcome;
        };
        const AwayRequesterResult turn =
            AwayAgent::runRequesterTurn(text, peer, agentConfig, askPeer);
        if (!turn.askedPeer) {
            if (!turn.ok)
                finish(false,
                       turn.error.isEmpty() ? QStringLiteral("请求失败") : turn.error,
                       QString(), false, QString());
            else
                finish(true, QString(), turn.reply, false, QString());
            return;
        }
        const bool ok = turn.ok && turn.outcome.ok;
        QString error;
        if (!ok) {
            if (!turn.outcome.ok) {
                error = turn.outcome.error.isEmpty() ? turn.error : turn.outcome.error;
                if (error.isEmpty())
                    error = QStringLiteral("请求失败");
            } else {
                error = turn.error.isEmpty() ? QStringLiteral("请求失败") : turn.error;
            }
        }
        finish(ok, error, turn.outcome.summary, recordedAny, turn.outcome.exchangeId);
        return;
    }

    AwayRequestOutcome outcome;
    bool ran = false;
    QString error;
    QString code;
    performRequest(peer, text, &outcome, &ran, &error, &code);
    if (!ran) {
        finish(false, error.isEmpty() ? QStringLiteral("请求失败") : error, QString(), false,
               QString());
        return;
    }
    const bool ok = outcome.ok;
    finish(ok, ok ? QString() : (outcome.error.isEmpty() ? QStringLiteral("请求失败") : outcome.error),
           outcome.summary, true, outcome.exchangeId);
}

QJsonObject AwayService::probeJson(Settings &settings)
{
    const QString configDir = Settings::configDir();
    NearbyStore nearby(configDir);
    QString warning;
    nearby.load(&warning);
    AwayStore store(configDir);
    store.load(&warning);
    QJsonObject root = store.probeJson();
    const QString apiUrl = settings.awayApiUrl();
    const QString model = settings.awayModel();
    const QString configuredDir = settings.awayReceiveDir().trimmed();
    root.insert(QStringLiteral("enabled"), settings.awayEnabled());
    root.insert(QStringLiteral("listening"), false);
    root.insert(QStringLiteral("activePeer"), QString());
    root.insert(QStringLiteral("apiUrl"), apiUrl);
    root.insert(QStringLiteral("model"), model);
    root.insert(QStringLiteral("apiConfigured"),
                !apiUrl.trimmed().isEmpty() && !model.trimmed().isEmpty() && store.hasApiKey());
    root.insert(QStringLiteral("receiveDir"),
                configuredDir.isEmpty() ? defaultReceiveDir() : configuredDir);
    root.insert(QStringLiteral("backupBeforeWrite"), settings.awayBackupBeforeWrite());
    root.insert(QStringLiteral("hotspotFallback"), settings.awayHotspotFallback());
    root.insert(QStringLiteral("hotspotBackupActive"), nearby.hasActiveHotspotBackup());
    QJsonArray peers;
    for (const NearbyPeer &peer : nearby.trustedPeers()) {
        QJsonObject item;
        item.insert(QStringLiteral("deviceId"), peer.deviceId);
        item.insert(QStringLiteral("name"), peer.name);
        item.insert(QStringLiteral("lastSeen"), peer.lastSeen);
        peers.append(item);
    }
    root.insert(QStringLiteral("trustedPeers"), peers);
    return root;
}

AwayService::CliResult AwayService::runListenCli(const QString &directory, int seconds,
                                                 const QString &fakeLlmPath,
                                                 const QString &outFile, quint16 port,
                                                 bool hotspotFallback)
{
    CliResult result;
    QElapsedTimer timer;
    timer.start();
    ApartmentScope apartment;
    ExecutionStateGuard powerGuard;
    const QString configDir = Settings::configDir();
    NearbyStore nearby(configDir);
    QString warning;
    if (!nearby.load(&warning)) {
        result.error = QStringLiteral("无法加载 nearby.json 身份/信任");
        result.json.insert(QStringLiteral("ok"), false);
        result.json.insert(QStringLiteral("error"), result.error);
        result.json.insert(QStringLiteral("code"), QStringLiteral("identity_failed"));
        writeJsonOut(outFile, result.json, nullptr);
        return result;
    }
    AwayStore store(configDir);
    store.load(&warning);
    if (store.markOpenExchangesInterrupted() > 0)
        store.save();
    {
        QString recoverError;
        if (recoverHotspotBackup(nearby, &recoverError)) {
            store.appendAudit(QStringLiteral("local"), QString(), QStringLiteral("hotspot_recover"),
                              QString(), recoverError.isEmpty(), 0, recoverError);
        }
    }

    const QString recvDir = directory.trimmed().isEmpty() ? defaultReceiveDir() : directory;
    if (!QDir().mkpath(recvDir)) {
        result.error = QStringLiteral("无法创建接收目录：%1").arg(recvDir);
        result.json.insert(QStringLiteral("ok"), false);
        result.json.insert(QStringLiteral("error"), result.error);
        result.json.insert(QStringLiteral("code"), QStringLiteral("invalid_directory"));
        writeJsonOut(outFile, result.json, nullptr);
        return result;
    }

    std::shared_ptr<FakeScript> script = std::make_shared<FakeScript>();
    QString scriptError;
    if (!loadFakeScript(fakeLlmPath, script.get(), &scriptError)) {
        result.error = scriptError;
        result.json.insert(QStringLiteral("ok"), false);
        result.json.insert(QStringLiteral("error"), result.error);
        result.json.insert(QStringLiteral("code"), QStringLiteral("invalid_fake_llm"));
        writeJsonOut(outFile, result.json, nullptr);
        return result;
    }
    AwayAgentConfig agentConfig = AwayAgent::loadConfig(configDir);
    AwayAgentConfig summaryConfig = agentConfig;
    if (!fakeLlmPath.trimmed().isEmpty()) {
        agentConfig.transport = makeFakeTransport(script);
        summaryConfig = AwayAgentConfig(); // deterministic fallback summary for fake runs
    }
    AwayRequestHandler handler = makeAgentHandler(agentConfig, configDir);

    const bool hostWanted =
        hotspotFallback
        || QSettings(Settings::configFile(), QSettings::IniFormat)
               .value(QStringLiteral("away.hotspotFallback"), true)
               .toBool();
    HotspotController::Backup original;
    bool originalCaptured = false;
    bool backupSaved = false;
    bool hotspotStarted = false;
    QString hotspotToken;
    QString hotspotSsid;
    QString hotspotIp;
    QString hotspotError;
    NearbyBleAdvertiser ble;
    bool bleRunning = false;
    bool cleaned = false;
    auto cleanupHotspot = [&]() {
        if (cleaned)
            return;
        cleaned = true;
        awayShutdownTrace(QStringLiteral("cleanupHotspot begin hotspotStarted=%1 ble=%2 origValid=%3 wasOn=%4")
                              .arg(hotspotStarted ? 1 : 0)
                              .arg(bleRunning ? 1 : 0)
                              .arg(originalCaptured && original.valid ? 1 : 0)
                              .arg(originalCaptured && original.wasOn ? 1 : 0));
        QElapsedTimer cleanupTimer;
        cleanupTimer.start();
        if (bleRunning) {
            ble.stop();
            bleRunning = false;
            awayShutdownTrace(QStringLiteral("cleanupHotspot bleStop +%1ms").arg(cleanupTimer.elapsed()));
        }
        if (originalCaptured && original.valid) {
            HotspotController::restoreAccessPoint(original, nullptr);
            awayShutdownTrace(QStringLiteral("cleanupHotspot restoreAp +%1ms").arg(cleanupTimer.elapsed()));
            originalCaptured = false;
        }
        if (backupSaved) {
            nearby.clearHotspotBackup();
            backupSaved = false;
        }
    };
    ScopeExit hotspotGuard{cleanupHotspot};

    if (hostWanted) {
        QString capError;
        original = HotspotController::captureBackup(&capError);
        if (!original.valid) {
            hotspotError = capError.isEmpty()
                               ? QStringLiteral("当前设备不支持移动热点或没有可用的网络连接")
                               : capError;
        } else {
            originalCaptured = true;
            NearbyHotspotBackup backup;
            backup.active = true;
            backup.wasOn = original.wasOn;
            backup.ssid = original.ssid;
            backup.passphrase = original.passphrase;
            if (!nearby.saveHotspotBackup(backup, &capError)) {
                originalCaptured = false;
                hotspotError = capError.isEmpty()
                                   ? QStringLiteral("无法写入 nearby-hotspot-backup.json")
                                   : capError;
            } else {
                backupSaved = true;
                hotspotToken = NearbyCrypto::generateToken(NearbyProtocol::kSsidTokenLength);
                hotspotSsid = NearbyProtocol::makeSsid(hotspotToken);
                const QString passphrase =
                    NearbyProtocol::deriveHotspotPassphrase(hotspotToken);
                if (hotspotToken.isEmpty()
                    || !HotspotController::configureAccessPoint(hotspotSsid, passphrase,
                                                                &capError)
                    || !HotspotController::startTethering(&capError)) {
                    hotspotError = capError.isEmpty() ? QStringLiteral("启动移动热点失败")
                                                      : capError;
                } else {
                    hotspotStarted = true;
                    HotspotController::waitForState(true, 10000, nullptr);
                    hotspotIp = HotspotController::hotspotIpv4();
                }
            }
            if (!hotspotStarted) {
                if (originalCaptured && original.valid) {
                    HotspotController::restoreAccessPoint(original, nullptr);
                    originalCaptured = false;
                }
                if (backupSaved) {
                    nearby.clearHotspotBackup();
                    backupSaved = false;
                }
            }
        }
        if (!hotspotError.isEmpty()) {
            store.appendAudit(QStringLiteral("local"), QString(), QStringLiteral("hotspot_fallback"),
                              QString(), false, 0, hotspotError);
        }
    }

    QTcpServer server;
    if (!server.listen(QHostAddress::AnyIPv4, port)) {
        result.error = QStringLiteral("TCP %1 监听失败：%2").arg(port).arg(server.errorString());
        result.json.insert(QStringLiteral("ok"), false);
        result.json.insert(QStringLiteral("error"), result.error);
        result.json.insert(QStringLiteral("code"), QStringLiteral("port_in_use"));
        result.json.insert(QStringLiteral("port"), int(port));
        writeJsonOut(outFile, result.json, nullptr);
        return result;
    }
    const quint16 actualPort = server.serverPort();

    if (hotspotStarted) {
        const bool bleEnabled = QSettings(Settings::configFile(), QSettings::IniFormat)
                                    .value(QStringLiteral("nearby.bleRendezvous"), true)
                                    .toBool();
        if (bleEnabled) {
            QJsonObject payload;
            payload.insert(QStringLiteral("v"), NearbyProtocol::kVersion);
            payload.insert(QStringLiteral("deviceId"), nearby.deviceId());
            payload.insert(QStringLiteral("name"), nearby.name());
            payload.insert(QStringLiteral("token"), hotspotToken);
            payload.insert(QStringLiteral("ssid"), hotspotSsid);
            payload.insert(QStringLiteral("pass"),
                           NearbyProtocol::deriveHotspotPassphrase(hotspotToken));
            payload.insert(QStringLiteral("host"), hotspotIp);
            payload.insert(QStringLiteral("port"), int(actualPort));
            payload.insert(QStringLiteral("state"), QStringLiteral("listening"));
            QString bleError;
            bleRunning = ble.start(QJsonDocument(payload).toJson(QJsonDocument::Compact),
                                   &bleError);
        }
    }

    AwayDiscovery::Responder responder;
    QString discoveryError;
    const bool discovery =
        responder.start(nearby.deviceId(), nearby.name(), actualPort, &discoveryError,
                        AwayProtocol::kUdpPort, QHostAddress::AnyIPv4);

    const int safeSeconds = seconds <= 0 ? 30 : seconds;
    const qint64 deadlineMs = QDateTime::currentMSecsSinceEpoch() + qint64(safeSeconds) * 1000;
    QString lastError;
    QString lastCode;
    AwayProtocol::PeerRateLimiter rateLimiter;

    while (QDateTime::currentMSecsSinceEpoch() < deadlineMs) {
        const qint64 remaining = deadlineMs - QDateTime::currentMSecsSinceEpoch();
        if (remaining <= 0)
            break;
        if (!server.waitForNewConnection(int(qMin<qint64>(remaining, 500))))
            continue;
        QTcpSocket *socket = server.nextPendingConnection();
        if (!socket)
            continue;
        AwaySessionOptions options;
        options.receiveDir = recvDir;
        options.autoAcceptFiles = true;
        options.overallDeadlineMs = deadlineMs;
        options.rateLimiter = &rateLimiter;
        AwaySessionCallbacks callbacks;
        callbacks.onRejected = [&store](const QString &peerDeviceId, const QString &,
                                        const QString &errorCode, const QString &errorMessage) {
            store.appendAudit(peerDeviceId.isEmpty() ? QStringLiteral("unknown") : peerDeviceId,
                              QString(), QStringLiteral("reject"), QString(), false, 0,
                              errorMessage.isEmpty() ? errorCode
                                                     : errorCode + QStringLiteral("：")
                                                           + errorMessage);
        };
        AwaySession session(nearby, options, callbacks);
        AwayListenOutcome outcome;
        session.runExecutor(socket, handler, &outcome);
        delete socket;
        if (outcome.ok && outcome.handledCount > 0) {
            const AwayExchange exchange =
                makeExchangeRecord(outcome.request, QStringLiteral("executor"), summaryConfig);
            saveExchangeRecord(store, exchange);
            result.ok = true;
            result.json = outcomeToJson(outcome.request);
            result.json.insert(QStringLiteral("ok"), true);
            result.json.insert(QStringLiteral("state"), QStringLiteral("handled"));
            result.json.insert(QStringLiteral("elapsedMs"), double(timer.elapsed()));
            result.json.insert(QStringLiteral("port"), int(actualPort));
            result.json.insert(QStringLiteral("udpPort"), int(AwayProtocol::kUdpPort));
            result.json.insert(QStringLiteral("discovery"), discovery);
            if (!discoveryError.isEmpty())
                result.json.insert(QStringLiteral("discoveryError"), discoveryError);
            result.json.insert(QStringLiteral("hotspot"), hotspotStarted);
            if (hotspotStarted) {
                result.json.insert(QStringLiteral("hotspotSsid"), hotspotSsid);
                result.json.insert(QStringLiteral("hotspotIp"), hotspotIp);
            }
            if (!hotspotError.isEmpty())
                result.json.insert(QStringLiteral("hotspotError"), hotspotError);
            result.json.insert(QStringLiteral("ble"), bleRunning);
            result.json.insert(QStringLiteral("summary"), exchange.summary);
            result.json.insert(QStringLiteral("exchange"), outcomeToJson(outcome.request));
            responder.stop();
            server.close();
            cleanupHotspot();
            QString outError;
            if (!writeJsonOut(outFile, result.json, &outError)) {
                result.ok = false;
                result.error = outError;
            }
            return result;
        }
        lastError = outcome.error.isEmpty() ? QStringLiteral("处理请求失败") : outcome.error;
        lastCode = outcome.errorCode;
    }
    responder.stop();
    server.close();
    cleanupHotspot();

    result.ok = false;
    result.error = lastError.isEmpty() ? QStringLiteral("等待超时（未收到请求）") : lastError;
    result.json.insert(QStringLiteral("ok"), false);
    result.json.insert(QStringLiteral("state"), lastError.isEmpty() ? QStringLiteral("timeout")
                                                                    : QStringLiteral("error"));
    result.json.insert(QStringLiteral("error"), result.error);
    result.json.insert(QStringLiteral("code"), lastCode.isEmpty() ? QStringLiteral("timeout") : lastCode);
    result.json.insert(QStringLiteral("elapsedMs"), double(timer.elapsed()));
    result.json.insert(QStringLiteral("port"), int(actualPort));
    result.json.insert(QStringLiteral("udpPort"), int(AwayProtocol::kUdpPort));
    result.json.insert(QStringLiteral("discovery"), discovery);
    if (!discoveryError.isEmpty())
        result.json.insert(QStringLiteral("discoveryError"), discoveryError);
    result.json.insert(QStringLiteral("hotspot"), hotspotStarted);
    if (hotspotStarted) {
        result.json.insert(QStringLiteral("hotspotSsid"), hotspotSsid);
        result.json.insert(QStringLiteral("hotspotIp"), hotspotIp);
    }
    if (!hotspotError.isEmpty())
        result.json.insert(QStringLiteral("hotspotError"), hotspotError);
    result.json.insert(QStringLiteral("ble"), bleRunning);
    writeJsonOut(outFile, result.json, nullptr);
    return result;
}

AwayService::CliResult AwayService::runRequestCli(const QString &target, const QString &text,
                                                  const QString &host, int seconds,
                                                  const QString &fakeLlmPath,
                                                  const QString &outFile,
                                                  const QStringList &sendFiles, quint16 port,
                                                  bool preferHotspot)
{
    CliResult result;
    QElapsedTimer timer;
    timer.start();
    ApartmentScope apartment;
    ExecutionStateGuard powerGuard;
    const QString configDir = Settings::configDir();
    NearbyStore nearby(configDir);
    QString warning;
    if (!nearby.load(&warning)) {
        result.error = QStringLiteral("无法加载 nearby.json 身份/信任");
        result.json.insert(QStringLiteral("ok"), false);
        result.json.insert(QStringLiteral("error"), result.error);
        result.json.insert(QStringLiteral("code"), QStringLiteral("identity_failed"));
        writeJsonOut(outFile, result.json, nullptr);
        return result;
    }
    AwayStore store(configDir);
    store.load(&warning);

    std::shared_ptr<FakeScript> script = std::make_shared<FakeScript>();
    QString scriptError;
    if (!loadFakeScript(fakeLlmPath, script.get(), &scriptError)) {
        result.error = scriptError;
        result.json.insert(QStringLiteral("ok"), false);
        result.json.insert(QStringLiteral("error"), result.error);
        result.json.insert(QStringLiteral("code"), QStringLiteral("invalid_fake_llm"));
        writeJsonOut(outFile, result.json, nullptr);
        return result;
    }
    QString requestText = text;
    if (requestText.trimmed().isEmpty() && !script->entries.isEmpty())
        requestText = script->entries.first().content;
    if (requestText.trimmed().isEmpty()) {
        result.error = QStringLiteral("请求文本不能为空");
        result.json.insert(QStringLiteral("ok"), false);
        result.json.insert(QStringLiteral("error"), result.error);
        result.json.insert(QStringLiteral("code"), QStringLiteral("empty_text"));
        writeJsonOut(outFile, result.json, nullptr);
        return result;
    }

    const int safeSeconds = seconds <= 0 ? 60 : seconds;
    const qint64 deadlineMs = QDateTime::currentMSecsSinceEpoch() + qint64(safeSeconds) * 1000;
    const AwayAgentConfig realConfig = AwayAgent::loadConfig(configDir);
    const bool fakeMode = !fakeLlmPath.trimmed().isEmpty();
    const AwayAgentConfig summaryConfig = fakeMode ? AwayAgentConfig() : realConfig;

    QString usedPath;
    QString usedHotspotSsid;
    bool usedWifiRestored = true;

    auto performRequest = [&](const QString &peerSpec, const QString &reqText,
                              const QStringList &filesToSend,
                              AwayRequestOutcome *outcomeOut, QString *errorOut,
                              QString *codeOut, QString *hostOut,
                              quint16 *portOut) -> bool {
        if (outcomeOut)
            *outcomeOut = AwayRequestOutcome();
        if (errorOut)
            errorOut->clear();
        if (codeOut)
            codeOut->clear();
        usedPath.clear();
        usedHotspotSsid.clear();
        usedWifiRestored = true;
        const QString wanted =
            peerSpec.trimmed().isEmpty() ? target.trimmed() : peerSpec.trimmed();
        QString targetDeviceId;
        bool foundTrusted = false;
        for (const NearbyPeer &peer : nearby.trustedPeers()) {
            if (wanted.isEmpty() || peer.deviceId == wanted
                || peer.name.compare(wanted, Qt::CaseInsensitive) == 0) {
                targetDeviceId = peer.deviceId;
                foundTrusted = true;
                break;
            }
        }
        if (!foundTrusted) {
            if (errorOut)
                *errorOut = wanted.isEmpty() ? QStringLiteral("没有已信任设备")
                                             : QStringLiteral("目标设备不在信任列表中");
            if (codeOut)
                *codeOut = QStringLiteral("target_not_trusted");
            return false;
        }

        auto sessionWithHost = [&](const QString &connectHost, quint16 connectPort,
                                   AwayRequestOutcome *out, bool *ranOut, QString *errorOut2,
                                   QString *codeOut2) {
            if (ranOut)
                *ranOut = false;
            if (out)
                *out = AwayRequestOutcome();
            if (errorOut2)
                errorOut2->clear();
            if (codeOut2)
                codeOut2->clear();
            if (hostOut)
                *hostOut = connectHost;
            if (portOut)
                *portOut = connectPort;
            QTcpSocket socket;
            socket.setProxy(QNetworkProxy::NoProxy);
            bool connected = false;
            for (int attempt = 0; attempt < 2 && !connected; ++attempt) {
                const qint64 remaining = deadlineMs - QDateTime::currentMSecsSinceEpoch();
                if (remaining <= 0)
                    break;
                socket.connectToHost(connectHost, connectPort);
                const int waitMs = int(qMin<qint64>(remaining, 8000));
                connected = socket.waitForConnected(waitMs);
                if (!connected && attempt == 0)
                    QThread::msleep(300);
            }
            if (!connected) {
                if (errorOut2) {
                    *errorOut2 = QStringLiteral("连接对端 %1:%2 失败：%3")
                                     .arg(connectHost)
                                     .arg(connectPort)
                                     .arg(socket.errorString());
                }
                if (codeOut2)
                    *codeOut2 = QStringLiteral("connect_failed");
                return;
            }

            const QSettings ini(Settings::configFile(), QSettings::IniFormat);
            const QString configuredDir =
                ini.value(QStringLiteral("away.receiveDir")).toString().trimmed();
            const QString recvDir = configuredDir.isEmpty() ? defaultReceiveDir()
                                                            : configuredDir;
            QDir().mkpath(recvDir);
            AwaySessionOptions options;
            options.receiveDir = recvDir;
            options.autoAcceptFiles = true;
            options.overallDeadlineMs = deadlineMs;
            options.expectedPeerDeviceId = targetDeviceId;
            AwaySessionCallbacks callbacks;
            AwaySession session(nearby, options, callbacks);
            AwayRequestOutcome localOutcome;
            const bool ran =
                session.runRequester(&socket, reqText, QJsonArray(), filesToSend, &localOutcome);
            if (ran) {
                const AwayExchange exchange =
                    makeExchangeRecord(localOutcome, QStringLiteral("requester"), summaryConfig);
                saveExchangeRecord(store, exchange);
            }
            if (out)
                *out = localOutcome;
            if (ranOut)
                *ranOut = ran;
            if (!ran) {
                const QString rejectCode = localOutcome.errorCode;
                if (rejectCode == QStringLiteral("untrusted")
                    || rejectCode == QStringLiteral("peer_mismatch")
                    || rejectCode == QStringLiteral("handshake_failed")
                    || rejectCode == QStringLiteral("rate_limited")) {
                    store.appendAudit(targetDeviceId, QString(), QStringLiteral("reject"),
                                      QString(), false, 0,
                                      rejectCode
                                          + QStringLiteral("：")
                                          + (localOutcome.error.isEmpty()
                                                 ? QStringLiteral("请求失败")
                                                 : localOutcome.error));
                }
                if (errorOut2)
                    *errorOut2 = localOutcome.error.isEmpty() ? QStringLiteral("请求失败")
                                                             : localOutcome.error;
                if (codeOut2)
                    *codeOut2 = localOutcome.errorCode;
                return;
            }
            if (!localOutcome.ok && errorOut2) {
                *errorOut2 = localOutcome.error.isEmpty() ? QStringLiteral("请求未成功")
                                                         : localOutcome.error;
            }
            if (!localOutcome.ok && codeOut2)
                *codeOut2 = localOutcome.errorCode;
        };

        const QString directHost = host.trimmed();
        if (!directHost.isEmpty()) {
            usedPath = QStringLiteral("direct");
            bool ran = false;
            sessionWithHost(directHost, port, outcomeOut, &ran, errorOut, codeOut);
            return ran;
        }

        if (!preferHotspot) {
            const std::atomic<bool> noCancel{false};
            const QVector<AwayDiscoveredPeer> peers = AwayDiscovery::findPeers(
                nearby.deviceId(), 1500, 2, &noCancel, AwayProtocol::kUdpPort, true);
            for (const AwayDiscoveredPeer &peer : peers) {
                if (peer.deviceId != targetDeviceId)
                    continue;
                usedPath = QStringLiteral("lan");
                bool ran = false;
                sessionWithHost(peer.host, peer.tcpPort, outcomeOut, &ran, errorOut, codeOut);
                return ran;
            }
        }

        // Hotspot fallback: scan Tender-* SSIDs, join, connect to the hotspot
        // gateway, verify the expected peer deviceId in the handshake, then
        // restore the original Wi-Fi.
        usedPath = QStringLiteral("hotspot");
        const NearbyWifiSaved savedWifi = NearbyDiscovery::captureCurrentWifi();
        bool wifiSwitched = false;
        auto restoreWifi = [&]() {
            if (!wifiSwitched)
                return;
            wifiSwitched = false;
            if (savedWifi.valid) {
                QString restoreError;
                usedWifiRestored =
                    NearbyDiscovery::reconnectSavedWifi(savedWifi, 6000, &restoreError);
            } else {
                usedWifiRestored = true;
            }
        };
        ScopeExit wifiGuard{restoreWifi};
        QStringList tried;
        QString lastError;
        QString lastCode = QStringLiteral("peer_not_found");
        bool reached = false;
        while (QDateTime::currentMSecsSinceEpoch() < deadlineMs) {
            const QVector<NearbyWifiNetwork> networks =
                scanAwayHotspotNetworks(deadlineMs, nullptr, tried);
            if (networks.isEmpty())
                break;
            const NearbyWifiNetwork chosen = networks.first();
            tried.push_back(chosen.ssid);
            const QString token = NearbyProtocol::tokenFromSsid(chosen.ssid);
            if (token.isEmpty())
                continue;
            const QString passphrase = NearbyProtocol::deriveHotspotPassphrase(token);
            const qint64 remaining =
                qMax<qint64>(3000, deadlineMs - QDateTime::currentMSecsSinceEpoch());
            const NearbyJoinResult join = NearbyDiscovery::joinWifi(
                chosen.ssid, passphrase, int(qMin<qint64>(remaining, 15000)));
            if (!join.ok) {
                lastError = join.error;
                lastCode = QStringLiteral("hotspot_join_failed");
                continue;
            }
            wifiSwitched = true;
            usedHotspotSsid = chosen.ssid;
            const QString connectHost =
                join.gateway.isEmpty() ? QStringLiteral("192.168.137.1") : join.gateway;
            bool ran = false;
            QString stepError;
            QString stepCode;
            sessionWithHost(connectHost, port, outcomeOut, &ran, &stepError, &stepCode);
            if (ran) {
                if (errorOut)
                    *errorOut = stepError;
                if (codeOut)
                    *codeOut = stepCode;
                reached = true;
                break;
            }
            lastError = stepError;
            lastCode = stepCode;
            if (stepCode != QStringLiteral("peer_mismatch")
                && stepCode != QStringLiteral("untrusted")
                && stepCode != QStringLiteral("handshake_failed")
                && stepCode != QStringLiteral("connect_failed")
                && stepCode != QStringLiteral("rate_limited")) {
                break;
            }
        }
        restoreWifi();
        if (!reached) {
            if (errorOut) {
                *errorOut = lastError.isEmpty()
                                ? QStringLiteral("未在局域网或 Tender 热点发现目标设备（可先用 --away-host 指定 IP）")
                                : lastError;
            }
            if (codeOut)
                *codeOut = lastCode.isEmpty() ? QStringLiteral("peer_not_found") : lastCode;
        }
        return reached;
    };

    if (fakeMode) {
        AwayAgentConfig agentConfig;
        agentConfig.configDir = configDir;
        agentConfig.model = QStringLiteral("fake");
        agentConfig.transport = makeFakeTransport(script);
        QString agentHost;
        quint16 agentPort = port;
        const AwayAgent::AskPeerCallback askPeer =
            [&](const QString &peerArg, const QString &reqText) -> AwayRequestOutcome {
            AwayRequestOutcome outcome;
            QString error;
            QString code;
            QString usedHost;
            quint16 usedPort = port;
            const bool ran = performRequest(peerArg, reqText, sendFiles, &outcome, &error,
                                            &code, &usedHost, &usedPort);
            if (ran) {
                if (!usedHost.isEmpty())
                    agentHost = usedHost;
                agentPort = usedPort;
            } else {
                outcome.ok = false;
                outcome.error = error;
                outcome.errorCode = code;
            }
            return outcome;
        };
        const AwayRequesterResult turn =
            AwayAgent::runRequesterTurn(text, target, agentConfig, askPeer);
        if (!turn.askedPeer) {
            result.ok = false;
            result.error = turn.ok
                               ? QStringLiteral("Agent 未发起请求：%1").arg(turn.reply)
                               : (turn.error.isEmpty() ? QStringLiteral("请求失败") : turn.error);
            result.json.insert(QStringLiteral("ok"), false);
            result.json.insert(QStringLiteral("error"), result.error);
            result.json.insert(QStringLiteral("code"),
                               turn.errorCode.isEmpty() ? QStringLiteral("agent_no_request")
                                                        : turn.errorCode);
            result.json.insert(QStringLiteral("agentReply"), turn.reply);
            result.json.insert(QStringLiteral("elapsedMs"), double(timer.elapsed()));
            writeJsonOut(outFile, result.json, nullptr);
            return result;
        }
        const bool ok = turn.ok && turn.outcome.ok;
        result.ok = ok;
        if (!ok) {
            result.error = !turn.outcome.error.isEmpty()
                               ? turn.outcome.error
                               : (turn.error.isEmpty() ? QStringLiteral("请求未成功")
                                                       : turn.error);
        }
        QJsonObject json = outcomeToJson(turn.outcome);
        json.insert(QStringLiteral("ok"), ok);
        json.insert(QStringLiteral("error"), result.error);
        json.insert(QStringLiteral("code"), turn.outcome.errorCode.isEmpty()
                                                ? (ok ? QString() : QStringLiteral("request_failed"))
                                                : turn.outcome.errorCode);
        json.insert(QStringLiteral("agentReply"), turn.reply);
        json.insert(QStringLiteral("agentRequestText"), turn.requestText);
        json.insert(QStringLiteral("host"), agentHost.isEmpty() ? host.trimmed() : agentHost);
        json.insert(QStringLiteral("port"), int(agentPort));
        json.insert(QStringLiteral("networkPath"), usedPath);
        if (!usedHotspotSsid.isEmpty())
            json.insert(QStringLiteral("hotspotSsid"), usedHotspotSsid);
        json.insert(QStringLiteral("wifiRestored"), usedWifiRestored);
        json.insert(QStringLiteral("elapsedMs"), double(timer.elapsed()));
        result.json = json;
        QString outError;
        if (!writeJsonOut(outFile, result.json, &outError)) {
            result.ok = false;
            result.error = outError;
        }
        return result;
    }

    QString connectHost;
    quint16 connectPort = port;
    AwayRequestOutcome outcome;
    QString error;
    QString code;
    const bool ran = performRequest(target, requestText, sendFiles, &outcome, &error, &code,
                                    &connectHost, &connectPort);
    const bool ok = ran && outcome.ok;
    result.ok = ok;
    if (!ok)
        result.error = !error.isEmpty() ? error
                                        : (ran ? QStringLiteral("请求未成功")
                                               : QStringLiteral("请求失败"));
    QJsonObject json = outcomeToJson(outcome);
    json.insert(QStringLiteral("ok"), ok);
    json.insert(QStringLiteral("error"), result.error);
    json.insert(QStringLiteral("code"), outcome.errorCode.isEmpty()
                                            ? (ok ? QString() : QStringLiteral("request_failed"))
                                            : outcome.errorCode);
    json.insert(QStringLiteral("host"), connectHost);
    json.insert(QStringLiteral("port"), int(connectPort));
    json.insert(QStringLiteral("networkPath"), usedPath);
    if (!usedHotspotSsid.isEmpty())
        json.insert(QStringLiteral("hotspotSsid"), usedHotspotSsid);
    json.insert(QStringLiteral("wifiRestored"), usedWifiRestored);
    json.insert(QStringLiteral("elapsedMs"), double(timer.elapsed()));
    result.json = json;
    QString outError;
    if (!writeJsonOut(outFile, result.json, &outError)) {
        result.ok = false;
        result.error = outError;
    }
    return result;
}

// ---------------------------------------------------------------------------
// InTend phone bridge (HTTP 47658, docs/SPEC-INTEND.md)
// All methods below are safe to call from HTTP connection threads: they touch
// away.json under awayFileMutex() and schedule GUI updates with queued
// invokes, never touching QML properties directly.
// ---------------------------------------------------------------------------

bool AwayService::acceptIncomingHumanChat(const QString &sessionId, const QString &messageId,
                                          const QString &peerDeviceId, const QString &peerName,
                                          const QString &text, const QString &via,
                                          bool httpChannel)
{
    const bool courierOn =
        QSettings(Settings::configFile(), QSettings::IniFormat)
            .value(QStringLiteral("away.enabled"), false)
            .toBool();
    if (!courierOn || via != QLatin1String("human"))
        return false;
    AwayAgentConfig courierConfig = AwayAgent::loadConfig(Settings::configDir());
    if (m_testTransport)
        courierConfig.transport = m_testTransport;
    const bool apiOk = courierConfig.transport || AwayAgent::isConfigured(courierConfig, nullptr);
    if (!apiOk)
        return false;
    if (httpChannel)
        intendTapeBegin(sessionId);
    CourierTask task;
    task.sessionId = sessionId;
    task.messageId = messageId;
    task.peerDeviceId = peerDeviceId;
    task.peerName = peerName;
    task.text = text;
    enqueueCourier(task);
    return true;
}

void AwayService::intendTapeBegin(const QString &sessionId)
{
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    std::lock_guard<std::mutex> lock(m_intendTapeMutex);
    for (auto it = m_intendTapes.begin(); it != m_intendTapes.end();) {
        if (it.value().done && nowMs - it.value().doneAtMs > IntendProtocol::kEventsTapeGraceMs)
            it = m_intendTapes.erase(it);
        else
            ++it;
    }
    IntendTapeState state;
    state.active = true;
    m_intendTapes.insert(sessionId, state);
}

void AwayService::intendTapeAppend(const QString &sessionId, const QJsonObject &event)
{
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    std::lock_guard<std::mutex> lock(m_intendTapeMutex);
    auto it = m_intendTapes.find(sessionId);
    if (it == m_intendTapes.end())
        return;
    it.value().events.push_back(event);
    if (event.value(QStringLiteral("type")).toString() == QLatin1String("done")) {
        it.value().active = false;
        it.value().done = true;
        it.value().doneAtMs = nowMs;
    }
}

void AwayService::intendTapeDone(const QString &sessionId)
{
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    std::lock_guard<std::mutex> lock(m_intendTapeMutex);
    auto it = m_intendTapes.find(sessionId);
    if (it == m_intendTapes.end() || it.value().done)
        return;
    QJsonObject done;
    done.insert(QStringLiteral("type"), QStringLiteral("done"));
    done.insert(QStringLiteral("content"), QJsonValue());
    it.value().events.push_back(done);
    it.value().active = false;
    it.value().done = true;
    it.value().doneAtMs = nowMs;
}

void AwayService::intendRequestPushStatus(const QString &status)
{
    const QString text = status.trimmed();
    if (text.isEmpty())
        return;
    std::lock_guard<std::mutex> lock(m_intendReqMutex);
    if (m_intendReqJob.statuses.isEmpty() || m_intendReqJob.statuses.last() != text)
        m_intendReqJob.statuses.append(text);
}

QJsonObject AwayService::intendPingJson()
{
    const QString configDir = Settings::configDir();
    NearbyStore nearby(configDir);
    AwayStore store(configDir);
    QString warning;
    {
        QMutexLocker lock(&awayFileMutex());
        nearby.load(&warning);
        store.load(&warning);
    }
    // Read config.ini through a private QSettings instance: this runs on HTTP
    // connection threads, and the GUI thread's Settings object is not shared.
    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    const QString apiUrl = ini.value(QStringLiteral("away.apiUrl")).toString();
    const QString model = ini.value(QStringLiteral("away.model")).toString();
    const bool awayOn = ini.value(QStringLiteral("away.enabled"), false).toBool();
    IntendStore intend(configDir);
    QJsonObject out;
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("name"), nearby.name());
    out.insert(QStringLiteral("deviceId"), nearby.deviceId());
    out.insert(QStringLiteral("apiConfigured"),
               !apiUrl.trimmed().isEmpty() && !model.trimmed().isEmpty() && store.hasApiKey());
    out.insert(QStringLiteral("awayEnabled"), awayOn);
    out.insert(QStringLiteral("trustedPeerCount"), nearby.trustedPeers().size());
    out.insert(QStringLiteral("hasPairedPhone"), intend.hasPairedPhone());
    out.insert(QStringLiteral("lastPhoneSeen"), intend.lastPhoneSeen());
    out.insert(QStringLiteral("lastPhoneName"), intend.lastPhoneName());
    return out;
}

QJsonObject AwayService::intendPeersJson()
{
    const QString configDir = Settings::configDir();
    NearbyStore nearby(configDir);
    QString warning;
    {
        QMutexLocker lock(&awayFileMutex());
        nearby.load(&warning);
    }
    QJsonArray peers;
    for (const NearbyPeer &peer : nearby.trustedPeers()) {
        QJsonObject item;
        item.insert(QStringLiteral("deviceId"), peer.deviceId);
        item.insert(QStringLiteral("name"), peer.name);
        item.insert(QStringLiteral("lastSeen"), peer.lastSeen);
        peers.append(item);
    }
    QJsonObject out;
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("peers"), peers);
    return out;
}

QJsonObject AwayService::intendSessionsJson()
{
    QVector<AwayChatSession> phoneSessions;
    {
        QMutexLocker lock(&awayFileMutex());
        AwayStore store(Settings::configDir());
        QString warning;
        store.load(&warning);
        for (const AwayChatSession &session : store.sessions()) {
            if (IntendProtocol::isPhonePeerId(session.peerDeviceId))
                phoneSessions.push_back(session);
        }
    }
    std::stable_sort(phoneSessions.begin(), phoneSessions.end(),
                     [](const AwayChatSession &a, const AwayChatSession &b) {
                         return a.updatedAt > b.updatedAt;
                     });
    QJsonArray sessions;
    for (const AwayChatSession &session : phoneSessions) {
        int unreadCount = 0;
        QString lastText;
        QString lastAt;
        QString lastSender;
        QString lastVia;
        for (const AwayChatMessage &message : session.messages) {
            if (message.unread)
                ++unreadCount;
            lastText = message.text;
            lastAt = message.at;
            lastSender = message.sender;
            lastVia = message.via;
        }
        QJsonObject item;
        item.insert(QStringLiteral("id"), session.id);
        item.insert(QStringLiteral("peerDeviceId"), session.peerDeviceId);
        item.insert(QStringLiteral("peerName"), session.peerName);
        item.insert(QStringLiteral("favorite"), session.favorite);
        item.insert(QStringLiteral("title"), session.title);
        item.insert(QStringLiteral("createdAt"), session.createdAt);
        item.insert(QStringLiteral("updatedAt"), session.updatedAt);
        item.insert(QStringLiteral("unreadCount"), unreadCount);
        item.insert(QStringLiteral("lastText"), lastText);
        item.insert(QStringLiteral("lastAt"), lastAt);
        item.insert(QStringLiteral("lastSender"), lastSender);
        item.insert(QStringLiteral("lastVia"), lastVia);
        item.insert(QStringLiteral("messageCount"), session.messages.size());
        item.insert(QStringLiteral("channel"), QStringLiteral("http"));
        sessions.append(item);
    }
    QJsonObject out;
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("sessions"), sessions);
    return out;
}

QJsonObject AwayService::intendSessionJson(const QString &sessionId, int after)
{
    QJsonObject out;
    out.insert(QStringLiteral("ok"), false);
    out.insert(QStringLiteral("code"), QStringLiteral("unknown_session"));
    out.insert(QStringLiteral("error"), QStringLiteral("unknown session"));
    if (sessionId.isEmpty() || after < 0)
        return out;
    QMutexLocker lock(&awayFileMutex());
    AwayStore store(Settings::configDir());
    QString warning;
    store.load(&warning);
    const AwayChatSession *session = store.findSession(sessionId);
    if (!session || !IntendProtocol::isPhonePeerId(session->peerDeviceId))
        return out;
    QJsonArray messages;
    for (int i = after; i < session->messages.size(); ++i)
        messages.append(AwayStore::chatMessageToJson(session->messages.at(i)));
    out.insert(QStringLiteral("ok"), true);
    out.remove(QStringLiteral("code"));
    out.remove(QStringLiteral("error"));
    out.insert(QStringLiteral("id"), session->id);
    out.insert(QStringLiteral("total"), session->messages.size());
    out.insert(QStringLiteral("messages"), messages);
    return out;
}

bool AwayService::intendIsPhoneSession(const QString &sessionId)
{
    if (sessionId.isEmpty())
        return false;
    QMutexLocker lock(&awayFileMutex());
    AwayStore store(Settings::configDir());
    QString warning;
    store.load(&warning);
    const AwayChatSession *session = store.findSession(sessionId);
    return session && IntendProtocol::isPhonePeerId(session->peerDeviceId);
}

QJsonObject AwayService::intendPostMessageJson(const QJsonObject &body)
{
    auto fail = [](const QString &code, const QString &error) {
        QJsonObject out;
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("code"), code);
        out.insert(QStringLiteral("error"), error);
        return out;
    };
    const QString text = body.value(QStringLiteral("text")).toString().trimmed();
    if (text.isEmpty())
        return fail(QStringLiteral("invalid_text"), QStringLiteral("text is empty"));
    if (text.size() > IntendProtocol::kMaxMessageChars)
        return fail(QStringLiteral("text_too_long"), QStringLiteral("text too long"));
    QString messageId = body.value(QStringLiteral("msgId")).toString().trimmed();
    const bool haveMsgId = !messageId.isEmpty();
    if (haveMsgId && !AwayProtocol::isValidId(messageId))
        return fail(QStringLiteral("invalid_msgid"), QStringLiteral("msgId must be 16 hex chars"));
    if (!haveMsgId)
        messageId = AwayProtocol::generateId();
    const QString requestedSession = body.value(QStringLiteral("sessionId")).toString().trimmed();
    QString phoneName = body.value(QStringLiteral("phoneName")).toString().trimmed().left(64);
    if (phoneName.isEmpty())
        phoneName = IntendProtocol::defaultPhoneName();

    const QString now = isoNowUtc();
    QString sessionId;
    QString sessionPeerName = phoneName;
    bool duplicate = false;
    {
        QMutexLocker lock(&awayFileMutex());
        AwayStore store(Settings::configDir());
        QString warning;
        store.load(&warning);
        AwayChatSession *session = nullptr;
        if (!requestedSession.isEmpty()) {
            if (!AwayProtocol::isValidId(requestedSession))
                return fail(QStringLiteral("unknown_session"), QStringLiteral("unknown session"));
            session = store.findSessionMutable(requestedSession);
            if (!session || !IntendProtocol::isPhonePeerId(session->peerDeviceId))
                return fail(QStringLiteral("unknown_session"), QStringLiteral("unknown session"));
            sessionId = session->id;
            if (!session->peerName.isEmpty())
                sessionPeerName = session->peerName;
        } else {
            sessionId = AwayProtocol::generateId();
            AwayChatSession created;
            created.id = sessionId;
            created.peerDeviceId = QString::fromLatin1(IntendProtocol::kPhoneDeviceId);
            created.peerName = phoneName;
            created.createdAt = now;
            created.updatedAt = now;
            created.extra.insert(QStringLiteral("channel"), QStringLiteral("http"));
            store.upsertSession(created);
            session = store.findSessionMutable(sessionId);
        }
        if (!session)
            return fail(QStringLiteral("unknown_session"), QStringLiteral("unknown session"));
        if (haveMsgId) {
            for (const AwayChatMessage &message : session->messages) {
                if (message.id == messageId) {
                    duplicate = true;
                    break;
                }
            }
        }
        if (!duplicate) {
            AwayChatMessage message;
            message.id = messageId;
            message.sender = QStringLiteral("peer");
            message.via = QStringLiteral("human");
            message.text = text;
            message.at = now;
            message.status = QStringLiteral("delivered");
            message.unread = true;
            message.extra.insert(QStringLiteral("channel"), QStringLiteral("http"));
            session->messages.push_back(message);
            session->updatedAt = now;
            store.enforceSessionLimit();
            store.save();
        }
    }
    if (duplicate) {
        QJsonObject out;
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("sessionId"), sessionId);
        out.insert(QStringLiteral("messageId"), messageId);
        out.insert(QStringLiteral("courier"), false);
        out.insert(QStringLiteral("duplicate"), true);
        return out;
    }
    IntendStore(Settings::configDir()).recordPhoneSeen(phoneName);
    emitChatUpdated();
    QMetaObject::invokeMethod(
        this,
        [this, sessionId, messageId, sessionPeerName, text]() {
            emit peerMessageReceived(sessionId, messageId,
                                     QString::fromLatin1(IntendProtocol::kPhoneDeviceId),
                                     sessionPeerName, text, QStringLiteral("human"));
        },
        Qt::QueuedConnection);
    const bool courier = acceptIncomingHumanChat(
        sessionId, messageId, QString::fromLatin1(IntendProtocol::kPhoneDeviceId), sessionPeerName,
        text, QStringLiteral("human"), true);
    QJsonObject out;
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("sessionId"), sessionId);
    out.insert(QStringLiteral("messageId"), messageId);
    out.insert(QStringLiteral("courier"), courier);
    return out;
}

QJsonObject AwayService::intendEventsPoll(const QString &sessionId, int since)
{
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    std::lock_guard<std::mutex> lock(m_intendTapeMutex);
    for (auto it = m_intendTapes.begin(); it != m_intendTapes.end();) {
        if (it.value().done && nowMs - it.value().doneAtMs > IntendProtocol::kEventsTapeGraceMs)
            it = m_intendTapes.erase(it);
        else
            ++it;
    }
    QJsonObject out;
    out.insert(QStringLiteral("ok"), true);
    auto it = m_intendTapes.find(sessionId);
    if (it == m_intendTapes.end()) {
        out.insert(QStringLiteral("known"), false);
        out.insert(QStringLiteral("events"), QJsonArray());
        out.insert(QStringLiteral("active"), false);
        out.insert(QStringLiteral("done"), false);
        out.insert(QStringLiteral("total"), 0);
        return out;
    }
    const IntendTapeState &state = it.value();
    QJsonArray events;
    for (int i = qMax(0, since); i < state.events.size(); ++i)
        events.append(state.events.at(i));
    out.insert(QStringLiteral("known"), true);
    out.insert(QStringLiteral("events"), events);
    out.insert(QStringLiteral("active"), state.active);
    out.insert(QStringLiteral("done"), state.done);
    out.insert(QStringLiteral("total"), state.events.size());
    return out;
}

QJsonObject AwayService::intendStartRequest(const QString &peer, const QString &text)
{
    auto fail = [](const QString &code, const QString &error) {
        QJsonObject out;
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("code"), code);
        out.insert(QStringLiteral("error"), error);
        return out;
    };
    bool expected = false;
    if (!m_requestBusy.compare_exchange_strong(expected, true))
        return fail(QStringLiteral("busy"), QStringLiteral("已有请求进行中"));
    const QString jobId = AwayProtocol::generateId();
    {
        std::lock_guard<std::mutex> lock(m_intendReqMutex);
        m_intendReqJob = IntendRequestJob();
        m_intendReqJob.id = jobId;
        m_intendReqJob.statuses.append(QStringLiteral("请求中 · %1").arg(peer));
    }
    if (m_requestThread.joinable())
        m_requestThread.join();
    m_requestCancel.store(false);
    QMetaObject::invokeMethod(
        this,
        [this, peer]() {
            m_error.clear();
            m_notice.clear();
            m_activePeer = peer;
            m_status = QStringLiteral("请求中 · %1").arg(peer);
            emit stateChanged();
        },
        Qt::QueuedConnection);
    m_requestThread = std::thread([this, peer, text]() { requestWorker(peer, text, true); });
    QJsonObject out;
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("jobId"), jobId);
    return out;
}

QJsonObject AwayService::intendRequestPoll(const QString &jobId, int sinceStatus)
{
    QJsonObject out;
    std::lock_guard<std::mutex> lock(m_intendReqMutex);
    if (jobId.isEmpty() || jobId != m_intendReqJob.id) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("code"), QStringLiteral("unknown_job"));
        out.insert(QStringLiteral("error"), QStringLiteral("unknown job"));
        return out;
    }
    QJsonArray statuses;
    for (int i = qMax(0, sinceStatus); i < m_intendReqJob.statuses.size(); ++i)
        statuses.append(m_intendReqJob.statuses.at(i));
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("statuses"), statuses);
    out.insert(QStringLiteral("done"), m_intendReqJob.done);
    out.insert(QStringLiteral("result"), m_intendReqJob.result);
    return out;
}

QJsonObject AwayService::intendSetSessionFavoriteJson(const QJsonObject &body)
{
    auto fail = [](const QString &code, const QString &error) {
        return QJsonObject{{QStringLiteral("ok"), false},
                           {QStringLiteral("code"), code},
                           {QStringLiteral("error"), error}};
    };
    const QString id = body.value(QStringLiteral("id")).toString().trimmed();
    if (id.isEmpty())
        return fail(QStringLiteral("invalid_session"), QStringLiteral("invalid session"));
    const QJsonValue favoriteValue = body.value(QStringLiteral("favorite"));
    if (!favoriteValue.isBool())
        return fail(QStringLiteral("invalid_favorite"),
                    QStringLiteral("favorite must be a boolean"));
    const bool favorite = favoriteValue.toBool();
    bool changed = false;
    {
        QMutexLocker lock(&awayFileMutex());
        AwayStore store(Settings::configDir());
        QString warning;
        store.load(&warning);
        AwayChatSession *session = store.findSessionMutable(id);
        if (!session || !IntendProtocol::isPhonePeerId(session->peerDeviceId))
            return fail(QStringLiteral("unknown_session"), QStringLiteral("unknown session"));
        if (session->favorite != favorite) {
            session->favorite = favorite;
            changed = store.save();
        }
    }
    if (changed)
        emitChatUpdated();
    return QJsonObject{{QStringLiteral("ok"), true},
                       {QStringLiteral("id"), id},
                       {QStringLiteral("favorite"), favorite}};
}

QJsonObject AwayService::intendSetSessionRenameJson(const QJsonObject &body)
{
    auto fail = [](const QString &code, const QString &error) {
        return QJsonObject{{QStringLiteral("ok"), false},
                           {QStringLiteral("code"), code},
                           {QStringLiteral("error"), error}};
    };
    const QString id = body.value(QStringLiteral("id")).toString().trimmed();
    if (id.isEmpty())
        return fail(QStringLiteral("invalid_session"), QStringLiteral("invalid session"));
    const QJsonValue titleValue = body.value(QStringLiteral("title"));
    if (!titleValue.isString())
        return fail(QStringLiteral("invalid_title"), QStringLiteral("title must be a string"));
    const QString title = titleValue.toString().trimmed().left(64);
    bool changed = false;
    {
        QMutexLocker lock(&awayFileMutex());
        AwayStore store(Settings::configDir());
        QString warning;
        store.load(&warning);
        AwayChatSession *session = store.findSessionMutable(id);
        if (!session || !IntendProtocol::isPhonePeerId(session->peerDeviceId))
            return fail(QStringLiteral("unknown_session"), QStringLiteral("unknown session"));
        if (session->title != title) {
            session->title = title;
            changed = store.save();
        }
    }
    if (changed)
        emitChatUpdated();
    return QJsonObject{{QStringLiteral("ok"), true},
                       {QStringLiteral("id"), id},
                       {QStringLiteral("title"), title}};
}

QJsonObject AwayService::intendDeleteSessionJson(const QJsonObject &body)
{
    auto fail = [](const QString &code, const QString &error) {
        return QJsonObject{{QStringLiteral("ok"), false},
                           {QStringLiteral("code"), code},
                           {QStringLiteral("error"), error}};
    };
    const QString id = body.value(QStringLiteral("id")).toString().trimmed();
    if (id.isEmpty())
        return fail(QStringLiteral("invalid_session"), QStringLiteral("invalid session"));
    bool changed = false;
    {
        QMutexLocker lock(&awayFileMutex());
        AwayStore store(Settings::configDir());
        QString warning;
        store.load(&warning);
        const AwayChatSession *session = store.findSession(id);
        if (!session || !IntendProtocol::isPhonePeerId(session->peerDeviceId))
            return fail(QStringLiteral("unknown_session"), QStringLiteral("unknown session"));
        changed = store.removeSession(id);
        if (changed)
            store.save();
    }
    if (!changed)
        return fail(QStringLiteral("unknown_session"), QStringLiteral("unknown session"));
    emitChatUpdated();
    return QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("id"), id}};
}

void AwayService::intendRecordTicketDownload(const QString &sessionId, const QString &messageId,
                                             const QString &name, qint64 size,
                                             const QString &sha256, const QString &path)
{
    if (sessionId.isEmpty() || messageId.isEmpty())
        return;
    bool changed = false;
    {
        QMutexLocker lock(&awayFileMutex());
        AwayStore store(Settings::configDir());
        QString warning;
        store.load(&warning);
        AwayChatSession *session = store.findSessionMutable(sessionId);
        AwayChatMessage *message = findMutableMessage(session, messageId);
        if (message) {
            bool exists = false;
            for (const AwayProtocol::AwayTransfer &transfer : message->transfers) {
                if (transfer.direction == QLatin1String("out") && transfer.path == path
                    && transfer.name == name) {
                    exists = true;
                    break;
                }
            }
            if (!exists) {
                AwayProtocol::AwayTransfer transfer;
                transfer.direction = QStringLiteral("out");
                transfer.name = name;
                transfer.size = quint64(size);
                transfer.sha256 = sha256;
                transfer.path = path;
                transfer.status = QStringLiteral("done");
                message->transfers.push_back(transfer);
                if (session)
                    session->updatedAt = isoNowUtc();
                changed = store.save();
            }
        }
    }
    if (changed)
        emitChatUpdated();
}
