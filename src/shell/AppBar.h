#pragma once

#include "core/Win32Util.h"

#include <QAbstractNativeEventFilter>
#include <QObject>

class QWindow;

/// Registers a bottom screen-edge AppBar for the Metro taskbar window.
class AppBar : public QObject, public QAbstractNativeEventFilter
{
    Q_OBJECT

public:
    explicit AppBar(QWindow *window, QObject *parent = nullptr);
    ~AppBar() override;

    bool registerBottom(int heightPhysicalPx);
    void unregister();
    void reposition();
    bool isRegistered() const { return m_registered; }

protected:
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override;

private:
    QWindow *m_window = nullptr;
    HWND m_hwnd = nullptr;
    UINT m_callbackMsg = 0;
    bool m_registered = false;
    int m_heightPx = 0;
};
