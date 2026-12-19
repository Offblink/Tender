#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

#include <functional>

class Settings;

/// Win+R command source: PATH/App Paths/RunMRU candidates + ShellExecute execution.
class RunService : public QObject
{
    Q_OBJECT
public:
    explicit RunService(Settings *settings, QObject *parent = nullptr);

    QVariantList candidates() const { return m_candidates; }
    QString hintMode() const { return m_hintMode; }
    QString hintText() const { return m_hintText; }
    QString query() const { return m_query; }
    QString error() const { return m_error; }

    void prepare();
    void setQuery(const QString &query);
    void rememberLastInput();
    void browseHistory(int delta);
    bool executeSelected();
    bool executeRaw(bool asAdmin = false);

    using TerminalLauncher = std::function<bool(const QString &commandLine,
                                                const QString &workingDirectory,
                                                const QString &displayName,
                                                QString *errorOut)>;
    /// Routes terminal-class commands (cmd/powershell/pwsh/wsl/omp/wt) to
    /// Tender's embedded ConPTY terminal instead of ShellExecute.
    void setTerminalLauncher(TerminalLauncher launcher) { m_terminalLauncher = std::move(launcher); }

    static bool probeToFile(const QString &file, const QString &query);

signals:
    void candidatesChanged();
    void queryChanged();
    void errorChanged();
    void executed();

private:
    void ensureCandidates();
    void loadExeCandidates();
    void loadHistoryCandidates();
    void refreshCandidates();
    void applyQuery(const QString &query);
    void addHistoryEntry(const QString &line);
    bool executeLine(const QString &line, bool asAdmin);
    void setError(const QString &message);

    Settings *m_settings = nullptr;
    bool m_collected = false;
    QVariantList m_exeCandidates;
    QVariantList m_historyCandidates;
    QVariantList m_candidates;
    QString m_hintMode;
    QString m_hintText;
    int m_historyIndex = -1;
    QString m_historyDraft;
    QString m_query;
    QString m_error;
    TerminalLauncher m_terminalLauncher;
};
