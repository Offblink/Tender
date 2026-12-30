#pragma once

#include <QString>
#include <QtGlobal>

/// Windows "require a password on wakeup" (CONSOLELOCK power setting,
/// hidden under SUB_NONE). Tender replaces the Windows idle lock with its own
/// lock screen; when enabled by default Tender sets this to 0 (never require
/// sign-in on wake) while leaving the Windows PIN untouched.
namespace WindowsAutoLock {

struct State {
    bool ok = false;
    int ac = -1;
    int dc = -1;
    quint32 error = 0;
};

enum class Result { Ok, Cancelled, Failed };

/// Parse "0", "1" or "ac,dc" (values 0/1).
bool parsePair(const QString &raw, int *ac, int *dc);

/// Read CONSOLELOCK for the active power scheme (non-elevated read is allowed).
State read();

/// Write CONSOLELOCK AC/DC (0 = do not require sign-in on wake, 1 = default)
/// and re-apply the active scheme. Returns a Win32 error code (0 = success);
/// normally ERROR_ACCESS_DENIED (5) without elevation.
quint32 writeDirectPair(int ac, int dc);

/// Run an elevated copy of Tender (`--windows-autolock ac,dc`) via UAC and wait
/// for the result written to its temporary log file.
Result applyElevated(int ac, int dc, QString *error = nullptr);

/// Internal elevated helper entry point. Writes a small JSON result when
/// logPath is non-empty and returns 0 on success.
int runCli(int ac, int dc, const QString &logPath = QString());

} // namespace WindowsAutoLock
