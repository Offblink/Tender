#pragma once

#include "core/Win32Util.h"

#include <dwmapi.h>

#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

class QQuickWindow;
class QQuickCloseEvent;
class QQmlApplicationEngine;
class QPropertyAnimation;
class QSystemTrayIcon;
class Settings;
class AppRegistry;
class WindowTracker;
class HotkeyHook;
class AppBar;

class ShellController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString accentName READ accentName NOTIFY settingsChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY settingsChanged)
    Q_PROPERTY(QString onAccentColor READ onAccentColor NOTIFY settingsChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList accentList READ accentList NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(QVariantList windows READ windows NOTIFY windowsChanged)
    Q_PROPERTY(QVariantList switcherItems READ switcherItems NOTIFY switcherChanged)
    Q_PROPERTY(int switcherIndex READ switcherIndex NOTIFY switcherChanged)
    Q_PROPERTY(QString switcherMode READ switcherMode NOTIFY switcherChanged)
    Q_PROPERTY(QString page READ page NOTIFY pageChanged)
    Q_PROPERTY(bool closeOnLaunch READ closeOnLaunch NOTIFY settingsChanged)
    Q_PROPERTY(bool showAllApps READ showAllApps NOTIFY settingsChanged)
    Q_PROPERTY(bool autostart READ autostart NOTIFY settingsChanged)
    Q_PROPERTY(bool hotkeyStartEnabled READ hotkeyStartEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool hotkeyCharmsEnabled READ hotkeyCharmsEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool switcherAltTabEnabled READ switcherAltTabEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool switcherWinTabEnabled READ switcherWinTabEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool switcherThumbnailsEnabled READ switcherThumbnailsEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QString taskbarMode READ taskbarMode NOTIFY settingsChanged)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)

public:
    ShellController(Settings *settings, AppRegistry *registry, WindowTracker *tracker,
                    HotkeyHook *hook, QObject *parent = nullptr);
    ~ShellController() override;

    void setEngine(QQmlApplicationEngine *engine) { m_engine = engine; }
    void initWindows(bool galleryOnly);
    void start(bool enableHookAndTray);
    void shutdown();

    QString accentName() const;
    QString accentColor() const;
    QString onAccentColor() const;
    bool reducedMotion() const;
    QVariantList accentList() const;
    QVariantList apps() const;
    QVariantList windows() const;
    QVariantList switcherItems() const { return m_switcherItems; }
    int switcherIndex() const { return m_switcherIndex; }
    QString switcherMode() const { return m_switcherMode; }
    QString page() const { return m_page; }
    bool closeOnLaunch() const;
    bool showAllApps() const;
    bool autostart() const;
    bool hotkeyStartEnabled() const;
    bool hotkeyCharmsEnabled() const;
    bool switcherAltTabEnabled() const;
    bool switcherWinTabEnabled() const;
    bool switcherThumbnailsEnabled() const;
    QString taskbarMode() const;
    QString version() const;
    QString qtVersion() const;

    Q_INVOKABLE void hideStart();
    Q_INVOKABLE void toggleStart();
    Q_INVOKABLE void launchApp(const QString &appId);
    Q_INVOKABLE QVariantList searchApps(const QString &query);
    Q_INVOKABLE void charmsAction(const QString &action);
    Q_INVOKABLE void dismissCharms() { hideCharms(true); }
    Q_INVOKABLE void closePage();
    Q_INVOKABLE void openAppList() { openPage(QStringLiteral("applist")); }
    Q_INVOKABLE void setAccent(const QString &name);
    Q_INVOKABLE void setReducedMotion(bool value);
    Q_INVOKABLE void setCloseOnLaunch(bool value);
    Q_INVOKABLE void setShowAllApps(bool value);
    Q_INVOKABLE void setAutostart(bool value);
    Q_INVOKABLE void setHotkeyStartEnabled(bool value);
    Q_INVOKABLE void setHotkeyCharmsEnabled(bool value);
    Q_INVOKABLE void setSwitcherAltTab(bool value);
    Q_INVOKABLE void setSwitcherWinTab(bool value);
    Q_INVOKABLE void setSwitcherThumbnails(bool value);
    Q_INVOKABLE void setTaskbarMode(const QString &mode);
    Q_INVOKABLE void switcherMove(int dx, int dy);
    Q_INVOKABLE void switcherStep(int delta);
    Q_INVOKABLE void switcherSelect(int index);
    Q_INVOKABLE void switcherCommit();
    Q_INVOKABLE void switcherCancel();
    Q_INVOKABLE void taskbarWindowClicked(const QString &hwndStr);
    Q_INVOKABLE void requestQuit();

    void showStart();
    void showCharms();
    void hideCharms(bool restoreForeground = true);
    void openPage(const QString &name);
    void showSwitcher(const QString &mode, bool backward);
    void handleSecondInstance(const QString &command);

signals:
    void settingsChanged();
    void appsChanged();
    void windowsChanged();
    void switcherChanged();
    void pageChanged();
    void focusSearchRequested();
    void quitRequested();

private slots:
    void onHotkeyStart();
    void onHotkeyCharms();
    void onWinTabShow();
    void onAltTabShow(bool backward);
    void onAltTabStep(int delta);
    void onAltTabCommit();
    void onAltTabCancel();
    void onSettingsChanged();
    void applyTaskbarMode();

private:
    QQuickWindow *findWindow(const QString &objectName) const;
    QRect primaryGeometry() const;
    void rememberForeground();
    void restorePreviousForeground();
    void hideSwitcher();
    void updateThumbnails();
    void unregisterThumbnails();
    void performShare(HWND target);
    void createTray();
    void updateTrayIcon();
    QIcon makeTrayIcon() const;
    static int switcherSlots(int count, int screenHeight);

    Settings *m_settings = nullptr;
    AppRegistry *m_registry = nullptr;
    WindowTracker *m_tracker = nullptr;
    HotkeyHook *m_hook = nullptr;
    QQmlApplicationEngine *m_engine = nullptr;

    QQuickWindow *m_startWindow = nullptr;
    QQuickWindow *m_charmsWindow = nullptr;
    QQuickWindow *m_switcherWindow = nullptr;
    QQuickWindow *m_pageWindow = nullptr;
    QQuickWindow *m_taskbarWindow = nullptr;
    QQuickWindow *m_galleryWindow = nullptr;

    QSystemTrayIcon *m_tray = nullptr;
    AppBar *m_appBar = nullptr;
    QTimer m_guardTimer;

    HWND m_prevForeground = nullptr;

    QString m_page;
    QString m_switcherMode;
    QVariantList m_switcherItems;
    int m_switcherIndex = 0;
    QList<HTHUMBNAIL> m_thumbnails;

    bool m_shutdown = false;
};
