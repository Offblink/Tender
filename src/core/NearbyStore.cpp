#include "core/NearbyCrypto.h"
#include "core/NearbyProtocol.h"
#include "core/NearbyStore.h"
#include "core/Settings.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSysInfo>

namespace {

constexpr quint32 kEcdsaPublicP256Magic = 0x31534345u;  // 'ECS1' (BCRYPT_ECDSA_PUBLIC_P256_MAGIC)
constexpr quint32 kEcdsaPrivateP256Magic = 0x32534345u; // 'ECS2' (BCRYPT_ECDSA_PRIVATE_P256_MAGIC)

quint32 readMagic(const QByteArray &blob)
{
    if (blob.size() < 4)
        return 0;
    const auto *p = reinterpret_cast<const unsigned char *>(blob.constData());
    return quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
}

bool exportPublicFromPrivate(const QByteArray &privateBlob, QByteArray *publicBlob)
{
    if (privateBlob.size() < 8 + 32 + 32 || readMagic(privateBlob) != kEcdsaPrivateP256Magic)
        return false;
    QByteArray out;
    out.reserve(8 + 32 + 32);
    out.append(privateBlob.constData(), 8);
    // Public blob carries the public magic ('ECS1').
    out[0] = char(kEcdsaPublicP256Magic & 0xFF);
    out[1] = char((kEcdsaPublicP256Magic >> 8) & 0xFF);
    out[2] = char((kEcdsaPublicP256Magic >> 16) & 0xFF);
    out[3] = char((kEcdsaPublicP256Magic >> 24) & 0xFF);
    out.append(privateBlob.constData() + 8, 64);
    *publicBlob = out;
    return true;
}

QString timestampSuffix()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
}

} // namespace

NearbyStore::NearbyStore(const QString &configDir)
    : m_dir(configDir.isEmpty() ? Settings::configDir() : configDir)
{
    QDir().mkpath(m_dir);
}

QString NearbyStore::storePath() const
{
    return QDir(m_dir).filePath(QStringLiteral("nearby.json"));
}

QString NearbyStore::backupPath() const
{
    return QDir(m_dir).filePath(QStringLiteral("nearby-hotspot-backup.json"));
}

QString NearbyStore::defaultDeviceName()
{
    const QString host = QSysInfo::machineHostName().trimmed();
    if (!host.isEmpty())
        return host;
    const QString env = qEnvironmentVariable("COMPUTERNAME").trimmed();
    return env.isEmpty() ? QStringLiteral("Tender PC") : env;
}

bool NearbyStore::validateIdentity(const QByteArray &publicBlob, const QByteArray &protectedBlob) const
{
    if (publicBlob.size() < 8 + 32 + 32 || readMagic(publicBlob) != kEcdsaPublicP256Magic)
        return false;
    const QByteArray privateBlob = NearbyCrypto::unprotectData(protectedBlob);
    QByteArray expectedPublic;
    if (!exportPublicFromPrivate(privateBlob, &expectedPublic))
        return false;
    return expectedPublic.left(8 + 32 + 32) == publicBlob.left(8 + 32 + 32);
}

void NearbyStore::resetIdentity()
{
    NearbyCrypto::KeyPair keyPair;
    QString error;
    if (!NearbyCrypto::generateEcdsaP256(&keyPair, &error))
        return;
    const QByteArray protectedBlob = NearbyCrypto::protectData(keyPair.privateBlob, &error);
    if (protectedBlob.isEmpty())
        return;
    m_identity.publicKeyBlob = keyPair.publicBlob;
    m_identity.privateKeyProtected = protectedBlob;
    m_identity.deviceId = NearbyCrypto::base32Encode(NearbyCrypto::sha256(keyPair.publicBlob)).left(12);
}

void NearbyStore::ensureIdentity(bool *regenerated, QString *warning)
{
    if (regenerated)
        *regenerated = false;
    if (validateIdentity(m_identity.publicKeyBlob, m_identity.privateKeyProtected)) {
        if (m_identity.deviceId.isEmpty()) {
            m_identity.deviceId = NearbyCrypto::base32Encode(
                NearbyCrypto::sha256(m_identity.publicKeyBlob)).left(12);
        }
        return;
    }
    resetIdentity();
    if (regenerated)
        *regenerated = true;
    if (warning)
        *warning = QStringLiteral("nearby.json 身份密钥损坏或缺失，已重新生成");
}

bool NearbyStore::load(QString *warning)
{
    if (warning)
        warning->clear();
    QDir().mkpath(m_dir);

    QFile file(storePath());
    if (!file.exists()) {
        m_rawRoot = QJsonObject();
        m_peers.clear();
        m_name = defaultDeviceName();
        resetIdentity();
        return save();
    }
    if (!file.open(QIODevice::ReadOnly)) {
        if (warning)
            *warning = QStringLiteral("无法读取 nearby.json");
        return false;
    }
    const QByteArray bytes = file.readAll();
    file.close();

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    bool corrupt = parseError.error != QJsonParseError::NoError || !doc.isObject();
    QJsonObject root = corrupt ? QJsonObject() : doc.object();

    if (!corrupt) {
        const QJsonObject identity = root.value(QStringLiteral("identity")).toObject();
        const QByteArray publicBlob = QByteArray::fromBase64(
            identity.value(QStringLiteral("publicKey")).toString().toLatin1());
        const QByteArray protectedBlob = QByteArray::fromBase64(
            identity.value(QStringLiteral("privateKeyProtected")).toString().toLatin1());
        m_identity.deviceId = root.value(QStringLiteral("deviceId")).toString();
        m_identity.publicKeyBlob = publicBlob;
        m_identity.privateKeyProtected = protectedBlob;
        if (!validateIdentity(publicBlob, protectedBlob))
            corrupt = true;
    }

    if (corrupt) {
        const QString backup = storePath() + QStringLiteral(".bak-") + timestampSuffix();
        QFile::remove(backup);
        QFile::rename(storePath(), backup);
        m_rawRoot = QJsonObject();
        m_peers.clear();
        m_name = defaultDeviceName();
        resetIdentity();
        if (warning)
            *warning = QStringLiteral("nearby.json 已损坏，旧文件备份为 %1 并重新生成身份").arg(QFileInfo(backup).fileName());
        return save();
    }

    m_rawRoot = root;
    const QJsonObject identity = root.value(QStringLiteral("identity")).toObject();
    m_identity.publicKeyBlob = QByteArray::fromBase64(
        identity.value(QStringLiteral("publicKey")).toString().toLatin1());
    m_identity.privateKeyProtected = QByteArray::fromBase64(
        identity.value(QStringLiteral("privateKeyProtected")).toString().toLatin1());
    if (m_identity.deviceId.isEmpty()) {
        m_identity.deviceId = NearbyCrypto::base32Encode(
            NearbyCrypto::sha256(m_identity.publicKeyBlob)).left(12);
    }
    m_name = root.value(QStringLiteral("name")).toString().trimmed();
    if (m_name.isEmpty())
        m_name = defaultDeviceName();

    m_peers.clear();
    const QJsonArray peers = root.value(QStringLiteral("trustedPeers")).toArray();
    for (const QJsonValue &value : peers) {
        const QJsonObject object = value.toObject();
        const QString deviceId = object.value(QStringLiteral("deviceId")).toString();
        if (deviceId.isEmpty())
            continue;
        NearbyPeer peer;
        peer.deviceId = deviceId;
        peer.name = object.value(QStringLiteral("name")).toString();
        peer.publicKey = object.value(QStringLiteral("publicKey")).toString();
        peer.lastSeen = object.value(QStringLiteral("lastSeen")).toString();
        peer.extra = object;
        peer.extra.remove(QStringLiteral("deviceId"));
        peer.extra.remove(QStringLiteral("name"));
        peer.extra.remove(QStringLiteral("publicKey"));
        peer.extra.remove(QStringLiteral("lastSeen"));
        m_peers.push_back(peer);
    }
    return true;
}

bool NearbyStore::save(QString *error)
{
    if (!m_identity.valid()) {
        resetIdentity();
        if (!m_identity.valid()) {
            if (error)
                *error = QStringLiteral("无法生成设备身份密钥");
            return false;
        }
    }
    QDir().mkpath(m_dir);
    QJsonObject root = m_rawRoot;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("deviceId"), m_identity.deviceId);
    root.insert(QStringLiteral("name"), name());
    QJsonObject identity;
    identity.insert(QStringLiteral("publicKey"), QString::fromLatin1(m_identity.publicKeyBlob.toBase64()));
    identity.insert(QStringLiteral("privateKeyProtected"),
                    QString::fromLatin1(m_identity.privateKeyProtected.toBase64()));
    root.insert(QStringLiteral("identity"), identity);
    QJsonArray peers;
    for (const NearbyPeer &peer : m_peers) {
        QJsonObject object = peer.extra;
        object.insert(QStringLiteral("deviceId"), peer.deviceId);
        object.insert(QStringLiteral("name"), peer.name);
        object.insert(QStringLiteral("publicKey"), peer.publicKey);
        object.insert(QStringLiteral("lastSeen"), peer.lastSeen);
        peers.append(object);
    }
    root.insert(QStringLiteral("trustedPeers"), peers);
    m_rawRoot = root;

    QFile file(storePath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = QStringLiteral("无法写入 nearby.json");
        return false;
    }
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    const bool ok = file.write(bytes) == bytes.size();
    file.close();
    if (!ok && error)
        *error = QStringLiteral("写入 nearby.json 失败");
    return ok;
}

QByteArray NearbyStore::privateKeyBlob(QString *error) const
{
    return NearbyCrypto::unprotectData(m_identity.privateKeyProtected, error);
}

QString NearbyStore::name() const
{
    return m_name.isEmpty() ? defaultDeviceName() : m_name;
}

void NearbyStore::setName(const QString &name)
{
    const QString trimmed = name.trimmed();
    m_name = trimmed.isEmpty() ? defaultDeviceName() : trimmed;
}

bool NearbyStore::hasPeer(const QString &deviceId) const
{
    for (const NearbyPeer &peer : m_peers) {
        if (peer.deviceId == deviceId)
            return true;
    }
    return false;
}

bool NearbyStore::isTrusted(const QString &deviceId, const QByteArray &publicKeyBlob) const
{
    for (const NearbyPeer &peer : m_peers) {
        if (peer.deviceId != deviceId)
            continue;
        if (publicKeyBlob.isEmpty())
            return true;
        const QString encoded = QString::fromLatin1(publicKeyBlob.toBase64());
        return peer.publicKey == encoded;
    }
    return false;
}

bool NearbyStore::trustPeer(const QString &deviceId, const QString &name, const QByteArray &publicKeyBlob)
{
    if (deviceId.isEmpty())
        return false;
    const QString encoded = QString::fromLatin1(publicKeyBlob.toBase64());
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    for (NearbyPeer &peer : m_peers) {
        if (peer.deviceId != deviceId)
            continue;
        const bool changed = peer.publicKey != encoded || peer.name != name;
        peer.name = name;
        peer.publicKey = encoded;
        peer.lastSeen = now;
        return changed;
    }
    NearbyPeer peer;
    peer.deviceId = deviceId;
    peer.name = name;
    peer.publicKey = encoded;
    peer.lastSeen = now;
    m_peers.push_back(peer);
    return true;
}

bool NearbyStore::forgetPeer(const QString &deviceId)
{
    for (int i = 0; i < m_peers.size(); ++i) {
        if (m_peers[i].deviceId == deviceId) {
            m_peers.removeAt(i);
            return true;
        }
    }
    return false;
}

void NearbyStore::touchPeer(const QString &deviceId)
{
    for (NearbyPeer &peer : m_peers) {
        if (peer.deviceId == deviceId) {
            peer.lastSeen = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
            return;
        }
    }
}

bool NearbyStore::saveHotspotBackup(const NearbyHotspotBackup &backup, QString *error)
{
    QDir().mkpath(m_dir);
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("active"), backup.active);
    root.insert(QStringLiteral("wasOn"), backup.wasOn);
    root.insert(QStringLiteral("ssid"), backup.ssid);
    root.insert(QStringLiteral("passphrase"), backup.passphrase);
    QFile file(backupPath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = QStringLiteral("无法写入热点备份");
        return false;
    }
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    const bool ok = file.write(bytes) == bytes.size();
    file.close();
    if (!ok && error)
        *error = QStringLiteral("写入热点备份失败");
    return ok;
}

bool NearbyStore::loadHotspotBackup(NearbyHotspotBackup *backup) const
{
    QFile file(backupPath());
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray bytes = file.readAll();
    file.close();
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const QJsonObject root = doc.object();
    NearbyHotspotBackup out;
    out.active = root.value(QStringLiteral("active")).toBool(false);
    out.wasOn = root.value(QStringLiteral("wasOn")).toBool(false);
    out.ssid = root.value(QStringLiteral("ssid")).toString();
    out.passphrase = root.value(QStringLiteral("passphrase")).toString();
    if (backup)
        *backup = out;
    return true;
}

bool NearbyStore::hasActiveHotspotBackup() const
{
    NearbyHotspotBackup backup;
    return loadHotspotBackup(&backup) && backup.active;
}

bool NearbyStore::clearHotspotBackup()
{
    if (!QFileInfo::exists(backupPath()))
        return true;
    return QFile::remove(backupPath());
}
