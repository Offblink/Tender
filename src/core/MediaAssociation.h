#pragma once

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <memory>

/// Registry backend for MediaAssociation (HKCU arbitrary subkeys). Tests
/// inject an in-memory implementation.
class MediaRegistry
{
public:
    virtual ~MediaRegistry() = default;
    virtual bool keyExists(const QString &subKey) const = 0;
    virtual bool readString(const QString &subKey, const QString &name, QString *value,
                            bool *isExpand = nullptr) const = 0;
    virtual bool writeString(const QString &subKey, const QString &name, const QString &value,
                             bool expand = false) = 0;
    virtual bool deleteValue(const QString &subKey, const QString &name) = 0;
    virtual bool deleteTree(const QString &subKey) = 0;
    /// Windows FILETIME (100ns since 1601) of the key's last write.
    virtual bool lastWriteTime(const QString &subKey, quint64 *fileTime) const = 0;
};

class WinMediaRegistry : public MediaRegistry
{
public:
    bool keyExists(const QString &subKey) const override;
    bool readString(const QString &subKey, const QString &name, QString *value,
                    bool *isExpand = nullptr) const override;
    bool writeString(const QString &subKey, const QString &name, const QString &value,
                     bool expand = false) override;
    bool deleteValue(const QString &subKey, const QString &name) override;
    bool deleteTree(const QString &subKey) override;
    bool lastWriteTime(const QString &subKey, quint64 *fileTime) const override;
};

struct MediaAssociationValue {
    bool exists = false;
    bool expand = false;
    QString data;
};

struct MediaExtSnapshot {
    bool extKeyExisted = false;
    MediaAssociationValue classDefault;
    bool userChoiceExisted = false;
    bool userChoiceProgIdExists = false;
    QString userChoiceProgId;
    bool userChoiceHashExists = false;
    QString userChoiceHash;
    bool userChoiceLatestExisted = false;
    bool userChoiceLatestHashExists = false;
    QString userChoiceLatestHash;
    bool userChoiceLatestProgIdExists = false;
    QString userChoiceLatestProgId;
    bool openWithExists = false;
};

struct MediaAssociationSnapshot {
    QHash<QString, MediaExtSnapshot> exts;
};

struct MediaAssociationResult {
    bool ok = false;
    bool changed = false;
    QString status; // ok | repaired | disabled | failed
    QString error;
};

/// Per-user media file association ("Feel 接管"):
/// HKCU\Software\Classes\.ext -> Tender.MediaFile (shell\open\command runs
/// `Tender.exe --feel-open "%1"`), removing the per-user UserChoice so Explorer
/// falls back to our ProgID. Original values (including UserChoice) are backed
/// up to JSON and restored exactly. Never writes HKLM.
class MediaAssociation
{
public:
    explicit MediaAssociation(MediaRegistry *registry = nullptr,
                              const QString &exePath = QString(),
                              const QString &backupFile = QString());
    ~MediaAssociation();

    void setExePath(const QString &exePath) { m_exePath = exePath; }
    QString exePath() const { return m_exePath; }
    void setBackupFile(const QString &backupFile) { m_backupFile = backupFile; }
    QString backupFile() const { return m_backupFile; }
    void setRegistry(MediaRegistry *registry);

    static QStringList defaultExtensions();
    static QString progId();
    static QString progIdKey();
    static QString commandSubKey();
    static QString extSubKey(const QString &ext);
    static QString openWithSubKey(const QString &ext);
    static QString userChoiceSubKey(const QString &ext);
    static QString userChoiceLatestSubKey(const QString &ext);
    static QString userChoiceLatestProgIdSubKey(const QString &ext);
    static QString defaultBackupFile();
    static QString expectedCommand(const QString &exePath);
    static QString normalizeFileTimeHex(quint64 fileTime);
    static QString machineId();
    static QString currentUserSid();
    static QString canonicalLatestInput(const QString &ext, const QString &progId,
                                        const QString &timestampHex, const QString &sid,
                                        const QString &machineId);
    static QString computeLatestHashForCanonical(const QString &canonical);
    static QString computeLatestHash(const QString &ext, const QString &progId,
                                     const QString &timestampHex, const QString &sid,
                                     const QString &machineId);

    MediaAssociationResult apply();
    MediaAssociationResult reconcile(bool repair);
    MediaAssociationResult probe(bool repair = false);
    MediaAssociationResult restore();

    bool readSnapshot(MediaAssociationSnapshot *out, bool *present = nullptr) const;
    bool saveSnapshot(const MediaAssociationSnapshot &snapshot) const;
    QJsonObject stateJson() const;

private:
    bool appliedState() const;

    MediaRegistry *m_registry = nullptr;
    std::unique_ptr<MediaRegistry> m_ownedRegistry;
    QString m_exePath;
    QString m_backupFile;
};
