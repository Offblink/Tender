#include "core/IntendStore.h"

#include "core/AwayProtocol.h"
#include "core/IntendProtocol.h"
#include "core/Settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>

namespace {

QMutex &intendMutex()
{
    static QMutex mutex;
    return mutex;
}

/// Expired tickets stay resolvable (410) for one more day before pruning so a
/// restart does not turn "expired" into "unknown".
constexpr qint64 kExpiredGraceMs = 24LL * 3600 * 1000;

QString generateTokenString()
{
    QByteArray bytes;
    bytes.resize(32);
    auto *gen = QRandomGenerator::system();
    for (int i = 0; i < 32; i += 4) {
        const quint32 value = gen->generate();
        bytes[i] = char(value & 0xFF);
        bytes[i + 1] = char((value >> 8) & 0xFF);
        bytes[i + 2] = char((value >> 16) & 0xFF);
        bytes[i + 3] = char((value >> 24) & 0xFF);
    }
    return QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding
                                              | QByteArray::OmitTrailingEquals));
}

QJsonObject defaultConfigObject()
{
    QJsonObject object;
    object.insert(QStringLiteral("v"), 1);
    object.insert(QStringLiteral("enabled"), false);
    object.insert(QStringLiteral("token"), QString());
    object.insert(QStringLiteral("tokenCreatedAt"), QString());
    object.insert(QStringLiteral("lastPhoneSeen"), QJsonValue());
    object.insert(QStringLiteral("lastPhoneName"), QString());
    object.insert(QStringLiteral("port"), int(IntendProtocol::kPort));
    return object;
}

} // namespace

QString IntendStore::isoNow()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

qint64 IntendStore::parseIsoMs(const QString &iso)
{
    const QDateTime dt = QDateTime::fromString(iso, Qt::ISODate);
    return dt.isValid() ? dt.toMSecsSinceEpoch() : 0;
}

bool IntendTicket::isExpired(qint64 nowMs) const
{
    const qint64 expires = IntendStore::parseIsoMs(expiresAt);
    if (expires <= 0)
        return false;
    return nowMs >= expires;
}

QJsonObject IntendTicket::toJson() const
{
    QJsonObject object;
    object.insert(QStringLiteral("id"), id);
    object.insert(QStringLiteral("sessionId"), sessionId);
    object.insert(QStringLiteral("messageId"), messageId);
    object.insert(QStringLiteral("name"), name);
    object.insert(QStringLiteral("size"), double(size));
    object.insert(QStringLiteral("sha256"), sha256Ready ? QJsonValue(sha256) : QJsonValue());
    object.insert(QStringLiteral("path"), path);
    object.insert(QStringLiteral("createdAt"), createdAt);
    object.insert(QStringLiteral("expiresAt"), expiresAt);
    object.insert(QStringLiteral("downloadedAt"),
                  downloadedAt.isEmpty() ? QJsonValue() : QJsonValue(downloadedAt));
    object.insert(QStringLiteral("status"), status);
    return object;
}

IntendTicket IntendTicket::fromJson(const QJsonObject &object)
{
    IntendTicket ticket;
    ticket.id = object.value(QStringLiteral("id")).toString();
    ticket.sessionId = object.value(QStringLiteral("sessionId")).toString();
    ticket.messageId = object.value(QStringLiteral("messageId")).toString();
    ticket.name = object.value(QStringLiteral("name")).toString();
    ticket.size = qint64(object.value(QStringLiteral("size")).toDouble(0));
    const QJsonValue sha = object.value(QStringLiteral("sha256"));
    if (sha.isString() && !sha.toString().isEmpty()) {
        ticket.sha256 = sha.toString();
        ticket.sha256Ready = true;
    }
    ticket.path = object.value(QStringLiteral("path")).toString();
    ticket.createdAt = object.value(QStringLiteral("createdAt")).toString();
    ticket.expiresAt = object.value(QStringLiteral("expiresAt")).toString();
    ticket.downloadedAt = object.value(QStringLiteral("downloadedAt")).toString();
    ticket.status = object.value(QStringLiteral("status")).toString();
    return ticket;
}

IntendStore::IntendStore(const QString &configDir)
    : m_dir(configDir.trimmed().isEmpty() ? Settings::configDir() : configDir.trimmed())
{
    QDir().mkpath(m_dir);
    m_configPath = QDir(m_dir).filePath(QString::fromLatin1(IntendProtocol::kConfigFileName));
    m_ticketsPath = QDir(m_dir).filePath(QString::fromLatin1(IntendProtocol::kTicketsFileName));
    m_auditPath = QDir(m_dir).filePath(QString::fromLatin1(IntendProtocol::kAuditFileName));
}

QString IntendStore::configPath() const
{
    return m_configPath;
}

QString IntendStore::ticketsPath() const
{
    return m_ticketsPath;
}

QString IntendStore::auditPath() const
{
    return m_auditPath;
}

QJsonObject IntendStore::loadConfigObject(bool *corruptRebuilt) const
{
    if (corruptRebuilt)
        *corruptRebuilt = false;
    QFile file(m_configPath);
    if (!file.open(QIODevice::ReadOnly))
        return defaultConfigObject();
    const QByteArray bytes = file.readAll();
    file.close();
    if (bytes.trimmed().isEmpty())
        return defaultConfigObject();
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        const QString backup = m_configPath + QStringLiteral(".bak-") + stamp;
        QFile::remove(backup);
        QFile::rename(m_configPath, backup);
        if (corruptRebuilt)
            *corruptRebuilt = true;
        return defaultConfigObject();
    }
    QJsonObject object = doc.object();
    const QJsonObject defaults = defaultConfigObject();
    for (auto it = defaults.constBegin(); it != defaults.constEnd(); ++it) {
        if (!object.contains(it.key()))
            object.insert(it.key(), it.value());
    }
    return object;
}

bool IntendStore::saveConfigObject(QJsonObject object) const
{
    QDir().mkpath(m_dir);
    const QByteArray bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    // QSaveFile's rename over the existing file can transiently fail on
    // Windows while another handle (indexer/AV/first-launch reader) lingers.
    for (int attempt = 0; attempt < 5; ++attempt) {
        QSaveFile file(m_configPath);
        bool failed = false;
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            qWarning("IntendStore: open %s failed (attempt %d): %s", qPrintable(m_configPath),
                     attempt, qPrintable(file.errorString()));
            failed = true;
        } else if (file.write(bytes) != bytes.size()) {
            qWarning("IntendStore: write %s failed (attempt %d): %s", qPrintable(m_configPath),
                     attempt, qPrintable(file.errorString()));
            file.cancelWriting();
            failed = true;
        } else if (file.commit()) {
            return true;
        } else {
            qWarning("IntendStore: commit %s failed (attempt %d): %s", qPrintable(m_configPath),
                     attempt, qPrintable(file.errorString()));
            failed = true;
        }
        Q_UNUSED(failed);
        QThread::msleep(60);
    }
    return false;
}

bool IntendStore::enabled() const
{
    QMutexLocker lock(&intendMutex());
    return loadConfigObject().value(QStringLiteral("enabled")).toBool(false);
}

bool IntendStore::setEnabled(bool on)
{
    QMutexLocker lock(&intendMutex());
    QJsonObject object = loadConfigObject();
    object.insert(QStringLiteral("enabled"), on);
    if (on) {
        QString token = object.value(QStringLiteral("token")).toString();
        if (token.isEmpty()) {
            object.insert(QStringLiteral("token"), generateTokenString());
            object.insert(QStringLiteral("tokenCreatedAt"), isoNow());
        }
    }
    return saveConfigObject(object);
}

QString IntendStore::token() const
{
    QMutexLocker lock(&intendMutex());
    return loadConfigObject().value(QStringLiteral("token")).toString();
}

QString IntendStore::ensureToken()
{
    QMutexLocker lock(&intendMutex());
    for (int attempt = 0; attempt < 4; ++attempt) {
        QJsonObject object = loadConfigObject();
        QString token = object.value(QStringLiteral("token")).toString();
        if (!token.isEmpty())
            return token;
        token = generateTokenString();
        object.insert(QStringLiteral("token"), token);
        object.insert(QStringLiteral("tokenCreatedAt"), isoNow());
        if (saveConfigObject(object))
            return token;
        QThread::msleep(50);
    }
    return QString();
}

bool IntendStore::rotateToken(QString *newToken)
{
    QString token;
    {
        QMutexLocker lock(&intendMutex());
        QJsonObject object = loadConfigObject();
        token = generateTokenString();
        object.insert(QStringLiteral("token"), token);
        object.insert(QStringLiteral("tokenCreatedAt"), isoNow());
        if (!saveConfigObject(object))
            return false;
    }
    appendAudit(QStringLiteral("token_reset"), QStringLiteral("ok"));
    if (newToken)
        *newToken = token;
    return true;
}

QString IntendStore::lastPhoneSeen() const
{
    QMutexLocker lock(&intendMutex());
    return loadConfigObject().value(QStringLiteral("lastPhoneSeen")).toString();
}

QString IntendStore::lastPhoneName() const
{
    QMutexLocker lock(&intendMutex());
    return loadConfigObject().value(QStringLiteral("lastPhoneName")).toString();
}

bool IntendStore::recordPhoneSeen(const QString &phoneName)
{
    QMutexLocker lock(&intendMutex());
    QJsonObject object = loadConfigObject();
    object.insert(QStringLiteral("lastPhoneSeen"), isoNow());
    const QString name = phoneName.trimmed().left(64);
    if (!name.isEmpty())
        object.insert(QStringLiteral("lastPhoneName"), name);
    return saveConfigObject(object);
}

bool IntendStore::hasPairedPhone() const
{
    QMutexLocker lock(&intendMutex());
    const QJsonObject object = loadConfigObject();
    return object.value(QStringLiteral("enabled")).toBool(false)
           && !object.value(QStringLiteral("lastPhoneSeen")).toString().isEmpty();
}

quint16 IntendStore::port() const
{
    QMutexLocker lock(&intendMutex());
    const int p = loadConfigObject().value(QStringLiteral("port")).toInt(int(IntendProtocol::kPort));
    return (p >= 1 && p <= 65535) ? quint16(p) : IntendProtocol::kPort;
}

QJsonObject IntendStore::loadTicketsRoot() const
{
    QFile file(m_ticketsPath);
    if (!file.open(QIODevice::ReadOnly))
        return QJsonObject{{QStringLiteral("v"), 1}, {QStringLiteral("tickets"), QJsonArray()}};
    const QByteArray bytes = file.readAll();
    file.close();
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return QJsonObject{{QStringLiteral("v"), 1}, {QStringLiteral("tickets"), QJsonArray()}};
    QJsonObject root = doc.object();
    if (!root.contains(QStringLiteral("v")))
        root.insert(QStringLiteral("v"), 1);
    if (!root.value(QStringLiteral("tickets")).isArray())
        root.insert(QStringLiteral("tickets"), QJsonArray());
    return root;
}

bool IntendStore::saveTicketsRoot(const QJsonObject &root) const
{
    QDir().mkpath(m_dir);
    QSaveFile file(m_ticketsPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

QVector<IntendTicket> IntendStore::tickets() const
{
    QMutexLocker lock(&intendMutex());
    QVector<IntendTicket> out;
    for (const QJsonValue &value : loadTicketsRoot().value(QStringLiteral("tickets")).toArray()) {
        if (value.isObject())
            out.push_back(IntendTicket::fromJson(value.toObject()));
    }
    return out;
}

IntendTicket IntendStore::createTicket(const QString &sessionId, const QString &messageId,
                                       const QString &path, QString *error)
{
    IntendTicket ticket;
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) {
        if (error)
            *error = QStringLiteral("文件不存在：%1").arg(path);
        return ticket;
    }
    QMutexLocker lock(&intendMutex());
    QJsonObject root = loadTicketsRoot();
    QJsonArray array = root.value(QStringLiteral("tickets")).toArray();
    const QDateTime now = QDateTime::currentDateTimeUtc();
    ticket.id = AwayProtocol::generateId();
    ticket.sessionId = sessionId;
    ticket.messageId = messageId;
    ticket.name = info.fileName();
    ticket.size = info.size();
    ticket.path = info.absoluteFilePath();
    ticket.createdAt = now.toString(Qt::ISODate);
    ticket.expiresAt = now.addSecs(qint64(IntendProtocol::kTicketTtlHours) * 3600).toString(Qt::ISODate);
    ticket.status = QStringLiteral("pending");
    array.append(ticket.toJson());
    while (array.size() > IntendProtocol::kMaxTickets)
        array.removeFirst();
    root.insert(QStringLiteral("tickets"), array);
    if (!saveTicketsRoot(root)) {
        if (error)
            *error = QStringLiteral("无法写入票据文件");
        return IntendTicket();
    }
    return ticket;
}

bool IntendStore::setTicketSha256(const QString &id, const QString &sha256)
{
    QMutexLocker lock(&intendMutex());
    QJsonObject root = loadTicketsRoot();
    QJsonArray array = root.value(QStringLiteral("tickets")).toArray();
    bool changed = false;
    for (int i = 0; i < array.size(); ++i) {
        QJsonObject object = array.at(i).toObject();
        if (object.value(QStringLiteral("id")).toString() == id) {
            object.insert(QStringLiteral("sha256"), sha256);
            array[i] = object;
            changed = true;
            break;
        }
    }
    if (!changed)
        return false;
    root.insert(QStringLiteral("tickets"), array);
    return saveTicketsRoot(root);
}

bool IntendStore::findTicket(const QString &id, IntendTicket *out, bool *expired) const
{
    if (expired)
        *expired = false;
    if (!IntendProtocol::isValidTicketId(id))
        return false;
    QMutexLocker lock(&intendMutex());
    const QJsonArray array = loadTicketsRoot().value(QStringLiteral("tickets")).toArray();
    for (const QJsonValue &value : array) {
        const IntendTicket ticket = IntendTicket::fromJson(value.toObject());
        if (ticket.id.compare(id, Qt::CaseInsensitive) != 0)
            continue;
        if (out)
            *out = ticket;
        if (expired)
            *expired = ticket.isExpired(QDateTime::currentMSecsSinceEpoch());
        return true;
    }
    return false;
}

bool IntendStore::markTicketDownloaded(const QString &id)
{
    QMutexLocker lock(&intendMutex());
    QJsonObject root = loadTicketsRoot();
    QJsonArray array = root.value(QStringLiteral("tickets")).toArray();
    for (int i = 0; i < array.size(); ++i) {
        QJsonObject object = array.at(i).toObject();
        if (object.value(QStringLiteral("id")).toString().compare(id, Qt::CaseInsensitive) != 0)
            continue;
        const bool already = !object.value(QStringLiteral("downloadedAt")).toString().isEmpty();
        if (already)
            return false;
        object.insert(QStringLiteral("downloadedAt"), isoNow());
        object.insert(QStringLiteral("status"), QStringLiteral("downloaded"));
        array[i] = object;
        root.insert(QStringLiteral("tickets"), array);
        saveTicketsRoot(root);
        return true;
    }
    return false;
}

int IntendStore::pruneTickets()
{
    QMutexLocker lock(&intendMutex());
    QJsonObject root = loadTicketsRoot();
    const QJsonArray array = root.value(QStringLiteral("tickets")).toArray();
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    QJsonArray kept;
    int removed = 0;
    for (const QJsonValue &value : array) {
        const IntendTicket ticket = IntendTicket::fromJson(value.toObject());
        const qint64 expiresMs = parseIsoMs(ticket.expiresAt);
        if (expiresMs > 0 && nowMs > expiresMs + kExpiredGraceMs) {
            ++removed;
            continue;
        }
        kept.append(value);
    }
    if (removed > 0) {
        root.insert(QStringLiteral("tickets"), kept);
        saveTicketsRoot(root);
    }
    return removed;
}

bool IntendStore::appendAudit(const QJsonObject &entry)
{
    QMutexLocker lock(&intendMutex());
    QDir().mkpath(m_dir);
    QJsonObject line = entry;
    if (!line.contains(QStringLiteral("ts")))
        line.insert(QStringLiteral("ts"), isoNow());
    line.insert(QStringLiteral("channel"), QStringLiteral("intend"));
    QFile file(m_auditPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append))
        return false;
    const QByteArray bytes = QJsonDocument(line).toJson(QJsonDocument::Compact) + '\n';
    const bool ok = file.write(bytes) == bytes.size();
    file.close();
    return ok;
}

bool IntendStore::appendAudit(const QString &op, const QString &status, const QString &name,
                              const QString &path, qint64 bytes, const QString &range,
                              const QString &error)
{
    QJsonObject entry;
    entry.insert(QStringLiteral("op"), op);
    if (!name.isEmpty())
        entry.insert(QStringLiteral("name"), name);
    if (!path.isEmpty())
        entry.insert(QStringLiteral("path"), path);
    if (bytes >= 0)
        entry.insert(QStringLiteral("bytes"), double(bytes));
    if (!range.isEmpty())
        entry.insert(QStringLiteral("range"), range);
    entry.insert(QStringLiteral("status"), status);
    if (!error.isEmpty())
        entry.insert(QStringLiteral("error"), error);
    return appendAudit(entry);
}
