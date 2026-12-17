#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVector>

/// Local state store: one entry per day, tagged with a preset state (which maps
/// to a display color), with manual ordering inside each day. Persists to
/// %APPDATA%/Tender/states.json (or the TENDER_CONFIG_DIR override) with atomic
/// writes. Legacy schedules.json (v1/v2) is migrated on first load.
class StateService : public QObject
{
    Q_OBJECT

public:
    struct Entry {
        QString id;
        QString date;
        QString title;
        QString state;
        int order = 0;
    };

    struct StateToken {
        const char *name;
        const char *label;
        const char *accent;
    };

    explicit StateService(const QString &filePath = QString(), QObject *parent = nullptr);

    QVariantList entries() const;
    QString lastError() const { return m_lastError; }
    bool addState(const QString &date, const QString &title, const QString &state);
    bool updateState(const QString &id, const QString &date, const QString &title,
                     const QString &state);
    bool removeState(const QString &id);
    bool moveState(const QString &id, int delta);
    bool pinState(const QString &id);

    static bool isValidDate(const QString &date);
    static bool isValidState(const QString &state);
    static const QVector<StateToken> &states();
    static QString labelForState(const QString &state);
    static QString accentForState(const QString &state);

signals:
    void entriesChanged();

private:
    bool load();
    bool loadCurrent();
    bool migrateLegacy(const QString &legacyPath);
    bool commit(QVector<Entry> list);
    bool writeEntries(const QVector<Entry> &list);
    static void sortEntries(QVector<Entry> &list);
    static void normalizeOrders(QVector<Entry> &list);
    static QString validate(const QString &date, const QString &state);
    static QString stateForAccent(const QString &accent);
    int nextOrder(const QVector<Entry> &list, const QString &date, const QString &excludeId = QString()) const;
    void setError(const QString &message);

    QString m_filePath;
    QString m_legacyPath;
    QVector<Entry> m_entries;
    QString m_lastError;
};
