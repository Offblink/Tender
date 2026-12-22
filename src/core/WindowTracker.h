#pragma once

#include "core/AttentionTracker.h"
#include "core/Win32Util.h"

#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVariantList>

class IconStore;

/// Tracks eligible top-level windows for the taskbar and the switcher.
class WindowTracker : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList windows READ windows NOTIFY windowsChanged)

public:
    explicit WindowTracker(IconStore *icons, QObject *parent = nullptr);
    ~WindowTracker() override;

    QVariantList windows() const { return m_windows; }
    QVariantList refresh();               // re-enumerate, emit if changed
    QVariantList snapshotForSwitcher();   // active first, then z-order
    void startWatching();
    Q_INVOKABLE void refreshNow();
    void setSuspended(bool suspended);
    void moveWindow(const QString &hwndStr, int toIndex);
    void registerOwnWindow(HWND hwnd, const QString &title, const QString &iconKey);
    void unregisterOwnWindow(HWND hwnd);

    static void activateWindow(HWND hwnd);
    static void minimizeWindow(HWND hwnd);

signals:
    void windowsChanged();
    void foregroundChanged();

private:
    struct Item {
        HWND hwnd = nullptr;
        QString title;
        QString iconKey;
        bool active = false;
        bool minimized = false;
    };
    struct OwnWindow {
        QString title;
        QString iconKey;
    };

    QList<Item> enumerate() const;
    QString iconKeyForExe(const QString &exe) const;

    static LRESULT CALLBACK shellHookWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static void CALLBACK winEventProc(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG idObject,
                                      LONG idChild, DWORD thread, DWORD time);
    void createShellHookWindow();
    void handleShellHook(quintptr eventCode, HWND hwnd);
    void scheduleAttentionTimer();
    void scheduleEventRefresh();
    void onAttentionTimeout();

    static WindowTracker *s_eventTarget;
    IconStore *m_icons = nullptr;
    QVariantList m_windows;
    QList<Item> m_zOrder;
    QList<HWND> m_order; // stable taskbar order
    QHash<HWND, OwnWindow> m_ownWindows;
    mutable QHash<QString, QString> m_iconKeys;
    QTimer m_timer;
    QTimer m_attentionTimer;
    QTimer m_eventRefreshTimer;
    AttentionTracker m_attention;
    HWND m_shellHookHwnd = nullptr;
    UINT m_shellHookMessage = 0;
    HWND m_activeHwnd = nullptr;
    bool m_suspended = false;
    void *m_eventHook = nullptr;
};
