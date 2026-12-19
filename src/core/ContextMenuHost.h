#pragma once

#include <QJsonObject>

/// Isolated Shell context-menu helper (M2).
///
/// Runs as `Tender.exe --context-menu-host` in a child process so third-party
/// shell extensions cannot crash or hang the Tender UI. Reads one JSON
/// request from stdin and writes JSON Lines to stdout.
namespace ContextMenuHost {

int runCli();
QJsonObject handleRequest(const QJsonObject &request);

} // namespace ContextMenuHost
