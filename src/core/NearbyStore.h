#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QVector>

struct NearbyPeer {
    QString deviceId;
    QString name;
    QString publicKey; // base64 BCRYPT_ECCPUBLIC_BLOB
    QString lastSeen;  // ISO8601
    QJsonObject extra;
};

struct NearbyIdentity {
    QString deviceId;
    QByteArray publicKeyBlob;       // raw BCRYPT_ECCPUBLIC_BLOB
    QByteArray privateKeyProtected; // raw DPAPI blob
    bool valid() const { return !publicKeyBlob.isEmpty() && !privateKeyProtected.isEmpty(); }
};

struct NearbyHotspotBackup {
    bool active = false;
    bool wasOn = false;
    QString ssid;
    QString passphrase;
};

/// Persistence around <configDir>/nearby.json and nearby-hotspot-backup.json.
/// Unknown JSON fields are preserved across load/save round trips.
class NearbyStore
{
public:
    explicit NearbyStore(const QString &configDir = QString());

    QString configDir() const { return m_dir; }
    QString storePath() const;
    QString backupPath() const;

    /// Loads nearby.json; generates an identity on first run. A corrupt file
    /// is moved aside to nearby.json.bak-<timestamp> and recreated.
    bool load(QString *warning = nullptr);
    bool save(QString *error = nullptr);

    const NearbyIdentity &identity() const { return m_identity; }
    QString deviceId() const { return m_identity.deviceId; }
    QByteArray publicKeyBlob() const { return m_identity.publicKeyBlob; }
    /// DPAPI-unprotected ECDSA private key blob.
    QByteArray privateKeyBlob(QString *error = nullptr) const;

    QString name() const;
    void setName(const QString &name);

    const QVector<NearbyPeer> &trustedPeers() const { return m_peers; }
    bool hasPeer(const QString &deviceId) const;
    bool isTrusted(const QString &deviceId, const QByteArray &publicKeyBlob = {}) const;
    /// Adds or updates (dedupes by deviceId). Caller saves when persistence is wanted.
    bool trustPeer(const QString &deviceId, const QString &name, const QByteArray &publicKeyBlob);
    bool forgetPeer(const QString &deviceId);
    void touchPeer(const QString &deviceId);

    // Hotspot backup file (crash recovery).
    bool saveHotspotBackup(const NearbyHotspotBackup &backup, QString *error = nullptr);
    bool loadHotspotBackup(NearbyHotspotBackup *backup) const;
    bool hasActiveHotspotBackup() const;
    bool clearHotspotBackup();

    static QString defaultDeviceName();

private:
    void ensureIdentity(bool *regenerated, QString *warning);
    bool validateIdentity(const QByteArray &publicBlob, const QByteArray &protectedBlob) const;
    void resetIdentity();

    QString m_dir;
    QJsonObject m_rawRoot;
    NearbyIdentity m_identity;
    QString m_name;
    QVector<NearbyPeer> m_peers;
};
