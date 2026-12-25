#include "core/FeelStore.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>

FeelStore::FeelStore(QString dbPath)
    : m_dbPath(std::move(dbPath))
    , m_connectionName(QStringLiteral("feel_") + QUuid::createUuid().toString(QUuid::WithoutBraces))
{
}

FeelStore::~FeelStore()
{
    close();
}

QString FeelStore::keyFor(const QString &path)
{
    QString p = path.trimmed();
    if (p.isEmpty())
        return QString();
    return QDir::toNativeSeparators(QDir::cleanPath(QFileInfo(p).absoluteFilePath()));
}

bool FeelStore::open(QString *error)
{
    close();
    const QFileInfo fi(m_dbPath);
    if (!fi.absolutePath().isEmpty())
        QDir().mkpath(fi.absolutePath());
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_db.setDatabaseName(m_dbPath);
    if (!m_db.open()) {
        if (error)
            *error = m_db.lastError().text();
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
        return false;
    }
    {
        QSqlQuery q(m_db);
        q.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
        q.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
        q.exec(QStringLiteral("PRAGMA busy_timeout=3000"));
    }
    return ensureSchema(error);
}

bool FeelStore::ensureSchema(QString *error)
{
    QSqlQuery q(m_db);
    const QStringList statements = {
        QStringLiteral("CREATE TABLE IF NOT EXISTS ocr_cache("
                       "path TEXT PRIMARY KEY, mtime INTEGER, size INTEGER, text TEXT, updated_at INTEGER)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS favorites("
                       "path TEXT PRIMARY KEY, created_at INTEGER)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS bookmarks("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT, path TEXT, pos_ms INTEGER, "
                       "label TEXT DEFAULT '', created_at INTEGER, UNIQUE(path, pos_ms))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS rotation("
                       "path TEXT PRIMARY KEY, degrees INTEGER)")
    };
    for (const QString &sql : statements) {
        if (!q.exec(sql)) {
            if (error)
                *error = q.lastError().text();
            return false;
        }
    }
    return true;
}

void FeelStore::close()
{
    if (m_db.isValid()) {
        if (m_db.isOpen())
            m_db.close();
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
    }
}

bool FeelStore::isOpen() const
{
    return m_db.isOpen();
}

QString FeelStore::dbPath() const
{
    return m_dbPath;
}

bool FeelStore::isFavorite(const QString &path) const
{
    const QString key = keyFor(path);
    if (!m_db.isOpen() || key.isEmpty())
        return false;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT 1 FROM favorites WHERE path = ? COLLATE NOCASE LIMIT 1"));
    q.addBindValue(key);
    return q.exec() && q.next();
}

bool FeelStore::setFavorite(const QString &path, bool favorite)
{
    const QString key = keyFor(path);
    if (!m_db.isOpen() || key.isEmpty())
        return false;
    QSqlQuery q(m_db);
    if (favorite) {
        q.prepare(QStringLiteral("INSERT OR REPLACE INTO favorites(path, created_at) VALUES(?, ?)"));
        q.addBindValue(key);
        q.addBindValue(QDateTime::currentSecsSinceEpoch());
    } else {
        q.prepare(QStringLiteral("DELETE FROM favorites WHERE path = ? COLLATE NOCASE"));
        q.addBindValue(key);
    }
    return q.exec();
}

QStringList FeelStore::favoritePaths() const
{
    QStringList out;
    if (!m_db.isOpen())
        return out;
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral("SELECT path FROM favorites ORDER BY created_at DESC"))) {
        while (q.next())
            out.append(q.value(0).toString());
    }
    return out;
}

int FeelStore::rotation(const QString &path) const
{
    const QString key = keyFor(path);
    if (!m_db.isOpen() || key.isEmpty())
        return 0;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT degrees FROM rotation WHERE path = ? COLLATE NOCASE LIMIT 1"));
    q.addBindValue(key);
    if (q.exec() && q.next()) {
        int d = q.value(0).toInt() % 360;
        if (d < 0)
            d += 360;
        return d;
    }
    return 0;
}

bool FeelStore::setRotation(const QString &path, int degrees)
{
    const QString key = keyFor(path);
    if (!m_db.isOpen() || key.isEmpty())
        return false;
    int normalized = degrees % 360;
    if (normalized < 0)
        normalized += 360;
    QSqlQuery q(m_db);
    if (normalized == 0) {
        q.prepare(QStringLiteral("DELETE FROM rotation WHERE path = ? COLLATE NOCASE"));
        q.addBindValue(key);
    } else {
        q.prepare(QStringLiteral("INSERT OR REPLACE INTO rotation(path, degrees) VALUES(?, ?)"));
        q.addBindValue(key);
        q.addBindValue(normalized);
    }
    return q.exec();
}

namespace {
QString contentRotationKey(const QString &signature)
{
    const QString sig = signature.trimmed().toLower();
    if (sig.isEmpty())
        return QString();
    return QStringLiteral("sha1:") + sig;
}
} // namespace

int FeelStore::rotationByContent(const QString &signature) const
{
    const QString key = contentRotationKey(signature);
    if (!m_db.isOpen() || key.isEmpty())
        return 0;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT degrees FROM rotation WHERE path = ? LIMIT 1"));
    q.addBindValue(key);
    if (q.exec() && q.next()) {
        int d = q.value(0).toInt() % 360;
        if (d < 0)
            d += 360;
        return d;
    }
    return 0;
}

bool FeelStore::setRotationByContent(const QString &signature, int degrees)
{
    const QString key = contentRotationKey(signature);
    if (!m_db.isOpen() || key.isEmpty())
        return false;
    int normalized = degrees % 360;
    if (normalized < 0)
        normalized += 360;
    QSqlQuery q(m_db);
    if (normalized == 0) {
        q.prepare(QStringLiteral("DELETE FROM rotation WHERE path = ?"));
        q.addBindValue(key);
    } else {
        q.prepare(QStringLiteral("INSERT OR REPLACE INTO rotation(path, degrees) VALUES(?, ?)"));
        q.addBindValue(key);
        q.addBindValue(normalized);
    }
    return q.exec();
}

QVariantList FeelStore::bookmarks(const QString &path) const
{
    QVariantList out;
    const QString key = keyFor(path);
    if (!m_db.isOpen() || key.isEmpty())
        return out;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT id, pos_ms, label, created_at FROM bookmarks "
        "WHERE path = ? COLLATE NOCASE ORDER BY pos_ms ASC"));
    q.addBindValue(key);
    if (q.exec()) {
        while (q.next()) {
            QVariantMap item;
            item.insert(QStringLiteral("id"), q.value(0).toLongLong());
            item.insert(QStringLiteral("posMs"), q.value(1).toLongLong());
            item.insert(QStringLiteral("label"), q.value(2).toString());
            item.insert(QStringLiteral("createdAt"), q.value(3).toLongLong());
            out.append(item);
        }
    }
    return out;
}

qint64 FeelStore::addBookmark(const QString &path, qint64 posMs, const QString &label)
{
    const QString key = keyFor(path);
    if (!m_db.isOpen() || key.isEmpty() || posMs < 0)
        return -1;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO bookmarks(path, pos_ms, label, created_at) VALUES(?, ?, ?, ?) "
        "ON CONFLICT(path, pos_ms) DO UPDATE SET label = excluded.label, created_at = excluded.created_at"));
    q.addBindValue(key);
    q.addBindValue(posMs);
    q.addBindValue(label.trimmed());
    q.addBindValue(now);
    if (!q.exec())
        return -1;
    QSqlQuery idQuery(m_db);
    idQuery.prepare(QStringLiteral(
        "SELECT id FROM bookmarks WHERE path = ? COLLATE NOCASE AND pos_ms = ? LIMIT 1"));
    idQuery.addBindValue(key);
    idQuery.addBindValue(posMs);
    if (idQuery.exec() && idQuery.next())
        return idQuery.value(0).toLongLong();
    return -1;
}

bool FeelStore::removeBookmark(qint64 id)
{
    if (!m_db.isOpen())
        return false;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("DELETE FROM bookmarks WHERE id = ?"));
    q.addBindValue(id);
    return q.exec();
}

QHash<QString, QPair<qint64, qint64>> FeelStore::ocrEntries() const
{
    QHash<QString, QPair<qint64, qint64>> out;
    if (!m_db.isOpen())
        return out;
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral("SELECT path, mtime, size FROM ocr_cache"))) {
        while (q.next())
            out.insert(q.value(0).toString().toLower(),
                       qMakePair(q.value(1).toLongLong(), q.value(2).toLongLong()));
    }
    return out;
}

bool FeelStore::hasOcrEntry(const QString &path, qint64 mtimeMs, qint64 size) const
{
    const QString key = keyFor(path);
    if (!m_db.isOpen() || key.isEmpty())
        return false;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT 1 FROM ocr_cache WHERE path = ? COLLATE NOCASE AND mtime = ? AND size = ? LIMIT 1"));
    q.addBindValue(key);
    q.addBindValue(mtimeMs);
    q.addBindValue(size);
    return q.exec() && q.next();
}

QString FeelStore::ocrText(const QString &path, qint64 mtimeMs, qint64 size) const
{
    const QString key = keyFor(path);
    if (!m_db.isOpen() || key.isEmpty())
        return QString();
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT text FROM ocr_cache WHERE path = ? COLLATE NOCASE AND mtime = ? AND size = ? LIMIT 1"));
    q.addBindValue(key);
    q.addBindValue(mtimeMs);
    q.addBindValue(size);
    if (q.exec() && q.next())
        return q.value(0).toString();
    return QString();
}

bool FeelStore::setOcrText(const QString &path, qint64 mtimeMs, qint64 size, const QString &text)
{
    const QString key = keyFor(path);
    if (!m_db.isOpen() || key.isEmpty())
        return false;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO ocr_cache(path, mtime, size, text, updated_at) VALUES(?, ?, ?, ?, ?)"));
    q.addBindValue(key);
    q.addBindValue(mtimeMs);
    q.addBindValue(size);
    q.addBindValue(text);
    q.addBindValue(QDateTime::currentSecsSinceEpoch());
    return q.exec();
}

bool FeelStore::clearOcrCache()
{
    if (!m_db.isOpen())
        return false;
    QSqlQuery q(m_db);
    return q.exec(QStringLiteral("DELETE FROM ocr_cache"));
}

bool FeelStore::renamePath(const QString &oldPath, const QString &newPath)
{
    const QString oldKey = keyFor(oldPath);
    const QString newKey = keyFor(newPath);
    if (!m_db.isOpen() || oldKey.isEmpty() || newKey.isEmpty() || oldKey == newKey)
        return false;
    QSqlQuery q(m_db);
    QList<QPair<QString, QString>> statements = {
        {QStringLiteral("UPDATE OR REPLACE favorites SET path = ? WHERE path = ? COLLATE NOCASE"),
         QStringLiteral("favorites")},
        {QStringLiteral("UPDATE OR REPLACE rotation SET path = ? WHERE path = ? COLLATE NOCASE"),
         QStringLiteral("rotation")},
        {QStringLiteral("UPDATE OR REPLACE ocr_cache SET path = ? WHERE path = ? COLLATE NOCASE"),
         QStringLiteral("ocr_cache")},
        {QStringLiteral("UPDATE OR REPLACE bookmarks SET path = ? WHERE path = ? COLLATE NOCASE"),
         QStringLiteral("bookmarks")},
    };
    bool ok = true;
    for (const auto &stmt : statements) {
        q.prepare(stmt.first);
        q.addBindValue(newKey);
        q.addBindValue(oldKey);
        if (!q.exec())
            ok = false;
    }
    return ok;
}

bool FeelStore::renamePathPrefix(const QString &oldDir, const QString &newDir)
{
    const QString oldKey = keyFor(oldDir);
    const QString newKey = keyFor(newDir);
    if (!m_db.isOpen() || oldKey.isEmpty() || newKey.isEmpty())
        return false;
    QString escaped = oldKey;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('%'), QStringLiteral("\\%"));
    escaped.replace(QLatin1Char('_'), QStringLiteral("\\_"));
    const QString pattern = escaped + QStringLiteral("\\%");
    QSqlQuery q(m_db);
    bool ok = true;
    for (const char *table : {"favorites", "rotation", "ocr_cache", "bookmarks"}) {
        q.prepare(QStringLiteral(
                      "UPDATE OR REPLACE %1 SET path = ? || substr(path, ?) "
                      "WHERE path LIKE ? ESCAPE '\\' COLLATE NOCASE")
                      .arg(QLatin1String(table)));
        q.addBindValue(newKey);
        q.addBindValue(oldKey.size() + 1);
        q.addBindValue(pattern);
        if (!q.exec())
            ok = false;
    }
    return ok;
}

bool FeelStore::removePath(const QString &path)
{
    const QString key = keyFor(path);
    if (!m_db.isOpen() || key.isEmpty())
        return false;
    QSqlQuery q(m_db);
    bool ok = true;
    for (const char *table : {"favorites", "rotation", "ocr_cache", "bookmarks"}) {
        q.prepare(QStringLiteral("DELETE FROM %1 WHERE path = ? COLLATE NOCASE").arg(QLatin1String(table)));
        q.addBindValue(key);
        if (!q.exec())
            ok = false;
    }
    return ok;
}

bool FeelStore::hasTable(const QString &connection, const QString &table) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT 1 FROM %1.sqlite_master WHERE type='table' AND name=? LIMIT 1")
                  .arg(connection));
    q.addBindValue(table);
    return q.exec() && q.next();
}

bool FeelStore::importLegacyIfNeeded(const QString &legacyPath, const QString &markerPath)
{
    if (!m_db.isOpen())
        return false;
    if (!markerPath.isEmpty() && QFileInfo::exists(markerPath))
        return false;
    if (legacyPath.isEmpty() || !QFileInfo::exists(legacyPath))
        return false;

    // Work on a private copy so the standalone Feel database is never modified.
    QTemporaryDir temp;
    if (!temp.isValid())
        return false;
    const QString copyPath = QDir(temp.path()).filePath(QStringLiteral("legacy.db"));
    if (!QFile::copy(legacyPath, copyPath))
        return false;
    for (const char *suffix : {"-wal", "-shm"}) {
        const QString src = legacyPath + QLatin1String(suffix);
        if (QFileInfo::exists(src))
            QFile::copy(src, copyPath + QLatin1String(suffix));
    }

    const QString attachName = QStringLiteral("feel_legacy");
    {
        QSqlQuery q(m_db);
        if (!q.exec(QStringLiteral("ATTACH DATABASE '%1' AS %2")
                        .arg(copyPath, attachName))) {
            return false;
        }
    }
    struct TableCopy {
        const char *table;
        const char *columns;
    };
    const TableCopy tables[] = {
        {"favorites", "path, created_at"},
        {"rotation", "path, degrees"},
        {"ocr_cache", "path, mtime, size, text, updated_at"},
        {"bookmarks", "id, path, pos_ms, label, created_at"},
    };
    bool ok = true;
    for (const TableCopy &t : tables) {
        const QString name = QLatin1String(t.table);
        if (!hasTable(attachName, name))
            continue;
        QSqlQuery q(m_db);
        const QString sql = QStringLiteral("INSERT OR IGNORE INTO main.%1(%2) SELECT %2 FROM %3.%1")
                                .arg(name, QLatin1String(t.columns), attachName);
        if (!q.exec(sql))
            ok = false;
    }
    {
        QSqlQuery q(m_db);
        q.exec(QStringLiteral("DETACH DATABASE %1").arg(attachName));
    }
    if (ok && !markerPath.isEmpty()) {
        QFile marker(markerPath);
        if (marker.open(QIODevice::WriteOnly)) {
            marker.write("imported\n");
            marker.close();
        }
    }
    return ok;
}
