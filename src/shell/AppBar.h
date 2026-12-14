#pragma once

#include "core/Win32Util.h"

#include <QObject>

#include <windows.h>

class QWindow;

/// Pins the replacement taskbar to the monitor bottom and reserves the work
/// area above it. The hidden native taskbar keeps its registration, so
/// SHAppBarMessage(ABM_QUERYPOS/SETPOS) would clamp the bar above the real
/// monitor edge; position the window and set SPI_SETWORKAREA directly instead.
class AppBar : public QObject
{
    Q_OBJECT

public:
    explicit AppBar(QWindow *window, QObject *parent = nullptr);
    ~AppBar() override;

    bool registerBottom(int heightPhysicalPx);
    void unregister();
    void reposition();
    bool isRegistered() const { return m_registered; }

private:
    QWindow *m_window = nullptr;
    HWND m_hwnd = nullptr;
    bool m_registered = false;
    int m_heightPx = 0;
    RECT m_savedWork{};
    bool m_hasSavedWork = false;
};
