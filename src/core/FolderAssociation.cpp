#include "core/FolderAssociation.h"

#include "core/Settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

#include <shlobj.h>

#include <windows.h>

namespace {

QString fullClassesPath(const QString &subKey)
{
    return QStringLiteral("Software\\Classes\\") + subKey;
}

bool queryValue(HKEY root, const QString &subKey, const QString &name, QString *value,
                bool *isExpand, DWORD *typeOut = nullptr)
{
    const std::wstring path = fullClassesPath(subKey).toStdWString();
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, path.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    const std::wstring valueName = name.toStdWString();
    LPCWSTR namePtr = valueName.empty() ? nullptr : valueName.c_str();
    DWORD type = 0;
    DWORD size = 0;
    LONG rc = RegQueryValueExW(key, namePtr, nullptr, &type, nullptr, &size);
    if (rc != ERROR_SUCCESS) {
        RegCloseKey(key);
        return false;
    }
    QByteArray buffer(static_cast<int>(size), 0);
    rc = RegQueryValueExW(key, namePtr, nullptr, &type,
                          reinterpret_cast<LPBYTE>(buffer.data()), &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS)
        return false;
    const int wchars = static_cast<int>(size / sizeof(wchar_t));
    QString text = QString::fromWCharArray(reinterpret_cast<const wchar_t *>(buffer.constData()),
                                           wchars);
    while (text.endsWith(QChar('\0')))
        text.chop(1);
    if (value)
        *value = text;
    if (isExpand)
        *isExpand = (type == REG_EXPAND_SZ);
    if (typeOut)
        *typeOut = type;
    return true;
}

bool writeValue(HKEY root, const QString &subKey, const QString &name, const QString &value,
                bool expand)
{
    const std::wstring path = fullClassesPath(subKey).toStdWString();
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, path.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS)
        return false;
    const std::wstring valueName = name.toStdWString();
    LPCWSTR namePtr = valueName.empty() ? nullptr : valueName.c_str();
    const std::wstring data = value.toStdWString();
    const DWORD type = expand ? REG_EXPAND_SZ : REG_SZ;
    const LONG rc = RegSetValueExW(key, namePtr, 0, type,
                                   reinterpret_cast<const BYTE *>(data.c_str()),
                                   static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

bool removeTree(HKEY root, const QString &subKey)
{
    const std::wstring path = fullClassesPath(subKey).toStdWString();
    const LONG rc = RegDeleteTreeW(root, path.c_str());
    return rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND;
}

bool removeValue(HKEY root, const QString &subKey, const QString &name)
{
    const std::wstring path = fullClassesPath(subKey).toStdWString();
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, path.c_str(), 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return true;
    const std::wstring valueName = name.toStdWString();
    LPCWSTR namePtr = valueName.empty() ? nullptr : valueName.c_str();
    const LONG rc = RegDeleteValueW(key, namePtr);
    RegCloseKey(key);
    return rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND;
}

QJsonObject snapshotValueJson(const FolderAssociationValue &value)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("exists"), value.exists);
    obj.insert(QStringLiteral("expand"), value.expand);
    obj.insert(QStringLiteral("data"), value.data);
    return obj;
}

FolderAssociationValue snapshotValueFromJson(const QJsonObject &obj)
{
    FolderAssociationValue value;
    value.exists = obj.value(QStringLiteral("exists")).toBool();
    value.expand = obj.value(QStringLiteral("expand")).toBool();
    value.data = obj.value(QStringLiteral("data")).toString();
    return value;
}

QJsonObject valueStateJson(bool exists, bool expand, const QString &data)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("exists"), exists);
    obj.insert(QStringLiteral("expand"), expand);
    obj.insert(QStringLiteral("value"), exists ? data : QString());
    return obj;
}

} // namespace

// ---------------- WinFolderRegistry ----------------

bool WinFolderRegistry::keyExists(const QString &subKey) const
{
    const std::wstring path = fullClassesPath(subKey).toStdWString();
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    RegCloseKey(key);
    return true;
}

bool WinFolderRegistry::readString(const QString &subKey, const QString &name, QString *value,
                                   bool *isExpand) const
{
    return queryValue(HKEY_CURRENT_USER, subKey, name, value, isExpand);
}

bool WinFolderRegistry::writeString(const QString &subKey, const QString &name,
                                    const QString &value, bool expand)
{
    return writeValue(HKEY_CURRENT_USER, subKey, name, value, expand);
}

bool WinFolderRegistry::deleteValue(const QString &subKey, const QString &name)
{
    return removeValue(HKEY_CURRENT_USER, subKey, name);
}

bool WinFolderRegistry::deleteTree(const QString &subKey)
{
    return removeTree(HKEY_CURRENT_USER, subKey);
}

bool WinFolderRegistry::readMergedString(const QString &subKey, const QString &name,
                                         QString *value) const
{
    if (queryValue(HKEY_CURRENT_USER, subKey, name, value, nullptr))
        return true;
    return queryValue(HKEY_LOCAL_MACHINE, subKey, name, value, nullptr);
}

// ---------------- FolderAssociation ----------------

FolderAssociation::FolderAssociation(FolderRegistry *registry, const QString &exePath,
                                     const QString &backupFile)
    : m_exePath(exePath)
    , m_backupFile(backupFile)
{
    if (registry) {
        m_registry = registry;
    } else {
        m_ownedRegistry = std::make_unique<WinFolderRegistry>();
        m_registry = m_ownedRegistry.get();
    }
    if (m_backupFile.isEmpty())
        m_backupFile = defaultBackupFile();
}

FolderAssociation::~FolderAssociation() = default;

void FolderAssociation::setRegistry(FolderRegistry *registry)
{
    if (registry) {
        m_registry = registry;
        m_ownedRegistry.reset();
    } else if (!m_ownedRegistry) {
        m_ownedRegistry = std::make_unique<WinFolderRegistry>();
        m_registry = m_ownedRegistry.get();
    }
}

QString FolderAssociation::openSubKey()
{
    return QStringLiteral("Folder\\shell\\open");
}

QString FolderAssociation::commandSubKey()
{
    return QStringLiteral("Folder\\shell\\open\\command");
}

QString FolderAssociation::defaultBackupFile()
{
    return QDir(Settings::configDir()).filePath(QStringLiteral("folder-association.json"));
}

QString FolderAssociation::expectedCommand(const QString &exePath)
{
    if (exePath.trimmed().isEmpty())
        return {};
    return QLatin1Char('"') + QDir::toNativeSeparators(exePath)
        + QStringLiteral("\" --open-folder \"%1\"");
}

QString FolderAssociation::windowsBuildString()
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", 0, KEY_READ,
                      &key) != ERROR_SUCCESS)
        return {};
    auto readText = [key](LPCWSTR name) {
        DWORD type = 0;
        DWORD size = 0;
        if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS)
            return QString();
        QByteArray buf(static_cast<int>(size), 0);
        if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()),
                             &size) != ERROR_SUCCESS)
            return QString();
        QString text = QString::fromWCharArray(
            reinterpret_cast<const wchar_t *>(buf.constData()),
            static_cast<int>(size / sizeof(wchar_t)));
        while (text.endsWith(QChar('\0')))
            text.chop(1);
        return text;
    };
    const QString build = readText(L"CurrentBuildNumber");
    DWORD ubr = 0;
    DWORD ubrSize = sizeof(ubr);
    DWORD ubrType = 0;
    const bool hasUbr = RegQueryValueExW(key, L"UBR", nullptr, &ubrType,
                                         reinterpret_cast<LPBYTE>(&ubr), &ubrSize)
        == ERROR_SUCCESS;
    RegCloseKey(key);
    if (build.isEmpty())
        return {};
    if (hasUbr)
        return build + QLatin1Char('.') + QString::number(ubr);
    return build;
}

bool FolderAssociation::readSnapshot(FolderAssociationSnapshot *out, bool *present) const
{
    if (present)
        *present = false;
    if (!QFileInfo::exists(m_backupFile)) {
        if (present)
            *present = false;
        return true;
    }
    QFile file(m_backupFile);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return false;
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("version")).toInt() != 1)
        return false;
    FolderAssociationSnapshot snap;
    snap.openKeyExisted = root.value(QStringLiteral("openKeyExisted")).toBool();
    snap.commandKeyExisted = root.value(QStringLiteral("commandKeyExisted")).toBool();
    snap.defaultVal = snapshotValueFromJson(root.value(QStringLiteral("default")).toObject());
    snap.delegateVal =
        snapshotValueFromJson(root.value(QStringLiteral("delegateExecute")).toObject());
    if (out)
        *out = snap;
    if (present)
        *present = true;
    return true;
}

bool FolderAssociation::saveSnapshot(const FolderAssociationSnapshot &snapshot) const
{
    const QFileInfo info(m_backupFile);
    if (!QDir().mkpath(info.absolutePath()))
        return false;
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("exePath"), m_exePath);
    root.insert(QStringLiteral("openKeyExisted"), snapshot.openKeyExisted);
    root.insert(QStringLiteral("commandKeyExisted"), snapshot.commandKeyExisted);
    root.insert(QStringLiteral("default"), snapshotValueJson(snapshot.defaultVal));
    root.insert(QStringLiteral("delegateExecute"), snapshotValueJson(snapshot.delegateVal));
    QSaveFile file(m_backupFile);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return file.commit();
}

bool FolderAssociation::appliedState() const
{
    if (!m_registry)
        return false;
    const QString expected = expectedCommand(m_exePath);
    if (expected.isEmpty())
        return false;
    QString hkcuDefault;
    QString hkcuDelegate;
    bool expand = false;
    if (!m_registry->readString(commandSubKey(), QString(), &hkcuDefault, &expand))
        return false;
    if (hkcuDefault != expected)
        return false;
    if (!m_registry->readString(commandSubKey(), QStringLiteral("DelegateExecute"),
                                &hkcuDelegate, &expand))
        return false;
    if (!hkcuDelegate.isEmpty())
        return false;
    QString mergedDefault;
    QString mergedDelegate;
    if (!m_registry->readMergedString(commandSubKey(), QString(), &mergedDefault))
        return false;
    if (mergedDefault != expected)
        return false;
    if (!m_registry->readMergedString(commandSubKey(), QStringLiteral("DelegateExecute"),
                                      &mergedDelegate))
        return false;
    return mergedDelegate.isEmpty();
}

FolderAssociationResult FolderAssociation::apply()
{
    FolderAssociationResult result;
    result.status = QStringLiteral("failed");
    if (!m_registry) {
        result.error = QStringLiteral("注册表后端不可用");
        return result;
    }
    const QString expected = expectedCommand(m_exePath);
    if (expected.isEmpty()) {
        result.error = QStringLiteral("无法确定 Tender.exe 路径");
        return result;
    }

    FolderAssociationSnapshot snapshot;
    bool present = false;
    if (!readSnapshot(&snapshot, &present)) {
        result.error = QStringLiteral("文件夹关联备份文件损坏");
        return result;
    }
    if (!present) {
        snapshot.openKeyExisted = m_registry->keyExists(openSubKey());
        snapshot.commandKeyExisted = m_registry->keyExists(commandSubKey());
        QString data;
        bool expand = false;
        if (m_registry->readString(commandSubKey(), QString(), &data, &expand)) {
            snapshot.defaultVal.exists = true;
            snapshot.defaultVal.expand = expand;
            snapshot.defaultVal.data = data;
        }
        if (m_registry->readString(commandSubKey(), QStringLiteral("DelegateExecute"), &data,
                                   &expand)) {
            snapshot.delegateVal.exists = true;
            snapshot.delegateVal.expand = expand;
            snapshot.delegateVal.data = data;
        }
        if (!saveSnapshot(snapshot)) {
            result.error = QStringLiteral("无法写入文件夹关联备份");
            return result;
        }
    }

    bool ok = m_registry->writeString(commandSubKey(), QString(), expected, false);
    // Shadow HKLM's DelegateExecute={11dbb47c-...} with an empty HKCU string
    // so the shell runs our command instead of the Explorer delegate.
    ok = m_registry->writeString(commandSubKey(), QStringLiteral("DelegateExecute"),
                                 QString(), false) && ok;
    if (!ok) {
        result.error = QStringLiteral("写入 HKCU 文件夹动词失败");
        return result;
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    result.ok = true;
    result.changed = true;
    result.status = QStringLiteral("ok");
    return result;
}

FolderAssociationResult FolderAssociation::probe(bool repair)
{
    if (repair)
        return reconcile(true);
    FolderAssociationResult result;
    if (!m_registry) {
        result.status = QStringLiteral("failed");
        result.error = QStringLiteral("注册表后端不可用");
        return result;
    }
    if (appliedState()) {
        result.ok = true;
        result.status = QStringLiteral("ok");
        return result;
    }
    result.ok = false;
    result.error = QStringLiteral("HKCU 文件夹动词未生效或与预期不一致");
    QString data;
    bool expand = false;
    const bool hasAny = m_registry->readString(commandSubKey(), QString(), &data, &expand)
        || m_registry->readString(commandSubKey(), QStringLiteral("DelegateExecute"), &data,
                                  &expand);
    result.status = hasAny ? QStringLiteral("failed") : QStringLiteral("disabled");
    if (!hasAny)
        result.error.clear();
    return result;
}

FolderAssociationResult FolderAssociation::reconcile(bool repair)
{
    FolderAssociationResult result = probe(false);
    if (result.ok)
        return result;
    if (!repair)
        return result;
    result = apply();
    if (result.ok)
        result.status = QStringLiteral("repaired");
    return result;
}

FolderAssociationResult FolderAssociation::restore()
{
    FolderAssociationResult result;
    result.status = QStringLiteral("disabled");
    if (!m_registry) {
        result.status = QStringLiteral("failed");
        result.error = QStringLiteral("注册表后端不可用");
        return result;
    }
    FolderAssociationSnapshot snapshot;
    bool present = false;
    if (!readSnapshot(&snapshot, &present)) {
        result.status = QStringLiteral("failed");
        result.error = QStringLiteral("文件夹关联备份文件损坏");
        return result;
    }
    bool ok = true;
    if (!present) {
        ok = m_registry->deleteTree(openSubKey());
    } else if (!snapshot.openKeyExisted) {
        ok = m_registry->deleteTree(openSubKey());
    } else if (!snapshot.commandKeyExisted) {
        ok = m_registry->deleteTree(commandSubKey());
    } else {
        if (snapshot.defaultVal.exists) {
            ok = m_registry->writeString(commandSubKey(), QString(),
                                         snapshot.defaultVal.data,
                                         snapshot.defaultVal.expand);
        } else {
            ok = m_registry->deleteValue(commandSubKey(), QString());
        }
        if (snapshot.delegateVal.exists) {
            ok = m_registry->writeString(commandSubKey(),
                                         QStringLiteral("DelegateExecute"),
                                         snapshot.delegateVal.data,
                                         snapshot.delegateVal.expand)
                && ok;
        } else {
            ok = m_registry->deleteValue(commandSubKey(), QStringLiteral("DelegateExecute"))
                && ok;
        }
    }
    if (!ok) {
        result.status = QStringLiteral("failed");
        result.error = QStringLiteral("恢复文件夹动词失败");
        return result;
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    if (present)
        QFile::remove(m_backupFile);
    result.ok = true;
    result.status = QStringLiteral("disabled");
    return result;
}

QJsonObject FolderAssociation::stateJson() const
{
    QJsonObject root;
    root.insert(QStringLiteral("exePath"), m_exePath);
    root.insert(QStringLiteral("expectedCommand"), expectedCommand(m_exePath));
    root.insert(QStringLiteral("backupFile"), m_backupFile);
    FolderAssociationSnapshot snapshot;
    bool present = false;
    const bool snapshotOk = readSnapshot(&snapshot, &present);
    root.insert(QStringLiteral("backupPresent"), present && snapshotOk);

    QJsonObject hkcu;
    if (m_registry) {
        hkcu.insert(QStringLiteral("openKeyExists"), m_registry->keyExists(openSubKey()));
        hkcu.insert(QStringLiteral("commandKeyExists"),
                    m_registry->keyExists(commandSubKey()));
        QString data;
        bool expand = false;
        bool exists = m_registry->readString(commandSubKey(), QString(), &data, &expand);
        hkcu.insert(QStringLiteral("default"), valueStateJson(exists, expand, data));
        expand = false;
        exists = m_registry->readString(commandSubKey(), QStringLiteral("DelegateExecute"),
                                        &data, &expand);
        hkcu.insert(QStringLiteral("delegateExecute"),
                    valueStateJson(exists, expand, data));
        QString mergedDefault;
        QString mergedDelegate;
        const bool hasMergedDefault =
            m_registry->readMergedString(commandSubKey(), QString(), &mergedDefault);
        const bool hasMergedDelegate = m_registry->readMergedString(
            commandSubKey(), QStringLiteral("DelegateExecute"), &mergedDelegate);
        root.insert(QStringLiteral("mergedDefault"), mergedDefault);
        root.insert(QStringLiteral("mergedDefaultExists"), hasMergedDefault);
        root.insert(QStringLiteral("mergedDelegateExecute"), mergedDelegate);
        root.insert(QStringLiteral("mergedDelegateExecuteExists"), hasMergedDelegate);
    }
    root.insert(QStringLiteral("hkcu"), hkcu);
    return root;
}
