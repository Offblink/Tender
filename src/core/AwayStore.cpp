#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "core/AwayStore.h"
#include "core/NearbyCrypto.h"
#include "core/Settings.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QString>

#include <string>

using namespace AwayProtocol;

namespace {

QString isoNow()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

QString timestampSuffix()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
}

std::wstring winPathW(const QString &path)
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

bool atomicWriteFile(const QString &path, const QByteArray &bytes, QString *error)
{
    const QString dirPath = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dirPath)) {
        if (error)
            *error = QStringLiteral("无法创建目录 %1").arg(dirPath);
        return false;
    }
    const QString tmp = path + QStringLiteral(".tmp-")
                        + QString::number(QRandomGenerator::global()->generate64(), 16)
                        + QStringLiteral("-") + timestampSuffix();
    QFile file(tmp);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = QStringLiteral("无法写入临时文件 %1").arg(tmp);
        return false;
    }
    qint64 written = 0;
    while (written < bytes.size()) {
        const qint64 chunk = file.write(bytes.constData() + written, bytes.size() - written);
        if (chunk <= 0)
            break;
        written += chunk;
    }
    file.flush();
    file.close();
    if (written != bytes.size()) {
        QFile::remove(tmp);
        if (error)
            *error = QStringLiteral("写入临时文件失败：%1").arg(path);
        return false;
    }
    if (!MoveFileExW(winPathW(tmp).c_str(), winPathW(path).c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD code = GetLastError();
        QFile::remove(tmp);
        if (error)
            *error = QStringLiteral("原子替换 %1 失败（Win32 %2）").arg(path).arg(code);
        return false;
    }
    return true;
}

QJsonObject takeExtra(QJsonObject object, const QStringList &knownKeys)
{
    for (const QString &key : knownKeys)
        object.remove(key);
    return object;
}

} // namespace

AwayStore::AwayStore(const QString &configDir)
    : m_dir(configDir.isEmpty() ? Settings::configDir() : configDir)
{
    QDir().mkpath(m_dir);
}

QString AwayStore::storePath() const
{
    return QDir(m_dir).filePath(QStringLiteral("away.json"));
}

QString AwayStore::auditPath() const
{
    return QDir(m_dir).filePath(QStringLiteral("away-audit.jsonl"));
}

QString AwayStore::backupDir() const
{
    return QDir(m_dir).filePath(QStringLiteral("away-backup"));
}

bool AwayStore::load(QString *warning)
{
    if (warning)
        warning->clear();
    QDir().mkpath(m_dir);

    QFile file(storePath());
    if (!file.exists()) {
        m_rawRoot = QJsonObject();
        m_apiKeyProtected.clear();
        m_exchanges.clear();
        m_sessions.clear();
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        if (warning)
            *warning = QStringLiteral("无法读取 away.json");
        return false;
    }
    const QByteArray bytes = file.readAll();
    file.close();

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    bool corrupt = parseError.error != QJsonParseError::NoError || !doc.isObject();
    QJsonObject root;
    if (!corrupt) {
        root = doc.object();
        const QJsonValue versionValue = root.value(QStringLiteral("v"));
        if (!versionValue.isDouble() || versionValue.toInt(-1) != AwayProtocol::kVersion)
            corrupt = true;
    }

    if (corrupt) {
        const QString backup = storePath() + QStringLiteral(".bak-") + timestampSuffix();
        QFile::remove(backup);
        QFile::rename(storePath(), backup);
        m_rawRoot = QJsonObject();
        m_apiKeyProtected.clear();
        m_exchanges.clear();
        m_sessions.clear();
        if (warning) {
            *warning = QStringLiteral("away.json 已损坏或版本不支持，旧文件备份为 %1 并重建")
                           .arg(QFileInfo(backup).fileName());
        }
        return save();
    }

    m_rawRoot = root;
    m_apiKeyProtected = QByteArray::fromBase64(
        root.value(QStringLiteral("apiKeyProtected")).toString().toLatin1());
    m_exchanges.clear();
    const QJsonArray exchanges = root.value(QStringLiteral("exchanges")).toArray();
    for (const QJsonValue &value : exchanges) {
        if (!value.isObject())
            continue;
        AwayExchange exchange = exchangeFromJson(value.toObject());
        if (!exchange.id.isEmpty())
            m_exchanges.push_back(exchange);
    }
    m_sessions.clear();
    const QJsonArray sessions = root.value(QStringLiteral("sessions")).toArray();
    for (const QJsonValue &value : sessions) {
        if (!value.isObject())
            continue;
        AwayChatSession session = chatSessionFromJson(value.toObject());
        if (!session.id.isEmpty())
            m_sessions.push_back(session);
    }
    return true;
}

bool AwayStore::save(QString *error)
{
    if (!QDir().mkpath(m_dir)) {
        if (error)
            *error = QStringLiteral("无法创建配置目录");
        return false;
    }
    QJsonObject root = m_rawRoot;
    root.insert(QStringLiteral("v"), AwayProtocol::kVersion);
    if (m_apiKeyProtected.isEmpty()) {
        root.remove(QStringLiteral("apiKeyProtected"));
    } else {
        root.insert(QStringLiteral("apiKeyProtected"),
                    QString::fromLatin1(m_apiKeyProtected.toBase64()));
    }
    QJsonArray exchanges;
    for (const AwayExchange &exchange : m_exchanges)
        exchanges.append(exchangeToJson(exchange));
    root.insert(QStringLiteral("exchanges"), exchanges);
    QJsonArray sessions;
    for (const AwayChatSession &session : m_sessions)
        sessions.append(chatSessionToJson(session));
    root.insert(QStringLiteral("sessions"), sessions);
    m_rawRoot = root;

    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    return atomicWriteFile(storePath(), bytes, error);
}

bool AwayStore::hasApiKey() const
{
    return !m_apiKeyProtected.isEmpty();
}

bool AwayStore::setApiKey(const QString &key, QString *error)
{
    const QString trimmed = key.trimmed();
    if (trimmed.isEmpty()) {
        clearApiKey();
        return true;
    }
    const QByteArray protectedBlob = NearbyCrypto::protectData(
        trimmed.toUtf8(), QString::fromLatin1(AwayProtocol::kApiKeyDescription), error);
    if (protectedBlob.isEmpty())
        return false;
    m_apiKeyProtected = protectedBlob;
    return true;
}

void AwayStore::clearApiKey()
{
    m_apiKeyProtected.clear();
}

QString AwayStore::apiKey(QString *error) const
{
    if (m_apiKeyProtected.isEmpty()) {
        if (error)
            *error = QStringLiteral("未配置 API Key");
        return {};
    }
    const QByteArray plain = NearbyCrypto::unprotectData(m_apiKeyProtected, error);
    if (plain.isEmpty())
        return {};
    return QString::fromUtf8(plain);
}

const AwayExchange *AwayStore::findExchange(const QString &id) const
{
    for (const AwayExchange &exchange : m_exchanges) {
        if (exchange.id == id)
            return &exchange;
    }
    return nullptr;
}

bool AwayStore::upsertExchange(const AwayExchange &exchange)
{
    if (exchange.id.isEmpty())
        return false;
    for (int i = 0; i < m_exchanges.size(); ++i) {
        if (m_exchanges.at(i).id == exchange.id) {
            m_exchanges[i] = exchange;
            enforceHistoryLimit();
            return true;
        }
    }
    m_exchanges.push_back(exchange);
    enforceHistoryLimit();
    return true;
}

bool AwayStore::removeExchange(const QString &id)
{
    for (int i = 0; i < m_exchanges.size(); ++i) {
        if (m_exchanges.at(i).id == id) {
            m_exchanges.removeAt(i);
            return true;
        }
    }
    return false;
}

void AwayStore::clearExchanges()
{
    m_exchanges.clear();
}

void AwayStore::enforceHistoryLimit(int limit)
{
    const int maxCount = qMax(0, limit);
    while (m_exchanges.size() > maxCount) {
        int oldestIndex = 0;
        QDateTime oldestTime = QDateTime::fromString(m_exchanges.at(0).createdAt, Qt::ISODate);
        if (!oldestTime.isValid())
            oldestTime = QDateTime::fromMSecsSinceEpoch(0, Qt::UTC);
        for (int i = 1; i < m_exchanges.size(); ++i) {
            QDateTime created = QDateTime::fromString(m_exchanges.at(i).createdAt, Qt::ISODate);
            if (!created.isValid())
                created = QDateTime::fromMSecsSinceEpoch(0, Qt::UTC);
            if (created < oldestTime) {
                oldestTime = created;
                oldestIndex = i;
            }
        }
        m_exchanges.removeAt(oldestIndex);
    }
}

bool AwayStore::closeExchange(const QString &id, const QString &status,
                              const QString &summary, const QString &closedAt)
{
    for (AwayExchange &exchange : m_exchanges) {
        if (exchange.id != id)
            continue;
        exchange.status = status;
        exchange.closedAt = closedAt.isEmpty() ? isoNow() : closedAt;
        if (summary.trimmed().isEmpty())
            exchange.summary = AwayProtocol::fallbackSummary(exchange);
        else
            exchange.summary = summary;
        return true;
    }
    return false;
}

int AwayStore::markOpenExchangesInterrupted(const QString &closedAt)
{
    int changed = 0;
    for (AwayExchange &exchange : m_exchanges) {
        if (exchange.status != QLatin1String("open"))
            continue;
        exchange.status = AwayProtocol::exchangeStatusName(AwayProtocol::ExchangeStatus::Interrupted);
        exchange.closedAt = closedAt.isEmpty() ? isoNow() : closedAt;
        if (exchange.summary.trimmed().isEmpty())
            exchange.summary = AwayProtocol::fallbackSummary(exchange);
        ++changed;
    }
    return changed;
}

bool AwayStore::appendAudit(const QJsonObject &entry, QString *error)
{
    if (!QDir().mkpath(m_dir)) {
        if (error)
            *error = QStringLiteral("无法创建配置目录");
        return false;
    }
    QJsonObject record = entry;
    if (!record.contains(QStringLiteral("time")))
        record.insert(QStringLiteral("time"), isoNow());
    QFile file(auditPath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) {
        if (error)
            *error = QStringLiteral("无法写入 audit 日志");
        return false;
    }
    QByteArray line = QJsonDocument(record).toJson(QJsonDocument::Compact);
    line.append('\n');
    const bool ok = file.write(line) == line.size();
    file.flush();
    file.close();
    if (!ok && error)
        *error = QStringLiteral("写入 audit 日志失败");
    return ok;
}

bool AwayStore::appendAudit(const QString &peer, const QString &exchangeId, const QString &op,
                            const QString &path, bool ok, qint64 bytes,
                            const QString &errorText, QString *error)
{
    QJsonObject entry;
    entry.insert(QStringLiteral("peer"), peer);
    entry.insert(QStringLiteral("exchangeId"), exchangeId);
    entry.insert(QStringLiteral("op"), op);
    entry.insert(QStringLiteral("path"), path);
    entry.insert(QStringLiteral("ok"), ok);
    entry.insert(QStringLiteral("bytes"), double(bytes));
    entry.insert(QStringLiteral("error"), errorText);
    return appendAudit(entry, error);
}

QJsonObject AwayStore::probeJson() const
{
    QString lastSummary;
    for (int i = m_exchanges.size() - 1; i >= 0; --i) {
        if (!m_exchanges.at(i).summary.isEmpty()) {
            lastSummary = m_exchanges.at(i).summary;
            break;
        }
    }
    QJsonObject object;
    object.insert(QStringLiteral("v"), AwayProtocol::kVersion);
    object.insert(QStringLiteral("apiConfigured"), hasApiKey());
    object.insert(QStringLiteral("exchangeCount"), m_exchanges.size());
    object.insert(QStringLiteral("lastSummary"), lastSummary);
    object.insert(QStringLiteral("storePath"), storePath());
    object.insert(QStringLiteral("auditPath"), auditPath());
    object.insert(QStringLiteral("backupDir"), backupDir());
    return object;
}

QJsonObject AwayStore::exchangeToJson(const AwayExchange &exchange)
{
    QJsonObject object = exchange.extra;
    object.insert(QStringLiteral("id"), exchange.id);
    object.insert(QStringLiteral("peerDeviceId"), exchange.peerDeviceId);
    object.insert(QStringLiteral("peerName"), exchange.peerName);
    object.insert(QStringLiteral("role"), exchange.role);
    object.insert(QStringLiteral("createdAt"), exchange.createdAt);
    object.insert(QStringLiteral("closedAt"), exchange.closedAt);
    object.insert(QStringLiteral("status"), exchange.status);
    object.insert(QStringLiteral("summary"), exchange.summary);
    object.insert(QStringLiteral("requestText"), exchange.requestText);
    object.insert(QStringLiteral("replyText"), exchange.replyText);

    QJsonArray messages;
    for (const AwayMessage &message : exchange.messages) {
        QJsonObject item = message.extra;
        item.insert(QStringLiteral("msgId"), message.msgId);
        item.insert(QStringLiteral("type"), message.type);
        item.insert(QStringLiteral("at"), message.at);
        item.insert(QStringLiteral("text"), message.text);
        item.insert(QStringLiteral("final"), message.final);
        messages.append(item);
    }
    object.insert(QStringLiteral("messages"), messages);

    QJsonArray actions;
    for (const AwayAction &action : exchange.actions) {
        QJsonObject item = action.extra;
        item.insert(QStringLiteral("op"), action.op);
        item.insert(QStringLiteral("path"), action.path);
        item.insert(QStringLiteral("backupPath"), action.backupPath);
        item.insert(QStringLiteral("ok"), action.ok);
        item.insert(QStringLiteral("error"), action.error);
        actions.append(item);
    }
    object.insert(QStringLiteral("actions"), actions);

    QJsonArray transfers;
    for (const AwayTransfer &transfer : exchange.transfers) {
        QJsonObject item = transfer.extra;
        item.insert(QStringLiteral("direction"), transfer.direction);
        item.insert(QStringLiteral("name"), transfer.name);
        item.insert(QStringLiteral("size"), double(transfer.size));
        item.insert(QStringLiteral("sha256"), transfer.sha256);
        item.insert(QStringLiteral("path"), transfer.path);
        item.insert(QStringLiteral("status"), transfer.status);
        transfers.append(item);
    }
    object.insert(QStringLiteral("transfers"), transfers);
    return object;
}

AwayExchange AwayStore::exchangeFromJson(const QJsonObject &object)
{
    AwayExchange exchange;
    exchange.id = object.value(QStringLiteral("id")).toString();
    exchange.peerDeviceId = object.value(QStringLiteral("peerDeviceId")).toString();
    exchange.peerName = object.value(QStringLiteral("peerName")).toString();
    exchange.role = object.value(QStringLiteral("role")).toString();
    exchange.createdAt = object.value(QStringLiteral("createdAt")).toString();
    exchange.closedAt = object.value(QStringLiteral("closedAt")).toString();
    exchange.status = object.value(QStringLiteral("status")).toString();
    exchange.summary = object.value(QStringLiteral("summary")).toString();
    exchange.requestText = object.value(QStringLiteral("requestText")).toString();
    exchange.replyText = object.value(QStringLiteral("replyText")).toString();
    exchange.extra = takeExtra(
        object, {QStringLiteral("id"), QStringLiteral("peerDeviceId"), QStringLiteral("peerName"),
                 QStringLiteral("role"), QStringLiteral("createdAt"), QStringLiteral("closedAt"),
                 QStringLiteral("status"), QStringLiteral("summary"),
                 QStringLiteral("requestText"), QStringLiteral("replyText"),
                 QStringLiteral("messages"), QStringLiteral("actions"),
                 QStringLiteral("transfers")});

    const QJsonArray messages = object.value(QStringLiteral("messages")).toArray();
    for (const QJsonValue &value : messages) {
        const QJsonObject item = value.toObject();
        AwayMessage message;
        message.msgId = item.value(QStringLiteral("msgId")).toString();
        message.type = item.value(QStringLiteral("type")).toString();
        message.at = item.value(QStringLiteral("at")).toString();
        message.text = item.value(QStringLiteral("text")).toString();
        message.final = item.value(QStringLiteral("final")).toBool(false);
        message.extra = takeExtra(item, {QStringLiteral("msgId"), QStringLiteral("type"),
                                         QStringLiteral("at"), QStringLiteral("text"),
                                         QStringLiteral("final")});
        exchange.messages.push_back(message);
    }

    const QJsonArray actions = object.value(QStringLiteral("actions")).toArray();
    for (const QJsonValue &value : actions) {
        const QJsonObject item = value.toObject();
        AwayAction action;
        action.op = item.value(QStringLiteral("op")).toString();
        action.path = item.value(QStringLiteral("path")).toString();
        action.backupPath = item.value(QStringLiteral("backupPath")).toString();
        action.ok = item.value(QStringLiteral("ok")).toBool(true);
        action.error = item.value(QStringLiteral("error")).toString();
        action.extra = takeExtra(item, {QStringLiteral("op"), QStringLiteral("path"),
                                        QStringLiteral("backupPath"), QStringLiteral("ok"),
                                        QStringLiteral("error")});
        exchange.actions.push_back(action);
    }

    const QJsonArray transfers = object.value(QStringLiteral("transfers")).toArray();
    for (const QJsonValue &value : transfers) {
        const QJsonObject item = value.toObject();
        AwayTransfer transfer;
        transfer.direction = item.value(QStringLiteral("direction")).toString();
        transfer.name = item.value(QStringLiteral("name")).toString();
        transfer.size = quint64(item.value(QStringLiteral("size")).toDouble(0));
        transfer.sha256 = item.value(QStringLiteral("sha256")).toString();
        transfer.path = item.value(QStringLiteral("path")).toString();
        transfer.status = item.value(QStringLiteral("status")).toString();
        transfer.extra = takeExtra(item, {QStringLiteral("direction"), QStringLiteral("name"),
                                          QStringLiteral("size"), QStringLiteral("sha256"),
                                          QStringLiteral("path"), QStringLiteral("status")});
        exchange.transfers.push_back(transfer);
    }
    return exchange;
}

const AwayChatSession *AwayStore::findSession(const QString &id) const
{
    for (const AwayChatSession &session : m_sessions) {
        if (session.id == id)
            return &session;
    }
    return nullptr;
}

AwayChatSession *AwayStore::findSessionMutable(const QString &id)
{
    for (AwayChatSession &session : m_sessions) {
        if (session.id == id)
            return &session;
    }
    return nullptr;
}

bool AwayStore::upsertSession(const AwayChatSession &session)
{
    if (session.id.isEmpty())
        return false;
    for (int i = 0; i < m_sessions.size(); ++i) {
        if (m_sessions.at(i).id == session.id) {
            m_sessions[i] = session;
            enforceSessionLimit();
            return true;
        }
    }
    m_sessions.push_back(session);
    enforceSessionLimit();
    return true;
}

bool AwayStore::removeSession(const QString &id)
{
    for (int i = 0; i < m_sessions.size(); ++i) {
        if (m_sessions.at(i).id == id) {
            m_sessions.removeAt(i);
            return true;
        }
    }
    return false;
}

int AwayStore::removeSessionsForPeer(const QString &peerDeviceId)
{
    int removed = 0;
    for (int i = m_sessions.size() - 1; i >= 0; --i) {
        if (m_sessions.at(i).peerDeviceId == peerDeviceId) {
            m_sessions.removeAt(i);
            ++removed;
        }
    }
    return removed;
}

void AwayStore::clearSessions()
{
    m_sessions.clear();
}

void AwayStore::enforceSessionLimit(int limit)
{
    const int maxCount = qMax(0, limit);
    while (m_sessions.size() > maxCount) {
        int oldestIndex = 0;
        QDateTime oldestTime = QDateTime::fromString(m_sessions.at(0).updatedAt, Qt::ISODate);
        if (!oldestTime.isValid())
            oldestTime = QDateTime::fromMSecsSinceEpoch(0, Qt::UTC);
        for (int i = 1; i < m_sessions.size(); ++i) {
            QDateTime updated = QDateTime::fromString(m_sessions.at(i).updatedAt, Qt::ISODate);
            if (!updated.isValid())
                updated = QDateTime::fromMSecsSinceEpoch(0, Qt::UTC);
            if (updated < oldestTime) {
                oldestTime = updated;
                oldestIndex = i;
            }
        }
        m_sessions.removeAt(oldestIndex);
    }
}

QJsonObject AwayStore::chatMessageToJson(const AwayChatMessage &message)
{
    QJsonObject object = message.extra;
    object.insert(QStringLiteral("id"), message.id);
    object.insert(QStringLiteral("sender"), message.sender);
    object.insert(QStringLiteral("via"), message.via);
    object.insert(QStringLiteral("text"), message.text);
    object.insert(QStringLiteral("at"), message.at);
    object.insert(QStringLiteral("status"), message.status);
    object.insert(QStringLiteral("unread"), message.unread);
    QJsonArray actions;
    for (const AwayAction &action : message.actions) {
        QJsonObject item = action.extra;
        item.insert(QStringLiteral("op"), action.op);
        item.insert(QStringLiteral("path"), action.path);
        item.insert(QStringLiteral("backupPath"), action.backupPath);
        item.insert(QStringLiteral("ok"), action.ok);
        item.insert(QStringLiteral("error"), action.error);
        actions.append(item);
    }
    object.insert(QStringLiteral("actions"), actions);
    QJsonArray transfers;
    for (const AwayTransfer &transfer : message.transfers) {
        QJsonObject item = transfer.extra;
        item.insert(QStringLiteral("direction"), transfer.direction);
        item.insert(QStringLiteral("name"), transfer.name);
        item.insert(QStringLiteral("size"), double(transfer.size));
        item.insert(QStringLiteral("sha256"), transfer.sha256);
        item.insert(QStringLiteral("path"), transfer.path);
        item.insert(QStringLiteral("status"), transfer.status);
        transfers.append(item);
    }
    object.insert(QStringLiteral("transfers"), transfers);
    return object;
}

AwayChatMessage AwayStore::chatMessageFromJson(const QJsonObject &object)
{
    AwayChatMessage message;
    message.id = object.value(QStringLiteral("id")).toString();
    message.sender = object.value(QStringLiteral("sender")).toString();
    message.via = object.value(QStringLiteral("via")).toString();
    message.text = object.value(QStringLiteral("text")).toString();
    message.at = object.value(QStringLiteral("at")).toString();
    message.status = object.value(QStringLiteral("status")).toString();
    message.unread = object.value(QStringLiteral("unread")).toBool(false);
    message.extra = takeExtra(
        object, {QStringLiteral("id"), QStringLiteral("sender"), QStringLiteral("via"),
                 QStringLiteral("text"), QStringLiteral("at"), QStringLiteral("status"),
                 QStringLiteral("unread"), QStringLiteral("actions"),
                 QStringLiteral("transfers")});
    for (const QJsonValue &value : object.value(QStringLiteral("actions")).toArray()) {
        const QJsonObject item = value.toObject();
        AwayAction action;
        action.op = item.value(QStringLiteral("op")).toString();
        action.path = item.value(QStringLiteral("path")).toString();
        action.backupPath = item.value(QStringLiteral("backupPath")).toString();
        action.ok = item.value(QStringLiteral("ok")).toBool(true);
        action.error = item.value(QStringLiteral("error")).toString();
        action.extra = takeExtra(item, {QStringLiteral("op"), QStringLiteral("path"),
                                        QStringLiteral("backupPath"), QStringLiteral("ok"),
                                        QStringLiteral("error")});
        message.actions.push_back(action);
    }
    for (const QJsonValue &value : object.value(QStringLiteral("transfers")).toArray()) {
        const QJsonObject item = value.toObject();
        AwayTransfer transfer;
        transfer.direction = item.value(QStringLiteral("direction")).toString();
        transfer.name = item.value(QStringLiteral("name")).toString();
        transfer.size = quint64(item.value(QStringLiteral("size")).toDouble(0));
        transfer.sha256 = item.value(QStringLiteral("sha256")).toString();
        transfer.path = item.value(QStringLiteral("path")).toString();
        transfer.status = item.value(QStringLiteral("status")).toString();
        transfer.extra = takeExtra(item, {QStringLiteral("direction"), QStringLiteral("name"),
                                          QStringLiteral("size"), QStringLiteral("sha256"),
                                          QStringLiteral("path"), QStringLiteral("status")});
        message.transfers.push_back(transfer);
    }
    return message;
}

QJsonObject AwayStore::chatSessionToJson(const AwayChatSession &session)
{
    QJsonObject object = session.extra;
    object.insert(QStringLiteral("id"), session.id);
    object.insert(QStringLiteral("peerDeviceId"), session.peerDeviceId);
    object.insert(QStringLiteral("peerName"), session.peerName);
    object.insert(QStringLiteral("createdAt"), session.createdAt);
    object.insert(QStringLiteral("updatedAt"), session.updatedAt);
    object.insert(QStringLiteral("favorite"), session.favorite);
    object.insert(QStringLiteral("title"), session.title);
    QJsonArray messages;
    for (const AwayChatMessage &message : session.messages)
        messages.append(chatMessageToJson(message));
    object.insert(QStringLiteral("messages"), messages);
    return object;
}

AwayChatSession AwayStore::chatSessionFromJson(const QJsonObject &object)
{
    AwayChatSession session;
    session.id = object.value(QStringLiteral("id")).toString();
    session.peerDeviceId = object.value(QStringLiteral("peerDeviceId")).toString();
    session.peerName = object.value(QStringLiteral("peerName")).toString();
    session.createdAt = object.value(QStringLiteral("createdAt")).toString();
    session.updatedAt = object.value(QStringLiteral("updatedAt")).toString();
    session.favorite = object.value(QStringLiteral("favorite")).toBool();
    session.title = object.value(QStringLiteral("title")).toString();
    session.extra = takeExtra(
        object, {QStringLiteral("id"), QStringLiteral("peerDeviceId"),
                 QStringLiteral("peerName"), QStringLiteral("createdAt"),
                 QStringLiteral("updatedAt"), QStringLiteral("favorite"),
                 QStringLiteral("title"), QStringLiteral("messages")});
    for (const QJsonValue &value : object.value(QStringLiteral("messages")).toArray()) {
        if (!value.isObject())
            continue;
        AwayChatMessage message = chatMessageFromJson(value.toObject());
        if (!message.id.isEmpty())
            session.messages.push_back(message);
    }
    return session;
}
