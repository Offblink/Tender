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
QImage exeIcon(const QString &exePath, int size = 32);
bool isWindowOurs(HWND hwnd);
/// Resolve a .lnk shortcut to its target path (empty when unavailable).
QString resolveShortcutTarget(const QString &lnkPath);

} // namespace winutil
