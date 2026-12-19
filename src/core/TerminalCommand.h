#pragma once

#include <QString>
#include <QStringList>

/// Result of classifying a Win+R / RunWindow command line for Tender's
/// embedded ConPTY terminal.
struct TerminalCommandPlan
{
    bool terminal = false;      // true: route to Tender TerminalWindow
    QString shell;              // cmd | powershell | pwsh | wsl | omp | wt | custom
    QString commandLine;        // full command line for CreateProcessW inside ConPTY
    QString workingDirectory;   // optional override for the start directory
    QString displayName;        // short label shown in the terminal title
    QString error;              // non-empty when it is terminal-class but unresolvable
};

/// Pure resolver for terminal-class commands (cmd / powershell / pwsh / wsl /
/// omp / wt, with arguments and paths). No process is spawned here.
class TerminalCommand
{
public:
    static TerminalCommandPlan resolve(const QString &input,
                                       const QString &homeDir = QString());
    /// Build a launch plan for a configured default shell ("cmd" by default).
    static TerminalCommandPlan shellPlan(const QString &shell, const QString &directory = QString());
    /// Resolve an executable name/path against PATH, PATHEXT and common
    /// install locations (npm global, WindowsApps, bun, scoop, System32).
    static QString resolveExecutable(const QString &name);
    /// Split a command line into arguments (double-quote aware).
    static QStringList splitArgs(const QString &line);
    static QString quoteArg(const QString &arg);

private:
    static bool takeFirstToken(const QString &line, QString *first, QString *rest);
    static QString resolveCmdExe();
    static TerminalCommandPlan resolveKnown(const QString &stem, const QString &firstToken,
                                            const QString &rest, const QString &input,
                                            const QString &homeDir);
};
