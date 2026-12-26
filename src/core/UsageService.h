#pragma once

#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QSqlDatabase>
#include <QString>
#include <QVariantList>

class IconStore;
class QTimer;
class Settings;

/// 前台应用信息 (凤辣子统计口径: exe 完整路径为身份, 名称小写).
struct UsageForegroundInfo {
    quintptr hwnd = 0;
    quint32 pid = 0;
    QString exePath;
    QString name; // 小写 exe 文件名

    bool isValid() const { return hwnd != 0 && pid != 0 && !exePath.isEmpty(); }
};

/// 纯逻辑累计器: 连续同应用成段, 精确起止时刻; 按凤辣子 session.py 语义移植.
/// 与 Qt/数据库解耦, 供单元测试直接驱动.
class UsageTracker
{
public:
    struct Record {
        QString date;     // 段开始日期 yyyy-MM-dd
        QString start;    // HH:mm:ss
        QString end;      // HH:mm:ss ('00:00:00' = 次日零点)
        QString appPath;
        QString appName;
        int seconds = 0;
    };

    UsageTracker();

    bool isPaused() const { return m_paused; }
    QString currentPath() const { return m_currentPath; }
    QString currentApp() const { return m_currentPath.isEmpty() ? QString() : m_currentName; }

    void pause();
    void resume();
    void tick(const QDateTime &now, const UsageForegroundInfo *fg);
    QList<Record> flush(const QDateTime &now);
    int pendingSeconds(const QString &date) const;

private:
    static constexpr int kMaxTickDeltaSeconds = 60;

    QString m_currentPath;
    QString m_currentName;
    QDateTime m_segStart;
    int m_segSeconds = 0;
    QDateTime m_last;
    bool m_hasLast = false;
    QList<Record> m_closed;
    QHash<QString, int> m_persisted;
    qint64 m_carryUs = 0;
    bool m_paused = false;

    void startSegment(const QDateTime &now, const UsageForegroundInfo *fg, int initialSeconds = 0);
    void closeSegment(const QDateTime &end);
    Record openRecord() const;
    qint64 elapsedUs(const QDateTime &now) const;
    int delta(const QDateTime &now);
    static QString keyFor(const Record &record);
};

/// SQLite 持久化 (与凤辣子 v3 schema 兼容).
class UsageStore
{
public:
    UsageStore();
    ~UsageStore();
    UsageStore(const UsageStore &) = delete;
    UsageStore &operator=(const UsageStore &) = delete;

    bool open(const QString &dbPath, QString *error = nullptr);
    void close();
    bool isOpen() const { return m_db.isOpen(); }
    QString dbPath() const { return m_dbPath; }

    bool addRecords(const QList<UsageTracker::Record> &records);
    int todayTotal(const QString &date) const;
    QVariantList appSegments(const QString &date) const;
    QVariantList dailyBreakdown(const QString &date) const;
    QVariantList lastNDays(int n, const QDate &endDate) const;
    int segmentCount() const;
    int importSegmentsFrom(const QString &legacyDbPath);
    QString lastError() const { return m_error; }

private:
    QString m_connectionName;
    QString m_dbPath;
    QSqlDatabase m_db;
    mutable QString m_error;

    static int parseMinutes(const QString &hhmmss);
    static QString displayName(const QString &appPath, const QString &appName);
};

/// 凤辣子原生服务: 1s 前台采样 + SQLite + 首次旧库导入 + QML 数据模型.
class UsageService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled NOTIFY enabledChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(int todayTotalSeconds READ todayTotalSeconds NOTIFY todayChanged)
    Q_PROPERTY(QString todayText READ todayText NOTIFY todayChanged)
    Q_PROPERTY(QString currentApp READ currentApp NOTIFY currentChanged)
    Q_PROPERTY(QString currentAppPath READ currentAppPath NOTIFY currentChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(QVariantList todayApps READ todayApps NOTIFY listsChanged)
    Q_PROPERTY(QVariantList todayBreakdown READ todayBreakdown NOTIFY listsChanged)
    Q_PROPERTY(QVariantList sevenDays READ sevenDays NOTIFY listsChanged)

public:
    explicit UsageService(Settings *settings, IconStore *icons, QObject *parent = nullptr);
    ~UsageService() override;

    bool enabled() const;
    /// User-facing pause flag (UsagePage toggle). Standby / idle-lock pauses
    /// are tracked separately so exiting standby never resumes a manual pause.
    bool paused() const { return m_userPaused; }
    bool idlePaused() const { return m_idlePaused; }
    int todayTotalSeconds() const { return m_todayTotal; }
    QString todayText() const;
    QString currentApp() const;
    QString currentAppPath() const;
    QString statusText() const;
    QVariantList todayApps() const { return m_todayApps; }
    QVariantList todayBreakdown() const { return m_todayBreakdown; }
    QVariantList sevenDays() const { return m_sevenDays; }

    void start();
    void shutdown();

    Q_INVOKABLE void setEnabled(bool value);
    Q_INVOKABLE void setPaused(bool value);
    Q_INVOKABLE void refresh();
    /// Pauses/resumes accounting while the standby curtain or idle lock screen
    /// is up so idle time is not counted as foreground usage.
    void setIdlePaused(bool idle);

    static bool probeToFile(const QString &file);
    static QString formatDuration(int seconds);

signals:
    void enabledChanged();
    void pausedChanged();
    void todayChanged();
    void currentChanged();
    void statusChanged();
    void listsChanged();

private slots:
    void onTick();

private:
    void ensureStore();
    void flushNow(const QDateTime &now);
    void applyPauseState();
    void updateTodayTotal(const QDateTime &now);
    void emitCurrentIfChanged();
    void decorateIcons(QVariantList &rows);
    static QString findLegacyUsageDb();
    static QVariantList buildSevenDays(const UsageStore &store, const QDate &endDate);

    Settings *m_settings = nullptr;
    IconStore *m_icons = nullptr;
    UsageStore m_store;
    UsageTracker m_tracker;
    QTimer *m_tick = nullptr;
    bool m_started = false;
    int m_tickCount = 0;
    QString m_lastForegroundPath;
    QString m_todayDate;
    int m_todayBase = 0;
    int m_todayTotal = 0;
    QString m_lastCurrentApp;
    QString m_lastCurrentPath;
    QString m_lastStatus;
    bool m_userPaused = false;
    bool m_idlePaused = false;
    QVariantList m_todayApps;
    QVariantList m_todayBreakdown;
    QVariantList m_sevenDays;
    QSet<QString> m_iconRequested;
    QHash<QString, QString> m_iconKeys;
};
