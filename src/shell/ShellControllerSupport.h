#pragma once

#include "core/Win32Util.h"

#include <QEasingCurve>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QWindow>

namespace tendershell {

bool shellLaunchPath(const QString &file, const QString &params, DWORD *pidOut);
void forceForeground(QWindow *window);
QEasingCurve metroCurve();
bool enableShutdownPrivilege();
bool isFullscreenOnMonitor(HWND window, HMONITOR monitor);
QPoint clampWindowPos(const QPoint &pos, const QRect &avail, int w, int h);

} // namespace tendershell
