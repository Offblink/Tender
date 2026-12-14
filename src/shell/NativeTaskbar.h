#pragma once

#include "core/Win32Util.h"

#include <QList>

/// Hides / restores the Windows shell taskbar windows.
class NativeTaskbar
{
public:
    static void hide();
    static void restore();
    static int hiddenCount();

private:
    static QList<HWND> taskbars();
};
