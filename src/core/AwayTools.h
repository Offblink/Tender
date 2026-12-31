#pragma once

#include "core/AwayProtocol.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <functional>

class AwaySession;

/// Execution context for Away file tools (worker thread; see SPEC-AWAY §5.2).
struct AwayToolContext {
    QString configDir;          // backup + audit root (defaults to Settings::configDir())
    QString exchangeId;
    QString peer;
    bool backupBeforeWrite = true;
    AwaySession *session = nullptr; // required for send_files
    /// Courier chat mode: send_files resolves paths now and queues them to be
    /// attached to the courier reply message. Returns an error string (empty
    /// = success). Used only when `session` is null.
    std::function<QString(const QStringList &resolvedPaths)> queueSendFiles;
    /// Requester-only ask_peer bridge: sends one request to a trusted peer and
    /// returns the result JSON (empty on executor where ask_peer is forbidden).
    std::function<QJsonObject(const QString &peer, const QString &text)> askPeer;

    // Test / seam overrides.
    QStringList searchRoots;          // fallback traversal roots (default: home + fixed drives)
    bool forceSearchFallback = false; // skip Everything IPC even when it is running
    qint64 searchTimeBudgetMs = 1500;
    int searchMaxDepth = 5;
    int searchMaxVisited = 20000;
};

/// Implements the SPEC-AWAY §5.2 file tools:
/// search_files, list_directory, stat_path, read_file, write_file,
/// create_directory, move_path, copy_path, rename_path, delete_path,
/// send_files (and a requester-only ask_peer stub rejected on the executor).
///
/// Every call returns `{ok: true, ...}` or `{ok: false, code, message}`,
/// fills `actionOut` for the exchange transcript (src/ops) and appends one
/// line to <configDir>/away-audit.jsonl (never file contents / API keys).
class AwayTools
{
public:
    static QJsonObject execute(const QString &name, const QJsonObject &arguments,
                               const AwayToolContext &context,
                               AwayProtocol::AwayAction *actionOut = nullptr);

    static QStringList toolNames();
    static bool isKnownTool(const QString &name);

    /// Expands %ENV%, `~` and relative paths (relative to the user home),
    /// keeps `\\?\` long-path prefixes intact and returns a clean absolute
    /// native-separator path. Empty result means invalid.
    static QString resolvePath(const QString &raw, QString *error = nullptr);
};
