#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

class Settings;

/// Win+R command source: PATH/App Paths/RunMRU candidates + ShellExecute execution.
class RunService : public QObject
{
    Q_OBJECT
public:
    explicit RunService(Settings *settings, QObject *parent = nullptr);

    QVariantList candidates() const { return m_candidates; }
    int selected() const { return m_selected; }
    QString query() const { return m_query; }
    QString error() const { return m_error; }

    void prepare();
    void setQuery(const QString &query);
    void moveSelection(int delta);
    bool executeSelected();
    bool executeRaw(bool asAdmin = false);

    static bool probeToFile(const QString &file, const QString &query);

signals:
    void candidatesChanged();
    void selectedChanged();
    void queryChanged();
    void errorChanged();
    void executed();

private:
    void ensureCandidates();
    void loadExeCandidates();
    void loadHistoryCandidates();
    void refreshCandidates();
    void addHistoryEntry(const QString &line);
    bool executeLine(const QString &line, bool asAdmin);
    void setError(const QString &message);

    Settings *m_settings = nullptr;
    bool m_collected = false;
    QVariantList m_exeCandidates;
    QVariantList m_historyCandidates;
    QVariantList m_candidates;
    int m_selected = 0;
    QString m_query;
    QString m_error;
};
