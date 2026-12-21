#include "core/AwayService.h"

#include "core/AwayDiscovery.h"
#include "core/AwaySession.h"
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

AwayExchange makeExchangeRecord(const AwayRequestOutcome &outcome, const QString &role)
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
    if (exchange.summary.isEmpty())
        exchange.summary = AwayProtocol::fallbackSummary(exchange);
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

AwayRequestHandler makeFakeHandler(const std::shared_ptr<FakeScript> &script)
{
    return [script](const AwayProtocol::Envelope &request, AwaySession &session) {
        AwayHandlerReply reply;
        FakeEntry entry;
        if (script && !script->entries.isEmpty()) {
            const int index = qMin(script->nextIndex, script->entries.size() - 1);
            entry = script->entries.at(index);
            ++script->nextIndex;
        }
        const QString requestText = request.body.value(QStringLiteral("text")).toString();
        QString content = entry.content;
        int sentFiles = 0;
        for (const QJsonValue &value : entry.toolCalls) {
            const QJsonObject toolCall = value.toObject();
            QString name;
            QJsonObject arguments;
            if (toolCall.contains(QStringLiteral("function"))) {
                const QJsonObject fn = toolCall.value(QStringLiteral("function")).toObject();
                name = fn.value(QStringLiteral("name")).toString();
                const QJsonValue rawArgs = fn.value(QStringLiteral("arguments"));
                if (rawArgs.isString()) {
                    const QJsonDocument doc = QJsonDocument::fromJson(rawArgs.toString().toUtf8());
                    if (doc.isObject())
                        arguments = doc.object();
                } else if (rawArgs.isObject()) {
                    arguments = rawArgs.toObject();
                }
            } else {
                name = toolCall.value(QStringLiteral("name")).toString();
                const QJsonValue rawArgs = toolCall.value(QStringLiteral("arguments"));
                if (rawArgs.isString()) {
                    const QJsonDocument doc = QJsonDocument::fromJson(rawArgs.toString().toUtf8());
                    if (doc.isObject())
                        arguments = doc.object();
                } else if (rawArgs.isObject()) {
                    arguments = rawArgs.toObject();
                }
            }
            if (name != QLatin1String("send_files"))
                continue;
            QStringList paths;
            const QJsonValue pathsValue = arguments.value(QStringLiteral("paths"));
            if (pathsValue.isArray()) {
                for (const QJsonValue &pathValue : pathsValue.toArray()) {
                    if (pathValue.isString() && !pathValue.toString().trimmed().isEmpty())
                        paths.push_back(pathValue.toString());
                }
            } else if (pathsValue.isString() && !pathsValue.toString().trimmed().isEmpty()) {
                paths.push_back(pathsValue.toString());
            }
            if (paths.isEmpty() && arguments.value(QStringLiteral("path")).isString())
                paths.push_back(arguments.value(QStringLiteral("path")).toString());
            if (paths.isEmpty())
                continue;
            QVector<AwayFileTransferResult> results;
            QString fileError;
            const bool ok = session.sendFiles(paths, &results, &fileError);
            AwayProtocol::AwayAction action;
            action.op = QStringLiteral("send_files");
            action.path = paths.join(QStringLiteral("; "));
            action.ok = ok;
            action.error = fileError;
            reply.actions.push_back(action);
            if (ok)
                sentFiles += results.size();
            else if (content.isEmpty())
                content = fileError;
        }
        if (content.isEmpty()) {
            if (sentFiles > 0)
                content = QStringLiteral("已发送 %1 个文件").arg(sentFiles);
            else
                content = QStringLiteral("已收到请求：%1").arg(requestText);
        }
        reply.ok = true;
        reply.reply = content;
        return reply;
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
        QSettings ini(Settings::configFile(), QSettings::IniFormat);
        ini.setValue(QStringLiteral("away.enabled"), true);
        ini.sync();
        m_error.clear();
        startListening();
    } else {
        stopListening();
        QSettings ini(Settings::configFile(), QSettings::IniFormat);
        ini.setValue(QStringLiteral("away.enabled"), false);
        ini.sync();
        m_state = QStringLiteral("stopped");
        m_status = QStringLiteral("已关闭");
        m_listening = false;
        m_activePeer.clear();
        emit stateChanged();
    }
}

QString AwayService::apiUrl() const
{
    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    return ini.value(QStringLiteral("away.apiUrl")).toString();
}

void AwayService::setApiUrl(const QString &value)
{
    QSettings ini(Settings::configFile(), QSettings::IniFormat);
    ini.setValue(QStringLiteral("away.apiUrl"), value.trimmed());
    ini.sync();
    emit configChanged();
}

QString AwayService::model() const
{
    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    return ini.value(QStringLiteral("away.model")).toString();
}

void AwayService::setModel(const QString &value)
{
    QSettings ini(Settings::configFile(), QSettings::IniFormat);
    ini.setValue(QStringLiteral("away.model"), value.trimmed());
    ini.sync();
    emit configChanged();
}

bool AwayService::apiConfigured() const
{
    return !apiUrl().trimmed().isEmpty() && !model().trimmed().isEmpty() && m_store.hasApiKey();
}

bool AwayService::backupBeforeWrite() const
{
    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    return ini.value(QStringLiteral("away.backupBeforeWrite"), true).toBool();
}

void AwayService::setBackupBeforeWrite(bool value)
{
    QSettings ini(Settings::configFile(), QSettings::IniFormat);
    ini.setValue(QStringLiteral("away.backupBeforeWrite"), value);
    ini.sync();
    emit configChanged();
}

QString AwayService::receiveDir() const
{
    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    const QString configured = ini.value(QStringLiteral("away.receiveDir")).toString().trimmed();
    return configured.isEmpty() ? defaultReceiveDir() : configured;
}

void AwayService::setReceiveDir(const QString &value)
{
    QSettings ini(Settings::configFile(), QSettings::IniFormat);
    ini.setValue(QStringLiteral("away.receiveDir"), value.trimmed());
    ini.sync();
    emit configChanged();
}

QString AwayService::lastPeerId() const
{
    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    return ini.value(QStringLiteral("away.lastPeerId")).toString();
}

void AwayService::setLastPeerId(const QString &value)
{
    QSettings ini(Settings::configFile(), QSettings::IniFormat);
    ini.setValue(QStringLiteral("away.lastPeerId"), value.trimmed());
    ini.sync();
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
        return false;
    }
    if (!m_store.save(&error)) {
        m_error = error;
        emit stateChanged();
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
    emit exchangesChanged();
}

void AwayService::clearError()
{
    m_error.clear();
    emit stateChanged();
}

void AwayService::reloadStores()
{
    QString warning;
    m_nearbyStore.load(&warning);
    m_store.load(&warning);
    emit peersChanged();
    emit exchangesChanged();
}

void AwayService::shutdown()
{
    stopListening();
    if (m_requestThread.joinable())
        m_requestThread.join();
    m_requestBusy.store(false);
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

    const QString recvDir = receiveDir();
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
        AwaySession session(nearby, options);
        AwayListenOutcome outcome;
        const bool ok = session.runExecutor(
            socket,
            [](const AwayProtocol::Envelope &request, AwaySession &) {
                AwayHandlerReply reply;
                reply.ok = true;
                reply.reply = QStringLiteral("已收到请求：%1")
                                  .arg(request.body.value(QStringLiteral("text")).toString());
                return reply;
            },
            &outcome);
        delete socket;
        if (ok && outcome.handledCount > 0) {
            const AwayExchange exchange = makeExchangeRecord(outcome.request, QStringLiteral("executor"));
            saveExchangeRecord(store, exchange);
            const QString summary = exchange.summary;
            const QString peer = exchange.peerName.isEmpty() ? exchange.peerDeviceId : exchange.peerName;
            QMetaObject::invokeMethod(
                this,
                [this, summary, peer]() {
                    m_activePeer.clear();
                    m_status = QStringLiteral("已开启 · 最后：%1 · %2").arg(peer, summary);
                    QString w;
                    m_store.load(&w);
                    emit exchangesChanged();
                    emit stateChanged();
                },
                Qt::QueuedConnection);
        }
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
    m_error.clear();
    m_activePeer = peerIdOrName;
    emit stateChanged();
    m_requestThread = std::thread([this, peerIdOrName, text]() {
        requestWorker(peerIdOrName, text);
    });
}

void AwayService::requestWorker(QString peer, QString text)
{
    auto finish = [this](bool ok, const QString &error, const QString &summary) {
        QMetaObject::invokeMethod(
            this,
            [this, ok, error, summary]() {
                m_requestBusy.store(false);
                m_activePeer.clear();
                m_error = error;
                if (ok)
                    m_status = summary;
                QString w;
                m_store.load(&w);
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

    QString targetDeviceId;
    for (const NearbyPeer &item : nearby.trustedPeers()) {
        if (item.deviceId == peer || item.name.compare(peer, Qt::CaseInsensitive) == 0) {
            targetDeviceId = item.deviceId;
            break;
        }
    }
    if (targetDeviceId.isEmpty()) {
        finish(false, QStringLiteral("目标设备不在信任列表中"), QString());
        return;
    }
    const QVector<AwayDiscoveredPeer> peers =
        AwayDiscovery::findPeers(nearby.deviceId(), 1500, 2, nullptr, AwayProtocol::kUdpPort, true);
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
        finish(false, QStringLiteral("未在局域网发现目标设备"), QString());
        return;
    }

    QTcpSocket socket;
    socket.setProxy(QNetworkProxy::NoProxy);
    socket.connectToHost(host, port);
    if (!socket.waitForConnected(8000)) {
        finish(false, QStringLiteral("连接对端失败：%1").arg(socket.errorString()), QString());
        return;
    }
    AwaySessionOptions options;
    options.receiveDir = receiveDir();
    QDir().mkpath(options.receiveDir);
    options.autoAcceptFiles = true;
    options.connectTimeoutMs = 8000;
    AwaySession session(nearby, options);
    AwayRequestOutcome outcome;
    const bool ran = session.runRequester(&socket, text, QJsonArray(), QStringList(), &outcome);
    if (ran) {
        const AwayExchange exchange = makeExchangeRecord(outcome, QStringLiteral("requester"));
        saveExchangeRecord(store, exchange);
    }
    const bool ok = ran && outcome.ok;
    finish(ok, ok ? QString() : (outcome.error.isEmpty() ? QStringLiteral("请求失败") : outcome.error),
           outcome.summary);
}

QJsonObject AwayService::probeJson(Settings &settings)
{
    Q_UNUSED(settings);
    const QString configDir = Settings::configDir();
    NearbyStore nearby(configDir);
    QString warning;
    nearby.load(&warning);
    AwayStore store(configDir);
    store.load(&warning);
    QJsonObject root = store.probeJson();
    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    const QString apiUrl = ini.value(QStringLiteral("away.apiUrl")).toString();
    const QString model = ini.value(QStringLiteral("away.model")).toString();
    const QString configuredDir = ini.value(QStringLiteral("away.receiveDir")).toString();
    root.insert(QStringLiteral("enabled"), ini.value(QStringLiteral("away.enabled"), false).toBool());
    root.insert(QStringLiteral("listening"), false);
    root.insert(QStringLiteral("activePeer"), QString());
    root.insert(QStringLiteral("apiUrl"), apiUrl);
    root.insert(QStringLiteral("model"), model);
    root.insert(QStringLiteral("apiConfigured"),
                !apiUrl.trimmed().isEmpty() && !model.trimmed().isEmpty() && store.hasApiKey());
    root.insert(QStringLiteral("receiveDir"),
                configuredDir.trimmed().isEmpty() ? defaultReceiveDir() : configuredDir);
    root.insert(QStringLiteral("backupBeforeWrite"),
                ini.value(QStringLiteral("away.backupBeforeWrite"), true).toBool());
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
    AwayRequestHandler handler = makeFakeHandler(script);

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
                makeExchangeRecord(outcome.request, QStringLiteral("executor"));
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
    QString connectHost = host.trimmed();
    quint16 connectPort = port;
    QString targetDeviceId;

    if (connectHost.isEmpty()) {
        bool foundTrusted = false;
        for (const NearbyPeer &peer : nearby.trustedPeers()) {
            if (target.trimmed().isEmpty() || peer.deviceId == target
                || peer.name.compare(target, Qt::CaseInsensitive) == 0) {
                targetDeviceId = peer.deviceId;
                foundTrusted = true;
                break;
            }
        }
        if (!foundTrusted) {
            result.error = target.trimmed().isEmpty()
                               ? QStringLiteral("没有已信任设备")
                               : QStringLiteral("目标设备不在信任列表中");
            result.json.insert(QStringLiteral("ok"), false);
            result.json.insert(QStringLiteral("error"), result.error);
            result.json.insert(QStringLiteral("code"), QStringLiteral("target_not_trusted"));
            writeJsonOut(outFile, result.json, nullptr);
            return result;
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
            result.error = QStringLiteral("未在局域网发现目标设备（可先用 --away-host 指定 IP）");
            result.json.insert(QStringLiteral("ok"), false);
            result.json.insert(QStringLiteral("error"), result.error);
            result.json.insert(QStringLiteral("code"), QStringLiteral("peer_not_found"));
            result.json.insert(QStringLiteral("targetDeviceId"), targetDeviceId);
            writeJsonOut(outFile, result.json, nullptr);
            return result;
        }
    } else if (!targetDeviceId.isEmpty()) {
        targetDeviceId.clear();
    }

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
        result.error = QStringLiteral("连接对端 %1:%2 失败：%3")
                           .arg(connectHost)
                           .arg(connectPort)
                           .arg(socket.errorString());
        result.json.insert(QStringLiteral("ok"), false);
        result.json.insert(QStringLiteral("error"), result.error);
        result.json.insert(QStringLiteral("code"), QStringLiteral("connect_failed"));
        result.json.insert(QStringLiteral("host"), connectHost);
        result.json.insert(QStringLiteral("port"), int(connectPort));
        writeJsonOut(outFile, result.json, nullptr);
        return result;
    }

    const QSettings ini(Settings::configFile(), QSettings::IniFormat);
    const QString configuredDir = ini.value(QStringLiteral("away.receiveDir")).toString().trimmed();
    const QString recvDir = configuredDir.isEmpty() ? defaultReceiveDir() : configuredDir;
    QDir().mkpath(recvDir);
    AwaySessionOptions options;
    options.receiveDir = recvDir;
    options.autoAcceptFiles = true;
    options.overallDeadlineMs = deadlineMs;
    AwaySessionCallbacks callbacks;
    AwaySession session(nearby, options, callbacks);
    AwayRequestOutcome outcome;
    const bool ran = session.runRequester(&socket, requestText, QJsonArray(), sendFiles, &outcome);
    if (ran) {
        const AwayExchange exchange = makeExchangeRecord(outcome, QStringLiteral("requester"));
        saveExchangeRecord(store, exchange);
    }
    const bool ok = ran && outcome.ok;
    result.ok = ok;
    if (!ok)
        result.error = outcome.error.isEmpty()
                           ? (ran ? QStringLiteral("请求未成功") : QStringLiteral("请求失败"))
                           : outcome.error;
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
