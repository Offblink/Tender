#pragma once

#include <QDateTime>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVector>

/// Reminder ("提醒") store + scheduler. Each routine is either a timed one
/// with a single HH:mm time and a recurrence preset (once / daily / weekdays /
/// weekends / custom weekdays), or a casual memo ("memo"/随手) with no time
/// that never fires notifications. Includes completion semantics and Get It
/// style snooze. Persists to %APPDATA%/Tender/routines.json (or the
/// TENDER_CONFIG_DIR override).
class RoutineService : public QObject
{
    Q_OBJECT

public:
    struct Routine {
        QString id;
        QString title;
        QString time;   // HH:mm
        QString repeat; // once / daily / weekdays / weekends / custom
        QString date;   // yyyy-MM-dd, only for once
        QVector<int> days; // 1 = Monday .. 7 = Sunday, only for custom
        bool completed = false;     // once routines
        QString completedAt;
        QString lastDoneDate;       // recurring: yyyy-MM-dd of last completed occurrence
        QString lastTriggeredAt;    // ISO datetime of last fired occurrence/snooze
        QString snoozedUntil;       // ISO datetime, Get It style snooze
        bool skipNext = false;      // "下次别叫我": skip only the next occurrence
    };

    explicit RoutineService(const QString &filePath = QString(), QObject *parent = nullptr);

    void start();
    void stop();

    QVariantList routines() const;
    QVariantList activeReminders() const;
    QString lastError() const { return m_lastError; }

    bool addRoutine(const QString &title, const QString &time, const QString &repeat,
                    const QString &date, const QVariantList &days, bool skipNext = false);
    bool updateRoutine(const QString &id, const QString &title, const QString &time,
                       const QString &repeat, const QString &date, const QVariantList &days,
                       bool skipNext = false);
    bool removeRoutine(const QString &id);
    bool setRoutineDone(const QString &id, bool done);
    bool completeReminder(const QString &id);
    bool snoozeReminder(const QString &id, int minutes);
    bool skipNextReminder(const QString &id);
    void tick(const QDateTime &now);

    static bool isValidTime(const QString &time);
    static bool isValidRepeat(const QString &repeat);
    static QString repeatLabel(const QString &repeat, const QVector<int> &days);
    static QString resolveOnceDate(const QString &time, const QDateTime &now);

signals:
    void routinesChanged();
    void remindersChanged();
    void reminderTriggered();

private:
    bool load();
    bool commit(QVector<Routine> list);
    bool writeRoutines(const QVector<Routine> &list);
    static void sortRoutines(QVector<Routine> &list);
    static QString validate(const QString &title, const QString &time, const QString &repeat,
                            QString &date, QVector<int> &days, const QDateTime &now,
                            bool completed);
    static QVector<int> parseDays(const QVariantList &days);
    static bool matchesDay(const Routine &r, const QDate &date);
    static QDateTime occurrenceOn(const Routine &r, const QDate &date);
    static bool alreadyTriggered(const Routine &r, const QDateTime &candidate);
    void fire(Routine &r, const QDateTime &now);
    void clearActive(const QString &id);
    void setError(const QString &message);

    QString m_filePath;
    QVector<Routine> m_routines;
    QStringList m_activeIds;
    QDateTime m_lastTick;
    QTimer m_timer;
    QString m_lastError;
};
