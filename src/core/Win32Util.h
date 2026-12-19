#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>

#include <QImage>
#include <QString>

namespace winutil {

QString hwndToString(HWND hwnd);
HWND stringToHwnd(const QString &value);
QString processPath(DWORD pid);
QString windowClass(HWND hwnd);
QImage imageFromHBitmap(HBITMAP bitmap);
QImage imageFromHIcon(HICON icon);
QImage exeIcon(const QString &exePath, int size = 256);
/// High-DPI Shell icon helper: per-file icon (IShellItemImageFactory ICONONLY,
/// falling back to SHGetFileInfo) or associated type icon via the system image
/// list (SHIL_JUMBO 256 -> SHIL_EXTRALARGE 48). Never upscales small icons.
QImage shellIcon(const QString &path, const QString &extension, bool useFileAttributes,
                 int size = 256);
bool isWindowOurs(HWND hwnd);
/// Resolve a .lnk shortcut to its target path (empty when unavailable).
QString resolveShortcutTarget(const QString &lnkPath);

} // namespace winutil
