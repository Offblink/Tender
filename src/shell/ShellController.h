#pragma once

#include "core/SoundService.h"
#include "core/Win32Util.h"

#include <dwmapi.h>

#include <QColor>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

class QQuickWindow;
class QImage;
class QQuickCloseEvent;
class QQmlContext;
class QAbstractNativeEventFilter;
class QQmlApplicationEngine;
class QPropertyAnimation;
class QVariantAnimation;
class QSystemTrayIcon;
class Settings;
class UpdateService;
class AppRegistry;
class WindowTracker;
class ClipboardService;
class HotkeyHook;
class AppBar;
class EverythingSearch;
class IconStore;
class NotificationService;
class BatteryAlertService;
class RunService;
class TaskManagerService;
class StateService;
class RoutineService;
class LockService;
class WallpaperService;
class UnlockService;
class UsageService;
class CaptureService;
class CursorService;
class MagnifierService;
class NearbyTransferService;
class AwayService;
class FeelService;
class FileManagerService;
class FilePickerService;
class PickerIpcService;
struct PickerIpcRequest;
class FileTransferService;
class FolderAssociation;
class MediaAssociation;
class FileShellWatcher;
class ShellChangeWatcher;
class FileDialogWatcher;
class DesktopIconService;
class DesktopShellHost;
class IconStore;

class ShellController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString accentName READ accentName NOTIFY settingsChanged)
    Q_PROPERTY(QString themeMode READ themeMode NOTIFY themeChanged)
    Q_PROPERTY(bool darkTheme READ darkTheme NOTIFY themeChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY settingsChanged)
    Q_PROPERTY(QString onAccentColor READ onAccentColor NOTIFY settingsChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList accentList READ accentList NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(QVariantList windows READ windows NOTIFY windowsChanged)
    Q_PROPERTY(QVariantList switcherItems READ switcherItems NOTIFY switcherChanged)
    Q_PROPERTY(int switcherIndex READ switcherIndex NOTIFY switcherChanged)
    Q_PROPERTY(QString switcherMode READ switcherMode NOTIFY switcherChanged)
    Q_PROPERTY(QVariantList snapAssistItems READ snapAssistItems NOTIFY snapAssistChanged)
    Q_PROPERTY(int snapAssistIndex READ snapAssistIndex NOTIFY snapAssistChanged)
    Q_PROPERTY(QString page READ page NOTIFY pageChanged)
    Q_PROPERTY(int pageDirection READ pageDirection NOTIFY pageChanged)
    Q_PROPERTY(bool flyoutClosing READ flyoutClosing NOTIFY flyoutClosingChanged)
    Q_PROPERTY(bool trayMenuClosing READ trayMenuClosing NOTIFY trayMenuClosingChanged)
    Q_PROPERTY(QVariantMap pageCover READ pageCover NOTIFY pageCoverChanged)
    Q_PROPERTY(bool pageCoverActive READ pageCoverActive NOTIFY pageCoverChanged)
    Q_PROPERTY(bool pageCoverOut READ pageCoverOut NOTIFY pageCoverChanged)
    Q_PROPERTY(bool closeOnLaunch READ closeOnLaunch NOTIFY settingsChanged)
    Q_PROPERTY(bool fileManagerShowHidden READ fileManagerShowHidden NOTIFY settingsChanged)
    Q_PROPERTY(bool autostart READ autostart NOTIFY settingsChanged)
    Q_PROPERTY(bool hotkeyStartEnabled READ hotkeyStartEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool hotkeyCharmsEnabled READ hotkeyCharmsEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool hotkeySettingsEnabled READ hotkeySettingsEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool hotkeyNotificationsEnabled READ hotkeyNotificationsEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool mediaKeysEnabled READ mediaKeysEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool replaceWindowsAutoLock READ replaceWindowsAutoLock NOTIFY windowsAutoLockChanged)
    Q_PROPERTY(bool standbyEnabled READ standbyEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QString windowsAutoLockStatus READ windowsAutoLockStatus NOTIFY windowsAutoLockChanged)
    Q_PROPERTY(bool startClosing READ startClosing NOTIFY startClosingChanged)
    Q_PROPERTY(bool startVisible READ startVisible NOTIFY startVisibleChanged)
    Q_PROPERTY(int webSearchTick READ webSearchTick NOTIFY webSearchTickChanged)
    Q_PROPERTY(bool charmsClosing READ charmsClosing NOTIFY charmsClosingChanged)
    Q_PROPERTY(bool notificationCenterClosing READ notificationCenterClosing NOTIFY notificationCenterClosingChanged)
    Q_PROPERTY(bool switcherAltTabEnabled READ switcherAltTabEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool switcherWinTabEnabled READ switcherWinTabEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool switcherThumbnailsEnabled READ switcherThumbnailsEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QString taskbarMode READ taskbarMode NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList pinnedApps READ pinnedApps NOTIFY pinnedAppsChanged)
    Q_PROPERTY(QVariantList startPinnedApps READ startPinnedApps NOTIFY startPinnedAppsChanged)
    Q_PROPERTY(QStringList startCardOrder READ startCardOrder NOTIFY startCardOrderChanged)
    Q_PROPERTY(QStringList trayOrder READ trayOrder NOTIFY trayOrderChanged)
    Q_PROPERTY(QStringList startCardLayout READ startCardLayout WRITE setStartCardLayout NOTIFY startCardLayoutChanged)
    Q_PROPERTY(QStringList startAppOrder READ startAppOrder WRITE setStartAppOrder NOTIFY startAppOrderChanged)
    Q_PROPERTY(QVariantList fileResults READ fileResults NOTIFY fileResultsChanged)
    Q_PROPERTY(bool fileSearchBusy READ fileSearchBusy NOTIFY fileSearchStateChanged)
    Q_PROPERTY(bool fileSearchAvailable READ fileSearchAvailable NOTIFY fileSearchStateChanged)
    Q_PROPERTY(QString fileSearchStatus READ fileSearchStatus NOTIFY fileSearchStateChanged)
    Q_PROPERTY(QString flyoutPage READ flyoutPage NOTIFY flyoutChanged)
    Q_PROPERTY(bool notifyTakeover READ notifyTakeover NOTIFY notifyStateChanged)
    Q_PROPERTY(bool soundEnabled READ soundEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool notifyBusy READ notifyBusy NOTIFY notifyStateChanged)
    Q_PROPERTY(QString notifyError READ notifyError NOTIFY notifyStateChanged)
    Q_PROPERTY(bool batteryTakeover READ batteryTakeover NOTIFY batteryAlertChanged)
    Q_PROPERTY(int batteryLowThreshold READ batteryLowThreshold NOTIFY batteryAlertChanged)
    Q_PROPERTY(int batteryLowThresholdMin READ batteryLowThresholdMin NOTIFY batteryAlertChanged)
    Q_PROPERTY(QString batteryAlertError READ batteryAlertError NOTIFY batteryAlertChanged)
    Q_PROPERTY(QVariantList notifications READ notifications NOTIFY notificationsChanged)
    Q_PROPERTY(QVariantList notificationHistory READ notificationHistory NOTIFY notificationsChanged)
    Q_PROPERTY(bool hotkeyRunEnabled READ hotkeyRunEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool hotkeyTaskMgrEnabled READ hotkeyTaskMgrEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList taskManagerTasks READ taskManagerTasks NOTIFY taskManagerChanged)
    Q_PROPERTY(int taskManagerCpu READ taskManagerCpu NOTIFY taskManagerChanged)
    Q_PROPERTY(int taskManagerMemoryUsedMb READ taskManagerMemoryUsedMb NOTIFY taskManagerChanged)
    Q_PROPERTY(int taskManagerMemoryTotalMb READ taskManagerMemoryTotalMb NOTIFY taskManagerChanged)
    Q_PROPERTY(QString taskManagerError READ taskManagerError NOTIFY taskManagerErrorChanged)
    Q_PROPERTY(QVariantList stateEntries READ stateEntries NOTIFY statesChanged)
    Q_PROPERTY(QVariantList statePresets READ statePresets CONSTANT)
    Q_PROPERTY(QString stateError READ stateError NOTIFY statesChanged)
    Q_PROPERTY(QVariantList routines READ routines NOTIFY routinesChanged)
    Q_PROPERTY(QString routineError READ routineError NOTIFY routinesChanged)
    Q_PROPERTY(QVariantList runCandidates READ runCandidates NOTIFY runStateChanged)
    Q_PROPERTY(QString runHintMode READ runHintMode NOTIFY runStateChanged)
    Q_PROPERTY(QString runHintText READ runHintText NOTIFY runStateChanged)
    Q_PROPERTY(QString runError READ runError NOTIFY runStateChanged)
    Q_PROPERTY(QString runQuery READ runQuery NOTIFY runStateChanged)
    Q_PROPERTY(QString trayMenuKind READ trayMenuKind NOTIFY trayMenuChanged)
    Q_PROPERTY(QString trayMenuPayload READ trayMenuPayload NOTIFY trayMenuChanged)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(int doubleClickInterval READ doubleClickInterval CONSTANT)
    Q_PROPERTY(qreal settingsScrollY READ settingsScrollY WRITE setSettingsScrollY NOTIFY settingsScrollYChanged)
    Q_PROPERTY(QString settingsSection READ settingsSection WRITE setSettingsSection NOTIFY settingsSectionChanged)
    Q_PROPERTY(QString lockTrayAction READ lockTrayAction NOTIFY lockTrayActionChanged)
    Q_PROPERTY(QString fileWindowTitle READ fileWindowTitle NOTIFY fileWindowTitleChanged)
    Q_PROPERTY(bool hotkeyExplorerEnabled READ hotkeyExplorerEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool hotkeyClipboardEnabled READ hotkeyClipboardEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool folderHandlerEnabled READ folderHandlerEnabled NOTIFY assocChanged)
    Q_PROPERTY(bool redirectWindowsEnabled READ redirectWindowsEnabled NOTIFY assocChanged)
    Q_PROPERTY(bool takeoverFileDialogsEnabled READ takeoverFileDialogsEnabled NOTIFY dialogTakeoverChanged)
    Q_PROPERTY(bool selfHealEnabled READ selfHealEnabled NOTIFY assocChanged)
    Q_PROPERTY(QString assocStatus READ assocStatus NOTIFY assocChanged)
    Q_PROPERTY(bool feelTakeoverEnabled READ feelTakeoverEnabled NOTIFY feelTakeoverChanged)
    Q_PROPERTY(QString feelTakeoverStatus READ feelTakeoverStatus NOTIFY feelTakeoverChanged)
    Q_PROPERTY(bool desktopIconsEnabled READ desktopIconsEnabled NOTIFY desktopIconsChanged)
    Q_PROPERTY(bool desktopIconsAutoArrange READ desktopIconsAutoArrange NOTIFY desktopIconsChanged)
    Q_PROPERTY(bool desktopIconsShowRecycleBin READ desktopIconsShowRecycleBin NOTIFY desktopIconsChanged)
    Q_PROPERTY(bool desktopIconsPagingEnabled READ desktopIconsPagingEnabled NOTIFY desktopIconsChanged)
    Q_PROPERTY(QString desktopIconsStatus READ desktopIconsStatus NOTIFY desktopIconsChanged)
    Q_PROPERTY(bool desktopLayerActive READ desktopLayerActive NOTIFY desktopIconsChanged)
    Q_PROPERTY(bool dragOverlayVisible READ dragOverlayVisible NOTIFY dragOverlayChanged)
    Q_PROPERTY(QString dragOverlayText READ dragOverlayText NOTIFY dragOverlayChanged)
    Q_PROPERTY(QString dragOverlayAction READ dragOverlayAction NOTIFY dragOverlayChanged)
    Q_PROPERTY(bool dragOverlayTrash READ dragOverlayTrash NOTIFY dragOverlayChanged)
    Q_PROPERTY(bool capturePrtscEnabled READ capturePrtscEnabled WRITE setCapturePrtscEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QString captureScreenshotDir READ captureScreenshotDir NOTIFY settingsChanged)
    Q_PROPERTY(QString captureRecordDir READ captureRecordDir NOTIFY settingsChanged)
    Q_PROPERTY(int captureRecordFps READ captureRecordFps WRITE setCaptureRecordFps NOTIFY settingsChanged)
    Q_PROPERTY(QString captureOcrLanguage READ captureOcrLanguage WRITE setCaptureOcrLanguage NOTIFY settingsChanged)
    Q_PROPERTY(bool cursorCustomEnabled READ cursorCustomEnabled WRITE setCursorCustomEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool cursorMagnifierEnabled READ cursorMagnifierEnabled WRITE setCursorMagnifierEnabled NOTIFY settingsChanged)
    Q_PROPERTY(qreal cursorMagnifierZoom READ cursorMagnifierZoom WRITE setCursorMagnifierZoom NOTIFY settingsChanged)
    Q_PROPERTY(int cursorMagnifierSize READ cursorMagnifierSize WRITE setCursorMagnifierSize NOTIFY settingsChanged)

public:
    ShellController(Settings *settings, AppRegistry *registry, WindowTracker *tracker,
                    HotkeyHook *hook, IconStore *icons, QObject *parent = nullptr);
    ~ShellController() override;

    void setEngine(QQmlApplicationEngine *engine) { m_engine = engine; }
    void initWindows(bool galleryOnly);
    void start(bool enableHookAndTray);
    void shutdown();
    LockService *lockService() const { return m_lock; }
    WallpaperService *wallpaperService() const { return m_wallpaper; }
    UnlockService *unlockService() const { return m_unlock; }
    UsageService *usageService() const { return m_usage; }
    CaptureService *captureService() const { return m_capture; }
    CursorService *cursorService() const { return m_cursor; }
    MagnifierService *magnifierService() const { return m_magnifier; }
    NearbyTransferService *nearbyService() const { return m_nearby; }
    AwayService *awayService() const { return m_away; }
    UpdateService *updateService() const { return m_update; }
    FeelService *feelService() const { return m_feel; }
    void requestCapture(bool windowMode);
    void requestCaptureMode(const QString &mode);
    void beginCapturePreview(const QString &mode, const QImage &image);
    void showCaptureOverlays();
    void hideCaptureOverlays();
    void updateCaptureFrameWindows();
    void updateCaptureWindowExclusions();
    void hideCaptureWindowsForLock();
    void showCaptureWindowsAfterLock();
    QSet<quintptr> captureExcludedWindowHwnds() const;
    Q_INVOKABLE void pickCaptureDir(const QString &kind);
    Q_INVOKABLE void pickCaptureSaveDir();
    Q_INVOKABLE void beginCaptureBarDrag();
    Q_INVOKABLE void dragCaptureBarToCursor();
    Q_INVOKABLE void endCaptureBarDrag();
    bool capturePrtscEnabled() const;
    Q_INVOKABLE void setCapturePrtscEnabled(bool enabled);
    QString captureScreenshotDir() const;
    QString captureRecordDir() const;
    int captureRecordFps() const;
    Q_INVOKABLE void setCaptureRecordFps(int fps);
    QString captureOcrLanguage() const;
    Q_INVOKABLE void setCaptureOcrLanguage(const QString &language);
    bool cursorCustomEnabled() const;
    Q_INVOKABLE void setCursorCustomEnabled(bool enabled);
    bool cursorMagnifierEnabled() const;
    Q_INVOKABLE void setCursorMagnifierEnabled(bool enabled);
    qreal cursorMagnifierZoom() const;
    Q_INVOKABLE void setCursorMagnifierZoom(qreal zoom);
    int cursorMagnifierSize() const;
    Q_INVOKABLE void setCursorMagnifierSize(int size);
    Q_INVOKABLE void restoreSystemCursors();
    void setCursorLayerOptions(bool noApply, bool forceApplyTest);
    FileManagerService *fileManagerService() const { return m_activeFile ? m_activeFile.data() : m_file; }
    DesktopIconService *desktopIconService() const { return m_desktop; }
    bool desktopIconsEnabled() const;
    bool desktopIconsAutoArrange() const;
    bool desktopIconsShowRecycleBin() const;
    bool desktopIconsPagingEnabled() const;
    QString desktopIconsStatus() const;
    bool desktopLayerActive() const;
    Q_INVOKABLE void setDesktopIconsEnabled(bool enabled);
    Q_INVOKABLE void setDesktopIconsAutoArrange(bool value);
    Q_INVOKABLE void setDesktopIconsShowRecycleBin(bool value);
    Q_INVOKABLE void setDesktopIconsPagingEnabled(bool value);
    Q_INVOKABLE void desktopPageNext();
    Q_INVOKABLE void desktopPagePrev();
    Q_INVOKABLE void desktopPageGo(int page);
    Q_INVOKABLE bool winKeyDown() const;
    Q_INVOKABLE void markWinComboConsumed();
    Q_INVOKABLE void restoreNativeDesktop();
    Q_INVOKABLE void startDesktopFileDrag(const QStringList &paths, const QString &action = QString());
    Q_INVOKABLE void beginExternalDragHint(const QString &label, const QString &action);
    Q_INVOKABLE void updateExternalDragHint(const QString &label, const QString &action);
    Q_INVOKABLE void endExternalDragHint();
    Q_INVOKABLE void setDragOverlayTarget(const QString &target);
    Q_INVOKABLE void showSnapPreview(int x, int y, int w, int h);
    Q_INVOKABLE void hideSnapPreview();
    /// Unified smooth geometry animation for Tender-owned windows (snap,
    /// Win+Arrow, maximize/restore). Targets are QWindow logical rects.
    /// Interrupts any in-flight transition from the current live geometry.
    Q_INVOKABLE void animateWindowGeometry(QObject *window, int x, int y, int w, int h,
                                           int durationMs = 120);
    Q_INVOKABLE void cancelWindowGeometryAnimation(QObject *window);
    /// Restores a window that Windows maximized natively (ShowWindow/Snap
    /// Assist/Win+Up), so Tender can then animate/resize it away from the
    /// native maximized state.
    Q_INVOKABLE void restoreWindowFromMaximize(QObject *window);
    /// Show a top-level helper window at an exact geometry (position set
    /// BEFORE show() so the first frame never flashes at the stale origin).
    Q_INVOKABLE void showTooltipAt(QObject *window, int x, int y, int w, int h);
    Q_INVOKABLE void hideTooltipWindow(QObject *window);
    Q_INVOKABLE void enterStandby();
    Q_INVOKABLE void exitStandby();
    Q_INVOKABLE void lockNow();
    Q_INVOKABLE bool standbyVisible() const { return m_standbyVisible; }
    Q_INVOKABLE bool dragOverlayVisible() const { return !m_dragOverlayMode.isEmpty(); }
    QString dragOverlayText() const;
    QString dragOverlayAction() const { return m_dragOverlayAction; }
    bool dragOverlayTrash() const { return m_dragOverlayTrash; }
    Q_INVOKABLE bool desktopDragShouldStartNative() const;
    Q_INVOKABLE QString desktopDragActionModifier() const;
    Q_INVOKABLE void openDynForImage(const QString &path);
    void setNoDesktopLayer(bool disabled) { m_noDesktopLayer = disabled; }
    void showDesktopForCli();
    FilePickerService *filePickerService() const { return m_picker; }
    FileTransferService *transferService() const { return m_transfer; }
    bool startPickerIpc(const QString &serverName, QString *error = nullptr);
    void stopPickerIpc();
    bool pickerBusy() const;
    Q_INVOKABLE void openPicker(const QString &mode, const QString &filter = QString(),
                                const QString &startDir = QString(),
                                const QString &requester = QString(),
                                const QString &suggestedName = QString());
    Q_INVOKABLE void showTransferWindow();
    Q_INVOKABLE void closeTransferWindow();
    Q_INVOKABLE void minimizeTransferWindow();
    Q_INVOKABLE void finishHideTransferWindow();
    Q_INVOKABLE void openTransferFromNotification();
    Q_INVOKABLE void hideTransferToast();
    Q_INVOKABLE void finishHidePicker();
    Q_INVOKABLE void seedDemoTransfer();
    QString fileWindowTitle() const;
    bool hotkeyExplorerEnabled() const;
    bool hotkeyClipboardEnabled() const;
    ClipboardService *clipboardService() const { return m_clipboard; }
    void showClipboardPanel();
    Q_INVOKABLE void toggleClipboardPanel();
    Q_INVOKABLE void closeClipboardPanel();
    Q_INVOKABLE void finishHideClipboardPanel();
    Q_INVOKABLE void pasteClipboardItem(const QString &id);
    Q_INVOKABLE void openFileWindow(const QString &path = QString(), const QString &select = QString());
    Q_INVOKABLE void closeFileWindow(QObject *window = nullptr);
    Q_INVOKABLE void finishCloseFileWindow(QObject *window = nullptr);
    Q_INVOKABLE QRect screenAvailableGeometry(int x, int y) const;
    Q_INVOKABLE QPoint fileWindowCursorPos() const;
    Q_INVOKABLE QString dragActionModifier() const;
    Q_INVOKABLE void startFileDrag(QObject *window, const QStringList &paths,
                                   const QString &action = QString());
    QQuickWindow *findQmlWindow(const QString &objectName) const;
    bool filterNativeMessage(void *message, qintptr *result);
    Q_INVOKABLE void setHotkeyExplorerEnabled(bool value);
    Q_INVOKABLE void setHotkeyClipboardEnabled(bool value);
    Q_INVOKABLE void setFolderHandlerEnabled(bool enabled);
    Q_INVOKABLE void setRedirectWindowsEnabled(bool enabled);
    Q_INVOKABLE void setTakeoverFileDialogsEnabled(bool enabled);
    Q_INVOKABLE void setSelfHealEnabled(bool enabled);
    Q_INVOKABLE void reapplyFolderAssociation();
    Q_INVOKABLE void restoreFolderAssociation();
    /// Restore folder verb override on exit/session end; keeps the
    /// fileManager.folderHandler setting so the next start re-applies. Idempotent.
    void restoreFolderAssociationForExit();
    Q_INVOKABLE void setFeelTakeoverEnabled(bool enabled);
    Q_INVOKABLE void reapplyFeelTakeover();
    Q_INVOKABLE void restoreFeelTakeover();
    /// Restore media associations on exit/session end; keeps feel.takeover so
    /// the next start re-applies. Idempotent.
    void restoreFeelTakeoverForExit();
    bool feelTakeoverEnabled() const;
    QString feelTakeoverStatus() const;
    bool folderHandlerEnabled() const;
    bool redirectWindowsEnabled() const;
    bool takeoverFileDialogsEnabled() const;
    bool selfHealEnabled() const;
    QString assocStatus() const;
    void setNoFolderRedirect(bool disabled) { m_noFolderRedirect = disabled; }
    void runRedirectProbe(const QString &target, const QString &outFile);

    QString accentName() const;
    QString themeMode() const;
    bool darkTheme() const;
    QString accentColor() const;
    QString onAccentColor() const;
    bool reducedMotion() const;
    QVariantList accentList() const;
    QVariantList apps() const;
    QVariantList windows() const;
    QVariantList switcherItems() const { return m_switcherItems; }
    int switcherIndex() const { return m_switcherIndex; }
    QString switcherMode() const { return m_switcherMode; }
    QVariantList snapAssistItems() const { return m_snapAssistItems; }
    int snapAssistIndex() const { return m_snapAssistIndex; }
    QString page() const { return m_page; }
    int pageDirection() const { return m_pageDirection; }
    bool flyoutClosing() const { return m_flyoutClosing; }
    bool trayMenuClosing() const { return m_trayMenuClosing; }
    QVariantMap pageCover() const { return m_pageCover; }
    bool pageCoverActive() const { return m_pageCoverActive; }
    bool pageCoverOut() const { return m_pageCoverOut; }
    bool closeOnLaunch() const;
    bool fileManagerShowHidden() const;
    bool autostart() const;
    bool hotkeyStartEnabled() const;
    bool hotkeyCharmsEnabled() const;
    bool hotkeySettingsEnabled() const;
    bool hotkeyNotificationsEnabled() const;
    bool mediaKeysEnabled() const;
    bool replaceWindowsAutoLock() const;
    bool standbyEnabled() const;
    QString windowsAutoLockStatus() const { return m_windowsAutoLockStatus; }
    bool startClosing() const { return m_startClosing; }
    bool charmsClosing() const { return m_charmsClosing; }
    bool notificationCenterClosing() const { return m_notificationCenterClosing; }
    bool switcherAltTabEnabled() const;
    bool switcherWinTabEnabled() const;
    bool switcherThumbnailsEnabled() const;
    QString taskbarMode() const;
    QVariantList pinnedApps() const;
    QVariantList startPinnedApps() const;
    QStringList startCardOrder() const;
    QStringList trayOrder() const;
    QStringList startCardLayout() const;
    void setStartCardLayout(const QStringList &layout);
    QStringList startAppOrder() const;
    void setStartAppOrder(const QStringList &order);
    QVariantList fileResults() const;
    bool fileSearchBusy() const;
    bool fileSearchAvailable() const;
    QString fileSearchStatus() const;
    QString flyoutPage() const { return m_flyoutPage; }
    QString trayMenuKind() const { return m_trayMenuKind; }
    QString trayMenuPayload() const { return m_trayMenuPayload; }
    bool notifyTakeover() const;
    bool soundEnabled() const;
    bool notifyBusy() const;
    QString notifyError() const;
    bool batteryTakeover() const;
    int batteryLowThreshold() const;
    int batteryLowThresholdMin() const;
    QString batteryAlertError() const;
    QVariantList notifications() const;
    QVariantList notificationHistory() const;
    bool hotkeyRunEnabled() const;
    bool hotkeyTaskMgrEnabled() const;
    QVariantList taskManagerTasks() const;
    int taskManagerCpu() const;
    int taskManagerMemoryUsedMb() const;
    int taskManagerMemoryTotalMb() const;
    QString taskManagerError() const;
    QVariantList stateEntries() const;
    QVariantList statePresets() const;
    QString stateError() const;
    Q_INVOKABLE bool addState(const QString &date, const QString &title, const QString &state);
    Q_INVOKABLE bool updateState(const QString &id, const QString &date, const QString &title,
                                 const QString &state);
    Q_INVOKABLE bool removeState(const QString &id);
    Q_INVOKABLE bool moveState(const QString &id, int delta);
    Q_INVOKABLE bool pinState(const QString &id);
    Q_INVOKABLE void openStatePage() { openPage(QStringLiteral("states")); }
    QVariantList routines() const;
    QString routineError() const;
    Q_INVOKABLE bool addRoutine(const QString &title, const QString &time, const QString &repeat,
                                const QString &date, const QVariantList &days, bool skipNext = false);
    Q_INVOKABLE bool updateRoutine(const QString &id, const QString &title, const QString &time,
                                   const QString &repeat, const QString &date,
                                   const QVariantList &days, bool skipNext = false);
    Q_INVOKABLE bool removeRoutine(const QString &id);
    Q_INVOKABLE bool setRoutineDone(const QString &id, bool done);
    Q_INVOKABLE bool completeReminder(const QString &routineId);
    Q_INVOKABLE bool snoozeReminder(const QString &routineId, int minutes);
    Q_INVOKABLE bool skipNextReminder(const QString &routineId);
    Q_INVOKABLE bool dismissMissedReminder(const QString &routineId);
    QVariantList runCandidates() const;
    QString runHintMode() const;
    QString runHintText() const;
    QString runError() const;
    QString runQuery() const;
    QString version() const;
    QString qtVersion() const;
    int doubleClickInterval() const;

    Q_INVOKABLE void hideStart();
    /// Animated hide; restoreForeground=false when launching an app so the
    /// previously focused window does not steal focus back from the launch.
    void hideStartAnimated(bool restoreForeground);
    Q_INVOKABLE void toggleStart();
    Q_INVOKABLE void finishHideStart();
    Q_INVOKABLE void launchApp(const QString &appId);
    Q_INVOKABLE QVariantList searchApps(const QString &query);
    Q_INVOKABLE void searchFiles(const QString &query);
    Q_INVOKABLE void openFileResult(const QString &path);
    Q_INVOKABLE void openFileLocation(const QString &path);
    Q_INVOKABLE void openWebSearch(const QString &query);
    Q_INVOKABLE void charmsAction(const QString &action);
    Q_INVOKABLE void dismissCharms() { hideCharms(true); }
    Q_INVOKABLE void finishHideCharms();
    Q_INVOKABLE void toggleNotificationCenter();
    Q_INVOKABLE void closeNotificationCenter();
    Q_INVOKABLE void finishNotificationCenterClose();
    Q_INVOKABLE void activateNotificationHistory(const QString &key);
    Q_INVOKABLE void dismissNotificationHistory(const QString &key);
    Q_INVOKABLE void clearNotificationHistory();
    Q_INVOKABLE void closePage();
    Q_INVOKABLE void pageBack();
    Q_INVOKABLE void openFeel(const QString &path = QString());
    Q_INVOKABLE void closeFeelWindow(QObject *window = nullptr);
    Q_INVOKABLE void finishCloseFeelWindow(QObject *window = nullptr);
    Q_INVOKABLE void finishPageBack();
    Q_INVOKABLE void setAccent(const QString &name);
    Q_INVOKABLE void setThemeMode(const QString &mode);
    Q_INVOKABLE void setReducedMotion(bool value);
    Q_INVOKABLE void setCloseOnLaunch(bool value);
    Q_INVOKABLE void setFileManagerShowHidden(bool value);
    Q_INVOKABLE void setAutostart(bool value);
    Q_INVOKABLE void setHotkeyStartEnabled(bool value);
    Q_INVOKABLE void setHotkeyCharmsEnabled(bool value);
    Q_INVOKABLE void setHotkeySettingsEnabled(bool value);
    Q_INVOKABLE void setHotkeyNotificationsEnabled(bool value);
    Q_INVOKABLE void setMediaKeysEnabled(bool value);
    Q_INVOKABLE void setReplaceWindowsAutoLock(bool enabled);
    Q_INVOKABLE void setStandbyEnabled(bool enabled);
    Q_INVOKABLE void setSwitcherAltTab(bool value);
    Q_INVOKABLE void setSwitcherWinTab(bool value);
    Q_INVOKABLE void setSwitcherThumbnails(bool value);
    Q_INVOKABLE void setTaskbarMode(const QString &mode);
    Q_INVOKABLE void setNotifyTakeover(bool enabled);
    Q_INVOKABLE void setSoundEnabled(bool enabled);
    Q_INVOKABLE void previewSound(const QString &kind);
    Q_INVOKABLE void activateNotification(uint id);
    Q_INVOKABLE void dismissNotification(uint id);
    Q_INVOKABLE void hideNotification(uint id);
    Q_INVOKABLE void activateAwayNotification(const QString &key);
    Q_INVOKABLE void hideAwayNotification(const QString &key);
    Q_INVOKABLE void setAwayViewingSession(const QString &sessionId);
    Q_INVOKABLE void activateCaptureNotification();
    Q_INVOKABLE void dismissCaptureToast();
    Q_INVOKABLE void showTestNotification();
    Q_INVOKABLE void setBatteryTakeover(bool enabled);
    Q_INVOKABLE void setBatteryLowThreshold(int threshold);
    Q_INVOKABLE void testBatteryNotification();
    Q_INVOKABLE void openSystemSettings(const QString &section);
    void updateBatteryState(bool present, bool acConnected, bool charging, int percent);
    void showBatterySimulation(int percent);
    Q_INVOKABLE void setHotkeyRunEnabled(bool enabled);
    Q_INVOKABLE void setHotkeyTaskMgrEnabled(bool enabled);
    Q_INVOKABLE bool endTask(int pid);
    Q_INVOKABLE void showRun(const QString &initialQuery = QString());
    Q_INVOKABLE void closeRun();
    Q_INVOKABLE void setRunQuery(const QString &query);
    Q_INVOKABLE void browseRunHistory(int delta);
    Q_INVOKABLE bool runSelectedCandidate();
    Q_INVOKABLE bool runRawInput(const QString &text, bool asAdmin);
    Q_INVOKABLE void switcherMove(int dx, int dy);
    Q_INVOKABLE void switcherStep(int delta);
    Q_INVOKABLE void switcherSelect(int index);
    Q_INVOKABLE void switcherCommit();
    Q_INVOKABLE void switcherCancel();
    Q_INVOKABLE void showSnapAssist(QObject *sourceWindow, const QString &direction);
    Q_INVOKABLE void snapAssistMove(int delta);
    Q_INVOKABLE void snapAssistSelect(int index);
    Q_INVOKABLE void snapAssistCommit();
    Q_INVOKABLE void snapAssistCancel();
    Q_INVOKABLE bool undoDesktopLastAction();
    Q_INVOKABLE void pinDroppedPathsToTaskbar(const QVariantList &items);
    Q_INVOKABLE bool canLockApp(const QString &appId) const;
    Q_INVOKABLE void taskbarWindowClicked(const QString &hwndStr);
    Q_INVOKABLE void activateTaskbarWindow(const QString &hwndStr);
    Q_INVOKABLE void cycleTaskbarWindow(int delta);
    Q_INVOKABLE bool isPinnedApp(const QString &appId) const;
    Q_INVOKABLE void togglePinnedApp(const QString &appId);
    Q_INVOKABLE bool isStartPinnedApp(const QString &appId) const;
    Q_INVOKABLE void toggleStartPinnedApp(const QString &appId);
    Q_INVOKABLE void moveStartPinnedApp(const QString &appId, int toIndex);
    Q_INVOKABLE bool canOpenAppLocation(const QString &appId) const;
    Q_INVOKABLE void openAppLocation(const QString &appId);
    Q_INVOKABLE void toggleFlyout(const QString &page);
    Q_INVOKABLE void showFlyout(const QString &page);
    Q_INVOKABLE void showQuickFlyout(const QString &page);
    Q_INVOKABLE void closeFlyout();
    Q_INVOKABLE void finishFlyoutClose();
    Q_INVOKABLE void finishHideContextMenu();
    Q_INVOKABLE void showContextMenu(const QString &kind, const QString &payload, int globalX, int globalY);
    Q_INVOKABLE void toggleConnectivity(int globalX, int globalY);
    Q_INVOKABLE void hideContextMenu();
    Q_INVOKABLE void closeTaskbarWindow(const QString &hwndStr);
    Q_INVOKABLE void openSettings() { openPage(QStringLiteral("settings")); }
    Q_INVOKABLE void toggleTrayOverflow();
    void toggleTrayOverflowSync();
    Q_INVOKABLE void movePinnedApp(const QString &appId, int toIndex);
    Q_INVOKABLE void moveStartCard(const QString &cardId, int toIndex);
    Q_INVOKABLE void moveTrayItem(const QString &kind, int toIndex);
    Q_INVOKABLE bool lockApp(const QString &appId);
    Q_INVOKABLE void clearLockTrayAction();
    Q_INVOKABLE void quitNow();
    Q_INVOKABLE void moveTaskbarWindow(const QString &hwndStr, int toIndex);
    Q_INVOKABLE bool powerAction(const QString &action);
    Q_INVOKABLE void setTaskbarDrag(bool active);
    QRect primaryGeometryPublic() const { return primaryGeometry(); }
    Q_INVOKABLE int desktopSafeBottom() const;
    Q_INVOKABLE void requestQuit();

    void showStart();
    void showCharms();
    void hideCharms(bool restoreForeground = true);
    void showNotificationCenter();
    Q_INVOKABLE void openPage(const QString &name);
    Q_INVOKABLE void openPageFromCover(const QString &name, qreal x, qreal y, qreal w, qreal h,
                                       qreal radius, const QColor &color, const QString &title);
    Q_INVOKABLE void finishPageCoverIn();
    Q_INVOKABLE void finishPageCoverOut();
    void presentPage();
    void resetPageCover();
    void openUnlockForPath(const QString &path, const QString &actionHint = QString(),
                           const QString &dest = QString());
    Q_INVOKABLE void closeUnlockWindow(bool ok);
    void openAvatarCrop(const QString &path);
    Q_INVOKABLE bool applyAvatarCrop(double cxNorm, double cyNorm, double radiusNorm);
    Q_INVOKABLE void closeAvatarCrop();
    void showSwitcher(const QString &mode, bool backward);
    void handleSecondInstance(const QString &command);
    qreal settingsScrollY() const { return m_settingsScrollY; }
    void setSettingsScrollY(qreal value);
    QString settingsSection() const { return m_settingsSection; }
    void setSettingsSection(const QString &value);
    QString lockTrayAction() const { return m_lockTrayAction; }
    bool startVisible() const;
    int webSearchTick() const { return m_webSearchTick; }

signals:
    void settingsChanged();
    void windowsAutoLockChanged();
    void themeChanged();
    void appsChanged();
    void windowsChanged();
    void pinnedAppsChanged();
    void startPinnedAppsChanged();
    void startCardOrderChanged();
    void trayOrderChanged();
    void startCardLayoutChanged();
    void startAppOrderChanged();
    void fileResultsChanged();
    void fileSearchStateChanged();
    void notifyStateChanged();
    void batteryAlertChanged();
    void notificationsChanged();
    void captureToastDismissRequested();
    void runStateChanged();
    void taskManagerChanged();
    void taskManagerErrorChanged();
    void statesChanged();
    void routinesChanged();
    void flyoutChanged();
    void trayMenuChanged();
    void switcherChanged();
    void snapAssistChanged();
    void pageChanged();
    void pageCoverChanged();
    void flyoutClosingChanged();
    void trayMenuClosingChanged();
    void startClosingChanged();
    void startVisibleChanged();
    void webSearchTickChanged();
    void charmsClosingChanged();
    void notificationCenterClosingChanged();
    void focusSearchRequested();
    void quitRequested();
    void settingsScrollYChanged();
    void settingsSectionChanged();
    void lockTrayActionChanged();
    void fileWindowTitleChanged();
    void assocChanged();
    void feelTakeoverChanged();
    void dialogTakeoverChanged();
    void desktopIconsChanged();
    void dragOverlayChanged();
    void windowGeometryAnimationFinished(QObject *window);
    void pickerResult(const QString &requester, bool accepted, const QString &path);

private slots:
    void onHotkeyStart();
    void onHotkeyCharms();
    void onHotkeyNotifications();
    void onHotkeyShowDesktop();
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
    void enterShowDesktop();
    void leaveShowDesktop();
    void hideSwitcher();
    void updateThumbnails();
    void unregisterThumbnails();
    void hideSnapAssist(bool restoreSource);
    void updateSnapAssistThumbnails();
    void unregisterSnapAssistThumbnails();
    QQuickWindow *fileWindowForHwnd(quintptr hwnd) const;
    void seedPinnedDefaults();
    QVariantMap pinnedAppInfo(const QString &appId) const;
    void toggleFilePathPinned(const QString &path, const QString &where);
    void setFilePathPinned(const QString &path, const QString &where, bool pinOnly);
    void updateTaskbarVisibilityForFullscreen();
    void setTaskbarSuppressed(bool suppressed);
    void updateNotificationWindow();
    void playNotificationSound(SoundService::Kind kind);
    void onTransferTasksChanged();
    bool transferWindowMinimized() const;
    void registerTransferOwnWindow();
    void unregisterTransferOwnWindow();
    void updateTransferOwnWindowTitle();
    QString transferOwnWindowTitle() const;
    void consumeTransferNotification();
    QVariantMap transferNoticeItem() const;
    void onAwayPeerMessage(const QString &sessionId, const QString &messageId,
                           const QString &peerDeviceId, const QString &peerName,
                           const QString &text, const QString &via);
    void discardTransferResults();
    void updateRunWindowGeometry();
    void hideRunWindow(bool restoreForeground);
    void hideClipboardPanelInternal(bool restoreForeground);
    void closePageInternal(bool restoreForeground);
    void dismissTransientSurfaces();
    void updateLockWindowState();
    struct FileWindowEntry {
        QQuickWindow *window = nullptr;
        FileManagerService *service = nullptr;
        QQmlContext *context = nullptr;
    };
    void wireFileService(FileManagerService *svc);
    void ensureFeelWindow();
    void updateFileWindowTitleForService(FileManagerService *svc);
    FileWindowEntry *fileWindowEntryFor(QObject *windowObj);
    FileWindowEntry *fileWindowEntryForService(FileManagerService *svc) const;
    FileManagerService *activeFileService() const;
    void setActiveFileService(FileManagerService *svc);
    void updateSnapAvailability();
    bool anyFileWindowVisible() const;
    QQuickWindow *activeOrVisibleFileWindow() const;
    QQuickWindow *fileWindowForService(FileManagerService *svc) const;
    FileManagerService *fileServiceForWindow(QQuickWindow *window) const;
    QString initialFileWindowPath() const;
    void reloadOtherFileLocations(FileManagerService *except);
    void handlePathsMoved(const QString &oldPrefix, const QString &newPrefix);
    void handlePathsRemoved(const QString &removedPrefix);
    void rewriteStoredPaths(const QString &oldPrefix, const QString &newPrefix);
    void enableNativeSnapStyles(QQuickWindow *win);
    QAbstractNativeEventFilter *m_nativeFilter = nullptr;
    QSet<quintptr> m_fileWindowHwnds;
    void openPickerInternal(const QString &mode, const QString &filter, const QString &startDir,
                            const QString &requester, const QString &context,
                            const QString &suggestedName = QString(),
                            const QRect &ownerRect = QRect(),
                            const QString &title = QString(),
                            const QString &defaultExtension = QString(),
                            bool multi = false);
    void handlePickerResult(bool accepted, const QString &path);
    void handlePickerResultMany(const QStringList &paths);
    void handlePickerIpcRequest(const PickerIpcRequest &request);
    void updateShellWatcher();
    void updateDialogWatcher();
    void beginExternalDialogTakeover(quintptr hwnd, quint32 pid, const QString &kind);
    void onExternalDialogShown(quintptr hwnd, const QString &filter);
    void finishExternalDialog(bool accepted, const QString &path);
    void completeExternalDialog();
    void abortExternalDialogTakeover();
    void ensureDialogShieldWindow();
    void showDialogShield();
    void hideDialogShield();
    void guardExternalDialogFocus();
    void pollExternalDialogClose();
    void reconcileFolderAssociation();
    void reconcileFeelTakeover();
    bool lockActive() const;
    void applyTheme();
    void createTray();
    void updateTrayIcon();
    QIcon makeTrayIcon() const;
    QIcon makeTenderWindowIcon() const;
    QIcon makeFeelWindowIcon() const;
    QIcon makeTransferWindowIcon() const;
    void applyTenderWindowIcons();
    void requestLockTrayAction(const QString &action);
    static int switcherSlots(int count, int screenHeight);
    static LRESULT CALLBACK mouseHookProc(int nCode, WPARAM wParam, LPARAM lParam);
    void installClickAwayHook();
    void uninstallClickAwayHook();
    void updateClickAwayHook();
    void handleGlobalMouseDown(int x, int y);
    static ShellController *s_clickAwayTarget;

    Settings *m_settings = nullptr;
    AppRegistry *m_registry = nullptr;
    EverythingSearch *m_fileSearch = nullptr;
    NotificationService *m_notifyService = nullptr;
    BatteryAlertService *m_batteryAlert = nullptr;
    RunService *m_runService = nullptr;
    TaskManagerService *m_taskManager = nullptr;
    StateService *m_states = nullptr;
    RoutineService *m_routines = nullptr;
    LockService *m_lock = nullptr;
    WallpaperService *m_wallpaper = nullptr;
    UnlockService *m_unlock = nullptr;
    UsageService *m_usage = nullptr;
    CaptureService *m_capture = nullptr;
    CursorService *m_cursor = nullptr;
    MagnifierService *m_magnifier = nullptr;
    bool m_noCursorLayer = false;
    bool m_forceCursorApplyTest = false;
    NearbyTransferService *m_nearby = nullptr;
    AwayService *m_away = nullptr;
    UpdateService *m_update = nullptr;
    FeelService *m_feel = nullptr;
    ClipboardService *m_clipboard = nullptr;
    QQuickWindow *m_feelWindow = nullptr;
    quintptr m_feelWindowHwnd = 0;
    QRect m_feelNormalGeometry;
    QList<QQuickWindow *> m_captureOverlays;
    quint64 m_captureOverlayEpoch = 0;
    QList<QQuickWindow *> m_captureFrames;
    int m_captureToastSerial = 0;
    bool m_captureBarDragging = false;
    QPoint m_captureBarDragOffset;
    FileManagerService *m_file = nullptr; // fallback for the global `File` context before any window exists
    FileManagerService *m_desktopUndo = nullptr; // desktop-initiated task undo stack (Ctrl+Z on desktop)
    QPointer<FileManagerService> m_activeFile; // service of the active/last active file window
    QList<FileWindowEntry> m_fileWindows;
    bool m_syncingFileLocations = false;
    QHash<int, QPointer<FileManagerService>> m_taskFileOrigin;
    QPointer<FileManagerService> m_lastCompletedFileService;
    QSet<int> m_pickerTransferTasks;
    QPointer<FilePickerService> m_lastCompletedPicker;
    QPointer<FileManagerService> m_pickerFileOrigin;
    FilePickerService *m_picker = nullptr;
    PickerIpcService *m_pickerIpc = nullptr;
    quintptr m_pickerApiOwnerHwnd = 0;
    FileTransferService *m_transfer = nullptr;
    DesktopIconService *m_desktop = nullptr;
    DesktopShellHost *m_desktopHost = nullptr;
    std::unique_ptr<FolderAssociation> m_folderAssoc;
    std::unique_ptr<MediaAssociation> m_mediaAssoc;
    FileShellWatcher *m_shellWatcher = nullptr;
    ShellChangeWatcher *m_shellChange = nullptr;
    FileDialogWatcher *m_dialogWatcher = nullptr;
    QTimer m_assocTimer;
    bool m_noFolderRedirect = false;
    bool m_redirectProbeDone = false;
    QElapsedTimer m_redirectProbeTimer;
    IconStore *m_icons = nullptr;
    WindowTracker *m_tracker = nullptr;
    HotkeyHook *m_hook = nullptr;
    QQmlApplicationEngine *m_engine = nullptr;

    QQuickWindow *m_startWindow = nullptr;
    QQuickWindow *m_charmsWindow = nullptr;
    QQuickWindow *m_switcherWindow = nullptr;
    QQuickWindow *m_snapAssistWindow = nullptr;
    QVariantList m_snapAssistItems;
    int m_snapAssistIndex = 0;
    quintptr m_snapAssistSourceHwnd = 0;
    QRect m_snapAssistOppositeRect;
    QTimer m_snapAssistTimer;
    QTimer m_snapAssistFocusTimer;
    bool m_snapAssistHadFocus = false;
    int m_snapAssistFocusRetries = 0;
    QList<HTHUMBNAIL> m_snapAssistThumbnails;
    QQuickWindow *m_pageWindow = nullptr;
    QQuickWindow *m_taskbarWindow = nullptr;
    QQuickWindow *m_galleryWindow = nullptr;
    QQuickWindow *m_flyoutWindow = nullptr;
    QQuickWindow *m_trayMenuWindow = nullptr;
    QQuickWindow *m_notifyWindow = nullptr;
    QQuickWindow *m_notificationCenterWindow = nullptr;
    QQuickWindow *m_runWindow = nullptr;
    QQuickWindow *m_clipboardWindow = nullptr;
    bool m_clipboardHadFocus = false;
    bool m_clipboardPasting = false;
    QQuickWindow *m_unlockWindow = nullptr;
    QPoint m_unlockSavedPos;
    bool m_unlockHasSavedPos = false;
    QQuickWindow *m_avatarCropWindow = nullptr;
    QString m_avatarCropPath;
    QQuickWindow *m_pickerWindow = nullptr;
    void *m_dialogShieldHwnd = nullptr;
    QQuickWindow *m_transferWindow = nullptr;
    QPoint m_transferSavedPos;
    bool m_transferHasSavedPos = false;
    QString m_transferNoticeState; // "" | "running" | "done"
    QVariantList m_awayNotifications; // transient toasts for incoming Away messages
    QString m_awayViewingSession;     // chat session currently open in AwayPage detail
    QString m_transferSummary;
    qint64 m_transferNoticeTimestamp = 0;
    bool m_transferToastVisible = false;
    bool m_transferOwnRegistered = false;
    QString m_transferOwnTitle;
    QQuickWindow *m_desktopWindow = nullptr;
    QQuickWindow *m_dragOverlayWindow = nullptr;
    QQuickWindow *m_snapPreviewWindow = nullptr;
    QQuickWindow *m_standbyWindow = nullptr;
    QTimer m_standbyIdleTimer;
    QTimer m_standbyWakeTimer;
    bool m_standbyVisible = false;
    // The idle-lock threshold was reached while the standby curtain was up:
    // keep the screen black and arm the lock so the next input reveals the
    // lock screen instead of exiting standby by itself.
    bool m_standbyLockPending = false;
    // Set when standby was entered from a physical hotkey chord: wait until
    // Win/Shift/L are released, then re-baseline the input tick so the
    // release itself is not mistaken for a wake event.
    bool m_standbyWaitHotkeyRelease = false;
    qint64 m_standbyEnterMs = 0;
    qint64 m_idleLockEnterMs = 0;
    DWORD m_standbyInputTick = 0;
    POINT m_standbyCursorPos{0, 0};
    bool m_savedScreenSaverActive = false;
    BOOL m_prevScreenSaverActive = FALSE;
    void onStandbyIdleTick();
    void onStandbyWakeTick();
    void enterIdleLock();
    bool idleLockSkip();
    void updateUsagePause();
    void disableWindowsScreensaver();
    void restoreWindowsScreensaver();
    void applyWindowsAutoLockSetting(bool interactive);
    void refreshWindowsAutoLockStatus(const QString &extra = QString());
    bool applyConsoleLock(int ac, int dc, QString *error, bool *cancelled);
    QString m_windowsAutoLockStatus;
    QString m_pickerRequester;
    QString m_pickerContext;
    bool m_pickerMulti = false;
    quintptr m_externalDialogHwnd = 0;
    quint32 m_externalDialogPid = 0;
    QString m_externalDialogKind;
    qint64 m_externalDialogDeadline = 0;
    QTimer m_externalFocusTimer;
    QTimer m_externalCloseTimer;
    bool m_runHiding = false;

    QSystemTrayIcon *m_tray = nullptr;
    AppBar *m_appBar = nullptr;
    void *m_clickAwayHook = nullptr;
    QTimer m_guardTimer;
    QTimer m_themeTimer;
    QTimer m_flyoutAutoHideTimer;
    QTimer m_fullscreenTimer;
    QVariantAnimation *m_notifyAnim = nullptr;
    bool m_taskbarSuppressed = false;
    bool m_appliedDark = true;
    bool m_startClosing = false;
    bool m_startRestoreForeground = true;
    int m_webSearchTick = 0;
    bool m_charmsClosing = false;
    bool m_charmsRestoreForeground = false;
    bool m_notificationCenterClosing = false;

    HWND m_prevForeground = nullptr;

    bool m_showDesktopActive = false;
    QString m_showDesktopPage;
    bool m_showDesktopPickerVisible = false;
    bool m_showDesktopTransferVisible = false;
    bool m_showDesktopUnlockVisible = false;
    bool m_showDesktopAvatarCropVisible = false;
    QList<HWND> m_showDesktopMinimized;
    HWND m_showDesktopPrevForeground = nullptr;
    QQuickWindow *m_showDesktopFocusWindow = nullptr;

    QString m_page;
    int m_pageDirection = 1;
    bool m_pageCoverActive = false;
    bool m_pageCoverOut = false;
    bool m_pageFromCover = false;
    QString m_pageCoverPage;
    QVariantMap m_pageCover;
    QStringList m_pageBackStack;
    bool m_pageBackPending = false;
    bool m_pageBackShowStart = false;
    void beginPageExit(bool showStartAfter);
    bool enableDesktopLayer(bool persistSetting);
    void disableDesktopLayer(bool persistSetting);
    void applyDesktopLayerGeometry();
    void startFileDragFrom(QObject *source, const QStringList &paths, const QString &action);
    void updateDragOverlayState();
    void positionDragOverlayWindow();
    void finishDragOverlay();
    bool m_noDesktopLayer = false;
    QTimer m_dragOverlayTimer;
    QString m_dragOverlayMode; // "" | "own" | "external"
    QString m_dragOverlayAction = QStringLiteral("move");
    QString m_dragOverlayTarget;
    bool m_dragOverlayTrash = false;
    QString m_switcherMode;
    QString m_flyoutPage;
    QString m_trayMenuKind;
    QString m_trayMenuPayload;
    bool m_flyoutQuick = false;
    bool m_flyoutClosing = false;
    bool m_trayMenuClosing = false;
    bool m_trayToggleBusy = false;
    QVariantList m_switcherItems;
    int m_switcherIndex = 0;
    QList<HTHUMBNAIL> m_thumbnails;

    bool m_shutdown = false;
    bool m_folderAssocApplied = false;
    bool m_mediaAssocApplied = false;
    qreal m_settingsScrollY = 0;
    QString m_settingsSection = QStringLiteral("appearance");
    QString m_lockTrayAction;
};
