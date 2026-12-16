#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVector>

/// Local schedule store: one entry per colored time range on a single day.
/// Persists to %APPDATA%/Wag/schedules.json (or the WAG_CONFIG_DIR override)
/// with atomic writes.
class ScheduleService : public QObject
{
    Q_OBJECT

public:
    struct Event {
        QString id;
        QString date;
        QString start;
        QString end;
        QString title;
        QString color;
    };

    explicit ScheduleService(const QString &filePath = QString(), QObject *parent = nullptr);

    QVariantList events() const;
    QString lastError() const { return m_lastError; }
    bool addSchedule(const QString &date, const QString &start, const QString &end,
                     const QString &title, const QString &color);
    bool updateSchedule(const QString &id, const QString &date, const QString &start,
                        const QString &end, const QString &title, const QString &color);
    bool removeSchedule(const QString &id);

    static bool isValidDate(const QString &date);
    static bool isValidTime(const QString &time);
    static bool isValidColor(const QString &color);

signals:
    void eventsChanged();

private:
    bool load();
    bool commit(QVector<Event> list);
    static void sortEvents(QVector<Event> &list);
    static QString validate(const QString &date, const QString &start, const QString &end,
                            const QString &color);
    void setError(const QString &message);

    QString m_filePath;
    QVector<Event> m_events;
    QString m_lastError;
};
