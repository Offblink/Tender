#pragma once

#include <QJsonObject>
#include <QString>

#include <memory>

/// Registry backend for FolderAssociation. The default implementation writes
/// HKCU\Software\Classes only; tests inject an in-memory implementation.
class FolderRegistry
{
public:
    virtual ~FolderRegistry() = default;

    virtual bool keyExists(const QString &subKey) const = 0;
    /// Read a value from HKCU\Software\Classes\<subKey>. Returns false when the
    /// key or value does not exist (an existing empty string returns true).
    virtual bool readString(const QString &subKey, const QString &name, QString *value,
                            bool *isExpand = nullptr) const = 0;
    virtual bool writeString(const QString &subKey, const QString &name, const QString &value,
                             bool expand = false) = 0;
    virtual bool deleteValue(const QString &subKey, const QString &name) = 0;
    virtual bool deleteTree(const QString &subKey) = 0;
    /// Read-only view of HKCR (HKCU\Software\Classes over HKLM\Software\Classes).
    virtual bool readMergedString(const QString &subKey, const QString &name,
                                  QString *value) const = 0;
};

class WinFolderRegistry : public FolderRegistry
{
public:
    bool keyExists(const QString &subKey) const override;
    bool readString(const QString &subKey, const QString &name, QString *value,
                    bool *isExpand = nullptr) const override;
    bool writeString(const QString &subKey, const QString &name, const QString &value,
                     bool expand = false) override;
    bool deleteValue(const QString &subKey, const QString &name) override;
    bool deleteTree(const QString &subKey) override;
    bool readMergedString(const QString &subKey, const QString &name,
                          QString *value) const override;
};

struct FolderAssociationValue {
    bool exists = false;
    bool expand = false;
    QString data;
};

struct FolderAssociationSnapshot {
    bool openKeyExisted = false;
    bool commandKeyExisted = false;
    FolderAssociationValue defaultVal;
    FolderAssociationValue delegateVal;
};

struct FolderAssociationResult {
    bool ok = false;
    bool changed = false;
    QString status; // ok | repaired | disabled | failed | fallback
    QString error;
};

/// M4: per-user folder verb redirect (HKCU\Software\Classes\Folder\shell\open)
/// with backup snapshot, reconcile/self-heal and exact restore. Never writes
/// HKLM; the merged HKCR view is only read to verify the override wins.
class FolderAssociation
{
public:
    explicit FolderAssociation(FolderRegistry *registry = nullptr,
                               const QString &exePath = QString(),
                               const QString &backupFile = QString());
    ~FolderAssociation();

    void setExePath(const QString &exePath) { m_exePath = exePath; }
    QString exePath() const { return m_exePath; }
    void setBackupFile(const QString &backupFile) { m_backupFile = backupFile; }
    QString backupFile() const { return m_backupFile; }
    void setRegistry(FolderRegistry *registry);

    static QString openSubKey();
    static QString commandSubKey();
    static QString defaultBackupFile();
    static QString expectedCommand(const QString &exePath);
    static QString windowsBuildString();

    FolderAssociationResult apply();
    FolderAssociationResult reconcile(bool repair);
    FolderAssociationResult probe(bool repair = false);
    FolderAssociationResult restore();

    bool readSnapshot(FolderAssociationSnapshot *out, bool *present = nullptr) const;
    bool saveSnapshot(const FolderAssociationSnapshot &snapshot) const;
    QJsonObject stateJson() const;

private:
    bool appliedState() const;

    FolderRegistry *m_registry = nullptr;
    std::unique_ptr<FolderRegistry> m_ownedRegistry;
    QString m_exePath;
    QString m_backupFile;
};
