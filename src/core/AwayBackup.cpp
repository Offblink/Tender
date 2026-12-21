#include "core/AwayBackup.h"

#include "core/Settings.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QTime>

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::wstring toFsPath(const QString &path)
{
    QString native = QDir::toNativeSeparators(path);
    if (native.startsWith(QStringLiteral("\\\\?\\")))
        return native.toStdWString();
    if (!QDir::isAbsolutePath(native))
        native = QDir::toNativeSeparators(QFileInfo(native).absoluteFilePath());
    if (native.startsWith(QStringLiteral("\\\\")))
        return (QStringLiteral("\\\\?\\UNC\\") + native.mid(2)).toStdWString();
    if (native.size() >= 2 && native.at(0).isLetter() && native.at(1) == QLatin1Char(':'))
        return (QStringLiteral("\\\\?\\") + native).toStdWString();
    return native.toStdWString();
}

QString isoNow()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

QString absoluteClean(const QString &path)
{
    return QDir::cleanPath(QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()));
}

bool isInsideOrEqual(const QString &child, const QString &parent)
{
    const QString c = QDir::cleanPath(QDir::fromNativeSeparators(absoluteClean(child))).toLower();
    const QString p = QDir::cleanPath(QDir::fromNativeSeparators(absoluteClean(parent))).toLower();
    if (c == p)
        return true;
    const QString prefix = p.endsWith(QLatin1Char('/')) ? p : p + QLatin1Char('/');
    return c.startsWith(prefix);
}

bool measurePath(const QString &path, quint64 *sizeOut, bool *isDirOut, QString *error)
{
    std::error_code ec;
    const fs::path p(toFsPath(path));
    const fs::file_status status = fs::status(p, ec);
    if (ec || !fs::exists(status)) {
        if (error)
            *error = QStringLiteral("源路径不存在或不可访问");
        return false;
    }
    if (fs::is_regular_file(status)) {
        const quint64 size = fs::file_size(p, ec);
        if (ec) {
            if (error)
                *error = QStringLiteral("无法读取源文件大小");
            return false;
        }
        if (sizeOut)
            *sizeOut = size;
        if (isDirOut)
            *isDirOut = false;
        return true;
    }
    if (fs::is_directory(status)) {
        quint64 total = 0;
        fs::recursive_directory_iterator it(p, fs::directory_options::skip_permission_denied, ec);
        if (ec) {
            if (error)
                *error = QStringLiteral("无法遍历源目录");
            return false;
        }
        for (const fs::recursive_directory_iterator end; it != end; it.increment(ec)) {
            if (ec) {
                if (error)
                    *error = QStringLiteral("遍历源目录失败");
                return false;
            }
            std::error_code itemEc;
            if (it->is_regular_file(itemEc)) {
                const quint64 size = it->file_size(itemEc);
                if (!itemEc)
                    total += size;
            }
        }
        if (sizeOut)
            *sizeOut = total;
        if (isDirOut)
            *isDirOut = true;
        return true;
    }
    if (error)
        *error = QStringLiteral("不支持的源路径类型（不是文件或目录）");
    return false;
}

bool copyPath(const QString &sourcePath, const QString &destPath, bool isDir, QString *error)
{
    std::error_code ec;
    const fs::path src(toFsPath(sourcePath));
    const fs::path dst(toFsPath(destPath));
    if (!isDir) {
        fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            if (error)
                *error = QStringLiteral("复制文件失败：%1").arg(QString::fromStdString(ec.message()));
            return false;
        }
        return true;
    }
    fs::create_directories(dst, ec);
    if (ec) {
        if (error)
            *error = QStringLiteral("创建备份目录失败：%1").arg(QString::fromStdString(ec.message()));
        return false;
    }
    fs::recursive_directory_iterator it(src, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        if (error)
            *error = QStringLiteral("遍历源目录失败：%1").arg(QString::fromStdString(ec.message()));
        return false;
    }
    for (const fs::recursive_directory_iterator end; it != end; it.increment(ec)) {
        if (ec) {
            if (error)
                *error = QStringLiteral("遍历源目录失败：%1").arg(QString::fromStdString(ec.message()));
            return false;
        }
        const fs::path relative = it->path().lexically_relative(src);
        const fs::path target = dst / relative;
        std::error_code itemEc;
        if (it->is_directory(itemEc)) {
            fs::create_directories(target, itemEc);
            if (itemEc) {
                if (error)
                    *error = QStringLiteral("创建备份子目录失败：%1")
                                 .arg(QString::fromStdString(itemEc.message()));
                return false;
            }
        } else if (it->is_regular_file(itemEc)) {
            fs::copy_file(it->path(), target, fs::copy_options::overwrite_existing, itemEc);
            if (itemEc) {
                if (error)
                    *error = QStringLiteral("复制文件失败：%1")
                                 .arg(QString::fromStdString(itemEc.message()));
                return false;
            }
        }
    }
    return true;
}

bool removePathRecursive(const QString &path)
{
    std::error_code ec;
    fs::remove_all(fs::path(toFsPath(path)), ec);
    return !ec;
}

QString uniqueFilePath(const QString &dirPath, const QString &fileName)
{
    const QString candidate = QDir(dirPath).filePath(fileName);
    if (!QFileInfo::exists(candidate))
        return candidate;
    const QFileInfo info(fileName);
    const QString stem = info.completeBaseName();
    const QString suffix = info.suffix();
    for (int n = 2; n < 100000; ++n) {
        const QString name = suffix.isEmpty()
                                 ? QStringLiteral("%1 (%2)").arg(stem).arg(n)
                                 : QStringLiteral("%1 (%2).%3").arg(stem).arg(n).arg(suffix);
        const QString path = QDir(dirPath).filePath(name);
        if (!QFileInfo::exists(path))
            return path;
    }
    return candidate;
}

QDateTime timestampFromDirName(const QString &name)
{
    if (name.size() < 15)
        return {};
    bool ok = true;
    const QDate date(name.mid(0, 4).toInt(&ok), name.mid(4, 2).toInt(&ok),
                     name.mid(6, 2).toInt(&ok));
    const QTime time(name.mid(9, 2).toInt(&ok), name.mid(11, 2).toInt(&ok),
                     name.mid(13, 2).toInt(&ok));
    if (!ok || !date.isValid() || !time.isValid())
        return {};
    return QDateTime(date, time, Qt::LocalTime);
}

} // namespace

QJsonObject AwayBackupItem::toJson() const
{
    QJsonObject object;
    object.insert(QStringLiteral("ts"), ts);
    object.insert(QStringLiteral("exchangeId"), exchangeId);
    object.insert(QStringLiteral("op"), op);
    object.insert(QStringLiteral("originalPath"), originalPath);
    object.insert(QStringLiteral("backupPath"), backupPath);
    object.insert(QStringLiteral("size"), double(size));
    return object;
}

AwayBackup::AwayBackup(const QString &configDir)
    : m_dir(configDir.isEmpty() ? Settings::configDir() : configDir)
{
}

QString AwayBackup::rootDir() const
{
    return QDir(m_dir).filePath(QStringLiteral("away-backup"));
}

QString AwayBackup::manifestFileName()
{
    return QStringLiteral("manifest.json");
}

bool AwayBackup::backup(const QString &sourcePath, const QString &op,
                        const QString &exchangeId, AwayBackupItem *item, QString *error)
{
    if (error)
        error->clear();
    const QString sourceAbs = absoluteClean(sourcePath);
    if (!QFileInfo::exists(sourceAbs)) {
        if (error)
            *error = QStringLiteral("源路径不存在：%1").arg(sourcePath);
        return false;
    }
    if (isInsideOrEqual(sourceAbs, rootDir())) {
        if (error)
            *error = QStringLiteral("不能备份备份区自身的路径");
        return false;
    }

    quint64 size = 0;
    bool isDir = false;
    if (!measurePath(sourceAbs, &size, &isDir, error))
        return false;

    const QString root = rootDir();
    if (!QDir().mkpath(root)) {
        if (error)
            *error = QStringLiteral("无法创建备份根目录：%1").arg(root);
        return false;
    }

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString backupDir = QDir(root).filePath(stamp);
    int suffix = 2;
    while (QFileInfo::exists(backupDir)) {
        backupDir = QDir(root).filePath(QStringLiteral("%1-%2").arg(stamp).arg(suffix++));
    }
    if (!QDir().mkpath(backupDir)) {
        if (error)
            *error = QStringLiteral("无法创建备份目录：%1").arg(backupDir);
        return false;
    }

    const QString sourceName = QFileInfo(sourceAbs).fileName();
    if (sourceName.isEmpty()) {
        removePathRecursive(backupDir);
        if (error)
            *error = QStringLiteral("无法获取源文件名");
        return false;
    }
    const QString destPath = uniqueFilePath(backupDir, sourceName);
    if (!copyPath(sourceAbs, destPath, isDir, error)) {
        removePathRecursive(backupDir);
        return false;
    }

    AwayBackupItem entry;
    entry.ts = isoNow();
    entry.exchangeId = exchangeId;
    entry.op = op;
    entry.originalPath = sourceAbs;
    entry.backupPath = QDir::cleanPath(destPath);
    entry.size = size;

    const QString manifestPath = QDir(backupDir).filePath(manifestFileName());
    QFile manifest(manifestPath);
    const QByteArray bytes = QJsonDocument(entry.toJson()).toJson(QJsonDocument::Indented);
    bool manifestOk = manifest.open(QIODevice::WriteOnly | QIODevice::Truncate);
    if (manifestOk)
        manifestOk = manifest.write(bytes) == bytes.size();
    if (manifestOk)
        manifestOk = manifest.flush();
    manifest.close();
    if (!manifestOk) {
        removePathRecursive(backupDir);
        if (error)
            *error = QStringLiteral("写入备份 manifest 失败");
        return false;
    }

    if (item)
        *item = entry;
    return true;
}

bool AwayBackup::readManifest(const QString &backupDirPath, AwayBackupItem *item,
                              QString *error)
{
    const QString path = QDir(backupDirPath).filePath(manifestFileName());
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("无法读取备份 manifest：%1").arg(path);
        return false;
    }
    const QByteArray bytes = file.readAll();
    file.close();
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("备份 manifest 损坏");
        return false;
    }
    const QJsonObject object = doc.object();
    AwayBackupItem entry;
    entry.ts = object.value(QStringLiteral("ts")).toString();
    entry.exchangeId = object.value(QStringLiteral("exchangeId")).toString();
    entry.op = object.value(QStringLiteral("op")).toString();
    entry.originalPath = object.value(QStringLiteral("originalPath")).toString();
    entry.backupPath = object.value(QStringLiteral("backupPath")).toString();
    entry.size = quint64(object.value(QStringLiteral("size")).toDouble(0));
    if (entry.originalPath.isEmpty() || entry.backupPath.isEmpty()) {
        if (error)
            *error = QStringLiteral("备份 manifest 字段不完整");
        return false;
    }
    if (item)
        *item = entry;
    return true;
}

QStringList AwayBackup::backupDirs() const
{
    QStringList names;
    const QDir root(rootDir());
    if (!root.exists())
        return {};
    const QStringList entries = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    QStringList out;
    for (const QString &name : entries)
        out.push_back(root.filePath(name));
    return out;
}

quint64 AwayBackup::totalBytes() const
{
    if (!QFileInfo::exists(rootDir()))
        return 0;
    quint64 size = 0;
    if (!measurePath(rootDir(), &size, nullptr, nullptr))
        return 0;
    return size;
}

int AwayBackup::cleanup(qint64 nowMs, int maxAgeDays, quint64 maxTotalBytes,
                        QStringList *removed)
{
    if (removed)
        removed->clear();
    const QStringList dirs = backupDirs();
    if (dirs.isEmpty())
        return 0;
    if (nowMs <= 0)
        nowMs = QDateTime::currentMSecsSinceEpoch();

    struct Entry {
        QString path;
        QString name;
        qint64 tsMs = 0;
        quint64 size = 0;
    };
    std::vector<Entry> entries;
    entries.reserve(size_t(dirs.size()));
    for (const QString &dir : dirs) {
        Entry entry;
        entry.path = dir;
        entry.name = QFileInfo(dir).fileName();
        QDateTime stamp = timestampFromDirName(entry.name);
        if (!stamp.isValid())
            stamp = QFileInfo(dir).lastModified();
        entry.tsMs = stamp.isValid() ? stamp.toMSecsSinceEpoch() : 0;
        if (!measurePath(dir, &entry.size, nullptr, nullptr))
            entry.size = 0;
        entries.push_back(entry);
    }
    std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        if (a.tsMs != b.tsMs)
            return a.tsMs < b.tsMs;
        return a.name < b.name;
    });

    int removedCount = 0;
    const qint64 maxAgeMs = qint64(qMax(0, maxAgeDays)) * 24LL * 60LL * 60LL * 1000LL;
    std::vector<Entry> remaining;
    remaining.reserve(entries.size());
    for (const Entry &entry : entries) {
        const bool tooOld = maxAgeDays >= 0 && nowMs - entry.tsMs > maxAgeMs;
        if (tooOld) {
            if (removePathRecursive(entry.path)) {
                ++removedCount;
                if (removed)
                    removed->push_back(entry.path);
            }
        } else {
            remaining.push_back(entry);
        }
    }

    quint64 total = 0;
    for (const Entry &entry : remaining)
        total += entry.size;
    for (const Entry &entry : remaining) {
        if (total <= maxTotalBytes)
            break;
        if (removePathRecursive(entry.path)) {
            ++removedCount;
            if (removed)
                removed->push_back(entry.path);
            if (entry.size <= total)
                total -= entry.size;
            else
                total = 0;
        }
    }
    return removedCount;
}
