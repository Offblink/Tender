#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVector>

/// Local schedule store: one entry per time range on a single day, tagged with
/// a preset state (which maps to a display color). Persists to
/// %APPDATA%/Wag/schedules.json (or the WAG_CONFIG_DIR override) with atomic
/// writes.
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
        QString state;
    };

    struct StateToken {
        const char *name;
        const char *label;
        const char *accent;
    };

    explicit ScheduleService(const QString &filePath = QString(), QObject *parent = nullptr);

    QVariantList events() const;
    QString lastError() const { return m_lastError; }
    bool addSchedule(const QString &date, const QString &start, const QString &end,
                     const QString &title, const QString &state);
    bool updateSchedule(const QString &id, const QString &date, const QString &start,
                        const QString &end, const QString &title, const QString &state);
    bool removeSchedule(const QString &id);

    static bool isValidDate(const QString &date);
    static bool isValidTime(const QString &time);
    static bool isValidState(const QString &state);
    static const QVector<StateToken> &states();
    static QString labelForState(const QString &state);
    static QString accentForState(const QString &state);

signals:
    void eventsChanged();

private:
    bool load();
    bool commit(QVector<Event> list);
    static void sortEvents(QVector<Event> &list);
    static QString validate(const QString &date, const QString &start, const QString &end,
                            const QString &state);
    static QString stateForAccent(const QString &accent);
    void setError(const QString &message);

    QString m_filePath;
    QVector<Event> m_events;
    QString m_lastError;
};
