#include "core/UsageService.h"

#include "core/IconProvider.h"
#include "core/Settings.h"
#include "core/Win32Util.h"

#include <psapi.h>

#include <algorithm>
#include <iterator>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimer>
#include <QVariantMap>

namespace {

const QStringList &excludedProcessNames()
{
    static const QStringList names = {
        QStringLiteral("logonui.exe"),
        QStringLiteral("dwm.exe"),
        QStringLiteral("searchhost.exe"),
        QStringLiteral("shellexperiencehost.exe"),
        QStringLiteral("startmenuexperiencehost.exe"),
        QStringLiteral("applicationframehost.exe"),
        QStringLiteral("textinputhost.exe"),
        QStringLiteral("shellhost.exe"),
    };
    return names;
}

const QStringList &excludedWindowClasses()
{
    static const QStringList classes = {
        QStringLiteral("Progman"),
        QStringLiteral("Shell_TrayWnd"),
        QStringLiteral("Shell_SecondaryTrayWnd"),
        QStringLiteral("WorkerW"),
    };
    return classes;
}

QString devicePathToDrive(const QString &devicePath)
{
    wchar_t drives[512];
    const DWORD len = GetLogicalDriveStringsW(static_cast<DWORD>(std::size(drives)), drives);
    if (len == 0)
        return devicePath;
    for (const QString &drive : QString::fromWCharArray(drives, static_cast<int>(len))
                                   .split(QChar('\0'), Qt::SkipEmptyParts)) {
        wchar_t target[512];
        if (!QueryDosDeviceW(reinterpret_cast<LPCWSTR>(drive.utf16()), target,
                             static_cast<DWORD>(std::size(target))))
            continue;
        const QString prefix = QString::fromWCharArray(target);
        if (!prefix.isEmpty() && devicePath.startsWith(prefix, Qt::CaseInsensitive))
            return drive + devicePath.mid(prefix.size());
    }
    return devicePath;
}

QString foregroundProcessPath(DWORD pid)
{
    // Sampling runs once a second; cache the pid -> path mapping so the same
    // foreground process does not pay an OpenProcess + query every tick.
    static QHash<DWORD, QString> cache;
    const auto it = cache.constFind(pid);
    if (it != cache.constEnd())
        return it.value();
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h)
        return {};
    QString path;
    wchar_t buf[32768];
    DWORD size = static_cast<DWORD>(std::size(buf));
    if (QueryFullProcessImageNameW(h, 0, buf, &size))
        path = QString::fromWCharArray(buf, static_cast<int>(size));
    else {
        DWORD n = GetProcessImageFileNameW(h, buf, static_cast<DWORD>(std::size(buf)));
        if (n > 0)
            path = devicePathToDrive(QString::fromWCharArray(buf, static_cast<int>(n)));
    }
    CloseHandle(h);
    if (!path.isEmpty()) {
        if (cache.size() > 128)
            cache.clear();
        cache.insert(pid, path);
    }
    return path;
}

UsageForegroundInfo sampleForeground()
{
    UsageForegroundInfo info;
    const HWND hwnd = GetForegroundWindow();
    if (!hwnd)
        return info;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid || pid == GetCurrentProcessId())
        return info;
    if (excludedWindowClasses().contains(winutil::windowClass(hwnd)))
        return info;
    const QString path = foregroundProcessPath(pid);
    if (path.isEmpty())
        return info;
    const QString name = QFileInfo(path).fileName().toLower();
    if (excludedProcessNames().contains(name))
        return info;
    info.hwnd = reinterpret_cast<quintptr>(hwnd);
    info.pid = pid;
    info.exePath = path;
    info.name = name;
    return info;
}

} // namespace

// ---------------- UsageTracker ----------------

UsageTracker::UsageTracker() = default;

QString UsageTracker::keyFor(const Record &record)
{
    return record.date + QLatin1Char('|') + record.start + QLatin1Char('|') + record.appPath;
}

void UsageTracker::pause()
{
    if (m_paused)
        return;
    m_paused = true;
    const QDateTime end = m_hasLast ? m_last : m_segStart;
    closeSegment(end);
}

void UsageTracker::resume()
{
    m_paused = false;
}

void UsageTracker::tick(const QDateTime &now, const UsageForegroundInfo *fg)
{
    const int d = delta(now);
    m_last = now;
    m_hasLast = true;

    if (m_currentPath.isEmpty()) {
        startSegment(now, fg);
        return;
    }

    if (now.date() != m_segStart.date()) {
        // 跨午夜: 旧段结算到 00:00:00, 新段从零点起并计入跨边界秒数.
        QDateTime boundary = now;
        boundary.setTime(QTime(0, 0));
        closeSegment(boundary);
        startSegment(boundary, fg, d);
        return;
    }

    if (d > 0)
        m_segSeconds += d;

    if (m_paused || !fg || fg->exePath != m_currentPath || fg->name != m_currentName) {
        closeSegment(now);
        startSegment(now, fg);
    }
}

QList<UsageTracker::Record> UsageTracker::flush(const QDateTime &now)
{
    if (!m_currentPath.isEmpty() && m_hasLast) {
        const int d = delta(now);
        if (d > 0)
            m_segSeconds += d;
        m_last = now;
    }
    QList<Record> records = m_closed;
    m_closed.clear();
    if (!m_currentPath.isEmpty() && m_segSeconds > 0) {
        const Record rec = openRecord();
        records.append(rec);
        m_persisted.insert(keyFor(rec), rec.seconds);
    } else {
        for (const Record &rec : records)
            m_persisted.remove(keyFor(rec));
    }
    return records;
}

int UsageTracker::pendingSeconds(const QString &date) const
{
    int total = 0;
    for (const Record &rec : m_closed) {
        if (rec.date == date)
            total += rec.seconds - m_persisted.value(keyFor(rec));
    }
    if (!m_currentPath.isEmpty() && m_segStart.date().toString(QStringLiteral("yyyy-MM-dd")) == date) {
        Record open;
        open.date = date;
        open.start = m_segStart.toString(QStringLiteral("HH:mm:ss"));
        open.appPath = m_currentPath;
        total += m_segSeconds - m_persisted.value(keyFor(open));
    }
    return total;
}

void UsageTracker::startSegment(const QDateTime &now, const UsageForegroundInfo *fg,
                                int initialSeconds)
{
    if (m_paused || !fg || !fg->isValid())
        return;
    m_currentPath = fg->exePath;
    m_currentName = fg->name;
    m_segStart = now;
    m_segSeconds = initialSeconds;
}

void UsageTracker::closeSegment(const QDateTime &end)
{
    if (!m_currentPath.isEmpty() && m_segStart.isValid() && m_segSeconds > 0) {
        Record rec;
        rec.date = m_segStart.date().toString(QStringLiteral("yyyy-MM-dd"));
        rec.start = m_segStart.toString(QStringLiteral("HH:mm:ss"));
        rec.end = end.toString(QStringLiteral("HH:mm:ss"));
        rec.appPath = m_currentPath;
        rec.appName = m_currentName;
        rec.seconds = m_segSeconds;
        m_closed.append(rec);
    }
    m_currentPath.clear();
    m_currentName.clear();
    m_segStart = QDateTime();
    m_segSeconds = 0;
    m_carryUs = 0;
}

UsageTracker::Record UsageTracker::openRecord() const
{
    Record rec;
    rec.date = m_segStart.date().toString(QStringLiteral("yyyy-MM-dd"));
    rec.start = m_segStart.toString(QStringLiteral("HH:mm:ss"));
    const QDateTime end = m_hasLast ? m_last : m_segStart;
    rec.end = end.toString(QStringLiteral("HH:mm:ss"));
    rec.appPath = m_currentPath;
    rec.appName = m_currentName;
    rec.seconds = m_segSeconds;
    return rec;
}

qint64 UsageTracker::elapsedUs(const QDateTime &now) const
{
    if (!m_hasLast)
        return 0;
    const qint64 ms = m_last.msecsTo(now);
    return qBound<qint64>(0, ms * 1000, qint64(kMaxTickDeltaSeconds) * 1000000);
}

int UsageTracker::delta(const QDateTime &now)
{
    if (m_currentPath.isEmpty() || m_paused)
        return 0;
    m_carryUs += elapsedUs(now);
    const qint64 whole = m_carryUs / 1000000;
    m_carryUs %= 1000000;
    return static_cast<int>(whole);
}

// ---------------- UsageStore ----------------

UsageStore::UsageStore()
    : m_connectionName(QStringLiteral("tender-usage-%1")
                           .arg(reinterpret_cast<quintptr>(this), 0, 16))
{
}

UsageStore::~UsageStore()
{
    close();
}

int UsageStore::parseMinutes(const QString &hhmmss)
{
    const QStringList parts = hhmmss.split(QLatin1Char(':'));
    if (parts.size() < 2)
        return 0;
    return parts.at(0).toInt() * 60 + parts.at(1).toInt();
}

QString UsageStore::displayName(const QString &appPath, const QString &appName)
{
    const QString base = QFileInfo(appPath).fileName();
    return base.isEmpty() ? appName : base;
}

bool UsageStore::open(const QString &dbPath, QString *error)
{
    close();
    m_dbPath = dbPath;
    const QFileInfo fi(dbPath);
    if (!fi.absolutePath().isEmpty())
        QDir().mkpath(fi.absolutePath());
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_db.setDatabaseName(dbPath);
    if (!m_db.open()) {
        m_error = m_db.lastError().text();
        if (error)
            *error = m_error;
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
        return false;
    }
    bool ok = false;
    QString queryError;
    {
        QSqlQuery q(m_db);
        q.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
        q.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
        q.exec(QStringLiteral("PRAGMA busy_timeout=3000"));
        ok = q.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS segments ("
            "date TEXT NOT NULL, "
            "start TEXT NOT NULL, "
            "end TEXT NOT NULL, "
            "app_path TEXT NOT NULL, "
            "app_name TEXT NOT NULL, "
            "seconds INTEGER NOT NULL, "
            "PRIMARY KEY (date, start, app_path))"));
        if (!ok)
            queryError = q.lastError().text();
    }
    if (!ok) {
        m_error = queryError;
        if (error)
            *error = m_error;
        close();
        return false;
    }
    return true;
}

void UsageStore::close()
{
    if (m_db.isValid()) {
        if (m_db.isOpen())
            m_db.close();
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
    }
}

bool UsageStore::addRecords(const QList<UsageTracker::Record> &records)
{
    if (!m_db.isOpen())
        return false;
    if (records.isEmpty())
        return true;
    if (!m_db.transaction()) {
        m_error = m_db.lastError().text();
        return false;
    }
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO segments(date, start, end, app_path, app_name, seconds) "
        "VALUES(?,?,?,?,?,?) "
        "ON CONFLICT(date, start, app_path) DO UPDATE SET "
        "end=excluded.end, seconds=excluded.seconds, app_name=excluded.app_name"));
    bool ok = true;
    for (const UsageTracker::Record &r : records) {
        if (r.seconds <= 0)
            continue;
        q.bindValue(0, r.date);
        q.bindValue(1, r.start);
        q.bindValue(2, r.end);
        q.bindValue(3, r.appPath);
        q.bindValue(4, r.appName);
        q.bindValue(5, r.seconds);
        if (!q.exec()) {
            m_error = q.lastError().text();
            ok = false;
            break;
        }
    }
    if (!ok) {
        m_db.rollback();
        return false;
    }
    if (!m_db.commit()) {
        m_error = m_db.lastError().text();
        return false;
    }
    return true;
}

int UsageStore::todayTotal(const QString &date) const
{
    if (!m_db.isOpen())
        return 0;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT COALESCE(SUM(seconds), 0) FROM segments WHERE date = ?"));
    q.bindValue(0, date);
    if (q.exec() && q.next())
        return q.value(0).toInt();
    return 0;
}

QVariantList UsageStore::appSegments(const QString &date) const
{
    QVariantList out;
    if (!m_db.isOpen())
        return out;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT app_path, app_name, start, end, seconds FROM segments "
        "WHERE date = ? ORDER BY start"));
    q.bindValue(0, date);
    if (!q.exec())
        return out;

    QList<QVariantMap> apps;
    QHash<QString, int> index;
    while (q.next()) {
        const QString path = q.value(0).toString();
        const QString name = q.value(1).toString();
        const QString start = q.value(2).toString();
        const QString end = q.value(3).toString();
        const int seconds = q.value(4).toInt();
        int at = index.value(path, -1);
        if (at < 0) {
            at = apps.size();
            index.insert(path, at);
            QVariantMap app;
            app.insert(QStringLiteral("app_path"), path);
            app.insert(QStringLiteral("app_name"), name);
            app.insert(QStringLiteral("display_name"), displayName(path, name));
            app.insert(QStringLiteral("seconds"), 0);
            app.insert(QStringLiteral("segments"), QVariantList());
            apps.append(app);
        }
        QVariantMap app = apps.at(at);
        QVariantList segs = app.value(QStringLiteral("segments")).toList();
        QVariantMap seg;
        seg.insert(QStringLiteral("start_min"), parseMinutes(start));
        seg.insert(QStringLiteral("end_min"),
                   end == QStringLiteral("00:00:00") ? 1440 : parseMinutes(end));
        seg.insert(QStringLiteral("seconds"), seconds);
        seg.insert(QStringLiteral("start"), start);
        seg.insert(QStringLiteral("end"), end);
        segs.append(seg);
        app.insert(QStringLiteral("segments"), segs);
        app.insert(QStringLiteral("seconds"), app.value(QStringLiteral("seconds")).toInt() + seconds);
        apps[at] = app;
    }
    std::stable_sort(apps.begin(), apps.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a.value(QStringLiteral("seconds")).toInt()
            > b.value(QStringLiteral("seconds")).toInt();
    });
    for (const QVariantMap &app : apps)
        out.append(app);
    return out;
}

QVariantList UsageStore::dailyBreakdown(const QString &date) const
{
    QVariantList out;
    if (!m_db.isOpen())
        return out;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT app_path, MAX(app_name), SUM(seconds) FROM segments "
        "WHERE date = ? GROUP BY app_path ORDER BY SUM(seconds) DESC"));
    q.bindValue(0, date);
    if (!q.exec())
        return out;
    while (q.next()) {
        const QString path = q.value(0).toString();
        const QString name = q.value(1).toString();
        QVariantMap row;
        row.insert(QStringLiteral("app_path"), path);
        row.insert(QStringLiteral("app_name"), name);
        row.insert(QStringLiteral("display_name"), displayName(path, name));
        row.insert(QStringLiteral("seconds"), q.value(2).toInt());
        out.append(row);
    }
    return out;
}

QVariantList UsageStore::lastNDays(int n, const QDate &endDate) const
{
    QVariantList out;
    if (n <= 0)
        return out;
    const QDate start = endDate.addDays(-(n - 1));
    for (int i = 0; i < n; ++i) {
        const QDate day = start.addDays(i);
        const QString date = day.toString(QStringLiteral("yyyy-MM-dd"));
        QVariantMap row;
        row.insert(QStringLiteral("date"), date);
        row.insert(QStringLiteral("seconds"), todayTotal(date));
        out.append(row);
    }
    return out;
}

int UsageStore::segmentCount() const
{
    if (!m_db.isOpen())
        return 0;
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM segments")) && q.next())
        return q.value(0).toInt();
    return 0;
}

int UsageStore::importSegmentsFrom(const QString &legacyDbPath)
{
    if (!m_db.isOpen() || legacyDbPath.isEmpty() || !QFileInfo::exists(legacyDbPath))
        return 0;
    const QString legacyConn = m_connectionName + QStringLiteral("-legacy");
    int imported = 0;
    bool opened = false;
    {
        QSqlDatabase legacy = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), legacyConn);
        legacy.setDatabaseName(legacyDbPath);
        legacy.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        opened = legacy.open();
        if (opened) {
            bool hasTable = false;
            {
                QSqlQuery hasSegments(legacy);
                hasTable = hasSegments.exec(QStringLiteral(
                    "SELECT name FROM sqlite_master WHERE type='table' AND name='segments'"))
                    && hasSegments.next();
            }
            if (hasTable) {
                QList<UsageTracker::Record> records;
                {
                    QSqlQuery read(legacy);
                    if (read.exec(QStringLiteral(
                            "SELECT date, start, end, app_path, app_name, seconds FROM segments"))) {
                        while (read.next()) {
                            UsageTracker::Record r;
                            r.date = read.value(0).toString();
                            r.start = read.value(1).toString();
                            r.end = read.value(2).toString();
                            r.appPath = read.value(3).toString();
                            r.appName = read.value(4).toString();
                            r.seconds = read.value(5).toInt();
                            if (r.seconds > 0 && !r.date.isEmpty() && !r.start.isEmpty()
                                && !r.appPath.isEmpty())
                                records.append(r);
                        }
                    }
                }
                if (addRecords(records))
                    imported = records.size();
            }
            legacy.close();
        }
    }
    QSqlDatabase::removeDatabase(legacyConn);
    return imported;
}

// ---------------- UsageService ----------------

QString UsageService::formatDuration(int seconds)
{
    seconds = qMax(0, seconds);
    const int hours = seconds / 3600;
    const int rem = seconds % 3600;
    const int minutes = rem / 60;
    const int secs = rem % 60;
    if (hours > 0)
        return QStringLiteral("%1 小时 %2 分").arg(hours).arg(minutes);
    if (minutes > 0)
        return QStringLiteral("%1 分 %2 秒").arg(minutes).arg(secs);
    return QStringLiteral("%1 秒").arg(secs);
}

UsageService::UsageService(Settings *settings, IconStore *icons, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_icons(icons)
{
    m_tick = new QTimer(this);
    m_tick->setInterval(1000);
    connect(m_tick, &QTimer::timeout, this, &UsageService::onTick);
}

UsageService::~UsageService()
{
    shutdown();
}

bool UsageService::enabled() const
{
    return m_settings ? m_settings->usageEnabled() : true;
}

QString UsageService::todayText() const
{
    return formatDuration(m_todayTotal);
}

QString UsageService::currentApp() const
{
    if (!enabled())
        return {};
    const QString path = m_tracker.currentPath();
    if (path.isEmpty())
        return {};
    const QString base = QFileInfo(path).fileName();
    return base.isEmpty() ? m_tracker.currentApp() : base;
}

QString UsageService::currentAppPath() const
{
    return enabled() ? m_tracker.currentPath() : QString();
}

QString UsageService::statusText() const
{
    if (!enabled())
        return QStringLiteral("已关闭");
    if (m_userPaused)
        return QStringLiteral("已暂停");
    if (m_idlePaused)
        return QStringLiteral("休眠暂停");
    return QStringLiteral("正在统计");
}

QString UsageService::findLegacyUsageDb()
{
    const QString local = qEnvironmentVariable("LOCALAPPDATA");
    if (local.isEmpty())
        return {};
    const QStringList candidates = {
        QStringLiteral("UsageTrackerV4/usage.db"),
        QStringLiteral("UsageTrackerV5/usage.db"),
        QStringLiteral("UsageTracker/usage.db"),
    };
    QString best;
    QDateTime bestTime;
    for (const QString &rel : candidates) {
        const QString path = QDir(local).filePath(rel);
        const QFileInfo fi(path);
        if (!fi.exists() || !fi.isFile())
            continue;
        if (best.isEmpty() || fi.lastModified() > bestTime) {
            best = path;
            bestTime = fi.lastModified();
        }
    }
    return best;
}

void UsageService::ensureStore()
{
    if (m_store.isOpen())
        return;
    const QString dbPath = QDir(Settings::configDir()).filePath(QStringLiteral("usage.db"));
    QString error;
    if (!m_store.open(dbPath, &error)) {
        qWarning("Tender usage: failed to open %s: %s", qPrintable(dbPath), qPrintable(error));
        return;
    }
    if (m_store.segmentCount() == 0) {
        const QString legacy = findLegacyUsageDb();
        if (!legacy.isEmpty()) {
            const int imported = m_store.importSegmentsFrom(legacy);
            if (imported > 0)
                qInfo("Tender usage: imported %d segments from %s", imported,
                      qPrintable(legacy));
        }
    }
}

void UsageService::start()
{
    if (m_started || !enabled())
        return;
    ensureStore();
    m_started = true;
    m_tickCount = 0;
    m_lastForegroundPath.clear();
    m_tick->start();
    refresh();
}

void UsageService::shutdown()
{
    if (m_started) {
        flushNow(QDateTime::currentDateTime());
        m_tick->stop();
        m_started = false;
    }
    m_store.close();
}

void UsageService::setEnabled(bool value)
{
    if (!m_settings)
        return;
    const bool old = enabled();
    if (old == value)
        return;
    m_settings->setUsageEnabled(value);
    if (value) {
        if (!m_started) {
            ensureStore();
            m_started = true;
            m_tickCount = 0;
            m_lastForegroundPath.clear();
            m_tick->start();
            refresh();
        }
    } else {
        if (m_started) {
            flushNow(QDateTime::currentDateTime());
            m_tick->stop();
            m_started = false;
        }
        m_todayTotal = 0;
        m_todayApps.clear();
        m_todayBreakdown.clear();
        m_sevenDays.clear();
        m_lastForegroundPath.clear();
        emit todayChanged();
        emit listsChanged();
    }
    emit enabledChanged();
    emitCurrentIfChanged();
}

void UsageService::setPaused(bool value)
{
    if (m_userPaused == value)
        return;
    m_userPaused = value;
    applyPauseState();
}

void UsageService::setIdlePaused(bool idle)
{
    if (m_idlePaused == idle)
        return;
    m_idlePaused = idle;
    applyPauseState();
}

void UsageService::applyPauseState()
{
    const bool shouldPause = m_userPaused || m_idlePaused;
    if (m_tracker.isPaused() == shouldPause)
        return;
    if (shouldPause)
        m_tracker.pause();
    else
        m_tracker.resume();
    updateTodayTotal(QDateTime::currentDateTime());
    emit pausedChanged();
    emitCurrentIfChanged();
}

void UsageService::flushNow(const QDateTime &now)
{
    if (!m_store.isOpen())
        return;
    const QList<UsageTracker::Record> records = m_tracker.flush(now);
    if (!records.isEmpty())
        m_store.addRecords(records);
    if (!m_todayDate.isEmpty())
        m_todayBase = m_store.todayTotal(m_todayDate);
}

QVariantList UsageService::buildSevenDays(const UsageStore &store, const QDate &endDate)
{
    QVariantList out;
    const QDate start = endDate.addDays(-6);
    for (int i = 0; i < 7; ++i) {
        const QDate day = start.addDays(i);
        const QString date = day.toString(QStringLiteral("yyyy-MM-dd"));
        QVariantMap row;
        row.insert(QStringLiteral("date"), date);
        row.insert(QStringLiteral("seconds"), store.todayTotal(date));
        row.insert(QStringLiteral("top"), store.dailyBreakdown(date).mid(0, 3));
        out.append(row);
    }
    return out;
}

void UsageService::decorateIcons(QVariantList &rows)
{
    if (!m_icons)
        return;
    for (int i = 0; i < rows.size(); ++i) {
        QVariantMap m = rows.at(i).toMap();
        const QString path = m.value(QStringLiteral("app_path")).toString();
        QString key;
        if (!path.isEmpty()) {
            if (m_iconKeys.contains(path)) {
                key = m_iconKeys.value(path);
            } else if (!m_iconRequested.contains(path)) {
                m_iconRequested.insert(path);
                const QImage img = winutil::exeIcon(path, 256);
                if (!img.isNull()) {
                    key = QStringLiteral("usage2-") + QString::number(qHash(path), 16);
                    m_icons->setImage(key, img);
                    m_iconKeys.insert(path, key);
                }
            }
        }
        if (!key.isEmpty())
            m.insert(QStringLiteral("icon_key"), key);
        rows[i] = m;
    }
}

void UsageService::refresh()
{
    if (!m_store.isOpen())
        return;
    const QDate today = QDate::currentDate();
    m_todayDate = today.toString(QStringLiteral("yyyy-MM-dd"));
    m_todayBase = m_store.todayTotal(m_todayDate);
    const int total = m_todayBase + m_tracker.pendingSeconds(m_todayDate);
    if (total != m_todayTotal) {
        m_todayTotal = total;
        emit todayChanged();
    }

    QVariantList apps = m_store.appSegments(m_todayDate);
    decorateIcons(apps);
    m_todayApps = apps;

    QVariantList breakdown = m_store.dailyBreakdown(m_todayDate);
    decorateIcons(breakdown);
    m_todayBreakdown = breakdown;

    QVariantList week = buildSevenDays(m_store, today);
    for (int i = 0; i < week.size(); ++i) {
        QVariantMap day = week.at(i).toMap();
        QVariantList top = day.value(QStringLiteral("top")).toList();
        decorateIcons(top);
        day.insert(QStringLiteral("top"), top);
        week[i] = day;
    }
    m_sevenDays = week;
    emit listsChanged();
    emitCurrentIfChanged();
}

void UsageService::updateTodayTotal(const QDateTime &now)
{
    const QString todayStr = now.date().toString(QStringLiteral("yyyy-MM-dd"));
    if (todayStr != m_todayDate) {
        m_todayDate = todayStr;
        m_todayBase = m_store.isOpen() ? m_store.todayTotal(todayStr) : 0;
    }
    const int total = m_todayBase + m_tracker.pendingSeconds(todayStr);
    if (total != m_todayTotal) {
        m_todayTotal = total;
        emit todayChanged();
    }
    emitCurrentIfChanged();
}

void UsageService::emitCurrentIfChanged()
{
    const QString cur = currentApp();
    const QString curPath = currentAppPath();
    if (cur != m_lastCurrentApp || curPath != m_lastCurrentPath) {
        m_lastCurrentApp = cur;
        m_lastCurrentPath = curPath;
        emit currentChanged();
    }
    const QString st = statusText();
    if (st != m_lastStatus) {
        m_lastStatus = st;
        emit statusChanged();
    }
}

void UsageService::onTick()
{
    if (!m_started)
        return;
    const QDateTime now = QDateTime::currentDateTime();
    const QString todayStr = now.date().toString(QStringLiteral("yyyy-MM-dd"));
    if (todayStr != m_todayDate) {
        m_todayDate = todayStr;
        m_todayBase = m_store.isOpen() ? m_store.todayTotal(todayStr) : 0;
    }

    UsageForegroundInfo fg = sampleForeground();
    const UsageForegroundInfo *fgPtr = fg.isValid() ? &fg : nullptr;
    const QString path = fg.isValid() ? fg.exePath : QString();
    if (!path.isEmpty() && !m_lastForegroundPath.isEmpty() && path != m_lastForegroundPath)
        flushNow(now);
    m_lastForegroundPath = path;
    m_tracker.tick(now, fgPtr);

    ++m_tickCount;
    if (m_tickCount % 10 == 0)
        flushNow(now);
    // Only the cheap running-total/current-app signals update every tick. The
    // full list rebuild (SQLite queries + seven-day breakdown + icon cache) is
    // done on demand when the UsagePage opens or its 10 s refresh timer fires.
    updateTodayTotal(now);
}

bool UsageService::probeToFile(const QString &file)
{
    const QString dbPath = QDir(Settings::configDir()).filePath(QStringLiteral("usage.db"));
    UsageStore store;
    QString error;
    if (!store.open(dbPath, &error))
        return false;
    int imported = 0;
    if (store.segmentCount() == 0) {
        const QString legacy = findLegacyUsageDb();
        if (!legacy.isEmpty())
            imported = store.importSegmentsFrom(legacy);
    }
    const QDate today = QDate::currentDate();
    const QString todayStr = today.toString(QStringLiteral("yyyy-MM-dd"));
    QJsonObject root;
    root.insert(QStringLiteral("dbPath"), dbPath);
    root.insert(QStringLiteral("today"), todayStr);
    root.insert(QStringLiteral("todayTotalSeconds"), store.todayTotal(todayStr));
    root.insert(QStringLiteral("todayApps"),
                QJsonArray::fromVariantList(store.appSegments(todayStr)));
    root.insert(QStringLiteral("todayBreakdown"),
                QJsonArray::fromVariantList(store.dailyBreakdown(todayStr)));
    root.insert(QStringLiteral("sevenDays"),
                QJsonArray::fromVariantList(buildSevenDays(store, today)));
    root.insert(QStringLiteral("segmentCount"), store.segmentCount());
    root.insert(QStringLiteral("legacyImported"), imported);

    QFile out(file);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}
