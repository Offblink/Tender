#pragma once

#include "core/Win32Util.h"

#include <QList>
#include <QString>

#include <functional>

/// Reliable foreground activation + "raise the window I just launched" manager.
/// Windows frequently blocks SetForegroundWindow from launchers (foreground
/// lock). This module combines AllowSetForegroundWindow, thread input
/// attachment, SW_RESTORE, a topmost round-trip and a short watch for newly
/// appeared top-level windows of the launched process / launch delta.
namespace winraise {

/// Visible top-level application windows (excludes Tender's own windows and
/// shell surfaces such as Progman/WorkerW/taskbar).
QList<HWND> snapshotAppWindows();

/// Robustly bring an existing window to the foreground and the top of the
/// z-order (restores minimized windows first, works around foreground lock).
void raiseWindow(HWND hwnd);

/// Allow any process launched while Tender owns the foreground to become the
/// foreground window (used before ShellExecute/CoInitialize activation).
void allowAnyForeground();

/// True when `hwnd` is a visible top-level app window (not ours / not shell).
bool isAppWindow(HWND hwnd);

/// Run `launcher` (which returns the launched pid when available) and watch
/// for up to ~2.8s for new windows belonging to the launched process or newly
/// appearing app windows, raising each one once. Returns launcher's result.
bool launchAndRaise(const std::function<bool(DWORD *pid)> &launcher);

/// Human-readable title helper for probes/tests.
QString windowTitle(HWND hwnd);

} // namespace winraise
