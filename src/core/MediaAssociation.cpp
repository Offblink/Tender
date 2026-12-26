#include "core/MediaAssociation.h"

#include "core/Settings.h"

#include "HashCommon.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

#include <sddl.h>
#include <shlobj.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace {

bool queryHkcu(const QString &subKey, const QString &name, QString *value, bool *isExpand,
               DWORD *typeOut = nullptr)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey.toStdWString().c_str(), 0, KEY_READ, &key)
        != ERROR_SUCCESS)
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
    QString text = QString::fromWCharArray(
        reinterpret_cast<const wchar_t *>(buffer.constData()), wchars);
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

bool writeHkcu(const QString &subKey, const QString &name, const QString &value, bool expand)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subKey.toStdWString().c_str(), 0, nullptr, 0,
                        KEY_SET_VALUE, nullptr, &key, nullptr)
        != ERROR_SUCCESS)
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

bool removeHkcuValue(const QString &subKey, const QString &name)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey.toStdWString().c_str(), 0, KEY_SET_VALUE, &key)
        != ERROR_SUCCESS)
        return true;
    const std::wstring valueName = name.toStdWString();
    LPCWSTR namePtr = valueName.empty() ? nullptr : valueName.c_str();
    const LONG rc = RegDeleteValueW(key, namePtr);
    RegCloseKey(key);
    return rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND;
}

bool removeHkcuTree(const QString &subKey)
{
    const LONG rc = RegDeleteTreeW(HKEY_CURRENT_USER, subKey.toStdWString().c_str());
    return rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND;
}

QJsonObject valueToJson(const MediaAssociationValue &value)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("exists"), value.exists);
    obj.insert(QStringLiteral("expand"), value.expand);
    obj.insert(QStringLiteral("data"), value.data);
    return obj;
}

MediaAssociationValue valueFromJson(const QJsonObject &obj)
{
    MediaAssociationValue value;
    value.exists = obj.value(QStringLiteral("exists")).toBool();
    value.expand = obj.value(QStringLiteral("expand")).toBool();
    value.data = obj.value(QStringLiteral("data")).toString();
    return value;
}

} // namespace

// ---------------- WinMediaRegistry ----------------

bool WinMediaRegistry::keyExists(const QString &subKey) const
{
    HKEY key = nullptr;
    const LONG rc = RegOpenKeyExW(HKEY_CURRENT_USER, subKey.toStdWString().c_str(), 0, KEY_READ,
                                  &key);
    if (rc != ERROR_SUCCESS)
        return false;
    RegCloseKey(key);
    return true;
}

bool WinMediaRegistry::readString(const QString &subKey, const QString &name, QString *value,
                                  bool *isExpand) const
{
    return queryHkcu(subKey, name, value, isExpand);
}

bool WinMediaRegistry::writeString(const QString &subKey, const QString &name,
                                   const QString &value, bool expand)
{
    return writeHkcu(subKey, name, value, expand);
}

bool WinMediaRegistry::deleteValue(const QString &subKey, const QString &name)
{
    return removeHkcuValue(subKey, name);
}

bool WinMediaRegistry::deleteTree(const QString &subKey)
{
    return removeHkcuTree(subKey);
}

bool WinMediaRegistry::lastWriteTime(const QString &subKey, quint64 *fileTime) const
{
    if (!fileTime)
        return false;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey.toStdWString().c_str(), 0, KEY_QUERY_VALUE,
                      &key) != ERROR_SUCCESS)
        return false;
    FILETIME ft{};
    const LONG rc = RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                                     nullptr, nullptr, nullptr, nullptr, &ft);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS)
        return false;
    *fileTime = (static_cast<quint64>(ft.dwHighDateTime) << 32)
        | static_cast<quint64>(ft.dwLowDateTime);
    return true;
}

// ---------------- MediaAssociation ----------------

MediaAssociation::MediaAssociation(MediaRegistry *registry, const QString &exePath,
                                   const QString &backupFile)
    : m_exePath(exePath)
    , m_backupFile(backupFile)
{
    if (registry) {
        m_registry = registry;
    } else {
        m_ownedRegistry = std::make_unique<WinMediaRegistry>();
        m_registry = m_ownedRegistry.get();
    }
    if (m_backupFile.isEmpty())
        m_backupFile = defaultBackupFile();
}

MediaAssociation::~MediaAssociation() = default;

void MediaAssociation::setRegistry(MediaRegistry *registry)
{
    if (registry) {
        m_registry = registry;
        m_ownedRegistry.reset();
    } else if (!m_ownedRegistry) {
        m_ownedRegistry = std::make_unique<WinMediaRegistry>();
        m_registry = m_ownedRegistry.get();
    }
}

QStringList MediaAssociation::defaultExtensions()
{
    // Image / video / audio formats handled by Feel (SPEC-FEEL §5.1). `.ts`
    // is deliberately excluded: on developer machines it is TypeScript source.
    return {
        QStringLiteral(".jpg"), QStringLiteral(".jpeg"), QStringLiteral(".png"),
        QStringLiteral(".bmp"), QStringLiteral(".gif"), QStringLiteral(".webp"),
        QStringLiteral(".tif"), QStringLiteral(".tiff"), QStringLiteral(".ico"),
        QStringLiteral(".avif"),
        QStringLiteral(".mp4"), QStringLiteral(".mkv"), QStringLiteral(".avi"),
        QStringLiteral(".mov"), QStringLiteral(".wmv"), QStringLiteral(".flv"),
        QStringLiteral(".webm"), QStringLiteral(".m4v"), QStringLiteral(".mpg"),
        QStringLiteral(".mpeg"),
        QStringLiteral(".mp3"), QStringLiteral(".wav"), QStringLiteral(".flac"),
        QStringLiteral(".aac"), QStringLiteral(".m4a"), QStringLiteral(".wma"),
        QStringLiteral(".ogg"), QStringLiteral(".opus"), QStringLiteral(".aiff")
    };
}

QString MediaAssociation::progId()
{
    return QStringLiteral("Tender.MediaFile");
}

QString MediaAssociation::progIdKey()
{
    return QStringLiteral("Software\\Classes\\Tender.MediaFile");
}

QString MediaAssociation::commandSubKey()
{
    return progIdKey() + QStringLiteral("\\shell\\open\\command");
}

QString MediaAssociation::extSubKey(const QString &ext)
{
    return QStringLiteral("Software\\Classes\\") + ext;
}

QString MediaAssociation::openWithSubKey(const QString &ext)
{
    return extSubKey(ext) + QStringLiteral("\\OpenWithProgids");
}

QString MediaAssociation::userChoiceSubKey(const QString &ext)
{
    return QStringLiteral("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\")
        + ext + QStringLiteral("\\UserChoice");
}

QString MediaAssociation::userChoiceLatestSubKey(const QString &ext)
{
    return QStringLiteral("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\")
        + ext + QStringLiteral("\\UserChoiceLatest");
}

QString MediaAssociation::userChoiceLatestProgIdSubKey(const QString &ext)
{
    return userChoiceLatestSubKey(ext) + QStringLiteral("\\ProgId");
}

QString MediaAssociation::defaultBackupFile()
{
    return QDir(Settings::configDir()).filePath(QStringLiteral("media-association.json"));
}

QString MediaAssociation::expectedCommand(const QString &exePath)
{
    if (exePath.trimmed().isEmpty())
        return {};
    return QLatin1Char('"') + QDir::toNativeSeparators(exePath)
        + QStringLiteral("\" --feel-open \"%1\"");
}

QString MediaAssociation::normalizeFileTimeHex(quint64 fileTime)
{
    FILETIME ft{static_cast<DWORD>(fileTime & 0xFFFFFFFFULL),
                static_cast<DWORD>((fileTime >> 32) & 0xFFFFFFFFULL)};
    SYSTEMTIME st{};
    FILETIME normalized{};
    if (!FileTimeToSystemTime(&ft, &st) || !SystemTimeToFileTime(&st, &normalized))
        return QString();
    return (QStringLiteral("%1%2")
                .arg(normalized.dwHighDateTime, 8, 16, QLatin1Char('0'))
                .arg(normalized.dwLowDateTime, 8, 16, QLatin1Char('0')))
        .toLower();
}

QString MediaAssociation::machineId()
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\SQMClient", 0, KEY_READ, &key)
        != ERROR_SUCCESS)
        return QString();
    DWORD type = 0;
    DWORD size = 0;
    QString out;
    if (RegQueryValueExW(key, L"MachineID", nullptr, &type, nullptr, &size) == ERROR_SUCCESS
        && (type == REG_SZ || type == REG_EXPAND_SZ) && size > 0) {
        QByteArray buf(static_cast<int>(size), 0);
        if (RegQueryValueExW(key, L"MachineID", nullptr, &type,
                             reinterpret_cast<LPBYTE>(buf.data()), &size) == ERROR_SUCCESS) {
            out = QString::fromWCharArray(reinterpret_cast<const wchar_t *>(buf.constData()),
                                          static_cast<int>(size / sizeof(wchar_t)));
            while (out.endsWith(QChar('\0')))
                out.chop(1);
        }
    }
    RegCloseKey(key);
    out = out.trimmed();
    if (out.startsWith(QLatin1Char('{')) && out.endsWith(QLatin1Char('}')))
        out = out.mid(1, out.size() - 2);
    return out;
}

QString MediaAssociation::currentUserSid()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return QString();
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    QString out;
    if (size > 0) {
        QByteArray buffer(static_cast<int>(size), 0);
        if (GetTokenInformation(token, TokenUser, buffer.data(), size, &size)) {
            const TOKEN_USER *user = reinterpret_cast<const TOKEN_USER *>(buffer.constData());
            LPWSTR sidText = nullptr;
            if (ConvertSidToStringSidW(user->User.Sid, &sidText) && sidText) {
                out = QString::fromWCharArray(sidText).toLower();
                LocalFree(sidText);
            }
        }
    }
    CloseHandle(token);
    return out;
}

QString MediaAssociation::canonicalLatestInput(const QString &ext, const QString &progId,
                                               const QString &timestampHex, const QString &sid,
                                               const QString &machineIdValue)
{
    const QString mid = machineIdValue.trimmed();
    if (ext.isEmpty() || progId.isEmpty() || sid.isEmpty() || mid.isEmpty()
        || timestampHex.isEmpty())
        return {};
    static const QString salt0 =
        QStringLiteral("Copyright (C) Microsoft. All rights reserved {3822B7CA-C2F4-4889-B8CC-4CE39A8FB81C}");
    static const QString salt1 =
        QStringLiteral("Copyright (C) Microsoft. All rights reserved {D185E0A1-E265-4724-AA21-3A17B038D72E}");
    static const QString salt2 =
        QStringLiteral("Copyright (C) Microsoft. All rights reserved {97B6BCF4-C367-4577-95BE-73BD3053A5E0}");
    const int modClass = mid.at(mid.size() - 1).unicode() % 3;
    if (modClass == 0)
        return salt0 + ext + timestampHex + mid + progId + sid;
    if (modClass == 1)
        return salt1 + timestampHex + ext + sid + mid + progId;
    return sid + timestampHex + salt2 + ext + mid + progId;
}

QString MediaAssociation::computeLatestHashForCanonical(const QString &canonical)
{
    if (canonical.isEmpty())
        return QString();
    UserChoiceLatestHash::WorkingSeeds seeds;
    UserChoiceLatestHash::LoadProvidedSeeds(&seeds);
    std::wstring hash;
    if (!UserChoiceLatestHash::ComputeHash(canonical.toStdWString(), seeds, false, &hash, nullptr))
        return QString();
    return QString::fromStdWString(hash);
}

QString MediaAssociation::computeLatestHash(const QString &ext, const QString &progId,
                                            const QString &timestampHex, const QString &sid,
                                            const QString &machineIdValue)
{
    return computeLatestHashForCanonical(
        canonicalLatestInput(ext, progId, timestampHex, sid, machineIdValue));
}

bool MediaAssociation::readSnapshot(MediaAssociationSnapshot *out, bool *present) const
{
    if (present)
        *present = false;
    if (!QFileInfo::exists(m_backupFile))
        return true;
    QFile file(m_backupFile);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return false;
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("version")).toInt() != 1)
        return false;
    MediaAssociationSnapshot snap;
    const QJsonObject exts = root.value(QStringLiteral("exts")).toObject();
    for (auto it = exts.constBegin(); it != exts.constEnd(); ++it) {
        const QJsonObject o = it.value().toObject();
        MediaExtSnapshot s;
        s.extKeyExisted = o.value(QStringLiteral("extKeyExisted")).toBool();
        s.classDefault = valueFromJson(o.value(QStringLiteral("classDefault")).toObject());
        s.userChoiceExisted = o.value(QStringLiteral("userChoiceExisted")).toBool();
        s.userChoiceProgIdExists = o.value(QStringLiteral("userChoiceProgIdExists")).toBool();
        s.userChoiceProgId = o.value(QStringLiteral("userChoiceProgId")).toString();
        s.userChoiceHashExists = o.value(QStringLiteral("userChoiceHashExists")).toBool();
        s.userChoiceHash = o.value(QStringLiteral("userChoiceHash")).toString();
        s.userChoiceLatestExisted = o.value(QStringLiteral("userChoiceLatestExisted")).toBool();
        s.userChoiceLatestHashExists =
            o.value(QStringLiteral("userChoiceLatestHashExists")).toBool();
        s.userChoiceLatestHash = o.value(QStringLiteral("userChoiceLatestHash")).toString();
        s.userChoiceLatestProgIdExists =
            o.value(QStringLiteral("userChoiceLatestProgIdExists")).toBool();
        s.userChoiceLatestProgId =
            o.value(QStringLiteral("userChoiceLatestProgId")).toString();
        s.openWithExists = o.value(QStringLiteral("openWithExists")).toBool();
        snap.exts.insert(it.key(), s);
    }
    if (out)
        *out = snap;
    if (present)
        *present = true;
    return true;
}

bool MediaAssociation::saveSnapshot(const MediaAssociationSnapshot &snapshot) const
{
    const QFileInfo info(m_backupFile);
    if (!QDir().mkpath(info.absolutePath()))
        return false;
    QJsonObject exts;
    for (auto it = snapshot.exts.constBegin(); it != snapshot.exts.constEnd(); ++it) {
        const MediaExtSnapshot &s = it.value();
        QJsonObject o;
        o.insert(QStringLiteral("extKeyExisted"), s.extKeyExisted);
        o.insert(QStringLiteral("classDefault"), valueToJson(s.classDefault));
        o.insert(QStringLiteral("userChoiceExisted"), s.userChoiceExisted);
        o.insert(QStringLiteral("userChoiceProgIdExists"), s.userChoiceProgIdExists);
        o.insert(QStringLiteral("userChoiceProgId"), s.userChoiceProgId);
        o.insert(QStringLiteral("userChoiceHashExists"), s.userChoiceHashExists);
        o.insert(QStringLiteral("userChoiceHash"), s.userChoiceHash);
        o.insert(QStringLiteral("userChoiceLatestExisted"), s.userChoiceLatestExisted);
        o.insert(QStringLiteral("userChoiceLatestHashExists"), s.userChoiceLatestHashExists);
        o.insert(QStringLiteral("userChoiceLatestHash"), s.userChoiceLatestHash);
        o.insert(QStringLiteral("userChoiceLatestProgIdExists"), s.userChoiceLatestProgIdExists);
        o.insert(QStringLiteral("userChoiceLatestProgId"), s.userChoiceLatestProgId);
        o.insert(QStringLiteral("openWithExists"), s.openWithExists);
        exts.insert(it.key(), o);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("exePath"), m_exePath);
    root.insert(QStringLiteral("exts"), exts);
    QSaveFile file(m_backupFile);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return file.commit();
}

bool MediaAssociation::appliedState() const
{
    if (!m_registry)
        return false;
    const QString expected = expectedCommand(m_exePath);
    if (expected.isEmpty())
        return false;
    QString data;
    bool expand = false;
    if (!m_registry->readString(commandSubKey(), QString(), &data, &expand))
        return false;
    if (data != expected)
        return false;
    const QString sid = currentUserSid();
    const QString mid = machineId();
    for (const QString &ext : defaultExtensions()) {
        if (!m_registry->readString(extSubKey(ext), QString(), &data, &expand))
            return false;
        if (data != progId())
            return false;
        if (m_registry->keyExists(userChoiceSubKey(ext)))
            return false;
        QString latestProgId;
        if (!m_registry->readString(userChoiceLatestProgIdSubKey(ext),
                                    QStringLiteral("ProgId"), &latestProgId)
            || latestProgId != progId())
            return false;
        QString latestHash;
        if (!m_registry->readString(userChoiceLatestSubKey(ext), QStringLiteral("Hash"),
                                    &latestHash))
            return false;
        quint64 fileTime = 0;
        if (!m_registry->lastWriteTime(userChoiceLatestProgIdSubKey(ext), &fileTime))
            return false;
        const QString expected = computeLatestHash(ext, progId(), normalizeFileTimeHex(fileTime),
                                                   sid, mid);
        if (expected.isEmpty()
            || QString::compare(expected, latestHash, Qt::CaseInsensitive) != 0)
            return false;
    }
    return true;
}

MediaAssociationResult MediaAssociation::apply()
{
    MediaAssociationResult result;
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
    MediaAssociationSnapshot snapshot;
    bool present = false;
    if (!readSnapshot(&snapshot, &present)) {
        result.error = QStringLiteral("媒体关联备份文件损坏");
        return result;
    }
    const QStringList extensions = defaultExtensions();
    if (!present) {
        for (const QString &ext : extensions) {
            MediaExtSnapshot s;
            s.extKeyExisted = m_registry->keyExists(extSubKey(ext));
            QString data;
            bool expand = false;
            if (m_registry->readString(extSubKey(ext), QString(), &data, &expand)) {
                s.classDefault.exists = true;
                s.classDefault.expand = expand;
                s.classDefault.data = data;
            }
            s.userChoiceExisted = m_registry->keyExists(userChoiceSubKey(ext));
            if (s.userChoiceExisted) {
                if (m_registry->readString(userChoiceSubKey(ext), QStringLiteral("ProgId"),
                                           &data, &expand)) {
                    s.userChoiceProgIdExists = true;
                    s.userChoiceProgId = data;
                }
                if (m_registry->readString(userChoiceSubKey(ext), QStringLiteral("Hash"),
                                           &data, &expand)) {
                    s.userChoiceHashExists = true;
                    s.userChoiceHash = data;
                }
            }
            s.userChoiceLatestExisted = m_registry->keyExists(userChoiceLatestSubKey(ext));
            if (s.userChoiceLatestExisted) {
                if (m_registry->readString(userChoiceLatestSubKey(ext), QStringLiteral("Hash"),
                                           &data, &expand)) {
                    s.userChoiceLatestHashExists = true;
                    s.userChoiceLatestHash = data;
                }
                if (m_registry->readString(userChoiceLatestProgIdSubKey(ext),
                                           QStringLiteral("ProgId"), &data, &expand)) {
                    s.userChoiceLatestProgIdExists = true;
                    s.userChoiceLatestProgId = data;
                }
            }
            s.openWithExists = m_registry->keyExists(openWithSubKey(ext));
            snapshot.exts.insert(ext, s);
        }
        if (!saveSnapshot(snapshot)) {
            result.error = QStringLiteral("无法写入媒体关联备份");
            return result;
        }
    }

    bool ok = true;
    ok = m_registry->writeString(progIdKey(), QString(),
                                 QStringLiteral("Tender 媒体查看器"), false) && ok;
    ok = m_registry->writeString(progIdKey(), QStringLiteral("FriendlyTypeName"),
                                 QStringLiteral("Tender 媒体查看器"), false) && ok;
    ok = m_registry->writeString(progIdKey(), QStringLiteral("DefaultIcon"),
                                 QLatin1Char('"') + QDir::toNativeSeparators(m_exePath)
                                     + QStringLiteral("\",0"), false) && ok;
    ok = m_registry->writeString(commandSubKey(), QString(), expected, false) && ok;
    const QString sid = currentUserSid();
    const QString mid = machineId();
    bool hashFailed = false;
    for (const QString &ext : extensions) {
        ok = m_registry->writeString(extSubKey(ext), QString(), progId(), false) && ok;
        ok = m_registry->deleteTree(userChoiceSubKey(ext)) && ok;
        ok = m_registry->deleteTree(userChoiceLatestSubKey(ext)) && ok;
        // Win11 24H2+: UserChoiceLatest with a valid hash is what Shell honours.
        const QString progKey = userChoiceLatestProgIdSubKey(ext);
        ok = m_registry->writeString(progKey, QStringLiteral("ProgId"), progId(), false) && ok;
        quint64 fileTime = 0;
        const bool hasTime = m_registry->lastWriteTime(progKey, &fileTime);
        const QString hash = (hasTime && !sid.isEmpty() && !mid.isEmpty())
            ? computeLatestHash(ext, progId(), normalizeFileTimeHex(fileTime), sid, mid)
            : QString();
        if (hash.isEmpty()) {
            hashFailed = true;
            ok = false;
        } else {
            ok = m_registry->writeString(userChoiceLatestSubKey(ext), QStringLiteral("Hash"),
                                         hash, false) && ok;
        }
        ok = m_registry->writeString(openWithSubKey(ext), progId(), QString(), false) && ok;
    }
    if (!ok) {
        // Roll back any partial registry changes; keep the backup until restore.
        restore();
        result.error = hashFailed ? QStringLiteral("无法计算 UserChoiceLatest 哈希")
                                  : QStringLiteral("写入 HKCU 媒体关联失败");
        return result;
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    result.ok = true;
    result.changed = true;
    result.status = QStringLiteral("ok");
    return result;
}

MediaAssociationResult MediaAssociation::probe(bool repair)
{
    if (repair)
        return reconcile(true);
    MediaAssociationResult result;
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
    bool any = m_registry->keyExists(progIdKey());
    QString data;
    if (!any && m_registry->readString(extSubKey(QStringLiteral(".jpg")), QString(), &data))
        any = (data == progId());
    result.ok = false;
    result.status = any ? QStringLiteral("failed") : QStringLiteral("disabled");
    if (any)
        result.error = QStringLiteral("媒体文件关联未生效或已被其他程序覆盖");
    return result;
}

MediaAssociationResult MediaAssociation::reconcile(bool repair)
{
    MediaAssociationResult result = probe(false);
    if (result.ok)
        return result;
    if (!repair)
        return result;
    result = apply();
    if (result.ok)
        result.status = QStringLiteral("repaired");
    return result;
}

MediaAssociationResult MediaAssociation::restore()
{
    MediaAssociationResult result;
    result.status = QStringLiteral("disabled");
    if (!m_registry) {
        result.status = QStringLiteral("failed");
        result.error = QStringLiteral("注册表后端不可用");
        return result;
    }
    MediaAssociationSnapshot snapshot;
    bool present = false;
    if (!readSnapshot(&snapshot, &present)) {
        result.status = QStringLiteral("failed");
        result.error = QStringLiteral("媒体关联备份文件损坏");
        return result;
    }
    const QStringList extensions = defaultExtensions();
    bool ok = true;
    for (const QString &ext : extensions) {
        if (!present) {
            QString data;
            bool expand = false;
            if (m_registry->readString(extSubKey(ext), QString(), &data, &expand)
                && data == progId())
                ok = m_registry->deleteValue(extSubKey(ext), QString()) && ok;
            ok = m_registry->deleteValue(openWithSubKey(ext), progId()) && ok;
            continue;
        }
        const MediaExtSnapshot s = snapshot.exts.value(ext);
        if (!s.extKeyExisted) {
            ok = m_registry->deleteTree(extSubKey(ext)) && ok;
        } else {
            if (s.classDefault.exists) {
                ok = m_registry->writeString(extSubKey(ext), QString(), s.classDefault.data,
                                             s.classDefault.expand) && ok;
            } else {
                ok = m_registry->deleteValue(extSubKey(ext), QString()) && ok;
            }
            if (!s.openWithExists)
                ok = m_registry->deleteValue(openWithSubKey(ext), progId()) && ok;
            else
                ok = m_registry->deleteValue(openWithSubKey(ext), progId()) && ok;
        }
        if (s.userChoiceExisted) {
            if (s.userChoiceProgIdExists)
                ok = m_registry->writeString(userChoiceSubKey(ext), QStringLiteral("ProgId"),
                                             s.userChoiceProgId, false) && ok;
            if (s.userChoiceHashExists)
                ok = m_registry->writeString(userChoiceSubKey(ext), QStringLiteral("Hash"),
                                             s.userChoiceHash, false) && ok;
        } else {
            ok = m_registry->deleteTree(userChoiceSubKey(ext)) && ok;
        }
        if (s.userChoiceLatestExisted) {
            if (s.userChoiceLatestHashExists)
                ok = m_registry->writeString(userChoiceLatestSubKey(ext),
                                             QStringLiteral("Hash"),
                                             s.userChoiceLatestHash, false) && ok;
            if (s.userChoiceLatestProgIdExists)
                ok = m_registry->writeString(userChoiceLatestProgIdSubKey(ext),
                                             QStringLiteral("ProgId"),
                                             s.userChoiceLatestProgId, false) && ok;
        } else {
            ok = m_registry->deleteTree(userChoiceLatestSubKey(ext)) && ok;
        }
    }
    ok = m_registry->deleteTree(progIdKey()) && ok;
    if (!ok) {
        result.status = QStringLiteral("failed");
        result.error = QStringLiteral("恢复媒体文件关联失败");
        return result;
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    if (present)
        QFile::remove(m_backupFile);
    result.ok = true;
    result.changed = present;
    result.status = QStringLiteral("disabled");
    return result;
}

QJsonObject MediaAssociation::stateJson() const
{
    QJsonObject root;
    root.insert(QStringLiteral("exePath"), m_exePath);
    root.insert(QStringLiteral("expectedCommand"), expectedCommand(m_exePath));
    root.insert(QStringLiteral("backupFile"), m_backupFile);
    MediaAssociationSnapshot snapshot;
    bool present = false;
    const bool snapshotOk = readSnapshot(&snapshot, &present);
    root.insert(QStringLiteral("backupPresent"), present && snapshotOk);
    root.insert(QStringLiteral("applied"), appliedState());
    return root;
}
