#include "core/AwayService.h"

#include "core/AwayAgent.h"
#include "core/AwayDiscovery.h"
#include "core/AwaySession.h"
#include "core/AwayTools.h"
#include "core/NearbyProtocol.h"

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
#include <QNetworkProxy>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>

#include <algorithm>
#include <memory>
#include <mutex>

namespace {

QString isoNowUtc()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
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

} // namespace

AwayService::AwayService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_nearbyStore(Settings::configDir())
    , m_store(Settings::configDir())
{
    QString warning;
    m_nearbyStore.load(&warning);
    m_store.load(&warning);
    if (m_store.markOpenExchangesInterrupted() > 0)
        m_store.save();
    if (enabled()) {
        QMetaObject::invokeMethod(this, [this]() { startListening(); }, Qt::QueuedConnection);
    }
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

void AwayService::setEnabled(bool value)
{
    if (value == enabled()) {
        if (value && !m_listening && !isLocked())
            startListening();
        return;
    }
    if (value) {
        if (isLocked()) {
            m_error = QStringLiteral("锁定时不能开启离开一下");
            emit stateChanged();
            return;
        }
        if (trustedPeers().isEmpty()) {
            m_error = QStringLiteral("需要先通过附近传输配对至少一个信任设备");
            emit stateChanged();
            return;
        }
        if (!apiConfigured()) {
            m_error = QStringLiteral("请先配置 API 地址、模型和 API Key");
            emit stateChanged();
            return;
        }
        if (m_settings)
            m_settings->setAwayEnabled(true);
        else {
            QSettings ini(Settings::configFile(), QSettings::IniFormat);
            ini.setValue(QStringLiteral("away.enabled"), true);
            ini.sync();
        }
        m_error.clear();
        startListening();
    } else {
        m_requestCancel.store(true);
        stopListening();
        if (m_settings)
            m_settings->setAwayEnabled(false);
        else {
            QSettings ini(Settings::configFile(), QSettings::IniFormat);
            ini.setValue(QStringLiteral("away.enabled"), false);
            ini.sync();
        }
        m_state = QStringLiteral("stopped");
        m_status = QStringLiteral("已关闭");
        m_listening = false;
        m_activePeer.clear();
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
    m_store.clearApiKey();
    m_store.save();
    emit configChanged();
    emit stateChanged();
}

void AwayService::clearHistory()
{
    m_store.clearExchanges();
    m_store.save();
    m_unread = 0;
    emit exchangesChanged();
}

void AwayService::clearError()
{
    m_error.clear();
    emit stateChanged();
}

void AwayService::markRead()
{
    if (m_unread == 0)
        return;
    m_unread = 0;
    emit exchangesChanged();
}

void AwayService::refresh()
{
    QString warning;
    m_nearbyStore.load(&warning);
    m_store.load(&warning);
    emit peersChanged();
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
    else {
        stopListening();
        m_state = QStringLiteral("stopped");
        m_status = QStringLiteral("已关闭");
        m_listening = false;
        m_activePeer.clear();
        emit stateChanged();
    }
}

void AwayService::shutdown()
{
    m_requestCancel.store(true);
    stopListening();
    if (m_requestThread.joinable())
        m_requestThread.join();
    m_requestBusy.store(false);
    if (m_testThread.joinable())
        m_testThread.join();
    m_testing.store(false);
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
            emit stateChanged();
        },
        Qt::QueuedConnection);
}

void AwayService::startListening()
{
    if (m_listenThread.joinable())
        return;
    m_listenStop.store(false);
    m_state = QStringLiteral("starting");
    m_status = QStringLiteral("正在开启…");
    m_error.clear();
    m_listening = false;
    emit stateChanged();
    m_listenThread = std::thread([this]() { listenWorker(); });
}

void AwayService::stopListening()
{
    m_listenStop.store(true);
    if (m_listenThread.joinable())
        m_listenThread.join();
    m_listening = false;
}

void AwayService::listenWorker()
{
    const QString configDir = Settings::configDir();
    NearbyStore nearby(configDir);
    QString warning;
    nearby.load(&warning);
    AwayStore store(configDir);
    store.load(&warning);
    if (store.markOpenExchangesInterrupted() > 0)
        store.save();

    const QString configuredRecv =
        QSettings(Settings::configFile(), QSettings::IniFormat)
            .value(QStringLiteral("away.receiveDir"))
            .toString()
            .trimmed();
    const QString recvDir = configuredRecv.isEmpty() ? defaultReceiveDir() : configuredRecv;
    QDir().mkpath(recvDir);

    QTcpServer server;
    if (!server.listen(QHostAddress::AnyIPv4, AwayProtocol::kTcpPort)) {
        postState(QStringLiteral("error"), QStringLiteral("监听失败"),
                  QStringLiteral("端口 %1 被占用或无法监听").arg(AwayProtocol::kTcpPort));
        return;
    }
    AwayDiscovery::Responder responder;
    QString discoveryError;
    responder.start(nearby.deviceId(), nearby.name(), server.serverPort(), &discoveryError);
    postState(QStringLiteral("listening"), QStringLiteral("已开启 · 等待已信任设备"));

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
        AwaySession *sessionPtr = nullptr;
        AwaySessionCallbacks callbacks;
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
        AwaySession session(nearby, options, callbacks);
        sessionPtr = &session;
        AwayListenOutcome outcome;
        const AwayAgentConfig agentConfig = AwayAgent::loadConfig(configDir);
        const bool ok = session.runExecutor(
            socket, makeAgentHandler(agentConfig, configDir), &outcome);
        sessionPtr = nullptr;
        delete socket;
        const bool recorded = ok && outcome.handledCount > 0;
        QString summary;
        QString peer;
        if (recorded) {
            const AwayExchange exchange =
                makeExchangeRecord(outcome.request, QStringLiteral("executor"), agentConfig);
            saveExchangeRecord(store, exchange);
            summary = exchange.summary;
            peer = exchange.peerName.isEmpty() ? exchange.peerDeviceId : exchange.peerName;
        }
        const bool stopped = m_listenStop.load();
        QMetaObject::invokeMethod(
            this,
            [this, recorded, stopped, summary, peer]() {
                m_activePeer.clear();
                QString w;
                m_store.load(&w);
                if (recorded) {
                    ++m_unread;
                    if (!stopped)
                        m_status = QStringLiteral("已开启 · 最后：%1 · %2").arg(peer, summary);
                } else if (!stopped && m_state == QLatin1String("listening")) {
                    m_status = QStringLiteral("已开启 · 等待已信任设备");
                }
                emit exchangesChanged();
                emit stateChanged();
            },
            Qt::QueuedConnection);
    }
    responder.stop();
    server.close();
    if (m_listenStop.load())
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
    m_activePeer = peerIdOrName;
    m_status = QStringLiteral("请求中 · %1").arg(peerIdOrName);
    emit stateChanged();
    m_requestThread = std::thread([this, peerIdOrName, text]() {
        requestWorker(peerIdOrName, text);
    });
}

void AwayService::requestWorker(QString peer, QString text)
{
    auto finish = [this](bool ok, const QString &error, const QString &summary,
                         bool recorded) {
        QMetaObject::invokeMethod(
            this,
            [this, ok, error, summary, recorded]() {
                m_requestBusy.store(false);
                m_activePeer.clear();
                m_error = error;
                m_status = ok
                    ? summary
                    : (error.isEmpty() ? QStringLiteral("请求失败") : error);
                QString w;
                m_store.load(&w);
                if (recorded)
                    ++m_unread;
                emit exchangesChanged();
                emit stateChanged();
            },
            Qt::QueuedConnection);
    };

    const QString configDir = Settings::configDir();
    NearbyStore nearby(configDir);
    QString warning;
    nearby.load(&warning);
    AwayStore store(configDir);
    store.load(&warning);
    const AwayAgentConfig agentConfig = AwayAgent::loadConfig(configDir);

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
        const QVector<AwayDiscoveredPeer> peers = AwayDiscovery::findPeers(
            nearby.deviceId(), 1500, 2, nullptr, AwayProtocol::kUdpPort, true);
        QString host;
        quint16 port = AwayProtocol::kTcpPort;
        for (const AwayDiscoveredPeer &candidate : peers) {
            if (candidate.deviceId == targetDeviceId) {
                host = candidate.host;
                port = candidate.tcpPort;
                break;
            }
        }
        if (host.isEmpty()) {
            if (errorOut)
                *errorOut = QStringLiteral("未在局域网发现目标设备");
            if (errorCodeOut)
                *errorCodeOut = QStringLiteral("peer_not_found");
            return;
        }

        QTcpSocket socket;
        socket.setProxy(QNetworkProxy::NoProxy);
        socket.connectToHost(host, port);
        if (!socket.waitForConnected(8000)) {
            if (errorOut)
                *errorOut = QStringLiteral("连接对端失败：%1").arg(socket.errorString());
            if (errorCodeOut)
                *errorCodeOut = QStringLiteral("connect_failed");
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
        AwaySessionCallbacks callbacks;
        callbacks.onState = [this, requested](const QString &state) {
            QString phase;
            if (state == QLatin1String("waiting_result"))
                phase = QStringLiteral("等待结果");
            else if (state == QLatin1String("handling_request"))
                phase = QStringLiteral("对端执行中");
            if (phase.isEmpty())
                return;
            QMetaObject::invokeMethod(
                this,
                [this, requested, phase]() {
                    if (!m_requestBusy.load())
                        return;
                    m_status = QStringLiteral("请求中 · %1 · %2").arg(requested, phase);
                    emit stateChanged();
                },
                Qt::QueuedConnection);
        };
        callbacks.onProgress = [this, requested](const AwayProtocol::Envelope &envelope) {
            const QString text =
                envelope.body.value(QStringLiteral("text")).toString().left(60);
            if (text.isEmpty())
                return;
            QMetaObject::invokeMethod(
                this,
                [this, requested, text]() {
                    if (!m_requestBusy.load())
                        return;
                    m_status = QStringLiteral("请求中 · %1 · %2").arg(requested, text);
                    emit stateChanged();
                },
                Qt::QueuedConnection);
        };
        AwaySession session(nearby, options, callbacks);
        AwayRequestOutcome localOutcome;
        const bool ran =
            session.runRequester(&socket, requestText, QJsonArray(), QStringList(), &localOutcome);
        if (ran) {
            const AwayExchange exchange =
                makeExchangeRecord(localOutcome, QStringLiteral("requester"), agentConfig);
            saveExchangeRecord(store, exchange);
        } else {
            localOutcome.error = localOutcome.error.isEmpty()
                                     ? QStringLiteral("请求失败")
                                     : localOutcome.error;
            if (errorOut)
                *errorOut = localOutcome.error;
            if (errorCodeOut)
                *errorCodeOut = localOutcome.errorCode;
        }
        if (outcome)
            *outcome = localOutcome;
        if (ranOut)
            *ranOut = ran;
    };

    if (AwayAgent::isConfigured(agentConfig, nullptr)) {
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
                       QString(), false);
            else
                finish(true, QString(), turn.reply, false);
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
        finish(ok, error, turn.outcome.summary, recordedAny);
        return;
    }

    AwayRequestOutcome outcome;
    bool ran = false;
    QString error;
    QString code;
    performRequest(peer, text, &outcome, &ran, &error, &code);
    if (!ran) {
        finish(false, error.isEmpty() ? QStringLiteral("请求失败") : error, QString(), false);
        return;
    }
    const bool ok = outcome.ok;
    finish(ok, ok ? QString() : (outcome.error.isEmpty() ? QStringLiteral("请求失败") : outcome.error),
           outcome.summary, true);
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
                                                 const QString &outFile, quint16 port)
{
    CliResult result;
    QElapsedTimer timer;
    timer.start();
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

    AwayDiscovery::Responder responder;
    QString discoveryError;
    const bool discovery =
        responder.start(nearby.deviceId(), nearby.name(), actualPort, &discoveryError,
                        AwayProtocol::kUdpPort, QHostAddress::AnyIPv4);

    const int safeSeconds = seconds <= 0 ? 30 : seconds;
    const qint64 deadlineMs = QDateTime::currentMSecsSinceEpoch() + qint64(safeSeconds) * 1000;
    QString lastError;
    QString lastCode;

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
        AwaySession session(nearby, options);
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
            result.json.insert(QStringLiteral("summary"), exchange.summary);
            result.json.insert(QStringLiteral("exchange"), outcomeToJson(outcome.request));
            responder.stop();
            server.close();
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
    writeJsonOut(outFile, result.json, nullptr);
    return result;
}

AwayService::CliResult AwayService::runRequestCli(const QString &target, const QString &text,
                                                  const QString &host, int seconds,
                                                  const QString &fakeLlmPath,
                                                  const QString &outFile,
                                                  const QStringList &sendFiles, quint16 port)
{
    CliResult result;
    QElapsedTimer timer;
    timer.start();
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
        QString connectHost = host.trimmed();
        quint16 connectPort = port;
        QString targetDeviceId;
        const QString wanted =
            peerSpec.trimmed().isEmpty() ? target.trimmed() : peerSpec.trimmed();
        if (connectHost.isEmpty()) {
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
            const std::atomic<bool> noCancel{false};
            const QVector<AwayDiscoveredPeer> peers = AwayDiscovery::findPeers(
                nearby.deviceId(), 1500, 2, &noCancel, AwayProtocol::kUdpPort, true);
            for (const AwayDiscoveredPeer &peer : peers) {
                if (peer.deviceId == targetDeviceId) {
                    connectHost = peer.host;
                    connectPort = peer.tcpPort;
                    break;
                }
            }
            if (connectHost.isEmpty()) {
                if (errorOut)
                    *errorOut =
                        QStringLiteral("未在局域网发现目标设备（可先用 --away-host 指定 IP）");
                if (codeOut)
                    *codeOut = QStringLiteral("peer_not_found");
                return false;
            }
        }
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
            if (errorOut) {
                *errorOut = QStringLiteral("连接对端 %1:%2 失败：%3")
                                .arg(connectHost)
                                .arg(connectPort)
                                .arg(socket.errorString());
            }
            if (codeOut)
                *codeOut = QStringLiteral("connect_failed");
            return false;
        }

        const QSettings ini(Settings::configFile(), QSettings::IniFormat);
        const QString configuredDir =
            ini.value(QStringLiteral("away.receiveDir")).toString().trimmed();
        const QString recvDir = configuredDir.isEmpty() ? defaultReceiveDir() : configuredDir;
        QDir().mkpath(recvDir);
        AwaySessionOptions options;
        options.receiveDir = recvDir;
        options.autoAcceptFiles = true;
        options.overallDeadlineMs = deadlineMs;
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
        if (outcomeOut)
            *outcomeOut = localOutcome;
        if (!ran) {
            if (errorOut)
                *errorOut = localOutcome.error.isEmpty() ? QStringLiteral("请求失败")
                                                         : localOutcome.error;
            if (codeOut)
                *codeOut = localOutcome.errorCode;
            return false;
        }
        if (!localOutcome.ok) {
            if (errorOut)
                *errorOut = localOutcome.error.isEmpty() ? QStringLiteral("请求未成功")
                                                         : localOutcome.error;
            if (codeOut)
                *codeOut = localOutcome.errorCode;
        }
        return true;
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
    json.insert(QStringLiteral("elapsedMs"), double(timer.elapsed()));
    result.json = json;
    QString outError;
    if (!writeJsonOut(outFile, result.json, &outError)) {
        result.ok = false;
        result.error = outError;
    }
    return result;
}
