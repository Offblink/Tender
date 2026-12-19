#pragma once

#include <QString>

class ShellController;

/// Windows 11 "Default Terminal Application" delegation for Tender.
///
/// Uses the documented open-source contract from Windows Terminal:
///   HKCU\Console\%%Startup {DelegationConsole, DelegationTerminal}
/// where DelegationConsole points at Windows Terminal's packaged OpenConsole
/// (console API host) and DelegationTerminal points at Tender's own COM
/// LocalServer implementing ITerminalHandoff3. All changes are per-user
/// (HKCU), admin-free, and restored on exit/disable; the previous values are
/// backed up so a crash is recovered on the next Tender start.
class DefaultTerminal
{
public:
    static bool isSupported(QString *why = nullptr);
    static bool applyEnabled(bool enable, QString *errorOut = nullptr);
    static bool restoreNative(QString *errorOut = nullptr);
    static void recoverStale();
    static bool backupExists();
    static QString backupFile();

    /// Register/unregister the in-process COM class factory that receives
    /// ITerminalHandoff3::EstablishPtyHandoff calls from OpenConsole.
    static void registerServer(ShellController *controller);
    static void unregisterServer();
    static bool serverRegistered();
};
