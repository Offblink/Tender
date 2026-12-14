#pragma once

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

    static void activateWindow(HWND hwnd);
    static void minimizeWindow(HWND hwnd);

signals:
    void windowsChanged();

private:
    struct Item {
        HWND hwnd = nullptr;
        QString title;
        QString iconKey;
        bool active = false;
        bool minimized = false;
    };

    QList<Item> enumerate() const;
    QString iconKeyForExe(const QString &exe) const;

    IconStore *m_icons = nullptr;
    QVariantList m_windows;
    QList<Item> m_zOrder;
    QList<HWND> m_order; // stable taskbar order
    mutable QHash<QString, QString> m_iconKeys;
    QTimer m_timer;
    bool m_suspended = false;
    void *m_eventHook = nullptr;
};
