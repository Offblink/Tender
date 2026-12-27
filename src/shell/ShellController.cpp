#include "shell/ShellController.h"

#include "core/AppRegistry.h"
#include "core/EverythingSearch.h"
#include "core/MetroTokens.h"
#include "core/NotificationService.h"
#include "core/BatteryAlertService.h"
#include "core/RunService.h"
#include "core/TaskManagerService.h"
#include "core/StateService.h"
#include "core/RoutineService.h"
#include "core/IdleLockPolicy.h"
#include "core/LockService.h"
#include "core/WallpaperService.h"
#include "core/UnlockService.h"
#include "core/UsageService.h"
#include "core/CaptureLog.h"
#include "core/CaptureService.h"
#include "core/CursorService.h"
#include "core/MagnifierService.h"
#include "core/NearbyTransferService.h"
#include "core/AwayService.h"
#include "core/FeelService.h"
#include "core/FileManagerService.h"
#include "core/FilePickerService.h"
#include "core/PickerIpcService.h"
#include "core/FileTransferService.h"
#include "core/FolderAssociation.h"
#include "core/MediaAssociation.h"
#include "core/FileShellWatcher.h"
#include "core/ShellChangeWatcher.h"
#include "core/FileDialogWatcher.h"
#include "core/DesktopIconService.h"
#include "core/DesktopShellHost.h"
#include "core/WindowRaise.h"
#include "core/TrayProbe.h"
#include "core/IconProvider.h"
#include "core/Settings.h"
#include "core/WindowTracker.h"
#include "shell/AppBar.h"
#include "shell/HotkeyHook.h"
#include "shell/NativeTaskbar.h"

#include <combaseapi.h>
#include <roapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <winstring.h>

#include <QAbstractAnimation>
#include <QAbstractNativeEventFilter>
#include <QVariantAnimation>
#include <QApplication>
#include <QCoreApplication>
#include <QCursor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDrag>
#include <QEasingCurve>
#include <QMimeData>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QStyleHints>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPointer>
#include <QPolygonF>
#include <QPropertyAnimation>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickWindow>
#include <QScreen>
#include <QWindow>
#include <QQmlEngine>
#include <QSettings>
#include <QScreen>
#include <QSet>
#include <QSystemTrayIcon>
#include <QUrl>
#include <QVariantMap>

#include <functional>

namespace {

// FileWindow is a frameless WS_POPUP window. Adding WS_THICKFRAME /
// WS_MAXIMIZEBOX / WS_SYSMENU makes Windows treat it as a snappable window
// (listed in native Snap Assist); WM_NCCALCSIZE is swallowed so the native
// frame never appears and QML keeps drawing the whole surface.
class TenderNativeEventFilter : public QAbstractNativeEventFilter
{
public:
    explicit TenderNativeEventFilter(ShellController *controller)
        : m_controller(controller)
    {
    }
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override
    {
        Q_UNUSED(eventType);
        return m_controller && m_controller->filterNativeMessage(message, result);
    }

private:
    ShellController *m_controller = nullptr;
};

bool shellLaunchPath(const QString &file, const QString &params, DWORD *pidOut)
{
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = L"open";
    const std::wstring wfile = file.toStdWString();
    const std::wstring wparams = params.toStdWString();
    sei.lpFile = wfile.c_str();
    sei.lpParameters = params.isEmpty() ? nullptr : wparams.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei))
        return false;
    if (sei.hProcess) {
        if (pidOut)
            *pidOut = GetProcessId(sei.hProcess);
        CloseHandle(sei.hProcess);
    }
    return true;
}

void forceForeground(QWindow *window)
{
    if (!window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    else
        ShowWindow(hwnd, SW_SHOW);
    const HWND fg = GetForegroundWindow();
    const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    const DWORD curThread = GetCurrentThreadId();
    const bool attached = fgThread && fgThread != curThread
        && AttachThreadInput(curThread, fgThread, TRUE);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    if (GetForegroundWindow() != hwnd)
        SwitchToThisWindow(hwnd, TRUE);
    if (attached)
        AttachThreadInput(curThread, fgThread, FALSE);
    // Background processes are often denied SetForegroundWindow (Win+E/Win+R
    // arrive through the keyboard hook). For normal windows, a brief topmost
    // round-trip reliably raises them above the current foreground window;
    // topmost Tender windows (Start/taskbar) must keep their WS_EX_TOPMOST.
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (!(exStyle & WS_EX_TOPMOST)) {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetForegroundWindow(hwnd);
    }
    window->requestActivate();
}

QEasingCurve metroCurve()
{
    QEasingCurve curve(QEasingCurve::BezierSpline);
    curve.addCubicBezierSegment(QPointF(0.1, 0.9), QPointF(0.2, 1.0), QPointF(1.0, 1.0));
    return curve;
}

bool enableShutdownPrivilege()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return false;
    LUID luid{};
    bool ok = false;
    if (LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &luid)) {
        TOKEN_PRIVILEGES tp{};
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Luid = luid;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        ok = AdjustTokenPrivileges(token, FALSE, &tp, sizeof(tp), nullptr, nullptr) != FALSE
            && GetLastError() == ERROR_SUCCESS;
    }
    CloseHandle(token);
    return ok;
}

bool isFullscreenOnMonitor(HWND window, HMONITOR monitor)
{
    if (!window || !IsWindow(window) || !IsWindowVisible(window) || IsIconic(window))
        return false;
    if (winutil::isWindowOurs(window))
        return false;
    const QString cls = winutil::windowClass(window);
    if (cls == QStringLiteral("Progman") || cls == QStringLiteral("WorkerW")
        || cls == QStringLiteral("Shell_TrayWnd")
        || cls == QStringLiteral("Shell_SecondaryTrayWnd")
        || cls == QStringLiteral("TopLevelWindowForOverflowXamlIsland"))
        return false;
    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))
        && cloaked)
        return false;
    // 注意：Chromium/Edge 的 HTML5 视频全屏会同时置 WS_MAXIMIZE（IsZoomed 为真），
    // 所以不能仅凭 IsZoomed 排除；普通最大化窗口的工作区不覆盖任务栏，下面的 covers 判定会挡住它。
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!monitor || !GetMonitorInfoW(monitor, &mi))
        return false;
    RECT bounds{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds)))
        || bounds.right <= bounds.left || bounds.bottom <= bounds.top) {
        if (!GetWindowRect(window, &bounds))
            return false;
    }
    constexpr int tolerance = 2;
    const RECT &screen = mi.rcMonitor;
    const bool covers = bounds.left <= screen.left + tolerance
        && bounds.top <= screen.top + tolerance
        && bounds.right >= screen.right - tolerance
        && bounds.bottom >= screen.bottom - tolerance;
    if (!covers)
        return false;
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    return (style & WS_POPUP) != 0 || (style & WS_CAPTION) != WS_CAPTION;
}

QPoint clampWindowPos(const QPoint &pos, const QRect &avail, int w, int h)
{
    const int maxX = qMax(avail.x(), avail.x() + avail.width() - w);
    const int maxY = qMax(avail.y(), avail.y() + avail.height() - h);
    return QPoint(qBound(avail.x(), pos.x(), maxX),
                  qBound(avail.y(), pos.y(), maxY));
}

} // namespace

ShellController::ShellController(Settings *settings, AppRegistry *registry, WindowTracker *tracker,
                                 HotkeyHook *hook, IconStore *icons, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_registry(registry)
    , m_tracker(tracker)
    , m_hook(hook)
    , m_icons(icons)
{
    applyTenderWindowIcons();
    connect(m_settings, &Settings::accentChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::hotkeyExplorerChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::themeModeChanged, this, [this]() {
        applyTheme();
        emit themeChanged();
    });
    connect(m_settings, &Settings::reducedMotionChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::hotkeyStartChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::hotkeyCharmsChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::hotkeySettingsChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::hotkeyNotificationsChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::hotkeyRunChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::hotkeyTaskMgrChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::mediaKeysEnabledChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::taskbarModeChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::taskbarModeChanged, this, &ShellController::applyTaskbarMode);
    connect(m_settings, &Settings::autostartChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::closeOnLaunchChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::switcherAltTabChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::switcherWinTabChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::switcherThumbnailsChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::notifyTakeoverChanged, this, &ShellController::notifyStateChanged);
    connect(m_settings, &Settings::soundEnabledChanged, this, &ShellController::settingsChanged);
    connect(m_settings, &Settings::pinnedAppsChanged, this, &ShellController::pinnedAppsChanged);
    connect(m_settings, &Settings::startPinnedAppsChanged, this,
            &ShellController::startPinnedAppsChanged);
    connect(m_settings, &Settings::startCardOrderChanged, this,
            &ShellController::startCardOrderChanged);
    connect(m_settings, &Settings::trayOrderChanged, this, &ShellController::trayOrderChanged);
    connect(m_settings, &Settings::startCardLayoutChanged, this,
            &ShellController::startCardLayoutChanged);
    connect(m_settings, &Settings::startAppOrderChanged, this,
            &ShellController::startAppOrderChanged);

    m_fileSearch = new EverythingSearch(this);
    connect(m_fileSearch, &EverythingSearch::resultsChanged, this, &ShellController::fileResultsChanged);
    connect(m_fileSearch, &EverythingSearch::stateChanged, this,
            &ShellController::fileSearchStateChanged);

    m_notifyService = new NotificationService(m_settings, icons, this);
    connect(m_notifyService, &NotificationService::stateChanged, this, &ShellController::notifyStateChanged);
    connect(m_notifyService, &NotificationService::notificationsChanged, this, [this]() {
        emit notificationsChanged();
        updateNotificationWindow();
    });
    connect(m_notifyService, &NotificationService::historyChanged, this,
            &ShellController::notificationsChanged);

    m_batteryAlert = new BatteryAlertService(m_settings, this);
    connect(m_batteryAlert, &BatteryAlertService::lowBattery, this,
            [this](int percent, int threshold) {
                if (m_notifyService)
                    m_notifyService->injectBatteryNotification(percent, threshold);
                playNotificationSound(SoundService::Kind::BatteryLow);
            });
    connect(m_batteryAlert, &BatteryAlertService::changed, this,
            &ShellController::batteryAlertChanged);

    m_runService = new RunService(m_settings, this);
    connect(m_runService, &RunService::candidatesChanged, this, [this]() {
        emit runStateChanged();
        if (m_runWindow && m_runWindow->isVisible())
            updateRunWindowGeometry();
    });
    connect(m_runService, &RunService::queryChanged, this, &ShellController::runStateChanged);
    connect(m_runService, &RunService::errorChanged, this, [this]() {
        emit runStateChanged();
        if (m_runWindow && m_runWindow->isVisible())
            updateRunWindowGeometry();
    });

    m_taskManager = new TaskManagerService(icons, this);
    connect(m_taskManager, &TaskManagerService::tasksChanged,
            this, &ShellController::taskManagerChanged);
    connect(m_taskManager, &TaskManagerService::errorChanged,
            this, &ShellController::taskManagerErrorChanged);

    m_states = new StateService(QString(), this);
    connect(m_states, &StateService::entriesChanged, this, &ShellController::statesChanged);
    m_routines = new RoutineService(QString(), this);
    connect(m_routines, &RoutineService::routinesChanged,
            this, &ShellController::routinesChanged);
    connect(m_routines, &RoutineService::remindersChanged, this, [this]() {
        emit notificationsChanged();
        updateNotificationWindow();
    });
    connect(m_routines, &RoutineService::reminderTriggered, this, [this]() {
        playNotificationSound(SoundService::Kind::Reminder);
    });
    m_routines->start();

    m_lock = new LockService(this);
    connect(m_lock, &LockService::overlayVisibleChanged, this,
            &ShellController::updateLockWindowState);
    connect(m_lock, &LockService::idleLockVisibleChanged, this,
            &ShellController::updateLockWindowState);
    connect(m_lock, &LockService::idleLockVisibleChanged, this, [this]() {
        const bool idleVisible = m_lock && m_lock->idleLockVisible();
        if (!idleVisible) {
            m_idleLockEnterMs = 0;
            if (!m_standbyVisible)
                SetThreadExecutionState(ES_CONTINUOUS);
        }
        updateUsagePause();
    });
    m_wallpaper = new WallpaperService(m_settings, this);
    m_unlock = new UnlockService(this);
    m_usage = new UsageService(m_settings, icons, this);
    m_capture = new CaptureService(m_settings, this);
    m_capture->setAccentColor(accentColor());
    m_cursor = new CursorService(m_settings, this);
    m_magnifier = new MagnifierService(m_settings, this);
    m_nearby = new NearbyTransferService(m_settings, this);
    m_nearby->setLockChecker([this]() { return lockActive(); });
    m_away = new AwayService(m_settings, this);
    m_away->setLockChecker([this]() { return lockActive(); });
    m_feel = new FeelService(m_settings, this);
    connect(m_feel, &FeelService::pickerRequested, this,
            [this](const QString &mode, const QString &filter, const QString &startDir,
                   const QString &requester) {
                openPicker(mode, filter, startDir, requester);
            });
    m_nearby->setHotspotBusyChecker([this]() {
        return m_away && (m_away->enabled() || m_away->listening() || m_away->hotspotActive());
    });
    m_away->setNearbyHotspotBusyChecker(
        [this]() { return m_nearby && m_nearby->hotspotInUse(); });
    connect(m_nearby, &NearbyTransferService::peersChanged, m_away, [this]() {
        if (m_away)
            m_away->refresh();
    });
    connect(m_capture, &CaptureService::overlayShowRequested, this,
            &ShellController::showCaptureOverlays);
    connect(m_capture, &CaptureService::overlayHideRequested, this,
            &ShellController::hideCaptureOverlays);
    connect(m_capture, &CaptureService::stateChanged, this,
            &ShellController::updateCaptureFrameWindows);
    connect(m_capture, &CaptureService::stateChanged, this,
            &ShellController::updateCaptureWindowExclusions);
    connect(m_capture, &CaptureService::recordingChanged, this,
            &ShellController::updateCaptureWindowExclusions);
    connect(m_capture, &CaptureService::toastChanged, this,
            &ShellController::updateCaptureWindowExclusions);
    connect(m_capture, &CaptureService::overlayFocusRequested, this, [this]() {
        if (!m_capture)
            return;
        const int idx = m_capture->primaryScreenIndex();
        if (QQuickWindow *ov = m_captureOverlays.value(idx))
            forceForeground(ov);
    });
    connect(m_capture, &CaptureService::toastRevealRequested, this,
            [this](const QString &folder, const QString &fileName) {
                if (!m_engine || lockActive() || folder.isEmpty()) {
                    if (folder.isEmpty())
                        return;
                    const QString target = QDir::toNativeSeparators(
                        QDir(folder).filePath(fileName));
                    const std::wstring params =
                        (QStringLiteral("/select,\"") + target + QStringLiteral("\""))
                            .toStdWString();
                    ShellExecuteW(nullptr, L"open", L"explorer.exe", params.c_str(), nullptr,
                                  SW_SHOWNORMAL);
                    return;
                }
                openFileWindow(folder, fileName);
            });
    connect(m_capture, &CaptureService::toastChanged, this, [this]() {
        if (m_capture && m_capture->toastVisible()) {
            ++m_captureToastSerial;
            playNotificationSound(m_capture->toastError()
                                      ? SoundService::Kind::CaptureError
                                      : SoundService::Kind::Capture);
        }
        emit notificationsChanged();
        updateNotificationWindow();
    });
    connect(m_capture, &CaptureService::toastDismissRequested, this,
            &ShellController::captureToastDismissRequested);
    connect(m_settings, &Settings::captureChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::cursorChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::magnifierChanged, this, &ShellController::onSettingsChanged);
    connect(m_settings, &Settings::accentChanged, this, [this]() {
        if (m_capture)
            m_capture->setAccentColor(accentColor());
    });

    m_file = new FileManagerService(icons, m_settings, this);
    m_desktopUndo = new FileManagerService(icons, m_settings, this);
    connect(m_desktopUndo, &FileManagerService::undoActionRequested, this,
            [this](const QString &kind, const QStringList &sources, const QString &destDir,
                   const QString &newName, bool permanent) {
                if (!m_transfer)
                    return;
                const int id = m_transfer->enqueueUndo(kind, sources, destDir, newName, permanent);
                if (id > 0)
                    m_taskFileOrigin.insert(id, m_desktopUndo);
            });
    m_activeFile = m_file;
    m_dragOverlayTimer.setInterval(16);
    connect(&m_dragOverlayTimer, &QTimer::timeout, this, [this]() {
        if (m_dragOverlayMode == QStringLiteral("own")) {
            const QString act = desktopDragActionModifier();
            if (act != m_dragOverlayAction) {
                m_dragOverlayAction = act;
                updateDragOverlayState();
            }
        }
        positionDragOverlayWindow();
    });

    m_folderAssoc = std::make_unique<FolderAssociation>(
        nullptr, QDir::toNativeSeparators(QCoreApplication::applicationFilePath()),
        FolderAssociation::defaultBackupFile());
    m_mediaAssoc = std::make_unique<MediaAssociation>(
        nullptr, QDir::toNativeSeparators(QCoreApplication::applicationFilePath()),
        MediaAssociation::defaultBackupFile());
    m_shellWatcher = new FileShellWatcher(this);
    m_shellWatcher->setRedirectHandler([this](const QString &path, const QString &select) -> bool {
        if (lockActive())
            return false;
        openFileWindow(path, select);
        return true;
    });
    m_shellChange = new ShellChangeWatcher(this);
    connect(m_shellChange, &ShellChangeWatcher::pathRenamed, this,
            [this](const QString &oldPath, const QString &newPath) {
                handlePathsMoved(oldPath, newPath);
            });
    connect(m_shellChange, &ShellChangeWatcher::pathRemoved, this,
            [this](const QString &path) { handlePathsRemoved(path); });
    m_assocTimer.setInterval(10 * 60 * 1000);
    connect(&m_assocTimer, &QTimer::timeout, this, [this]() {
        reconcileFolderAssociation();
        reconcileFeelTakeover();
    });

    m_picker = new FilePickerService(m_settings, this, m_icons);
    m_dialogWatcher = new FileDialogWatcher(this);
    connect(m_dialogWatcher, &FileDialogWatcher::dialogDetected, this,
            [this](quintptr hwnd, quint32 pid, const QString &kind) {
                beginExternalDialogTakeover(hwnd, pid, kind);
            });
    connect(m_dialogWatcher, &FileDialogWatcher::dialogShown, this,
            [this](quintptr hwnd, const QString &filter) { onExternalDialogShown(hwnd, filter); });
    connect(m_dialogWatcher, &FileDialogWatcher::dialogGone, this, [this](quintptr hwnd) {
        if (hwnd && hwnd == m_externalDialogHwnd) {
            if (m_picker && m_picker->active())
                m_picker->cancel();
            completeExternalDialog();
        }
    });
    m_externalFocusTimer.setInterval(30);
    connect(&m_externalFocusTimer, &QTimer::timeout, this,
            [this]() { guardExternalDialogFocus(); });
    m_externalCloseTimer.setInterval(30);
    connect(&m_externalCloseTimer, &QTimer::timeout, this,
            [this]() { pollExternalDialogClose(); });
    m_transfer = new FileTransferService(m_settings, this);
    connect(m_picker, &FilePickerService::picked, this,
            [this](const QString &path) { handlePickerResult(true, path); });
    connect(m_picker, &FilePickerService::pickedMany, this,
            [this](const QStringList &paths) { handlePickerResultMany(paths); });
    connect(m_picker, &FilePickerService::cancelled, this,
            [this]() { handlePickerResult(false, QString()); });
    connect(m_transfer, &FileTransferService::unlockRequested, this,
            [this](const QString &path, const QString &hint) { openUnlockForPath(path, hint); });
    connect(m_transfer, &FileTransferService::windowRequested, this, [this]() {
        // Minimized means "keep working in the background": never steal focus
        // or restore the window; the taskbar title updates via tasksChanged.
        if (m_transferWindow && transferWindowMinimized())
            return;
        showTransferWindow();
    });
    connect(m_transfer, &FileTransferService::closeWindowRequested, this, [this]() {
        if (!m_transferWindow)
            return;
        unregisterTransferOwnWindow();
        const bool minimized = transferWindowMinimized();
        if (!minimized && !m_transferWindow->isVisible())
            return;
        if (minimized || reducedMotion())
            m_transferWindow->hide();
        else
            QMetaObject::invokeMethod(m_transferWindow, "fadeOutToHide");
    });
    connect(m_transfer, &FileTransferService::tasksChanged, this,
            &ShellController::onTransferTasksChanged);
    connect(m_transfer, &FileTransferService::transferFinished, this,
            [this](const QStringList &selectNames, bool clearCut, bool wasDelete) {
                FileManagerService *svc = m_lastCompletedFileService.data();
                m_lastCompletedFileService.clear();
                if (svc)
                    svc->finishTransfer(selectNames, clearCut, wasDelete);
            });
    connect(m_transfer, &FileTransferService::taskCompleted, this,
            [this](int taskId, bool ok, const QString &kind, const QStringList &sources,
                   const QString &destDir, const QString &newName, bool permanent,
                   const QStringList &producedNames, const QStringList &producedPaths,
                   bool undoOrigin) {
                FileManagerService *origin = m_taskFileOrigin.take(taskId).data();
                m_lastCompletedFileService = origin;
                if (ok && !undoOrigin) {
                    if (kind == QStringLiteral("rename") && !sources.isEmpty()
                        && !producedPaths.isEmpty()) {
                        handlePathsMoved(sources.first(), producedPaths.first());
                    } else if (kind == QStringLiteral("move")) {
                        for (int i = 0; i < sources.size() && i < producedPaths.size(); ++i)
                            handlePathsMoved(sources.at(i), producedPaths.at(i));
                    } else if (kind == QStringLiteral("delete")) {
                        for (const QString &source : sources)
                            handlePathsRemoved(source);
                    }
                }
                if (ok && !undoOrigin && origin)
                    origin->recordUndoFromTask(kind, sources, destDir, newName, permanent,
                                               producedNames, producedPaths);
                if (m_desktop)
                    m_desktop->onTaskCompleted(kind, sources, destDir, newName, ok, producedPaths);
            });
    auto forwardPicker = [this](const QString &mode, const QString &filter,
                                const QString &startDir, const QString &requester) {
        openPickerInternal(mode, filter, startDir, requester, QString());
    };
    connect(m_lock, &LockService::pickerRequested, this, forwardPicker);
    connect(m_unlock, &UnlockService::pickerRequested, this, forwardPicker);
    connect(m_wallpaper, &WallpaperService::pickerRequested, this, forwardPicker);

    // Desktop icon layer (D1–D4).
    m_desktopHost = new DesktopShellHost(this);
    m_desktop = new DesktopIconService(m_settings, m_icons, this);
    connect(m_desktop, &DesktopIconService::openFolderRequested, this,
            [this](const QString &path) { openFileWindow(path); });
    connect(m_desktop, &DesktopIconService::revealRequested, this,
            [this](const QString &path, const QString &select) {
                openFileWindow(path, select);
            });
    connect(m_desktop, &DesktopIconService::pinRequested, this,
            [this](const QString &path, const QString &where) {
                if (where == QStringLiteral("quick")) {
                    if (FileManagerService *svc = activeFileService())
                        svc->toggleQuickAccessPin(path);
                    return;
                }
                toggleFilePathPinned(path, where);
            });
    connect(m_desktop, &DesktopIconService::lockAppRequested, this,
            [this](const QString &path) {
                if (!m_registry || path.isEmpty())
                    return;
                const QString appId = m_registry->appIdForPath(path);
                if (!appId.isEmpty())
                    lockApp(appId);
            });
    connect(m_desktop, &DesktopIconService::pickerRequested, this,
            [this](const QString &mode, const QString &filter, const QString &startDir,
                   const QString &requester, const QString &context) {
                openPickerInternal(mode, filter, startDir, requester, context);
            });
    connect(m_desktop, &DesktopIconService::transferRequested, this,
            [this](const QString &kind, const QStringList &sources, const QString &destDir,
                   bool permanent, bool clearClipboardAfter) {
                if (!m_transfer)
                    return;
                const int id = m_transfer->enqueueFromFileManager(
                    kind, sources, destDir, permanent, {}, clearClipboardAfter);
                if (id > 0 && m_desktopUndo)
                    m_taskFileOrigin.insert(id, m_desktopUndo);
            });
    connect(m_desktop, &DesktopIconService::renameRequested, this,
            [this](const QString &path, const QString &newName) {
                if (!m_transfer)
                    return;
                const int id = m_transfer->enqueueRename(path, newName);
                if (id > 0 && m_desktopUndo)
                    m_taskFileOrigin.insert(id, m_desktopUndo);
            });
    connect(m_desktop, &DesktopIconService::newFolderRequested, this,
            [this](const QString &dir) {
                if (!m_transfer)
                    return;
                const int id = m_transfer->enqueueNewFolder(dir, QString());
                if (id > 0 && m_desktopUndo)
                    m_taskFileOrigin.insert(id, m_desktopUndo);
            });
    connect(m_desktop, &DesktopIconService::hideLayerRequested, this,
            [this]() { setDesktopIconsEnabled(false); });
    connect(m_settings, &Settings::desktopIconsEnabledChanged, this,
            &ShellController::desktopIconsChanged);
    connect(m_settings, &Settings::desktopIconsAutoArrangeChanged, this,
            &ShellController::desktopIconsChanged);
    connect(m_settings, &Settings::desktopIconsShowRecycleBinChanged, this,
            &ShellController::desktopIconsChanged);
    connect(m_settings, &Settings::desktopIconsPagingEnabledChanged, this, [this]() {
        if (m_hook && m_settings)
            m_hook->setDesktopPagingEnabled(m_settings->desktopIconsPagingEnabled());
        emit desktopIconsChanged();
    });
    connect(m_settings, &Settings::desktopIconsStatusChanged, this,
            &ShellController::desktopIconsChanged);
    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        connect(screen, &QScreen::geometryChanged, this, [this]() { applyDesktopLayerGeometry(); });
        connect(screen, &QScreen::availableGeometryChanged, this, [this]() {
            if (m_desktop)
                m_desktop->relayout();
        });
    }

    connect(m_registry, &AppRegistry::appsChanged, this, &ShellController::appsChanged);
    connect(m_registry, &AppRegistry::appsChanged, this, [this]() {
        seedPinnedDefaults();
        emit pinnedAppsChanged();
        emit startPinnedAppsChanged();
    });
    connect(m_tracker, &WindowTracker::windowsChanged, this, &ShellController::windowsChanged);
    connect(m_tracker, &WindowTracker::windowsChanged, this,
            &ShellController::updateSnapAvailability);
    connect(m_tracker, &WindowTracker::foregroundChanged, this,
            &ShellController::updateTaskbarVisibilityForFullscreen);

    connect(m_hook, &HotkeyHook::magnifierCtrlDown, m_magnifier, [this]() {
        if (!lockActive())
            m_magnifier->onCtrlDown();
    });
    connect(m_hook, &HotkeyHook::magnifierCtrlUp, m_magnifier, &MagnifierService::onCtrlUp);
    connect(m_hook, &HotkeyHook::magnifierCtrlCancel, m_magnifier, &MagnifierService::cancel);
    connect(m_hook, &HotkeyHook::startTapped, this, &ShellController::onHotkeyStart);
    connect(m_hook, &HotkeyHook::charmsTapped, this, &ShellController::onHotkeyCharms);
    connect(m_hook, &HotkeyHook::notificationsTapped, this, &ShellController::onHotkeyNotifications);
    connect(m_hook, &HotkeyHook::settingsTapped, this, [this]() {
        if (!m_pageWindow || lockActive())
            return;
        if (m_page == QStringLiteral("settings") && m_pageWindow->isVisible()) {
            forceForeground(m_pageWindow);
            return;
        }
        openPage(QStringLiteral("settings"));
    });
    connect(m_hook, &HotkeyHook::desktopPageRequested, this, [this](const QString &cmd) {
        if (cmd == QStringLiteral("desktopPageNext"))
            desktopPageNext();
        else if (cmd == QStringLiteral("desktopPagePrev"))
            desktopPagePrev();
        else if (cmd.startsWith(QStringLiteral("desktopPage:")))
            desktopPageGo(cmd.mid(QStringLiteral("desktopPage:").length()).toInt());
    });
    connect(m_hook, &HotkeyHook::runTapped, this, [this]() { showRun(); });
    connect(m_hook, &HotkeyHook::explorerTapped, this, [this]() { openFileWindow(); });
    connect(m_hook, &HotkeyHook::showDesktopTapped, this, &ShellController::onHotkeyShowDesktop);
    connect(m_hook, &HotkeyHook::windowSnapRequested, this, [this](const QString &direction) {
        QQuickWindow *target = nullptr;
        const HWND fg = GetForegroundWindow();
        for (const FileWindowEntry &e : m_fileWindows) {
            if (!e.window || !e.window->isVisible())
                continue;
            const HWND h = reinterpret_cast<HWND>(e.window->winId());
            if (e.window->isActive() || (fg && h && (fg == h || GetAncestor(fg, GA_ROOT) == h))) {
                target = e.window;
                break;
            }
        }
        if (!target) {
            for (const FileWindowEntry &e : m_fileWindows) {
                if (e.window && e.window->isVisible()
                    && !(e.window->windowState() & Qt::WindowMinimized)) {
                    if (!target)
                        target = e.window;
                    else {
                        target = nullptr;
                        break;
                    }
                }
            }
        }
        if (!target && m_feelWindow && m_feelWindow->isVisible()
            && !(m_feelWindow->windowState() & Qt::WindowMinimized)) {
            const HWND fh = reinterpret_cast<HWND>(m_feelWindow->winId());
            if (m_feelWindow->isActive() || (fg && fh && (fg == fh || GetAncestor(fg, GA_ROOT) == fh)))
                target = m_feelWindow;
        }
        if (!target && m_feelWindow && m_feelWindow->isVisible()
            && !(m_feelWindow->windowState() & Qt::WindowMinimized)) {
            bool anyFileVisible = false;
            for (const FileWindowEntry &e : m_fileWindows) {
                if (e.window && e.window->isVisible()
                    && !(e.window->windowState() & Qt::WindowMinimized)) {
                    anyFileVisible = true;
                    break;
                }
            }
            if (!anyFileVisible)
                target = m_feelWindow;
        }
        if (!target && m_pickerWindow && m_pickerWindow->isVisible() && m_pickerWindow->isActive())
            target = m_pickerWindow;
        if (!target)
            return;
        if (target == m_feelWindow) {
            QVariant snapResult;
            const bool called = QMetaObject::invokeMethod(
                target, "snapWindow", Q_RETURN_ARG(QVariant, snapResult),
                Q_ARG(QVariant, direction));
            const QString snappedSide = called ? snapResult.toString() : QString();
            if (snappedSide == QStringLiteral("left") || snappedSide == QStringLiteral("right")) {
                QPointer<QQuickWindow> source = target;
                const QString dir = snappedSide;
                QTimer::singleShot(150, this, [this, source, dir]() {
                    if (source && source->isVisible())
                        showSnapAssist(source, dir);
                });
            }
            return;
        }
        if (fileServiceForWindow(target)) {
            QVariant snapResult;
            const bool called = QMetaObject::invokeMethod(
                target, "snapWindow", Q_RETURN_ARG(QVariant, snapResult),
                Q_ARG(QVariant, direction));
            const QString snappedSide = called ? snapResult.toString() : QString();
            if (snappedSide == QStringLiteral("left") || snappedSide == QStringLiteral("right")) {
                QPointer<QQuickWindow> source = target;
                const QString dir = snappedSide;
                QTimer::singleShot(150, this, [this, source, dir]() {
                    if (source && source->isVisible())
                        showSnapAssist(source, dir);
                });
            }
        } else {
            QMetaObject::invokeMethod(target, "snapWindow", Q_ARG(QVariant, direction));
        }
    });
    connect(m_hook, &HotkeyHook::taskMgrTapped, this, [this]() {
        if (m_runWindow && m_runWindow->isVisible())
            hideRunWindow(false);
        closeFlyout();
        hideContextMenu();
        openPage(QStringLiteral("taskmgr"));
    });
    connect(m_hook, &HotkeyHook::feelTapped, this, [this]() { openFeel(QString()); });
    connect(m_hook, &HotkeyHook::standbyTapped, this, [this]() {
        if (m_standbyVisible)
            exitStandby();
        else
            enterStandby();
    });
    connect(m_hook, &HotkeyHook::lockScreenTapped, this, [this]() { lockNow(); });
    connect(m_hook, &HotkeyHook::winTabShow, this, &ShellController::onWinTabShow);
    connect(m_hook, &HotkeyHook::altTabShow, this, &ShellController::onAltTabShow);
    connect(m_hook, &HotkeyHook::altTabStep, this, &ShellController::onAltTabStep);
    connect(m_hook, &HotkeyHook::altTabCommit, this, &ShellController::onAltTabCommit);
    connect(m_hook, &HotkeyHook::altTabCancel, this, &ShellController::onAltTabCancel);

    m_flyoutAutoHideTimer.setSingleShot(true);
    m_flyoutAutoHideTimer.setInterval(1800);
    connect(&m_flyoutAutoHideTimer, &QTimer::timeout, this, &ShellController::closeFlyout);

    m_standbyIdleTimer.setInterval(1000);
    connect(&m_standbyIdleTimer, &QTimer::timeout, this, &ShellController::onStandbyIdleTick);
    m_standbyWakeTimer.setInterval(30);
    connect(&m_standbyWakeTimer, &QTimer::timeout, this, &ShellController::onStandbyWakeTick);

    m_fullscreenTimer.setInterval(500);
    connect(&m_fullscreenTimer, &QTimer::timeout, this,
            &ShellController::updateTaskbarVisibilityForFullscreen);

    m_themeTimer.setInterval(5000);
    connect(&m_themeTimer, &QTimer::timeout, this, [this]() {
        if (themeMode() == QStringLiteral("system"))
            applyTheme();
    });
    m_themeTimer.start();
}

ShellController::~ShellController()
{
    shutdown();
}

// ---------------- properties ----------------

QString ShellController::accentName() const
{
    return m_settings->accent();
}

QString ShellController::accentColor() const
{
    return metrotokens::colorFor(m_settings->accent());
}

QString ShellController::onAccentColor() const
{
    return metrotokens::onAccentFor(m_settings->accent());
}

bool ShellController::startVisible() const
{
    return m_startWindow && m_startWindow->isVisible();
}

bool ShellController::reducedMotion() const
{
    return m_settings->reducedMotion();
}

QVariantList ShellController::accentList() const
{
    QVariantList list;
    for (const auto &a : metrotokens::accents()) {
        QVariantMap map;
        map.insert(QStringLiteral("name"), QString::fromLatin1(a.name));
        map.insert(QStringLiteral("color"), QString::fromLatin1(a.color));
        map.insert(QStringLiteral("onAccent"), QString::fromLatin1(a.onAccent));
        list.push_back(map);
    }
    return list;
}

QVariantList ShellController::apps() const
{
    return m_registry->apps();
}

QVariantList ShellController::windows() const
{
    return m_tracker->windows();
}

bool ShellController::closeOnLaunch() const
{
    return m_settings->closeOnLaunch();
}

bool ShellController::fileManagerShowHidden() const
{
    return m_settings->fileManagerShowHidden();
}

bool ShellController::autostart() const
{
    return m_settings->autostart();
}

bool ShellController::hotkeyStartEnabled() const
{
    return m_settings->hotkeyStart() == QStringLiteral("win");
}

bool ShellController::hotkeyCharmsEnabled() const
{
    return m_settings->hotkeyCharms() == QStringLiteral("win+c");
}

bool ShellController::hotkeyNotificationsEnabled() const
{
    return m_settings->hotkeyNotifications() == QStringLiteral("win+n");
}

bool ShellController::mediaKeysEnabled() const
{
    return m_settings->mediaKeysEnabled();
}

void ShellController::setMediaKeysEnabled(bool value)
{
    m_settings->setMediaKeysEnabled(value);
}

bool ShellController::switcherAltTabEnabled() const
{
    return m_settings->switcherAltTab();
}

bool ShellController::switcherWinTabEnabled() const
{
    return m_settings->switcherWinTab();
}

bool ShellController::switcherThumbnailsEnabled() const
{
    return m_settings->switcherThumbnails();
}

QString ShellController::taskbarMode() const
{
    return m_settings->taskbarMode();
}

QVariantList ShellController::fileResults() const
{
    return m_fileSearch ? m_fileSearch->fileResults() : QVariantList();
}

bool ShellController::fileSearchBusy() const
{
    return m_fileSearch && m_fileSearch->busy();
}

bool ShellController::fileSearchAvailable() const
{
    return !m_fileSearch || m_fileSearch->available();
}

QString ShellController::fileSearchStatus() const
{
    return m_fileSearch ? m_fileSearch->status() : QString();
}

QString ShellController::version() const
{
    return QStringLiteral("0.2.0");
}

QString ShellController::qtVersion() const
{
    return QString::fromLatin1(qVersion());
}

int ShellController::doubleClickInterval() const
{
    return QGuiApplication::styleHints()->mouseDoubleClickInterval();
}

// ---------------- window discovery ----------------

QQuickWindow *ShellController::findWindow(const QString &objectName) const
{
    if (!m_engine)
        return nullptr;
    for (QObject *obj : m_engine->rootObjects()) {
        if (auto *win = qobject_cast<QQuickWindow *>(obj)) {
            if (win->objectName() == objectName)
                return win;
        }
    }
    return nullptr;
}

QQuickWindow *ShellController::findQmlWindow(const QString &objectName) const
{
    QQuickWindow *firstMatch = nullptr;
    if (m_engine) {
        for (QObject *obj : m_engine->rootObjects()) {
            if (auto *win = qobject_cast<QQuickWindow *>(obj)) {
                if (win->objectName() == objectName) {
                    if (win->isVisible())
                        return win;
                    if (!firstMatch)
                        firstMatch = win;
                }
            }
        }
    }
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.window && e.window->objectName() == objectName) {
            if (e.window->isVisible())
                return e.window;
            if (!firstMatch)
                firstMatch = e.window;
        }
    }
    if (m_feelWindow && m_feelWindow->objectName() == objectName) {
        if (m_feelWindow->isVisible())
            return m_feelWindow;
        if (!firstMatch)
            firstMatch = m_feelWindow;
    }
    return firstMatch;
}

bool ShellController::filterNativeMessage(void *message, qintptr *result)
{
    MSG *msg = static_cast<MSG *>(message);
    if (!msg)
        return false;
    if (msg->message == WM_SETTINGCHANGE) {
        if (m_cursor)
            m_cursor->onSystemSettingChange();
        return false;
    }
    if (!msg->hwnd || msg->message != WM_NCCALCSIZE)
        return false;
    if (!m_fileWindowHwnds.contains(reinterpret_cast<quintptr>(msg->hwnd))
        && reinterpret_cast<quintptr>(msg->hwnd) != m_feelWindowHwnd)
        return false;
    // Keep the QML surface edge-to-edge: no native caption/border inset.
    *result = 0;
    return true;
}

void ShellController::enableNativeSnapStyles(QQuickWindow *win)
{
    if (!win)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(win->winId());
    if (!hwnd)
        return;
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    style |= WS_THICKFRAME | WS_MAXIMIZEBOX | WS_MINIMIZEBOX | WS_SYSMENU;
    if (style == GetWindowLongPtrW(hwnd, GWL_STYLE))
        return;
    SetWindowLongPtrW(hwnd, GWL_STYLE, style);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void ShellController::initWindows(bool galleryOnly)
{
    applyTenderWindowIcons();
    if (!m_nativeFilter && QCoreApplication::instance()) {
        m_nativeFilter = new TenderNativeEventFilter(this);
        QCoreApplication::instance()->installNativeEventFilter(m_nativeFilter);
    }
    m_startWindow = findWindow(QStringLiteral("startWindow"));
    if (m_startWindow) {
        connect(m_startWindow, &QWindow::visibleChanged, this,
                [this]() { emit startVisibleChanged(); });
    }
    m_charmsWindow = findWindow(QStringLiteral("charmsWindow"));
    m_switcherWindow = findWindow(QStringLiteral("switcherWindow"));
    m_snapAssistWindow = findWindow(QStringLiteral("snapAssistWindow"));
    m_snapAssistTimer.setSingleShot(true);
    m_snapAssistTimer.setInterval(4000);
    connect(&m_snapAssistTimer, &QTimer::timeout, this, [this]() {
        if (m_snapAssistWindow && m_snapAssistWindow->isVisible())
            hideSnapAssist(true);
    });
    m_snapAssistFocusTimer.setSingleShot(true);
    m_snapAssistFocusTimer.setInterval(160);
    connect(&m_snapAssistFocusTimer, &QTimer::timeout, this, [this]() {
        if (!m_snapAssistWindow || !m_snapAssistWindow->isVisible())
            return;
        if (m_snapAssistWindow->isActive()) {
            m_snapAssistHadFocus = true;
            return;
        }
        // Foreground-lock can deny activation right after show(); retry a few
        // times before giving up on keyboard focus. Only hide once the panel
        // had focus and then lost it (user clicked elsewhere).
        if (!m_snapAssistHadFocus && m_snapAssistFocusRetries < 4) {
            ++m_snapAssistFocusRetries;
            forceForeground(m_snapAssistWindow);
            m_snapAssistFocusTimer.start();
            return;
        }
        if (m_snapAssistHadFocus && m_snapAssistFocusRetries >= 2) {
            hideSnapAssist(true);
            return;
        }
        if (m_snapAssistFocusRetries < 4) {
            ++m_snapAssistFocusRetries;
            m_snapAssistFocusTimer.start();
        }
    });
    if (m_snapAssistWindow) {
        connect(m_snapAssistWindow, &QQuickWindow::activeChanged, this, [this]() {
            if (!m_snapAssistWindow || !m_snapAssistWindow->isVisible())
                return;
            if (m_snapAssistWindow->isActive()) {
                m_snapAssistHadFocus = true;
                m_snapAssistFocusTimer.stop();
            } else if (m_snapAssistHadFocus) {
                m_snapAssistFocusTimer.start();
            } else {
                m_snapAssistFocusTimer.start();
            }
        });
    }
    m_pageWindow = findWindow(QStringLiteral("pageWindow"));
    m_taskbarWindow = findWindow(QStringLiteral("taskbarWindow"));
    m_galleryWindow = findWindow(QStringLiteral("galleryWindow"));
    m_flyoutWindow = findWindow(QStringLiteral("flyoutWindow"));
    m_trayMenuWindow = findWindow(QStringLiteral("trayMenuWindow"));
    m_notifyWindow = findWindow(QStringLiteral("notificationToastWindow"));
    if (m_notifyWindow) {
        connect(m_notifyWindow, &QQuickWindow::visibleChanged, this,
                [this]() { updateCaptureWindowExclusions(); });
    }
    m_notificationCenterWindow = findWindow(QStringLiteral("notificationCenterWindow"));
    // The global WH_MOUSE_LL hook is only needed while one of these popups is
    // visible; keep it uninstalled at idle so mouse input never waits on the
    // Qt main thread.
    for (QQuickWindow *popup : {m_flyoutWindow, m_trayMenuWindow, m_notificationCenterWindow}) {
        if (popup) {
            connect(popup, &QQuickWindow::visibleChanged, this,
                    [this]() { updateClickAwayHook(); });
        }
    }
    m_runWindow = findWindow(QStringLiteral("runWindow"));
    m_captureOverlays.clear();
    m_captureFrames.clear();
    if (m_engine) {
        for (QObject *obj : m_engine->rootObjects()) {
            if (auto *win = qobject_cast<QQuickWindow *>(obj)) {
                if (win->objectName() == QStringLiteral("captureOverlayWindow")
                    && !m_captureOverlays.contains(win))
                    m_captureOverlays.append(win);
                if (win->objectName() == QStringLiteral("captureFrameWindow")
                    && !m_captureFrames.contains(win))
                    m_captureFrames.append(win);
            }
        }
    }
    m_unlockWindow = findWindow(QStringLiteral("unlockWindow"));
    if (m_magnifier) {
        QQuickWindow *magnifierWindow = findWindow(QStringLiteral("magnifierOverlayWindow"));
        if (magnifierWindow) {
            const HWND hwnd = reinterpret_cast<HWND>(magnifierWindow->winId());
            if (hwnd)
                SetWindowDisplayAffinity(hwnd, 0x00000011); // WDA_EXCLUDEFROMCAPTURE
        }
        m_magnifier->setWindow(magnifierWindow);
    }
    m_standbyWindow = findWindow(QStringLiteral("standbyWindow"));
    if (m_unlockWindow) {
        auto saveUnlockPos = [this]() {
            if (m_unlockWindow && m_unlockWindow->isVisible()) {
                m_unlockSavedPos = m_unlockWindow->position();
                m_unlockHasSavedPos = true;
            }
        };
        connect(m_unlockWindow, &QWindow::xChanged, this, saveUnlockPos);
        connect(m_unlockWindow, &QWindow::yChanged, this, saveUnlockPos);
    }
    m_pickerWindow = findWindow(QStringLiteral("pickerWindow"));
    if (m_pickerWindow) {
        connect(m_pickerWindow, &QQuickWindow::activeChanged, this,
                &ShellController::updateSnapAvailability);
        connect(m_pickerWindow, &QQuickWindow::visibleChanged, this,
                &ShellController::updateSnapAvailability);
        connect(m_pickerWindow, &QQuickWindow::visibleChanged, this,
                [this]() { updateCaptureWindowExclusions(); });
    }
    m_transferWindow = findWindow(QStringLiteral("transferWindow"));
    if (m_transferWindow)
        m_transferWindow->setIcon(makeTransferWindowIcon());
    m_desktopWindow = findWindow(QStringLiteral("desktopLayer"));
    if (m_desktopWindow) {
        connect(m_desktopWindow, &QQuickWindow::activeChanged, this,
                &ShellController::updateSnapAvailability);
        connect(m_desktopWindow, &QQuickWindow::visibleChanged, this,
                &ShellController::updateSnapAvailability);
    }
    m_dragOverlayWindow = findWindow(QStringLiteral("dragOverlayWindow"));
    m_snapPreviewWindow = findWindow(QStringLiteral("snapPreviewWindow"));
    if (m_transferWindow) {
        auto saveTransferPos = [this]() {
            if (m_transferWindow && m_transferWindow->isVisible()) {
                m_transferSavedPos = m_transferWindow->position();
                m_transferHasSavedPos = true;
            }
        };
        connect(m_transferWindow, &QWindow::xChanged, this, saveTransferPos);
        connect(m_transferWindow, &QWindow::yChanged, this, saveTransferPos);
        connect(m_transferWindow, &QWindow::heightChanged, this, [this](int h) {
            if (!m_transferWindow || !m_transferWindow->isVisible())
                return;
            // Only move: writing height from C++ would break the QML binding
            // that derives the window height from the task count. Keep the
            // user's position; only nudge back inside the screen if needed.
            const QRect avail = primaryGeometry();
            const int w = m_transferWindow->width() > 0 ? m_transferWindow->width() : 620;
            const QPoint pos = clampWindowPos(m_transferWindow->position(), avail, w, h);
            if (m_transferWindow->x() != pos.x())
                m_transferWindow->setX(pos.x());
            if (m_transferWindow->y() != pos.y())
                m_transferWindow->setY(pos.y());
        });
    }
    if (m_lock) {
        m_lock->setOverlayWindow(findWindow(QStringLiteral("lockOverlayWindow")));
        m_lock->setLockScreenWindow(findWindow(QStringLiteral("lockScreenWindow")));
    }
    applyTheme();

    if (galleryOnly) {
        if (m_galleryWindow) {
            m_galleryWindow->show();
            m_galleryWindow->raise();
            m_galleryWindow->requestActivate();
        }
        return;
    }
}

QRect ShellController::primaryGeometry() const
{
    if (QScreen *screen = QGuiApplication::primaryScreen())
        return screen->geometry();
    return QRect(0, 0, 1920, 1080);
}

void ShellController::requestCapture(bool windowMode)
{
    if (lockActive() || !m_capture)
        return;
    const QString state = m_capture->state();
    if (state == QStringLiteral("countdown")) {
        m_capture->cancelCountdown();
        return;
    }
    if (state == QStringLiteral("recording")) {
        // PrtSc = in-recording screenshot; Alt+PrtSc = in-recording OCR.
        if (windowMode)
            m_capture->recordingOcr();
        else
            m_capture->recordingScreenshot();
        return;
    }
    if (state != QStringLiteral("idle"))
        return;
    m_capture->setExcludedWindowHwnds(captureExcludedWindowHwnds());
    m_capture->begin(windowMode);
}

QSet<quintptr> ShellController::captureExcludedWindowHwnds() const
{
    QSet<quintptr> excluded;
    if (!m_engine)
        return excluded;
    QSet<quintptr> allowed;
    auto allow = [&allowed](QQuickWindow *win) {
        if (win)
            allowed.insert(static_cast<quintptr>(win->winId()));
    };
    allow(m_pageWindow);
    allow(m_unlockWindow);
    allow(m_pickerWindow);
    allow(m_transferWindow);
    for (const FileWindowEntry &entry : m_fileWindows)
        allow(entry.window);
    for (QObject *obj : m_engine->rootObjects()) {
        if (auto *win = qobject_cast<QQuickWindow *>(obj)) {
            const quintptr hwnd = static_cast<quintptr>(win->winId());
            if (!allowed.contains(hwnd))
                excluded.insert(hwnd);
        }
    }
    return excluded;
}

void ShellController::beginCapturePreview(const QString &mode, const QImage &image)
{
    if (!m_capture || lockActive())
        return;
    m_capture->beginPreview(mode, image);
}

void ShellController::showCaptureOverlays()
{
    if (!m_capture)
        return;
    ++m_captureOverlayEpoch;
    const QVariantList screens = m_capture->screens();
    if (screens.isEmpty())
        return;
    int guard = 0;
    while (m_captureOverlays.size() < screens.size() && m_engine && guard < 8) {
        const int before = m_engine->rootObjects().size();
        m_engine->loadFromModule(QStringLiteral("Tender"), QStringLiteral("CaptureOverlay"));
        const QList<QObject *> roots = m_engine->rootObjects();
        for (int i = before; i < roots.size(); ++i) {
            if (auto *win = qobject_cast<QQuickWindow *>(roots.at(i))) {
                if (win->objectName() == QStringLiteral("captureOverlayWindow")
                    && !m_captureOverlays.contains(win))
                    m_captureOverlays.append(win);
            }
        }
        if (m_engine->rootObjects().size() == before)
            break;
        ++guard;
    }
    int frameGuard = 0;
    while (m_captureFrames.size() < screens.size() && m_engine && frameGuard < 8) {
        const int before = m_engine->rootObjects().size();
        m_engine->loadFromModule(QStringLiteral("Tender"), QStringLiteral("CaptureFrameOverlay"));
        const QList<QObject *> roots = m_engine->rootObjects();
        for (int i = before; i < roots.size(); ++i) {
            if (auto *win = qobject_cast<QQuickWindow *>(roots.at(i))) {
                if (win->objectName() == QStringLiteral("captureFrameWindow")
                    && !m_captureFrames.contains(win))
                    m_captureFrames.append(win);
            }
        }
        if (m_engine->rootObjects().size() == before)
            break;
        ++frameGuard;
    }
    for (int i = 0; i < m_captureFrames.size(); ++i) {
        QQuickWindow *win = m_captureFrames.at(i);
        if (!win)
            continue;
        if (i >= screens.size()) {
            if (win->isVisible())
                win->hide();
            continue;
        }
        const QVariantMap sc = screens.at(i).toMap();
        win->setProperty("overlayScreenIndex", i);
        win->setProperty("physX", sc.value(QStringLiteral("physX")).toInt());
        win->setProperty("physY", sc.value(QStringLiteral("physY")).toInt());
        win->setProperty("physW", sc.value(QStringLiteral("physW")).toInt());
        win->setProperty("physH", sc.value(QStringLiteral("physH")).toInt());
        win->setProperty("overlayDpr", sc.value(QStringLiteral("dpr")).toDouble());
        win->setGeometry(sc.value(QStringLiteral("logicalX")).toInt(),
                         sc.value(QStringLiteral("logicalY")).toInt(),
                         sc.value(QStringLiteral("logicalW")).toInt(),
                         sc.value(QStringLiteral("logicalH")).toInt());
    }
    const int activeIndex = m_capture->primaryScreenIndex();
    for (int i = 0; i < m_captureOverlays.size(); ++i) {
        QQuickWindow *win = m_captureOverlays.at(i);
        if (!win)
            continue;
        if (i >= screens.size()) {
            if (win->isVisible())
                win->hide();
            continue;
        }
        const QVariantMap sc = screens.at(i).toMap();
        win->setProperty("overlayScreenIndex", i);
        win->setProperty("physX", sc.value(QStringLiteral("physX")).toInt());
        win->setProperty("physY", sc.value(QStringLiteral("physY")).toInt());
        win->setProperty("physW", sc.value(QStringLiteral("physW")).toInt());
        win->setProperty("physH", sc.value(QStringLiteral("physH")).toInt());
        win->setProperty("overlayDpr", sc.value(QStringLiteral("dpr")).toDouble());
        // fitToRecordingBar() pins min/max size to the bar; release it before
        // restoring the full-screen selection overlay.
        win->setMinimumSize(QSize(0, 0));
        win->setMaximumSize(QSize(16777215, 16777215));
        win->setGeometry(sc.value(QStringLiteral("logicalX")).toInt(),
                         sc.value(QStringLiteral("logicalY")).toInt(),
                         sc.value(QStringLiteral("logicalW")).toInt(),
                         sc.value(QStringLiteral("logicalH")).toInt());
        win->show();
        win->raise();
        const HWND hwnd = reinterpret_cast<HWND>(win->winId());
        if (hwnd)
            SetWindowDisplayAffinity(hwnd, 0x11); // WDA_EXCLUDEFROMCAPTURE
    }
    if (QQuickWindow *active = m_captureOverlays.value(activeIndex))
        forceForeground(active);
    updateCaptureFrameWindows();
}

void ShellController::updateCaptureFrameWindows()
{
    if (!m_capture)
        return;
    const bool recording = m_capture->state() == QStringLiteral("recording")
        && m_capture->hasSelection();
    for (QQuickWindow *win : m_captureFrames) {
        if (!win)
            continue;
        if (!recording) {
            if (win->isVisible())
                win->hide();
            continue;
        }
        if (!win->isVisible())
            win->show();
        win->raise();
        const HWND hwnd = reinterpret_cast<HWND>(win->winId());
        if (hwnd)
            SetWindowDisplayAffinity(hwnd, 0x11); // WDA_EXCLUDEFROMCAPTURE
    }
    if (recording) {
        const int activeIndex = m_capture->primaryScreenIndex();
        if (QQuickWindow *bar = m_captureOverlays.value(activeIndex))
            bar->raise();
    }
}

void ShellController::beginCaptureBarDrag()
{
    if (!m_capture)
        return;
    QQuickWindow *win = m_captureOverlays.value(m_capture->primaryScreenIndex());
    if (!win || !win->isVisible())
        return;
    const QPoint cursor = QCursor::pos();
    m_captureBarDragOffset = cursor - QPoint(win->x(), win->y());
    m_captureBarDragging = true;
}

void ShellController::dragCaptureBarToCursor()
{
    if (!m_captureBarDragging || !m_capture)
        return;
    QQuickWindow *win = m_captureOverlays.value(m_capture->primaryScreenIndex());
    if (!win || !win->isVisible())
        return;
    const QPoint cursor = QCursor::pos();
    QScreen *screen = QGuiApplication::screenAt(cursor);
    if (!screen)
        screen = win->screen();
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    const QRect avail = screen->availableGeometry();
    const int maxX = qMax(avail.x(), avail.x() + avail.width() - win->width());
    const int maxY = qMax(avail.y(), avail.y() + avail.height() - win->height());
    const int x = qBound(avail.x(), cursor.x() - m_captureBarDragOffset.x(), maxX);
    const int y = qBound(avail.y(), cursor.y() - m_captureBarDragOffset.y(), maxY);
    if (win->x() != x || win->y() != y)
        win->setPosition(x, y);
}

void ShellController::endCaptureBarDrag()
{
    if (!m_captureBarDragging)
        return;
    m_captureBarDragging = false;
    if (!m_capture)
        return;
    QQuickWindow *win = m_captureOverlays.value(m_capture->primaryScreenIndex());
    if (win && win->isVisible())
        m_capture->setRecordBarPos(QPoint(win->x(), win->y()));
}

void ShellController::hideCaptureWindowsForLock()
{
    // Lock surfaces must cover the capture control bar without ending the
    // recording; the overlays and frame borders come back on unlock.
    for (QQuickWindow *win : m_captureOverlays) {
        if (win && win->isVisible())
            win->hide();
    }
    for (QQuickWindow *win : m_captureFrames) {
        if (win && win->isVisible())
            win->hide();
    }
}

void ShellController::showCaptureWindowsAfterLock()
{
    if (!m_capture || m_capture->state() != QStringLiteral("recording")
        || !m_capture->hasSelection())
        return;
    const int activeIndex = m_capture->primaryScreenIndex();
    if (QQuickWindow *bar = m_captureOverlays.value(activeIndex)) {
        if (!bar->isVisible())
            bar->show();
        bar->raise();
        const HWND hwnd = reinterpret_cast<HWND>(bar->winId());
        if (hwnd)
            SetWindowDisplayAffinity(hwnd, 0x11); // WDA_EXCLUDEFROMCAPTURE
    }
    updateCaptureFrameWindows();
}

void ShellController::updateCaptureWindowExclusions()
{
    // During recording, capture-workflow UI (save-as picker, capture toast)
    // must never appear in the video; overlay/frame windows already carry
    // WDA_EXCLUDEFROMCAPTURE from showCaptureOverlays/updateCaptureFrameWindows.
    const bool recording = m_capture && m_capture->recorderRunning();
    auto apply = [recording](QQuickWindow *w) {
        if (!w)
            return;
        const HWND hwnd = reinterpret_cast<HWND>(w->winId());
        if (hwnd)
            SetWindowDisplayAffinity(hwnd, recording ? 0x11 : 0x0);
    };
    apply(m_pickerWindow);
    apply(m_notifyWindow);
}

void ShellController::hideCaptureOverlays()
{
    const quint64 epoch = ++m_captureOverlayEpoch;
    for (QQuickWindow *win : m_captureOverlays) {
        if (!win || !win->isVisible())
            continue;
        // Let the now-idle (transparent) overlay frame render and swap before
        // hiding. Otherwise the window's last swap-chain buffer still holds
        // the finished screenshot, and the next show() flashes that stale
        // frame for one frame before the fresh capture is painted.
        connect(win, &QQuickWindow::frameSwapped, this, [this, win, epoch]() {
            if (m_captureOverlayEpoch != epoch)
                return;
            if (win && win->isVisible())
                win->hide();
        }, Qt::SingleShotConnection);
        win->update();
        QTimer::singleShot(60, this, [this, win, epoch]() {
            if (m_captureOverlayEpoch != epoch)
                return;
            if (win && win->isVisible())
                win->hide();
        });
    }
    for (QQuickWindow *win : m_captureFrames) {
        if (win && win->isVisible())
            win->hide();
    }
}

void ShellController::pickCaptureDir(const QString &kind)
{
    if (!m_settings)
        return;
    const QString current = kind == QStringLiteral("record")
        ? m_settings->captureRecordDir() : m_settings->captureScreenshotDir();
    openPickerInternal(QStringLiteral("pickFolder"), QString(), current,
                       QStringLiteral("capture.dir:") + kind, QString());
}

void ShellController::pickCaptureSaveDir()
{
    if (!m_capture)
        return;
    openPickerInternal(QStringLiteral("saveFile"), QStringLiteral("png;jpg;jpeg"),
                       m_capture->defaultDirectory(), QStringLiteral("capture.saveAs"), QString(),
                       m_capture->defaultFileName());
}

bool ShellController::capturePrtscEnabled() const
{
    return m_settings->capturePrtsc();
}

void ShellController::setCapturePrtscEnabled(bool enabled)
{
    m_settings->setCapturePrtsc(enabled);
}

QString ShellController::captureScreenshotDir() const
{
    return m_settings->captureScreenshotDir();
}

QString ShellController::captureRecordDir() const
{
    return m_settings->captureRecordDir();
}

int ShellController::captureRecordFps() const
{
    return m_settings->captureRecordFps();
}

void ShellController::setCaptureRecordFps(int fps)
{
    m_settings->setCaptureRecordFps(fps);
}

QString ShellController::captureOcrLanguage() const
{
    return m_settings->captureOcrLanguage();
}

void ShellController::setCaptureOcrLanguage(const QString &language)
{
    m_settings->setCaptureOcrLanguage(language);
}

int ShellController::desktopSafeBottom() const
{
    int bottom = primaryGeometry().height();
    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect avail = screen->availableGeometry();
        if (avail.isValid())
            bottom = qMin(bottom, avail.bottom() + 1 - screen->geometry().top());
    }
    if (m_taskbarWindow && m_taskbarWindow->isVisible()) {
        const int taskbarTop = m_taskbarWindow->y()
            - (m_desktopWindow ? m_desktopWindow->y() : 0);
        if (taskbarTop > 0)
            bottom = qMin(bottom, taskbarTop);
    }
    return qMax(80, bottom);
}

void ShellController::rememberForeground()
{
    const HWND fg = GetForegroundWindow();
    if (!fg || !IsWindow(fg)) {
        m_prevForeground = nullptr;
        return;
    }
    // Focus on the desktop (Tender's own desktop layer, or the native shell /
    // desktop when the layer is off) means there is no app window to return
    // to. Drop any stale app remembered earlier, otherwise closing the start
    // screen while all windows are minimized would SW_RESTORE that old window
    // (and show it maximized again if it was maximized before).
    const HWND ownDesktop = m_desktopWindow
        ? reinterpret_cast<HWND>(m_desktopWindow->winId()) : nullptr;
    const QString cls = winutil::windowClass(fg);
    const bool desktopShell = fg == ownDesktop || fg == GetDesktopWindow()
        || fg == GetShellWindow()
        || cls == QStringLiteral("Progman") || cls == QStringLiteral("WorkerW")
        || cls == QStringLiteral("Shell_TrayWnd")
        || cls == QStringLiteral("Shell_SecondaryTrayWnd");
    if (desktopShell) {
        m_prevForeground = nullptr;
        return;
    }
    if (!winutil::isWindowOurs(fg))
        m_prevForeground = fg;
}

void ShellController::restorePreviousForeground()
{
    if (!m_prevForeground || !IsWindow(m_prevForeground))
        return;
    // A window minimized since it was remembered (e.g. Show Desktop ran while
    // the Tender surface was open) must stay minimized: SW_RESTORE would pop
    // it back, maximized if that was its pre-minimize state.
    if (IsIconic(m_prevForeground))
        return;
    const HWND fg = GetForegroundWindow();
    if (!fg || winutil::isWindowOurs(fg))
        WindowTracker::activateWindow(m_prevForeground);
}

// ---------------- Start screen ----------------

void ShellController::showStart()
{
    if (lockActive())
        return;
    if (!m_startWindow)
        return;
    if (m_startClosing) {
        m_startClosing = false;
        m_startRestoreForeground = true;
        emit startClosingChanged();
    }
    closeFlyout();
    closeNotificationCenter();
    hideContextMenu();
    if (m_switcherWindow && m_switcherWindow->isVisible())
        hideSwitcher();
    if (m_pageWindow && m_pageWindow->isVisible()) {
        m_pageWindow->hide();
        if (m_taskManager)
            m_taskManager->setActive(false);
        resetPageCover();
        m_page.clear();
        m_pageBackStack.clear();
        emit pageChanged();
    }
    if (!m_startWindow->isVisible())
        rememberForeground();
    setTaskbarSuppressed(false);
    const QRect g = primaryGeometry();
    const int barH = (m_taskbarWindow && m_taskbarWindow->isVisible()) ? 40 : 48;
    const QRect startRect(g.x(), g.y(), g.width(), qMax(200, g.height() - barH));
    if (m_startWindow->geometry() != startRect)
        m_startWindow->setGeometry(startRect);
    m_startWindow->show();
    forceForeground(m_startWindow);
}

void ShellController::hideStart()
{
    hideStartAnimated(true);
}

void ShellController::hideStartAnimated(bool restoreForeground)
{
    if (!m_startWindow || !m_startWindow->isVisible() || m_startClosing)
        return;
    m_startRestoreForeground = restoreForeground;
    if (m_settings->reducedMotion()) {
        m_startWindow->hide();
        if (restoreForeground)
            restorePreviousForeground();
        return;
    }
    m_startClosing = true;
    emit startClosingChanged();
}

void ShellController::finishHideStart()
{
    if (!m_startClosing)
        return;
    const bool restoreForeground = m_startRestoreForeground;
    const HWND startHwnd = m_startWindow
        ? reinterpret_cast<HWND>(m_startWindow->winId()) : nullptr;
    const HWND fg = GetForegroundWindow();
    const bool otherTenderForeground = fg && winutil::isWindowOurs(fg) && fg != startHwnd;
    if (m_startWindow && m_startWindow->isVisible())
        m_startWindow->hide();
    m_startClosing = false;
    m_startRestoreForeground = true;
    emit startClosingChanged();
    if (!otherTenderForeground && restoreForeground)
        restorePreviousForeground();
}

void ShellController::toggleStart()
{
    if (m_startWindow && m_startWindow->isVisible() && !m_startClosing)
        hideStart();
    else
        showStart();
}

void ShellController::launchApp(const QString &appId)
{
    const bool ok = m_registry->launch(appId);
    if (!ok)
        return;
    if (m_settings->closeOnLaunch()) {
        if (m_startWindow && m_startWindow->isVisible())
            hideStartAnimated(false);
        if (m_pageWindow && m_pageWindow->isVisible())
            closePage();
    }
    if (m_charmsWindow && m_charmsWindow->isVisible())
        hideCharms(false);
}

QVariantList ShellController::searchApps(const QString &query)
{
    return m_registry->search(query);
}

void ShellController::searchFiles(const QString &query)
{
    if (m_fileSearch)
        m_fileSearch->searchFiles(query);
}

void ShellController::openFileResult(const QString &path)
{
    const QString native = QDir::toNativeSeparators(path);
    if (native.isEmpty())
        return;
    const bool ok = winraise::launchAndRaise([&](DWORD *pid) {
        return shellLaunchPath(native, QString(), pid);
    });
    if (!ok)
        return;
    if (m_settings->closeOnLaunch()) {
        if (m_startWindow && m_startWindow->isVisible())
            hideStartAnimated(false);
        if (m_pageWindow && m_pageWindow->isVisible())
            closePage();
    }
    if (m_charmsWindow && m_charmsWindow->isVisible())
        hideCharms(false);
}

void ShellController::openFileLocation(const QString &path)
{
    const QString native = QDir::toNativeSeparators(path);
    if (native.isEmpty())
        return;
    const QString explorerParams = QFileInfo(native).isDir()
        ? QStringLiteral("\"%1\"").arg(native)
        : QStringLiteral("/select,\"%1\"").arg(native);
    winraise::launchAndRaise([&](DWORD *pid) {
        return shellLaunchPath(QStringLiteral("explorer.exe"), explorerParams, pid);
    });
    if (m_settings->closeOnLaunch()) {
        if (m_startWindow && m_startWindow->isVisible())
            hideStartAnimated(false);
        if (m_pageWindow && m_pageWindow->isVisible())
            closePage();
    }
    if (m_charmsWindow && m_charmsWindow->isVisible())
        hideCharms(false);
}

void ShellController::openWebSearch(const QString &query)
{
    const QString q = query.trimmed();
    if (q.isEmpty())
        return;
    const QUrl url(QStringLiteral("https://www.bing.com/search?q=")
                   + QString::fromLatin1(QUrl::toPercentEncoding(q)));
    winraise::launchAndRaise([&](DWORD *) { return QDesktopServices::openUrl(url); });
    ++m_webSearchTick;
    emit webSearchTickChanged();
    if (m_settings->closeOnLaunch()) {
        if (m_startWindow && m_startWindow->isVisible())
            hideStartAnimated(false);
        if (m_pageWindow && m_pageWindow->isVisible())
            closePage();
    }
    if (m_charmsWindow && m_charmsWindow->isVisible())
        hideCharms(false);
}

// ---------------- Charms ----------------

void ShellController::showCharms()
{
    if (!m_charmsWindow)
        return;
    if (m_charmsClosing) {
        m_charmsClosing = false;
        emit charmsClosingChanged();
    }
    const QRect g = primaryGeometry();
    const int w = 86;
    if (!m_charmsWindow->isVisible()) {
        rememberForeground();
        const int barH = (m_taskbarWindow && m_taskbarWindow->isVisible()) ? 40 : 48;
        const int topMargin = 48;
        const int bottomGap = barH + 24;
        const int h = qMax(240, g.height() - topMargin - bottomGap);
        m_charmsWindow->setGeometry(g.x() + g.width() - w - 8, g.y() + topMargin, w, h);
        m_charmsWindow->show();
        forceForeground(m_charmsWindow);
    } else {
        forceForeground(m_charmsWindow);
    }
}

void ShellController::hideCharms(bool restoreForeground)
{
    if (!m_charmsWindow || !m_charmsWindow->isVisible() || m_charmsClosing)
        return;
    if (m_settings->reducedMotion()) {
        m_charmsWindow->hide();
        if (restoreForeground)
            restorePreviousForeground();
        return;
    }
    m_charmsRestoreForeground = restoreForeground;
    m_charmsClosing = true;
    emit charmsClosingChanged();
}

void ShellController::finishHideCharms()
{
    if (!m_charmsClosing)
        return;
    m_charmsClosing = false;
    emit charmsClosingChanged();
    if (m_charmsWindow && m_charmsWindow->isVisible())
        m_charmsWindow->hide();
    if (m_charmsRestoreForeground)
        restorePreviousForeground();
    m_charmsRestoreForeground = false;
}

void ShellController::showNotificationCenter()
{
    if (!m_notificationCenterWindow)
        return;
    if (m_notificationCenterClosing) {
        m_notificationCenterClosing = false;
        emit notificationCenterClosingChanged();
    }
    closeFlyout();
    hideContextMenu();
    if (m_charmsWindow && m_charmsWindow->isVisible() && !m_charmsClosing)
        hideCharms(false);
    if (!m_notificationCenterWindow->isVisible()) {
        rememberForeground();
        const QRect g = primaryGeometry();
        const int w = 400;
        const int barH = (m_taskbarWindow && m_taskbarWindow->isVisible()) ? 40 : 48;
        const int topMargin = 48;
        const int bottomGap = barH + 24;
        const int h = qMax(260, g.height() - topMargin - bottomGap);
        m_notificationCenterWindow->setGeometry(g.x() + g.width() - w - 8, g.y() + topMargin, w, h);
        m_notificationCenterWindow->show();
        forceForeground(m_notificationCenterWindow);
    } else {
        forceForeground(m_notificationCenterWindow);
    }
}

void ShellController::toggleNotificationCenter()
{
    if (m_notificationCenterWindow && m_notificationCenterWindow->isVisible()
        && !m_notificationCenterClosing) {
        closeNotificationCenter();
    } else {
        showNotificationCenter();
    }
}

void ShellController::closeNotificationCenter()
{
    if (!m_notificationCenterWindow || !m_notificationCenterWindow->isVisible()
        || m_notificationCenterClosing)
        return;
    if (m_settings->reducedMotion()) {
        m_notificationCenterWindow->hide();
        return;
    }
    m_notificationCenterClosing = true;
    emit notificationCenterClosingChanged();
}

void ShellController::finishNotificationCenterClose()
{
    if (!m_notificationCenterClosing)
        return;
    m_notificationCenterClosing = false;
    emit notificationCenterClosingChanged();
    if (m_notificationCenterWindow && m_notificationCenterWindow->isVisible())
        m_notificationCenterWindow->hide();
}

void ShellController::activateNotificationHistory(const QString &key)
{
    if (key.startsWith(QStringLiteral("transfer:"))) {
        openTransferFromNotification();
        return;
    }
    if (!m_notifyService || key.startsWith(QStringLiteral("routine:")))
        return;
    for (const QVariant &value : m_notifyService->history()) {
        const QVariantMap map = value.toMap();
        if (map.value(QStringLiteral("key")).toString() == key) {
            if (map.value(QStringLiteral("kind")).toString() == QStringLiteral("battery")) {
                openSystemSettings(QStringLiteral("batterysaver"));
                return;
            }
            break;
        }
    }
    QString appId;
    uint id = 0;
    bool found = false;
    for (const QVariant &value : m_notifyService->history()) {
        const QVariantMap map = value.toMap();
        if (map.value(QStringLiteral("key")).toString() == key) {
            appId = map.value(QStringLiteral("appId")).toString();
            id = map.value(QStringLiteral("id")).toUInt();
            found = true;
            break;
        }
    }
    if (!found)
        return;
    bool active = false;
    for (const QVariant &value : m_notifyService->notifications()) {
        if (value.toMap().value(QStringLiteral("id")).toUInt() == id) {
            active = true;
            break;
        }
    }
    if (active)
        m_notifyService->dismiss(id, true);
    else if (!appId.isEmpty())
        NotificationService::openAppByAumid(appId);
    closeNotificationCenter();
}

void ShellController::dismissNotificationHistory(const QString &key)
{
    if (key.startsWith(QStringLiteral("transfer:"))) {
        // Running transfer notice is pinned: only the finished notice can be
        // dismissed (this also drops the retained results).
        if (m_transferNoticeState == QStringLiteral("done")) {
            m_transferNoticeState.clear();
            m_transferSummary.clear();
            m_transferNoticeTimestamp = 0;
            m_transferToastVisible = false;
            discardTransferResults();
            emit notificationsChanged();
            updateNotificationWindow();
        }
        return;
    }
    if (key.startsWith(QStringLiteral("routine:"))) {
        if (m_routines)
            m_routines->completeReminder(key.mid(8));
        return;
    }
    if (!m_notifyService)
        return;
    uint id = 0;
    bool found = false;
    bool active = false;
    for (const QVariant &value : m_notifyService->history()) {
        const QVariantMap map = value.toMap();
        if (map.value(QStringLiteral("key")).toString() == key) {
            id = map.value(QStringLiteral("id")).toUInt();
            found = true;
            break;
        }
    }
    if (!found)
        return;
    for (const QVariant &value : m_notifyService->notifications()) {
        if (value.toMap().value(QStringLiteral("id")).toUInt() == id) {
            active = true;
            break;
        }
    }
    if (active)
        m_notifyService->dismiss(id, false);
    m_notifyService->removeHistoryEntry(key);
}

void ShellController::clearNotificationHistory()
{
    bool transferCleared = false;
    if (m_transferNoticeState == QStringLiteral("done")) {
        // The running transfer item is pinned and skipped here.
        m_transferNoticeState.clear();
        m_transferSummary.clear();
        m_transferNoticeTimestamp = 0;
        m_transferToastVisible = false;
        discardTransferResults();
        transferCleared = true;
    }
    if (m_notifyService) {
        const QVariantList active = m_notifyService->notifications();
        for (const QVariant &value : active)
            m_notifyService->dismiss(value.toMap().value(QStringLiteral("id")).toUInt(), false);
        m_notifyService->clearHistory();
    }
    if (transferCleared) {
        emit notificationsChanged();
        updateNotificationWindow();
    }
}

void ShellController::performShare(HWND target)
{
    if (!target || !IsWindow(target))
        target = GetDesktopWindow();

    const wchar_t *className = L"Windows.ApplicationModel.DataTransfer.DataTransferManager";
    HSTRING cls = nullptr;
    if (FAILED(WindowsCreateString(className, static_cast<UINT32>(wcslen(className)), &cls)))
        return;
    IDataTransferManagerInterop *interop = nullptr;
    const HRESULT hr = RoGetActivationFactory(cls, IID_PPV_ARGS(&interop));
    WindowsDeleteString(cls);
    if (FAILED(hr) || !interop)
        return;

    IUnknown *dtm = nullptr;
    if (SUCCEEDED(interop->GetForWindow(target, IID_PPV_ARGS(&dtm)))) {
        interop->ShowShareUIForWindow(target);
        if (dtm)
            dtm->Release();
    }
    interop->Release();
}

void ShellController::charmsAction(const QString &action)
{
    if (action == QStringLiteral("search")) {
        hideCharms(false);
        showStart();
        emit focusSearchRequested();
    } else if (action == QStringLiteral("start")) {
        hideCharms(false);
        toggleStart();
    } else if (action == QStringLiteral("settings")) {
        hideCharms(false);
        openPage(QStringLiteral("settings"));
    } else if (action == QStringLiteral("share")) {
        HWND target = m_prevForeground;
        if (!target || !IsWindow(target)) {
            const HWND fg = GetForegroundWindow();
            target = winutil::isWindowOurs(fg) ? GetDesktopWindow() : fg;
        }
        hideCharms(true);
        if (target && target != GetDesktopWindow())
            WindowTracker::activateWindow(target);
        performShare(target);
    } else if (action == QStringLiteral("device")) {
        openSystemSettings(QStringLiteral("bluetooth"));
    }
}

// ---------------- Pages ----------------

bool ShellController::lockApp(const QString &appId)
{
    if (!m_registry || !m_lock)
        return false;
    const QVariantMap target = m_registry->lockTarget(appId);
    const QString kind = target.value(QStringLiteral("kind")).toString();
    const QString match = target.value(QStringLiteral("match")).toString();
    const QString name = target.value(QStringLiteral("name")).toString();
    if (!kind.isEmpty() && !match.isEmpty())
        m_lock->addRule(kind, match, name);
    openPage(QStringLiteral("lock"));
    return true;
}

void ShellController::openUnlockForPath(const QString &path, const QString &actionHint)
{
    if (!m_unlock || !m_unlockWindow || lockActive())
        return;
    if (m_unlockWindow->isVisible())
        m_unlockWindow->hide();
    closeFlyout();
    hideContextMenu();
    if (m_runWindow && m_runWindow->isVisible())
        hideRunWindow(false);
    if (m_startWindow && m_startWindow->isVisible())
        hideStart();
    if (m_pageWindow && m_pageWindow->isVisible())
        closePage();
    m_unlock->setContextPath(path, actionHint);
    rememberForeground();
    const int w = 520;
    const int h = 472;
    QRect avail = primaryGeometry();
    if (QScreen *screen = QGuiApplication::primaryScreen())
        avail = screen->availableGeometry();
    const QPoint pos = m_unlockHasSavedPos
        ? clampWindowPos(m_unlockSavedPos, avail, w, h)
        : QPoint(avail.x() + (avail.width() - w) / 2,
                 avail.y() + (avail.height() - h) / 2);
    m_unlockWindow->setGeometry(pos.x(), pos.y(), w, h);
    m_unlockWindow->show();
    forceForeground(m_unlockWindow);
}

void ShellController::closeUnlockWindow(bool ok)
{
    const QString path = m_unlock ? m_unlock->contextPath() : QString();
    if (m_unlockWindow && m_unlockWindow->isVisible())
        m_unlockWindow->hide();
    if (m_transfer)
        m_transfer->handleUnlockResult(path, ok);
    restorePreviousForeground();
}

void ShellController::openPickerInternal(const QString &mode, const QString &filter,
                                         const QString &startDir, const QString &requester,
                                         const QString &context, const QString &suggestedName,
                                         const QRect &ownerRect, const QString &title,
                                         const QString &defaultExtension, bool multi)
{
    if (!m_picker || !m_pickerWindow || lockActive())
        return;
    if (m_externalDialogHwnd && requester != QStringLiteral("external.dialog"))
        return;
    if (m_picker->active())
        return;
    if (anyFileWindowVisible())
        rememberForeground();
    m_pickerRequester = requester;
    m_pickerContext = context;
    m_pickerMulti = multi;
    m_picker->setHistoryFirst(requester == QStringLiteral("file.openWith"));
    m_picker->open(mode, filter, startDir, suggestedName, title, defaultExtension, multi);
    QRect avail = primaryGeometry();
    if (ownerRect.isValid()) {
        QScreen *screen = QGuiApplication::screenAt(ownerRect.center());
        if (!screen)
            screen = QGuiApplication::primaryScreen();
        if (screen)
            avail = screen->availableGeometry();
    }
    const int w = qMin(920, qMax(720, avail.width() - 80));
    const int h = qMin(640, qMax(480, avail.height() - 80));
    const QPoint center = ownerRect.isValid() ? ownerRect.center() : avail.center();
    const int x = qBound(avail.left(), center.x() - w / 2,
                         qMax(avail.left(), avail.right() - w + 1));
    const int y = qBound(avail.top(), center.y() - h / 2,
                         qMax(avail.top(), avail.bottom() - h + 1));
    const QRect startRect(x, y, w, h);
    cancelWindowGeometryAnimation(m_pickerWindow);
    m_pickerWindow->setProperty("maximized", false);
    m_pickerWindow->setProperty("snapped", false);
    m_pickerWindow->setProperty("maxAnimating", false);
    m_pickerWindow->setProperty("normalGeometry", QRectF(startRect));
    m_pickerWindow->setGeometry(startRect);
    const HWND hwnd = reinterpret_cast<HWND>(m_pickerWindow->winId());
    // Let the QML surface (radius 28) be the only visible corner shape: DWM's own
    // 8px rounding + border would otherwise draw a second, squarer outline around it.
    const DWORD cornerPref = 1; // DWMWCP_DONOTROUND
    DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPref,
                          sizeof(cornerPref));
    const DWORD borderColor = 0xFFFFFFFE; // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &borderColor,
                          sizeof(borderColor));
    m_pickerWindow->show();
    forceForeground(m_pickerWindow);
}

void ShellController::openPicker(const QString &mode, const QString &filter,
                                 const QString &startDir, const QString &requester,
                                 const QString &suggestedName)
{
    openPickerInternal(mode, filter, startDir, requester, QString(), suggestedName);
}

bool ShellController::startPickerIpc(const QString &serverName, QString *error)
{
    if (!m_pickerIpc) {
        m_pickerIpc = new PickerIpcService(this);
        connect(m_pickerIpc, &PickerIpcService::pickRequested, this,
                &ShellController::handlePickerIpcRequest);
        connect(m_pickerIpc, &PickerIpcService::clientDisconnected, this, [this]() {
            if (m_picker && m_picker->active()
                && m_pickerRequester == QStringLiteral("api"))
                m_picker->cancel();
        });
    }
    return m_pickerIpc->listen(serverName, error);
}

void ShellController::stopPickerIpc()
{
    if (m_pickerIpc)
        m_pickerIpc->close();
}

bool ShellController::pickerBusy() const
{
    return (m_picker && m_picker->active())
        || (m_pickerWindow && m_pickerWindow->isVisible())
        || m_externalDialogHwnd != 0;
}

void ShellController::handlePickerIpcRequest(const PickerIpcRequest &request)
{
    if (!m_pickerIpc)
        return;
    if (lockActive()) {
        m_pickerIpc->finish(QStringLiteral("locked"), {}, QStringLiteral("Tender is locked"));
        return;
    }
    if (pickerBusy()) {
        m_pickerIpc->finish(QStringLiteral("busy"), {}, QStringLiteral("picker is busy"));
        return;
    }
    QString mode;
    if (request.mode == QLatin1String("open"))
        mode = QStringLiteral("openFile");
    else if (request.mode == QLatin1String("folder"))
        mode = QStringLiteral("pickFolder");
    else if (request.mode == QLatin1String("save"))
        mode = QStringLiteral("saveFile");
    else {
        m_pickerIpc->finish(QStringLiteral("error"), {}, QStringLiteral("unsupported mode"));
        return;
    }
    m_pickerApiOwnerHwnd = request.ownerHwnd;
    openPickerInternal(mode, request.filter, request.startDir, QStringLiteral("api"),
                       QString(), request.suggestedName, request.ownerRect,
                       request.title, request.defaultExt, request.multi);
    if (!m_picker || !m_picker->active()) {
        m_pickerApiOwnerHwnd = 0;
        m_pickerIpc->finish(QStringLiteral("error"), {}, QStringLiteral("picker unavailable"));
    }
}

void ShellController::handlePickerResult(bool accepted, const QString &path)
{
    const QString requester = m_pickerRequester;
    const QString context = m_pickerContext;
    QPointer<FileManagerService> originFile = m_pickerFileOrigin;
    m_pickerFileOrigin.clear();
    m_pickerRequester.clear();
    m_pickerContext.clear();
    m_pickerMulti = false;
    if (m_pickerWindow && m_pickerWindow->isVisible()) {
        if (reducedMotion())
            m_pickerWindow->hide();
        else
            QMetaObject::invokeMethod(m_pickerWindow, "fadeOutToHide");
    }
    if (requester == QStringLiteral("api")) {
        if (m_pickerIpc) {
            if (accepted && !path.isEmpty())
                m_pickerIpc->finish(QStringLiteral("ok"), {path}, QString());
            else
                m_pickerIpc->finish(QStringLiteral("cancelled"), {}, QString());
        }
        const HWND owner = reinterpret_cast<HWND>(m_pickerApiOwnerHwnd);
        m_pickerApiOwnerHwnd = 0;
        if (owner && IsWindow(owner))
            SetForegroundWindow(owner);
        return;
    }
    if (requester == QStringLiteral("external.dialog")) {
        finishExternalDialog(accepted, path);
        return;
    }
    if (requester.startsWith(QStringLiteral("capture.dir:"))) {
        if (accepted && !path.isEmpty() && m_settings) {
            const QString native = QDir::toNativeSeparators(path);
            if (requester.endsWith(QStringLiteral(":record")))
                m_settings->setCaptureRecordDir(native);
            else
                m_settings->setCaptureScreenshotDir(native);
            emit settingsChanged();
        }
        return;
    }
    if (requester == QStringLiteral("capture.saveAs")) {
        if (accepted && !path.isEmpty() && m_capture)
            m_capture->saveToPath(path);
        if (m_capture && m_capture->hasActiveOverlay()) {
            const int idx = m_capture->primaryScreenIndex();
            if (QQuickWindow *ov = m_captureOverlays.value(idx))
                forceForeground(ov);
        }
        return;
    }
    if (requester == QStringLiteral("nearby.send")) {
        if (accepted && !path.isEmpty() && m_nearby)
            m_nearby->addSendFile(path);
        return;
    }
    if (requester == QStringLiteral("nearby.dir")) {
        if (accepted && !path.isEmpty() && m_nearby)
            m_nearby->setReceiveDir(path);
        return;
    }
    if (requester == QStringLiteral("away.dir")) {
        if (accepted && !path.isEmpty() && m_away)
            m_away->setReceiveDir(QDir::toNativeSeparators(path));
        return;
    }
    if (requester == QStringLiteral("feel.openFile")) {
        if (accepted && !path.isEmpty() && m_feel)
            m_feel->openPath(path);
        return;
    }
    if (requester == QStringLiteral("feel.openFolder")) {
        if (accepted && !path.isEmpty() && m_feel)
            m_feel->navigateLibrary(path);
        return;
    }
    if (requester == QStringLiteral("feel.moveTarget")) {
        if (accepted && !path.isEmpty() && m_feel)
            m_feel->moveSelectedTo(path);
        return;
    }
    FileManagerService *file = originFile ? originFile.data() : activeFileService();
    if (accepted && requester == QStringLiteral("file.icon") && !context.isEmpty()) {
        if (file) {
            file->setCustomIcon(context, QDir::toNativeSeparators(path));
            file->refresh();
        }
    } else if (accepted && requester == QStringLiteral("file.openWith")) {
        if (file) {
            const QJsonDocument doc = QJsonDocument::fromJson(context.toUtf8());
            QStringList files;
            for (const QJsonValue &v : doc.array())
                files.append(v.toString());
            file->openWithExecutable(path, files);
        }
    } else {
        emit pickerResult(requester, accepted, path);
    }
    if (m_unlockWindow && m_unlockWindow->isVisible()) {
        forceForeground(m_unlockWindow);
    } else if (QQuickWindow *fw = fileWindowForService(originFile.data())) {
        forceForeground(fw);
    } else if (QQuickWindow *fw = activeOrVisibleFileWindow()) {
        forceForeground(fw);
    }
}

void ShellController::handlePickerResultMany(const QStringList &paths)
{
    if (m_pickerRequester != QStringLiteral("api")) {
        // Non-API callers are single-select today; keep their path for any
        // multi result that slips through.
        handlePickerResult(!paths.isEmpty(), paths.isEmpty() ? QString() : paths.first());
        return;
    }
    m_pickerFileOrigin.clear();
    m_pickerRequester.clear();
    m_pickerContext.clear();
    m_pickerMulti = false;
    if (m_pickerWindow && m_pickerWindow->isVisible()) {
        if (reducedMotion())
            m_pickerWindow->hide();
        else
            QMetaObject::invokeMethod(m_pickerWindow, "fadeOutToHide");
    }
    if (m_pickerIpc) {
        if (paths.size() > PickerIpcService::MaxMultiPaths)
            m_pickerIpc->finish(QStringLiteral("error"), {},
                                QStringLiteral("too many files"));
        else if (!paths.isEmpty())
            m_pickerIpc->finish(QStringLiteral("ok"), paths, QString());
        else
            m_pickerIpc->finish(QStringLiteral("cancelled"), {}, QString());
    }
    const HWND owner = reinterpret_cast<HWND>(m_pickerApiOwnerHwnd);
    m_pickerApiOwnerHwnd = 0;
    if (owner && IsWindow(owner))
        SetForegroundWindow(owner);
}

namespace {

COLORREF g_dialogShieldColor = RGB(0xFE, 0xF7, 0xFF);
ATOM g_dialogShieldClassAtom = 0;

LRESULT CALLBACK dialogShieldWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_ERASEBKGND || msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = nullptr;
        if (msg == WM_PAINT) {
            dc = BeginPaint(hwnd, &ps);
        } else {
            dc = reinterpret_cast<HDC>(wp);
        }
        if (dc) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            HBRUSH brush = CreateSolidBrush(g_dialogShieldColor);
            if (brush) {
                FillRect(dc, &rc, brush);
                DeleteObject(brush);
            }
        }
        if (msg == WM_PAINT)
            EndPaint(hwnd, &ps);
        return msg == WM_ERASEBKGND ? 1 : 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

void ShellController::ensureDialogShieldWindow()
{
    if (m_dialogShieldHwnd)
        return;
    if (!g_dialogShieldClassAtom) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &dialogShieldWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"TenderDialogShield";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        g_dialogShieldClassAtom = RegisterClassExW(&wc);
    }
    if (!g_dialogShieldClassAtom)
        return;
    // Created hidden once; shown with SetWindowPos + immediate fill when a
    // foreign file dialog is about to appear. A QQuickWindow cannot be used
    // here: its first show pays hundreds of ms of scene-graph/RHI init, and
    // the native dialog can be visible within ~0.8s of its creation.
    const HWND hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"TenderDialogShield", L"",
        WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    m_dialogShieldHwnd = hwnd;
}

void ShellController::showDialogShield()
{
    ensureDialogShieldWindow();
    const HWND hwnd = reinterpret_cast<HWND>(m_dialogShieldHwnd);
    if (!hwnd)
        return;
    // Matches Expressive.surface (dark #141218 / light #FEF7FF).
    g_dialogShieldColor = darkTheme() ? RGB(0x14, 0x12, 0x18) : RGB(0xFE, 0xF7, 0xFF);
    const int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    SetWindowPos(hwnd, HWND_TOPMOST, x, y, qMax(1, w), qMax(1, h),
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    RedrawWindow(hwnd, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE | RDW_ALLCHILDREN);
}

void ShellController::hideDialogShield()
{
    const HWND hwnd = reinterpret_cast<HWND>(m_dialogShieldHwnd);
    if (hwnd)
        ShowWindow(hwnd, SW_HIDE);
}

void ShellController::beginExternalDialogTakeover(quintptr hwnd, quint32 pid, const QString &kind)
{
    if (!m_dialogWatcher || !m_settings || !m_settings->takeoverFileDialogs() || lockActive()
        || !m_picker || !m_pickerWindow || m_externalDialogHwnd != 0
        || m_pickerWindow->isVisible() || m_picker->active()) {
        if (m_dialogWatcher)
            m_dialogWatcher->ignore(hwnd);
        return;
    }
    m_externalDialogHwnd = hwnd;
    m_externalDialogPid = pid;
    m_externalDialogKind = kind;
    // Cover the whole virtual desktop BEFORE the native dialog is shown so
    // it can never paint a frame (the dialog stays alive underneath).
    showDialogShield();
    const QString mode = kind == QStringLiteral("pickFolder") ? QStringLiteral("pickFolder")
                                                              : QStringLiteral("openFile");
    openPickerInternal(mode, QString(), QString(), QStringLiteral("external.dialog"),
                       QString::number(static_cast<qulonglong>(hwnd)));
    if (!m_pickerWindow || !m_pickerWindow->isVisible()) {
        const quintptr failed = m_externalDialogHwnd;
        m_externalDialogHwnd = 0;
        m_externalDialogPid = 0;
        m_externalDialogKind.clear();
        hideDialogShield();
        if (m_dialogWatcher && failed)
            m_dialogWatcher->ignore(failed);
        return;
    }
    m_externalFocusTimer.start();
}

void ShellController::onExternalDialogShown(quintptr hwnd, const QString &filter)
{
    if (!hwnd || hwnd != m_externalDialogHwnd)
        return;
    if (!filter.isEmpty() && m_picker && filter != m_picker->filter())
        m_picker->setFilter(filter);
    // The native dialog just became visible and may have taken foreground
    // (under our topmost shield). Give it back to the picker right away.
    if (m_pickerWindow && m_pickerWindow->isVisible())
        forceForeground(m_pickerWindow);
}

void ShellController::guardExternalDialogFocus()
{
    if (!m_externalDialogHwnd || !m_pickerWindow || !m_pickerWindow->isVisible())
        return;
    const HWND dlg = reinterpret_cast<HWND>(m_externalDialogHwnd);
    const HWND fg = GetForegroundWindow();
    if (!fg)
        return;
    const HWND shield = reinterpret_cast<HWND>(m_dialogShieldHwnd);
    if (fg == dlg || GetAncestor(fg, GA_ROOT) == dlg || (shield && fg == shield))
        forceForeground(m_pickerWindow);
}

void ShellController::finishExternalDialog(bool accepted, const QString &path)
{
    const quintptr hwnd = m_externalDialogHwnd;
    m_externalFocusTimer.stop();
    if (!hwnd) {
        hideDialogShield();
        return;
    }
    const bool alive = m_dialogWatcher && m_dialogWatcher->isDialogAlive(hwnd);
    bool drove = false;
    if (alive) {
        drove = accepted ? m_dialogWatcher->acceptDialog(hwnd, path)
                         : m_dialogWatcher->cancelDialog(hwnd);
    }
    if (!alive || !drove || !m_dialogWatcher->isDialogAlive(hwnd)) {
        completeExternalDialog();
        return;
    }
    m_externalDialogDeadline = QDateTime::currentMSecsSinceEpoch() + 1200;
    m_externalCloseTimer.start();
}

void ShellController::pollExternalDialogClose()
{
    if (!m_externalDialogHwnd) {
        m_externalCloseTimer.stop();
        return;
    }
    const bool alive = m_dialogWatcher && m_dialogWatcher->isDialogAlive(m_externalDialogHwnd);
    if (!alive || QDateTime::currentMSecsSinceEpoch() > m_externalDialogDeadline)
        completeExternalDialog();
}

void ShellController::completeExternalDialog()
{
    m_externalFocusTimer.stop();
    m_externalCloseTimer.stop();
    const quintptr hwnd = m_externalDialogHwnd;
    m_externalDialogHwnd = 0;
    m_externalDialogPid = 0;
    m_externalDialogKind.clear();
    hideDialogShield();
    if (!hwnd)
        return;
    const HWND dlg = reinterpret_cast<HWND>(hwnd);
    const bool alive = dlg && IsWindow(dlg);
    if (alive) {
        // Timed out with the dialog still open (overwrite prompt, validation
        // box, ...): leave it to the user natively.
        if (m_dialogWatcher)
            m_dialogWatcher->ignore(hwnd);
        WindowTracker::activateWindow(dlg);
    }
}

void ShellController::abortExternalDialogTakeover()
{
    if (!m_externalDialogHwnd) {
        hideDialogShield();
        return;
    }
    m_externalFocusTimer.stop();
    m_externalCloseTimer.stop();
    const quintptr hwnd = m_externalDialogHwnd;
    m_externalDialogHwnd = 0;
    m_externalDialogPid = 0;
    m_externalDialogKind.clear();
    hideDialogShield();
    if (hwnd && m_dialogWatcher)
        m_dialogWatcher->ignore(hwnd);
    // The native dialog was never hidden; cancelling the picker must not
    // send a cancel to it, so requester handling sees hwnd == 0 above.
    if (m_picker && m_picker->active())
        m_picker->cancel();
}

bool ShellController::transferWindowMinimized() const
{
    if (!m_transferWindow)
        return false;
    if (m_transferWindow->windowState() & Qt::WindowMinimized)
        return true;
    const HWND hwnd = reinterpret_cast<HWND>(m_transferWindow->winId());
    return hwnd && IsIconic(hwnd);
}

QString ShellController::transferOwnWindowTitle() const
{
    int active = 0;
    if (m_transfer) {
        const QVariantList tasks = m_transfer->tasks();
        for (const QVariant &v : tasks) {
            const QString s = v.toMap().value(QStringLiteral("state")).toString();
            if (s == QStringLiteral("queued") || s == QStringLiteral("running")
                || s == QStringLiteral("waitingUnlock") || s == QStringLiteral("waitingConflict")
                || s == QStringLiteral("waitingError"))
                ++active;
        }
    }
    if (active > 0)
        return QStringLiteral("传输 · 进行中 %1").arg(active);
    return QStringLiteral("传输 — Tender");
}

void ShellController::registerTransferOwnWindow()
{
    if (!m_transferWindow || !m_tracker)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(m_transferWindow->winId());
    if (!hwnd)
        return;
    m_transferOwnTitle = transferOwnWindowTitle();
    m_tracker->registerOwnWindow(hwnd, m_transferOwnTitle, QStringLiteral("glyph:transfer"));
    m_transferOwnRegistered = true;
}

void ShellController::unregisterTransferOwnWindow()
{
    if (!m_transferOwnRegistered)
        return;
    if (m_transferWindow && m_tracker) {
        const HWND hwnd = reinterpret_cast<HWND>(m_transferWindow->winId());
        if (hwnd)
            m_tracker->unregisterOwnWindow(hwnd);
    }
    m_transferOwnRegistered = false;
    m_transferOwnTitle.clear();
}

void ShellController::updateTransferOwnWindowTitle()
{
    if (!m_transferOwnRegistered || !m_transferWindow || !m_tracker)
        return;
    const QString title = transferOwnWindowTitle();
    if (title == m_transferOwnTitle)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(m_transferWindow->winId());
    if (!hwnd)
        return;
    m_transferOwnTitle = title;
    m_tracker->registerOwnWindow(hwnd, title, QStringLiteral("glyph:transfer"));
}

QVariantMap ShellController::transferNoticeItem() const
{
    const bool running = m_transferNoticeState == QStringLiteral("running");
    const qint64 ts = m_transferNoticeTimestamp > 0 ? m_transferNoticeTimestamp
                                                    : QDateTime::currentSecsSinceEpoch();
    QVariantMap map;
    map.insert(QStringLiteral("key"),
               running ? QStringLiteral("transfer:running") : QStringLiteral("transfer:done"));
    map.insert(QStringLiteral("kind"), QStringLiteral("transfer"));
    map.insert(QStringLiteral("transferState"),
               running ? QStringLiteral("running") : QStringLiteral("done"));
    map.insert(QStringLiteral("id"), QVariant::fromValue<uint>(0));
    map.insert(QStringLiteral("appId"), QString());
    map.insert(QStringLiteral("appName"), QStringLiteral("传输"));
    map.insert(QStringLiteral("title"),
               running ? QStringLiteral("传输中") : QStringLiteral("传输完成"));
    map.insert(QStringLiteral("body"), m_transferSummary);
    map.insert(QStringLiteral("timeText"),
               QDateTime::fromSecsSinceEpoch(ts).toString(QStringLiteral("HH:mm")));
    map.insert(QStringLiteral("iconKey"), QString());
    map.insert(QStringLiteral("timestamp"), ts);
    return map;
}

void ShellController::consumeTransferNotification()
{
    bool changed = false;
    if (!m_transferNoticeState.isEmpty() || m_transferToastVisible) {
        m_transferNoticeState.clear();
        m_transferSummary.clear();
        m_transferNoticeTimestamp = 0;
        m_transferToastVisible = false;
        changed = true;
    }
    if (m_transfer && m_transfer->keepFinished()) {
        m_transfer->setKeepFinished(false);
        changed = true;
    }
    if (changed) {
        emit notificationsChanged();
        updateNotificationWindow();
    }
}

void ShellController::discardTransferResults()
{
    if (m_transfer) {
        m_transfer->setKeepFinished(false);
        if (!m_transfer->busy())
            m_transfer->clearFinished();
    }
}

void ShellController::onTransferTasksChanged()
{
    updateTransferOwnWindowTitle();
    if (!m_transfer || m_transferNoticeState.isEmpty())
        return;
    const bool busy = m_transfer->busy();
    if (m_transferNoticeState == QStringLiteral("running") && !busy) {
        // Closed while running and the queue just went idle: replace the
        // pinned "running" item with a normal completion notice (results are
        // still retained because keepFinished stays enabled).
        m_transferSummary = FileTransferService::batchResultSummary(m_transfer->tasks());
        m_transferNoticeState = QStringLiteral("done");
        m_transferToastVisible = true;
        m_transferNoticeTimestamp = QDateTime::currentSecsSinceEpoch();
        playNotificationSound(SoundService::Kind::Transfer);
        emit notificationsChanged();
        updateNotificationWindow();
    } else if (m_transferNoticeState == QStringLiteral("done") && busy) {
        // A new task began while the previous completion result was held:
        // drop the stale notice.
        m_transferNoticeState.clear();
        m_transferSummary.clear();
        m_transferNoticeTimestamp = 0;
        m_transferToastVisible = false;
        m_transfer->setKeepFinished(false);
        emit notificationsChanged();
        updateNotificationWindow();
    }
}

void ShellController::showTransferWindow()
{
    if (!m_transferWindow || lockActive())
        return;
    consumeTransferNotification();
    if (transferWindowMinimized()) {
        m_transferWindow->showNormal();
        registerTransferOwnWindow();
        if (m_tracker)
            m_tracker->refreshNow();
        forceForeground(m_transferWindow);
        return;
    }
    if (m_transferWindow->isVisible())
        QMetaObject::invokeMethod(m_transferWindow, "cancelFadeOut");
    if (!m_transferWindow->isVisible()) {
        const QRect avail = primaryGeometry();
        const int w = 620;
        const int h = qMin(avail.height(), qMax(220, m_transferWindow->height()));
        const QPoint pos = m_transferHasSavedPos
            ? clampWindowPos(m_transferSavedPos, avail, w, h)
            : QPoint(avail.x() + (avail.width() - w) / 2,
                     avail.y() + (avail.height() - h) / 2);
        m_transferWindow->setX(pos.x());
        m_transferWindow->setY(pos.y());
        const HWND hwnd = reinterpret_cast<HWND>(m_transferWindow->winId());
        const DWORD cornerPref = 1; // DWMWCP_DONOTROUND
        DwmSetWindowAttribute(hwnd, 33, &cornerPref, sizeof(cornerPref));
        const DWORD borderColor = 0xFFFFFFFE; // DWMWA_COLOR_NONE
        DwmSetWindowAttribute(hwnd, 34, &borderColor, sizeof(borderColor));
        m_transferWindow->show();
    }
    registerTransferOwnWindow();
    if (m_tracker)
        m_tracker->refreshNow();
    forceForeground(m_transferWindow);
}

void ShellController::minimizeTransferWindow()
{
    if (!m_transferWindow || lockActive())
        return;
    if (!m_transferWindow->isVisible() || transferWindowMinimized())
        return;
    registerTransferOwnWindow();
    m_transferWindow->showMinimized();
    if (m_tracker)
        m_tracker->refreshNow();
}

void ShellController::openTransferFromNotification()
{
    if (m_notificationCenterWindow && m_notificationCenterWindow->isVisible())
        closeNotificationCenter();
    showTransferWindow();
}

void ShellController::hideTransferToast()
{
    if (!m_transferToastVisible)
        return;
    m_transferToastVisible = false;
    emit notificationsChanged();
    updateNotificationWindow();
}

void ShellController::finishHidePicker()
{
    if (!m_pickerWindow)
        return;
    cancelWindowGeometryAnimation(m_pickerWindow);
    m_pickerWindow->setProperty("maximized", false);
    m_pickerWindow->setProperty("snapped", false);
    m_pickerWindow->setProperty("maxAnimating", false);
    if (m_pickerWindow->isVisible())
        m_pickerWindow->hide();
}

void ShellController::closeTransferWindow()
{
    if (!m_transferWindow)
        return;
    const bool visible = m_transferWindow->isVisible();
    const bool minimized = transferWindowMinimized();
    const bool busy = m_transfer && m_transfer->busy();
    if (m_transfer)
        m_transfer->clearFinished();
    unregisterTransferOwnWindow();
    if (visible || minimized) {
        if (minimized || reducedMotion())
            m_transferWindow->hide();
        else
            QMetaObject::invokeMethod(m_transferWindow, "fadeOutToHide");
    }
    if (busy) {
        if (m_transfer)
            m_transfer->setKeepFinished(true);
        if (m_transferNoticeState != QStringLiteral("running")) {
            m_transferNoticeState = QStringLiteral("running");
            m_transferSummary = m_transfer ? m_transfer->summaryText() : QString();
            m_transferNoticeTimestamp = QDateTime::currentSecsSinceEpoch();
            m_transferToastVisible = true;
            emit notificationsChanged();
            updateNotificationWindow();
        }
    }
}

void ShellController::finishHideTransferWindow()
{
    unregisterTransferOwnWindow();
    if (m_transferWindow && m_transferWindow->isVisible())
        m_transferWindow->hide();
}

void ShellController::seedDemoTransfer()
{
    if (m_transfer)
        m_transfer->seedDemo();
    showTransferWindow();
}

QString ShellController::fileWindowTitle() const
{
    FileManagerService *svc = activeFileService();
    return svc ? svc->windowTitle() : QStringLiteral("Tender 文件");
}

FileManagerService *ShellController::activeFileService() const
{
    return m_activeFile ? m_activeFile.data() : m_file;
}

void ShellController::setActiveFileService(FileManagerService *svc)
{
    FileManagerService *target = svc ? svc : m_file;
    if (activeFileService() == target)
        return;
    m_activeFile = target;
    if (m_engine && m_engine->rootContext())
        m_engine->rootContext()->setContextProperty(QStringLiteral("File"), target);
    emit fileWindowTitleChanged();
}

void ShellController::updateSnapAvailability()
{
    if (!m_hook)
        return;
    const HWND fg = GetForegroundWindow();
    bool fileActive = m_pickerWindow && m_pickerWindow->isVisible() && m_pickerWindow->isActive();
    if (!fileActive) {
        for (const FileWindowEntry &e : m_fileWindows) {
            if (!e.window || !e.window->isVisible())
                continue;
            const HWND h = reinterpret_cast<HWND>(e.window->winId());
            // A minimized FileWindow keeps isVisible()/isActive() true in Qt;
            // never let it keep Win+Arrow captured while a native window is
            // in the foreground.
            if ((e.window->windowState() & Qt::WindowMinimized) || (h && IsIconic(h)))
                continue;
            if (e.window->isActive() || (fg && h && (fg == h || GetAncestor(fg, GA_ROOT) == h))) {
                fileActive = true;
                break;
            }
        }
    }
    if (!fileActive && m_feelWindow && m_feelWindow->isVisible()
        && !(m_feelWindow->windowState() & Qt::WindowMinimized)) {
        const HWND h = reinterpret_cast<HWND>(m_feelWindow->winId());
        if (m_feelWindow->isActive() || (fg && h && (fg == h || GetAncestor(fg, GA_ROOT) == h)))
            fileActive = true;
    }
    m_hook->setWindowSnapEnabled(fileActive);
    const bool desktopActive = m_desktopWindow && m_desktopWindow->isVisible()
        && m_desktopWindow->isActive();
    m_hook->setDesktopActive(desktopActive);
    m_hook->setDesktopPagingEnabled(m_settings && m_settings->desktopIconsPagingEnabled());
}

bool ShellController::anyFileWindowVisible() const
{
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.window && e.window->isVisible())
            return true;
    }
    return false;
}

QQuickWindow *ShellController::activeOrVisibleFileWindow() const
{
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.window && e.window->isVisible() && e.window->isActive())
            return e.window;
    }
    if (QQuickWindow *activeSvcWindow = fileWindowForService(activeFileService())) {
        if (activeSvcWindow->isVisible())
            return activeSvcWindow;
    }
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.window && e.window->isVisible())
            return e.window;
    }
    return nullptr;
}

QQuickWindow *ShellController::fileWindowForService(FileManagerService *svc) const
{
    if (!svc)
        return nullptr;
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.service == svc)
            return e.window;
    }
    return nullptr;
}

FileManagerService *ShellController::fileServiceForWindow(QQuickWindow *window) const
{
    if (!window)
        return nullptr;
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.window == window)
            return e.service;
    }
    return nullptr;
}

ShellController::FileWindowEntry *ShellController::fileWindowEntryFor(QObject *windowObj)
{
    QQuickWindow *w = qobject_cast<QQuickWindow *>(windowObj);
    if (!w)
        return nullptr;
    for (FileWindowEntry &e : m_fileWindows) {
        if (e.window == w)
            return &e;
    }
    return nullptr;
}

ShellController::FileWindowEntry *ShellController::fileWindowEntryForService(FileManagerService *svc) const
{
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.service == svc)
            return const_cast<FileWindowEntry *>(&e);
    }
    return nullptr;
}

void ShellController::reloadOtherFileLocations(FileManagerService *except)
{
    if (m_syncingFileLocations)
        return;
    m_syncingFileLocations = true;
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.service && e.service != except)
            e.service->reloadLocations();
    }
    m_syncingFileLocations = false;
}

void ShellController::wireFileService(FileManagerService *svc)
{
    connect(svc, &FileManagerService::pathChanged, this, [this, svc]() {
        if (!svc->path().isEmpty() && !FileManagerService::isRecyclePath(svc->path()))
            m_settings->setFileManagerLastPath(svc->path());
        updateFileWindowTitleForService(svc);
        emit fileWindowTitleChanged();
    });
    connect(svc, &FileManagerService::locationsChanged, this, [this, svc]() {
        reloadOtherFileLocations(svc);
    });
    connect(svc, &FileManagerService::directoryMoved, this,
            [this](const QString &oldPrefix, const QString &newPrefix) {
                handlePathsMoved(oldPrefix, newPrefix);
            });
    connect(svc, &FileManagerService::pinRequested, this,
            [this](const QString &path, const QString &where) { toggleFilePathPinned(path, where); });
    connect(svc, &FileManagerService::lockAppRequested, this, [this](const QString &path) {
        if (!m_registry || path.isEmpty())
            return;
        const QString appId = m_registry->appIdForPath(path);
        if (!appId.isEmpty())
            lockApp(appId);
    });
    connect(svc, &FileManagerService::explorerLaunched, this, [this](const QString &dir) {
        if (m_shellWatcher)
            m_shellWatcher->suppressPath(dir, 8000);
    });
    connect(svc, &FileManagerService::transferRequested, this,
            [this, svc](const QString &kind, const QStringList &sources, const QString &destDir,
                        bool permanent, const QStringList &selectNames, bool clearClipboardAfter) {
                if (!m_transfer)
                    return;
                const int id = m_transfer->enqueueFromFileManager(
                    kind, sources, destDir, permanent, selectNames, clearClipboardAfter);
                if (id > 0)
                    m_taskFileOrigin.insert(id, svc);
            });
    connect(svc, &FileManagerService::renameRequested, this,
            [this, svc](const QString &path, const QString &newName) {
                if (!m_transfer)
                    return;
                const int id = m_transfer->enqueueRename(path, newName);
                if (id > 0)
                    m_taskFileOrigin.insert(id, svc);
            });
    connect(svc, &FileManagerService::newFolderRequested, this,
            [this, svc](const QString &dir, const QString &name) {
                if (!m_transfer)
                    return;
                const int id = m_transfer->enqueueNewFolder(dir, name);
                if (id > 0)
                    m_taskFileOrigin.insert(id, svc);
            });
    connect(svc, &FileManagerService::restoreRequested, this,
            [this, svc](const QStringList &sources) {
                if (!m_transfer)
                    return;
                const int id = m_transfer->enqueueRestore(sources);
                if (id > 0)
                    m_taskFileOrigin.insert(id, svc);
            });
    connect(svc, &FileManagerService::undoActionRequested, this,
            [this, svc](const QString &kind, const QStringList &sources, const QString &destDir,
                        const QString &newName, bool permanent) {
                if (!m_transfer)
                    return;
                const int id = m_transfer->enqueueUndo(kind, sources, destDir, newName, permanent);
                if (id > 0)
                    m_taskFileOrigin.insert(id, svc);
            });
    connect(svc, &FileManagerService::pickerRequested, this,
            [this, svc](const QString &mode, const QString &filter, const QString &startDir,
                        const QString &requester, const QString &context) {
                m_pickerFileOrigin = svc;
                openPickerInternal(mode, filter, startDir, requester, context);
            });
}

void ShellController::rewriteStoredPaths(const QString &oldPrefix, const QString &newPrefix)
{
    if (!m_settings || oldPrefix.isEmpty() || newPrefix.isEmpty()
        || oldPrefix.compare(newPrefix, Qt::CaseInsensitive) == 0)
        return;
    const QString last = m_settings->fileManagerLastPath();
    if (FileManagerService::pathIsUnder(last, oldPrefix))
        m_settings->setFileManagerLastPath(
            FileManagerService::rewritePathPrefix(last, oldPrefix, newPrefix));
    QStringList quick = m_settings->fileManagerQuickAccess();
    bool quickChanged = false;
    for (QString &p : quick) {
        if (FileManagerService::pathIsUnder(p, oldPrefix)) {
            p = FileManagerService::rewritePathPrefix(p, oldPrefix, newPrefix);
            quickChanged = true;
        }
    }
    if (quickChanged)
        m_settings->setFileManagerQuickAccess(quick);
    QStringList frequent = m_settings->fileManagerFrequent();
    bool frequentChanged = false;
    for (QString &entry : frequent) {
        const int tab = entry.indexOf(QLatin1Char('\t'));
        if (tab <= 0)
            continue;
        const QString path = entry.mid(tab + 1);
        if (!FileManagerService::pathIsUnder(path, oldPrefix))
            continue;
        entry = entry.left(tab + 1)
            + FileManagerService::rewritePathPrefix(path, oldPrefix, newPrefix);
        frequentChanged = true;
    }
    if (frequentChanged)
        m_settings->setFileManagerFrequent(frequent);
}

void ShellController::handlePathsMoved(const QString &oldPrefix, const QString &newPrefix)
{
    if (oldPrefix.isEmpty() || newPrefix.isEmpty()
        || oldPrefix.compare(newPrefix, Qt::CaseInsensitive) == 0)
        return;
    rewriteStoredPaths(oldPrefix, newPrefix);
    bool any = false;
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.service && e.service->applyMovedPath(oldPrefix, newPrefix))
            any = true;
    }
    if (m_file && !m_file->path().isEmpty() && m_file->applyMovedPath(oldPrefix, newPrefix))
        any = true;
    if (!any)
        return;
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.service)
            e.service->reloadLocations();
    }
    emit fileWindowTitleChanged();
}

void ShellController::handlePathsRemoved(const QString &removedPrefix)
{
    if (removedPrefix.isEmpty())
        return;
    bool any = false;
    for (const FileWindowEntry &e : m_fileWindows) {
        if (!e.service)
            continue;
        if (e.service->applyRemovedPath(removedPrefix,
                                        e.service->defaultFallbackPath(removedPrefix)))
            any = true;
    }
    if (!any)
        return;
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.service)
            e.service->reloadLocations();
    }
    emit fileWindowTitleChanged();
}

QString ShellController::initialFileWindowPath() const
{
    if (m_settings) {
        for (const QString &raw : m_settings->fileManagerFrequent()) {
            const int tab = raw.indexOf(QLatin1Char('\t'));
            if (tab <= 0)
                continue;
            const QString path = FileManagerService::normalizeInputPath(raw.mid(tab + 1));
            if (!path.isEmpty() && !FileManagerService::isShellPath(path)
                && QFileInfo(path).isDir())
                return path;
        }
        const QString last = m_settings->fileManagerLastPath();
        if (!last.isEmpty() && QDir(last).exists())
            return last;
    }
    return QDir::homePath();
}

bool ShellController::hotkeyExplorerEnabled() const
{
    return m_settings->hotkeyExplorer() == QStringLiteral("win+e");
}

void ShellController::setHotkeyExplorerEnabled(bool value)
{
    m_settings->setHotkeyExplorer(value ? QStringLiteral("win+e") : QStringLiteral("off"));
}

bool ShellController::folderHandlerEnabled() const
{
    return m_settings && m_settings->folderHandler();
}

bool ShellController::redirectWindowsEnabled() const
{
    return m_settings && m_settings->redirectWindows();
}

bool ShellController::takeoverFileDialogsEnabled() const
{
    return m_settings && m_settings->takeoverFileDialogs();
}

bool ShellController::selfHealEnabled() const
{
    return m_settings && m_settings->selfHeal();
}

QString ShellController::assocStatus() const
{
    return m_settings ? m_settings->assocStatus() : QStringLiteral("disabled");
}

bool ShellController::desktopIconsEnabled() const
{
    return m_settings && m_settings->desktopIconsEnabled();
}

bool ShellController::desktopIconsAutoArrange() const
{
    return m_settings && m_settings->desktopIconsAutoArrange();
}

bool ShellController::desktopIconsShowRecycleBin() const
{
    return m_settings && m_settings->desktopIconsShowRecycleBin();
}

bool ShellController::desktopIconsPagingEnabled() const
{
    return m_settings && m_settings->desktopIconsPagingEnabled();
}

void ShellController::setDesktopIconsPagingEnabled(bool value)
{
    if (m_settings)
        m_settings->setDesktopIconsPagingEnabled(value);
}

void ShellController::desktopPageNext()
{
    if (!(m_desktop && m_settings && m_settings->desktopIconsPagingEnabled()))
        return;
    if (m_desktopWindow
        && QMetaObject::invokeMethod(m_desktopWindow, "flipPage", Q_ARG(QVariant, 1)))
        return;
    m_desktop->nextPage();
}

void ShellController::desktopPagePrev()
{
    if (!(m_desktop && m_settings && m_settings->desktopIconsPagingEnabled()))
        return;
    if (m_desktopWindow
        && QMetaObject::invokeMethod(m_desktopWindow, "flipPage", Q_ARG(QVariant, -1)))
        return;
    m_desktop->prevPage();
}

void ShellController::desktopPageGo(int page)
{
    if (m_desktop && m_settings && m_settings->desktopIconsPagingEnabled())
        m_desktop->setCurrentPage(page);
}

bool ShellController::winKeyDown() const
{
    return m_hook ? m_hook->winDown() : false;
}

void ShellController::markWinComboConsumed()
{
    if (m_hook)
        m_hook->markWinComboConsumed();
}

QString ShellController::desktopIconsStatus() const
{
    return m_settings ? m_settings->desktopIconsStatus() : QStringLiteral("disabled");
}

bool ShellController::desktopLayerActive() const
{
    return m_desktopHost && m_desktopHost->active();
}

void ShellController::setDesktopIconsEnabled(bool enabled)
{
    if (!enabled) {
        disableDesktopLayer(true);
        return;
    }
    if (m_settings && m_settings->desktopIconsEnabled() && m_desktopHost && m_desktopHost->active())
        return;
    if (enableDesktopLayer(true) && m_settings)
        m_settings->setDesktopIconsEnabled(true);
    emit desktopIconsChanged();
}

void ShellController::setDesktopIconsAutoArrange(bool value)
{
    if (m_settings)
        m_settings->setDesktopIconsAutoArrange(value);
    emit desktopIconsChanged();
}

void ShellController::setDesktopIconsShowRecycleBin(bool value)
{
    if (m_settings)
        m_settings->setDesktopIconsShowRecycleBin(value);
    emit desktopIconsChanged();
}

void ShellController::restoreNativeDesktop()
{
    disableDesktopLayer(true);
}

void ShellController::showDesktopForCli()
{
    enableDesktopLayer(false);
}

bool ShellController::enableDesktopLayer(bool persistSetting)
{
    if (!m_desktopWindow || !m_desktop || !m_desktopHost)
        return false;
    if (m_desktopHost->active())
        return true;
    const HWND prevFg = GetForegroundWindow();
    m_desktopWindow->setGeometry(primaryGeometry());
    m_desktopHost->setLayerWindow(m_desktopWindow);
    if (!m_desktopWindow->isVisible())
        m_desktopWindow->show();
    m_desktopHost->reapplyLayer();
    QString err;
    const bool ok = m_desktopHost->activate(&err);
    if (!ok) {
        if (m_desktopWindow->isVisible())
            m_desktopWindow->hide();
        DesktopShellHost::restoreDefView();
        if (persistSetting && m_settings)
            m_settings->setDesktopIconsEnabled(false);
        if (m_settings)
            m_settings->setDesktopIconsStatus(QStringLiteral("unsupported"));
        emit desktopIconsChanged();
        return false;
    }
    m_desktop->start();
    if (prevFg && IsWindow(prevFg) && GetForegroundWindow() != prevFg) {
        if (winutil::isWindowOurs(prevFg))
            SetForegroundWindow(prevFg);
        else
            WindowTracker::activateWindow(prevFg);
    }
    if (m_settings)
        m_settings->setDesktopIconsStatus(QStringLiteral("ok"));
    emit desktopIconsChanged();
    return true;
}

void ShellController::disableDesktopLayer(bool persistSetting)
{
    if (m_desktopHost)
        m_desktopHost->deactivate();
    if (m_desktop)
        m_desktop->stop();
    if (m_desktopWindow && m_desktopWindow->isVisible())
        m_desktopWindow->hide();
    if (persistSetting && m_settings) {
        m_settings->setDesktopIconsEnabled(false);
        m_settings->setDesktopIconsStatus(QStringLiteral("disabled"));
    }
    emit desktopIconsChanged();
}

void ShellController::applyDesktopLayerGeometry()
{
    if (m_desktopWindow && m_desktopHost && m_desktopHost->active()) {
        m_desktopWindow->setGeometry(primaryGeometry());
        m_desktopHost->reapplyLayer();
    }
}

void ShellController::setFolderHandlerEnabled(bool enabled)
{
    if (!m_settings || !m_folderAssoc)
        return;
    if (m_noFolderRedirect) {
        m_settings->setFolderHandler(false);
        m_settings->setAssocStatus(QStringLiteral("disabled"));
        emit assocChanged();
        return;
    }
    if (!enabled) {
        m_folderAssoc->restore();
        m_folderAssocApplied = false;
        m_settings->setFolderHandler(false);
        m_settings->setAssocStatus(QStringLiteral("disabled"));
        m_assocTimer.stop();
        emit assocChanged();
        return;
    }
    const FolderAssociationResult result = m_folderAssoc->apply();
    if (result.ok) {
        m_folderAssocApplied = true;
        m_settings->setFolderHandler(true);
        m_settings->setAssocStatus(QStringLiteral("ok"));
        const QString build = FolderAssociation::windowsBuildString();
        if (!build.isEmpty())
            m_settings->setEnvLastBuild(build);
        if (m_settings->selfHeal())
            m_assocTimer.start();
    } else {
        m_settings->setFolderHandler(false);
        m_settings->setAssocStatus(m_settings->redirectWindows()
                                       ? QStringLiteral("fallback")
                                       : QStringLiteral("failed"));
    }
    emit assocChanged();
}

void ShellController::setRedirectWindowsEnabled(bool enabled)
{
    if (!m_settings)
        return;
    m_settings->setRedirectWindows(enabled);
    updateShellWatcher();
    emit assocChanged();
}

void ShellController::setTakeoverFileDialogsEnabled(bool enabled)
{
    if (!m_settings)
        return;
    if (!enabled)
        abortExternalDialogTakeover();
    m_settings->setTakeoverFileDialogs(enabled);
    updateDialogWatcher();
    emit dialogTakeoverChanged();
}

void ShellController::setSelfHealEnabled(bool enabled)
{
    if (!m_settings)
        return;
    m_settings->setSelfHeal(enabled);
    if (enabled && !m_noFolderRedirect && m_settings->folderHandler())
        m_assocTimer.start();
    else
        m_assocTimer.stop();
    emit assocChanged();
}

void ShellController::reapplyFolderAssociation()
{
    if (!m_settings || !m_folderAssoc)
        return;
    if (m_noFolderRedirect) {
        emit assocChanged();
        return;
    }
    const FolderAssociationResult result = m_folderAssoc->apply();
    if (result.ok) {
        m_folderAssocApplied = true;
        m_settings->setFolderHandler(true);
        m_settings->setAssocStatus(QStringLiteral("ok"));
        const QString build = FolderAssociation::windowsBuildString();
        if (!build.isEmpty())
            m_settings->setEnvLastBuild(build);
        if (m_settings->selfHeal())
            m_assocTimer.start();
    } else {
        m_settings->setAssocStatus(m_settings->redirectWindows()
                                       ? QStringLiteral("fallback")
                                       : QStringLiteral("failed"));
    }
    emit assocChanged();
}

void ShellController::restoreFolderAssociation()
{
    if (!m_settings || !m_folderAssoc)
        return;
    m_folderAssocApplied = false;
    const FolderAssociationResult result = m_folderAssoc->restore();
    m_settings->setFolderHandler(false);
    m_assocTimer.stop();
    m_settings->setAssocStatus(result.ok ? QStringLiteral("disabled")
                                         : QStringLiteral("failed"));
    emit assocChanged();
}

void ShellController::restoreFolderAssociationForExit()
{
    if (m_noFolderRedirect || !m_folderAssoc || !m_folderAssocApplied)
        return;
    m_folderAssocApplied = false;
    const FolderAssociationResult result = m_folderAssoc->restore();
    if (m_settings && result.ok)
        m_settings->setAssocStatus(QStringLiteral("disabled"));
    // Keep fileManager.folderHandler=true: the next start re-applies the verb.
    emit assocChanged();
}

bool ShellController::feelTakeoverEnabled() const
{
    return m_settings && m_settings->feelTakeover();
}

QString ShellController::feelTakeoverStatus() const
{
    return m_settings ? m_settings->feelTakeoverStatus() : QStringLiteral("disabled");
}

void ShellController::setFeelTakeoverEnabled(bool enabled)
{
    if (!m_settings || !m_mediaAssoc)
        return;
    if (m_noFolderRedirect) {
        m_settings->setFeelTakeover(false);
        m_settings->setFeelTakeoverStatus(QStringLiteral("disabled"));
        emit feelTakeoverChanged();
        return;
    }
    if (!enabled) {
        m_mediaAssoc->restore();
        m_mediaAssocApplied = false;
        m_settings->setFeelTakeover(false);
        m_settings->setFeelTakeoverStatus(QStringLiteral("disabled"));
        emit feelTakeoverChanged();
        return;
    }
    const MediaAssociationResult result = m_mediaAssoc->apply();
    if (result.ok) {
        m_mediaAssocApplied = true;
        m_settings->setFeelTakeover(true);
        m_settings->setFeelTakeoverStatus(QStringLiteral("ok"));
        if (m_settings->selfHeal())
            m_assocTimer.start();
    } else {
        m_settings->setFeelTakeover(false);
        m_settings->setFeelTakeoverStatus(QStringLiteral("failed"));
    }
    emit feelTakeoverChanged();
}

void ShellController::reapplyFeelTakeover()
{
    if (!m_settings || !m_mediaAssoc)
        return;
    if (m_noFolderRedirect) {
        emit feelTakeoverChanged();
        return;
    }
    const MediaAssociationResult result = m_mediaAssoc->apply();
    if (result.ok) {
        m_mediaAssocApplied = true;
        m_settings->setFeelTakeover(true);
        m_settings->setFeelTakeoverStatus(QStringLiteral("ok"));
        if (m_settings->selfHeal())
            m_assocTimer.start();
    } else {
        m_settings->setFeelTakeoverStatus(QStringLiteral("failed"));
    }
    emit feelTakeoverChanged();
}

void ShellController::restoreFeelTakeover()
{
    if (!m_settings || !m_mediaAssoc)
        return;
    m_mediaAssocApplied = false;
    const MediaAssociationResult result = m_mediaAssoc->restore();
    m_settings->setFeelTakeover(false);
    m_settings->setFeelTakeoverStatus(result.ok ? QStringLiteral("disabled")
                                               : QStringLiteral("failed"));
    emit feelTakeoverChanged();
}

void ShellController::restoreFeelTakeoverForExit()
{
    if (m_noFolderRedirect || !m_mediaAssoc || !m_mediaAssocApplied)
        return;
    m_mediaAssocApplied = false;
    const MediaAssociationResult result = m_mediaAssoc->restore();
    if (m_settings && result.ok)
        m_settings->setFeelTakeoverStatus(QStringLiteral("disabled"));
    // Keep feel.takeover=true: the next start re-applies the associations.
    emit feelTakeoverChanged();
}

void ShellController::reconcileFeelTakeover()
{
    if (!m_settings || !m_mediaAssoc)
        return;
    if (m_noFolderRedirect || !m_settings->feelTakeover()) {
        m_settings->setFeelTakeoverStatus(QStringLiteral("disabled"));
        emit feelTakeoverChanged();
        return;
    }
    // Detect user overrides only; never silently re-take over a default app
    // the user picked manually (toggle off/on re-applies explicitly).
    const MediaAssociationResult result = m_mediaAssoc->reconcile(false);
    if (result.ok)
        m_mediaAssocApplied = true;
    m_settings->setFeelTakeoverStatus(result.status);
    emit feelTakeoverChanged();
}

void ShellController::updateShellWatcher()
{
    if (!m_shellWatcher)
        return;
    if (!m_noFolderRedirect && m_settings && m_settings->redirectWindows())
        m_shellWatcher->start();
    else
        m_shellWatcher->stop();
}

void ShellController::updateDialogWatcher()
{
    if (!m_dialogWatcher)
        return;
    if (m_settings && m_settings->takeoverFileDialogs()) {
        m_dialogWatcher->start();
    } else {
        abortExternalDialogTakeover();
        m_dialogWatcher->stop();
    }
}

void ShellController::reconcileFolderAssociation()
{
    if (!m_settings || !m_folderAssoc)
        return;
    if (m_noFolderRedirect || !m_settings->folderHandler()) {
        m_settings->setAssocStatus(QStringLiteral("disabled"));
        emit assocChanged();
        return;
    }
    const FolderAssociationResult result = m_folderAssoc->reconcile(m_settings->selfHeal());
    if (result.ok)
        m_folderAssocApplied = true;
    QString status = result.status;
    if (!result.ok && status == QStringLiteral("failed"))
        status = m_settings->redirectWindows() ? QStringLiteral("fallback")
                                               : QStringLiteral("failed");
    m_settings->setAssocStatus(status);
    emit assocChanged();
}

void ShellController::runRedirectProbe(const QString &target, const QString &outFile)
{
    if (!m_shellWatcher)
        return;
    m_redirectProbeDone = false;
    // Restart so currently open Explorer windows count as pre-existing.
    m_shellWatcher->stop();
    m_shellWatcher->start();

    auto writeAndQuit = [this, outFile](const QJsonObject &object) {
        QFile out(outFile);
        if (out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            out.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
        if (m_shellWatcher)
            m_shellWatcher->stop();
        requestQuit();
    };

    connect(m_shellWatcher, &FileShellWatcher::redirected, this,
            [this, target, writeAndQuit](const QString &path, quintptr hwnd) {
                if (m_redirectProbeDone)
                    return;
                m_redirectProbeDone = true;
                const qint64 elapsed = m_redirectProbeTimer.isValid()
                    ? m_redirectProbeTimer.elapsed() : 0;
                QTimer::singleShot(900, this, [this, target, path, hwnd, elapsed,
                                               writeAndQuit]() {
                    QJsonObject object;
                    object.insert(QStringLiteral("ok"), true);
                    object.insert(QStringLiteral("target"), target);
                    object.insert(QStringLiteral("redirectedPath"), path);
                    object.insert(QStringLiteral("elapsedMs"), elapsed);
                    object.insert(QStringLiteral("explorerWindowClosed"),
                                  !IsWindow(reinterpret_cast<HWND>(hwnd)));
                    QQuickWindow *fw = activeOrVisibleFileWindow();
                    FileManagerService *fs = fw ? fileServiceForWindow(fw) : nullptr;
                    object.insert(QStringLiteral("fileWindowVisible"), fw != nullptr);
                    object.insert(QStringLiteral("fileWindowPath"),
                                  fs ? fs->path()
                                     : (fileManagerService() ? fileManagerService()->path()
                                                             : QString()));
                    writeAndQuit(object);
                });
            });
    connect(m_shellWatcher, &FileShellWatcher::redirectFailed, this,
            [this, target, writeAndQuit](quintptr, const QString &reason) {
                if (m_redirectProbeDone)
                    return;
                m_redirectProbeDone = true;
                if (m_shellWatcher)
                    m_shellWatcher->closeNewExplorerWindows();
                QJsonObject object;
                object.insert(QStringLiteral("ok"), false);
                object.insert(QStringLiteral("target"), target);
                object.insert(QStringLiteral("error"), reason);
                object.insert(QStringLiteral("elapsedMs"),
                              m_redirectProbeTimer.isValid()
                                  ? m_redirectProbeTimer.elapsed() : 0);
                writeAndQuit(object);
            });
    QTimer::singleShot(7000, this, [this, target, writeAndQuit]() {
        if (m_redirectProbeDone)
            return;
        m_redirectProbeDone = true;
        if (m_shellWatcher)
            m_shellWatcher->closeNewExplorerWindows();
        QJsonObject object;
        object.insert(QStringLiteral("ok"), false);
        object.insert(QStringLiteral("target"), target);
        object.insert(QStringLiteral("error"), QStringLiteral("timeout"));
        object.insert(QStringLiteral("elapsedMs"),
                      m_redirectProbeTimer.isValid() ? m_redirectProbeTimer.elapsed() : 0);
        writeAndQuit(object);
    });

    m_redirectProbeTimer.restart();
    const bool isShell = target.startsWith(QStringLiteral("shell:"), Qt::CaseInsensitive);
    std::wstring params;
    if (isShell) {
        params = target.toStdWString();
    } else if (!target.isEmpty()) {
        params = (QLatin1Char('"') + QDir::toNativeSeparators(target) + QLatin1Char('"'))
                     .toStdWString();
    } else {
        QJsonObject object;
        object.insert(QStringLiteral("ok"), false);
        object.insert(QStringLiteral("error"), QStringLiteral("missing target"));
        writeAndQuit(object);
        return;
    }
    ShellExecuteW(nullptr, L"open", L"explorer.exe", params.c_str(), nullptr, SW_SHOWNORMAL);
}

void ShellController::updateFileWindowTitleForService(FileManagerService *svc)
{
    FileWindowEntry *entry = fileWindowEntryForService(svc);
    if (!entry || !entry->window || !entry->window->isVisible())
        return;
    const HWND hwnd = reinterpret_cast<HWND>(entry->window->winId());
    if (m_tracker)
        m_tracker->registerOwnWindow(hwnd, svc->windowTitle(), QStringLiteral("glyph:tender"));
}

void ShellController::openFileWindow(const QString &path, const QString &select)
{
    if (!m_engine || lockActive())
        return;

    // Each folder window owns its own FileManagerService (navigation history,
    // selection, sort, watcher, undo stack) exposed to QML as `File` through a
    // per-window child context. The global `File` context follows the active
    // window for cross-window QML (desktop Ctrl+Z, picker breadcrumb, ...).
    auto *svc = new FileManagerService(m_icons, m_settings, this);
    wireFileService(svc);
    auto *ctx = new QQmlContext(m_engine->rootContext(), this);
    ctx->setContextProperty(QStringLiteral("File"), svc);

    QQmlComponent component(m_engine,
                            QUrl(QStringLiteral("qrc:/qt/qml/Tender/qml/FileWindow.qml")));
    QObject *obj = component.create(ctx);
    auto *win = qobject_cast<QQuickWindow *>(obj);
    if (!win) {
        qWarning("Tender: failed to create FileWindow instance: %s",
                 qPrintable(component.errorString()));
        if (obj)
            delete obj;
        delete ctx;
        delete svc;
        return;
    }
    QQmlEngine::setObjectOwnership(win, QQmlEngine::CppOwnership);

    if (!path.isEmpty()) {
        const QString normalized = FileManagerService::normalizeInputPath(path);
        if (!select.isEmpty() && !normalized.isEmpty() && QFileInfo(normalized).isDir())
            svc->navigateSelect(normalized, select);
        else
            svc->navigate(path);
    } else {
        const QString initial = initialFileWindowPath();
        if (!initial.isEmpty())
            svc->navigate(initial);
    }

    // Geometry: reuse the saved rect for the first window and cascade any
    // additional windows so they never land exactly on top of each other.
    const QRect avail = primaryGeometry();
    QRect target;
    const QString saved = m_settings->fileManagerWindowGeometry();
    if (!saved.isEmpty()) {
        const QStringList parts = saved.split(QLatin1Char(','), Qt::SkipEmptyParts);
        if (parts.size() == 4) {
            bool okX = false, okY = false, okW = false, okH = false;
            const int x = parts.at(0).toInt(&okX);
            const int y = parts.at(1).toInt(&okY);
            const int w = parts.at(2).toInt(&okW);
            const int h = parts.at(3).toInt(&okH);
            if (okX && okY && okW && okH) {
                const QRect candidate(x, y, qMax(760, w), qMax(480, h));
                if (candidate.intersects(avail) && candidate.width() > 200
                    && candidate.height() > 200)
                    target = candidate;
            }
        }
    }
    if (!target.isValid()) {
        const int w = qMin(1120, qMax(760, avail.width() - 80));
        const int h = qMin(720, qMax(480, avail.height() - 80));
        target = QRect(avail.x() + (avail.width() - w) / 2,
                       avail.y() + (avail.height() - h) / 2, w, h);
    }
    int openWindows = 0;
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.window && e.window->isVisible())
            ++openWindows;
    }
    if (openWindows > 0) {
        const int step = 32 * (((openWindows - 1) % 6) + 1);
        target.translate(step, step);
        target.moveLeft(qBound(avail.x(), target.x(),
                               qMax(avail.x(), avail.x() + avail.width() - target.width())));
        target.moveTop(qBound(avail.y(), target.y(),
                              qMax(avail.y(), avail.y() + avail.height() - target.height())));
    }

    m_fileWindows.append(FileWindowEntry{win, svc, ctx});

    connect(win, &QQuickWindow::activeChanged, this, [this, svc, win]() {
        if (win->isVisible() && win->isActive())
            setActiveFileService(svc);
        updateSnapAvailability();
    });
    connect(win, &QQuickWindow::visibleChanged, this, [this, svc, win]() {
        if (win->isVisible()) {
            updateFileWindowTitleForService(svc);
            if (win->isActive())
                setActiveFileService(svc);
        }
        updateSnapAvailability();
    });
    connect(win, &QWindow::windowStateChanged, this, [this](Qt::WindowState) {
        updateSnapAvailability();
    });
    connect(win, &QObject::destroyed, this, [this, win]() {
        for (int i = m_fileWindows.size() - 1; i >= 0; --i) {
            if (m_fileWindows.at(i).window == win)
                m_fileWindows.removeAt(i);
        }
        updateSnapAvailability();
    });

    cancelWindowGeometryAnimation(win);
    win->setGeometry(target);
    win->setProperty("maximized", false);
    win->setProperty("maxAnimating", false);
    win->setProperty("snapped", false);
    win->setProperty("normalGeometry", QRectF(target));
    // Guarantee a per-pixel transparent native surface before the first show:
    // if the window is realized while the QML Window.color binding is still
    // the default white, DWM keeps an opaque square background and the white
    // corner shows outside the rounded QML surface.
    win->setIcon(makeTenderWindowIcon());
    win->setColor(QColor(0, 0, 0, 0));
    win->show();
    const HWND hwnd = reinterpret_cast<HWND>(win->winId());
    const quintptr hwndKey = reinterpret_cast<quintptr>(hwnd);
    m_fileWindowHwnds.insert(hwndKey);
    connect(win, &QObject::destroyed, this,
            [this, hwndKey]() { m_fileWindowHwnds.remove(hwndKey); });
    // QML surface (radius 28) draws the only rounded shape. DWM's own 8px
    // rounding + frame would expose the native title-bar icon in the
    // transparent corner (the top-left "T" artifact).
    const DWORD cornerPref = 1; // DWMWCP_DONOTROUND
    DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPref,
                          sizeof(cornerPref));
    const DWORD borderColor = 0xFFFFFFFE; // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &borderColor,
                          sizeof(borderColor));
    enableNativeSnapStyles(win);
    win->setColor(QColor(0, 0, 0, 0));
    if (m_tracker)
        m_tracker->registerOwnWindow(hwnd, svc->windowTitle(), QStringLiteral("glyph:tender"));
    setActiveFileService(svc);
    forceForeground(win);
    updateSnapAvailability();
}

void ShellController::closeFileWindow(QObject *windowObj)
{
    QQuickWindow *win = qobject_cast<QQuickWindow *>(windowObj);
    if (!win)
        win = activeOrVisibleFileWindow();
    FileWindowEntry *entry = fileWindowEntryFor(win);
    if (!entry || !win || !win->isVisible())
        return;
    if (reducedMotion() || !win->property("closingRequested").isValid()) {
        finishCloseFileWindow(win);
        return;
    }
    win->setProperty("closingRequested", true);
}

QRect ShellController::screenAvailableGeometry(int x, int y) const
{
    if (QScreen *screen = QGuiApplication::screenAt(QPoint(x, y)))
        return screen->availableGeometry();
    if (QScreen *primary = QGuiApplication::primaryScreen())
        return primary->availableGeometry();
    return QRect(0, 0, 1920, 1080);
}

QPoint ShellController::fileWindowCursorPos() const
{
    QQuickWindow *win = activeOrVisibleFileWindow();
    if (!win)
        return {};
    POINT p{};
    if (!GetCursorPos(&p))
        return {};
    const HWND hwnd = reinterpret_cast<HWND>(win->winId());
    RECT rc{};
    if (!GetWindowRect(hwnd, &rc))
        return {};
    const qreal dpr = win->devicePixelRatio() > 0 ? win->devicePixelRatio() : 1.0;
    return QPoint(qRound((p.x - rc.left) / dpr), qRound((p.y - rc.top) / dpr));
}

QString ShellController::dragActionModifier() const
{
    // Mirror QPlatformDrag::defaultAction: Ctrl+Shift / Alt -> Link,
    // Ctrl -> Copy, Shift -> Move, none -> Move.
    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    if (ctrl && shift)
        return QStringLiteral("link");
    if (ctrl)
        return QStringLiteral("copy");
    if (shift)
        return QStringLiteral("move");
    if (alt)
        return QStringLiteral("link");
    return QStringLiteral("move");
}

QString ShellController::desktopDragActionModifier() const
{
    // During a desktop file drag: Ctrl after drag start = copy (takes priority
    // over Alt), Alt = create shortcut; no modifier = move.
    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    if (ctrl)
        return QStringLiteral("copy");
    if (alt)
        return QStringLiteral("link");
    return QStringLiteral("move");
}

bool ShellController::desktopDragShouldStartNative() const
{
    if (!m_desktopWindow || !m_desktopWindow->isVisible())
        return false;
    POINT pt{};
    if (!GetCursorPos(&pt))
        return false;
    HWND hit = WindowFromPoint(pt);
    if (!hit)
        return false;
    HWND root = GetAncestor(hit, GA_ROOT);
    if (!root)
        root = hit;
    const HWND layer = reinterpret_cast<HWND>(m_desktopWindow->winId());
    if (root == layer)
        return false;
    wchar_t cls[64] = {};
    GetClassNameW(root, cls, 63);
    if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0
        || wcscmp(cls, L"SHELLDLL_DefView") == 0)
        return false;
    // Pointer is over Tender's file window or any other native window: hand
    // the drag to OLE so DropAreas / external applications can receive it.
    return true;
}

void ShellController::startFileDrag(QObject *window, const QStringList &paths,
                                    const QString &action)
{
    QObject *source = window;
    if (!qobject_cast<QQuickWindow *>(source))
        source = activeOrVisibleFileWindow();
    startFileDragFrom(source, paths, action);
}

void ShellController::startDesktopFileDrag(const QStringList &paths, const QString &action)
{
    startFileDragFrom(m_desktopWindow, paths, action);
}

QString ShellController::dragOverlayText() const
{
    if (m_dragOverlayMode.isEmpty())
        return {};
    if (m_dragOverlayTrash || m_dragOverlayAction == QStringLiteral("delete"))
        return QStringLiteral("移入回收站");
    const QString target = m_dragOverlayTarget;
    if (m_dragOverlayAction == QStringLiteral("copy"))
        return target.isEmpty() ? QStringLiteral("复制") : (QStringLiteral("复制到 ") + target);
    if (m_dragOverlayAction == QStringLiteral("link"))
        return target.isEmpty() ? QStringLiteral("创建快捷方式")
                                : (QStringLiteral("在 ") + target + QStringLiteral(" 创建快捷方式"));
    return target.isEmpty() ? QStringLiteral("移动") : (QStringLiteral("移到 ") + target);
}

void ShellController::updateDragOverlayState()
{
    if (!m_dragOverlayWindow)
        return;
    const bool visible = !m_dragOverlayMode.isEmpty();
    if (visible) {
        const HWND hwnd = reinterpret_cast<HWND>(m_dragOverlayWindow->winId());
        const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        const LONG_PTR want = ex | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST
            | WS_EX_TRANSPARENT;
        if (want != ex)
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, want);
        if (!m_dragOverlayWindow->isVisible()) {
            m_dragOverlayWindow->show();
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
        positionDragOverlayWindow();
    } else if (m_dragOverlayWindow->isVisible()) {
        m_dragOverlayWindow->hide();
    }
    emit dragOverlayChanged();
}

void ShellController::positionDragOverlayWindow()
{
    if (!m_dragOverlayWindow || m_dragOverlayMode.isEmpty())
        return;
    POINT pt{};
    if (!GetCursorPos(&pt))
        return;
    qreal dpr = 1.0;
    if (QScreen *primary = QGuiApplication::primaryScreen())
        dpr = primary->devicePixelRatio();
    QPoint logical(qRound(pt.x / dpr), qRound(pt.y / dpr));
    QScreen *screen = QGuiApplication::screenAt(logical);
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (screen) {
        dpr = screen->devicePixelRatio();
        logical = QPoint(qRound(pt.x / dpr), qRound(pt.y / dpr));
    }
    const QRect avail = screen ? screen->availableGeometry() : primaryGeometry();
    const int w = m_dragOverlayWindow->width() > 0 ? m_dragOverlayWindow->width() : 220;
    const int h = m_dragOverlayWindow->height() > 0 ? m_dragOverlayWindow->height() : 36;
    int x = logical.x() + 18;
    if (x + w > avail.right() - 8)
        x = avail.right() - w - 8;
    if (x < avail.left() + 8)
        x = avail.left() + 8;
    int y = logical.y() + 22;
    if (y + h > avail.bottom() - 8)
        y = logical.y() - h - 12;
    if (y < avail.top() + 8)
        y = avail.top() + 8;
    m_dragOverlayWindow->setPosition(x, y);
}

void ShellController::showSnapPreview(int x, int y, int w, int h)
{
    if (!m_snapPreviewWindow || w <= 0 || h <= 0)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(m_snapPreviewWindow->winId());
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    const LONG_PTR want = ex | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST
        | WS_EX_TRANSPARENT;
    if (want != ex)
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, want);
    // Position before showing: no first-frame flash at the old location.
    // Keep sizing to Qt (logical units); never pass logical w/h to Win32
    // SetWindowPos, which expects physical pixels and would shrink the
    // preview on high-DPI displays.
    m_snapPreviewWindow->setGeometry(x, y, w, h);
    if (!m_snapPreviewWindow->isVisible()) {
        m_snapPreviewWindow->show();
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    } else {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void ShellController::hideSnapPreview()
{
    if (m_snapPreviewWindow && m_snapPreviewWindow->isVisible())
        m_snapPreviewWindow->hide();
}

void ShellController::cancelWindowGeometryAnimation(QObject *windowObj)
{
    auto *window = qobject_cast<QWindow *>(windowObj);
    if (!window)
        return;
    const QList<QObject *> children = window->children();
    for (QObject *child : children) {
        auto *anim = qobject_cast<QVariantAnimation *>(child);
        if (!anim || anim->objectName() != QLatin1String("tenderGeometryAnim"))
            continue;
        anim->setObjectName(QString());
        anim->stop();
        anim->deleteLater();
    }
}

void ShellController::restoreWindowFromMaximize(QObject *windowObj)
{
    auto *win = qobject_cast<QQuickWindow *>(windowObj);
    if (!win)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(win->winId());
    if (!hwnd)
        return;
    if (!IsZoomed(hwnd) && win->windowState() != Qt::WindowMaximized)
        return;
    if (IsZoomed(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    if (win->windowState() == Qt::WindowMaximized)
        win->setWindowState(Qt::WindowNoState);
}

void ShellController::animateWindowGeometry(QObject *windowObj, int x, int y, int w, int h,
                                            int durationMs)
{
    auto *window = qobject_cast<QWindow *>(windowObj);
    if (!window)
        return;
    cancelWindowGeometryAnimation(windowObj);
    const int clampedW = qMax(window->minimumWidth(), w);
    const int clampedH = qMax(window->minimumHeight(), h);
    const QRect target(x, y, clampedW, clampedH);
    if (reducedMotion() || durationMs <= 1) {
        window->setGeometry(target);
        emit windowGeometryAnimationFinished(windowObj);
        return;
    }
    const QRect start = window->geometry();
    if (start == target) {
        emit windowGeometryAnimationFinished(windowObj);
        return;
    }
    auto *anim = new QVariantAnimation(window);
    anim->setObjectName(QStringLiteral("tenderGeometryAnim"));
    anim->setStartValue(start);
    anim->setEndValue(target);
    anim->setDuration(durationMs);
    // Expressive.curveMain [0.2, 0, 0, 1].
    QEasingCurve curve(QEasingCurve::BezierSpline);
    curve.addCubicBezierSegment(QPointF(0.2, 0.0), QPointF(0.0, 1.0), QPointF(1.0, 1.0));
    anim->setEasingCurve(curve);
    QPointer<QWindow> guard(window);
    QObject *owner = windowObj;
    connect(anim, &QVariantAnimation::valueChanged, window, [guard](const QVariant &value) {
        if (guard)
            guard->setGeometry(value.toRect());
    });
    connect(anim, &QVariantAnimation::finished, this,
            [this, guard, owner, target, anim]() {
                anim->setObjectName(QString());
                if (guard)
                    guard->setGeometry(target);
                if (owner)
                    emit windowGeometryAnimationFinished(owner);
                anim->deleteLater();
            });
    anim->start();
}

void ShellController::showTooltipAt(QObject *windowObj, int x, int y, int w, int h)
{
    auto *window = qobject_cast<QWindow *>(windowObj);
    if (!window || w <= 0 || h <= 0)
        return;
    window->setGeometry(x, y, w, h);
    if (!window->isVisible())
        window->show();
}

void ShellController::hideTooltipWindow(QObject *windowObj)
{
    auto *window = qobject_cast<QWindow *>(windowObj);
    if (window && window->isVisible())
        window->hide();
}

void ShellController::finishDragOverlay()
{
    m_dragOverlayTimer.stop();
    if (m_dragOverlayMode.isEmpty() && m_dragOverlayTarget.isEmpty())
        return;
    m_dragOverlayMode.clear();
    m_dragOverlayTarget.clear();
    m_dragOverlayAction = QStringLiteral("move");
    m_dragOverlayTrash = false;
    updateDragOverlayState();
}

void ShellController::beginExternalDragHint(const QString &label, const QString &action)
{
    if (m_dragOverlayMode == QStringLiteral("own")) {
        if (action == QStringLiteral("delete")) {
            m_dragOverlayTrash = true;
            m_dragOverlayTarget.clear();
        } else {
            m_dragOverlayTrash = false;
            m_dragOverlayTarget = label;
        }
        updateDragOverlayState();
        return;
    }
    const bool wasEmpty = m_dragOverlayMode.isEmpty();
    m_dragOverlayMode = QStringLiteral("external");
    m_dragOverlayTarget = action == QStringLiteral("delete") ? QString() : label;
    const QString act = action == QStringLiteral("copy") ? QStringLiteral("copy")
        : (action == QStringLiteral("link") ? QStringLiteral("link")
           : (action == QStringLiteral("delete") ? QStringLiteral("delete")
                                                 : QStringLiteral("move")));
    m_dragOverlayAction = act;
    m_dragOverlayTrash = act == QStringLiteral("delete");
    updateDragOverlayState();
    if (!m_dragOverlayTimer.isActive())
        m_dragOverlayTimer.start();
    Q_UNUSED(wasEmpty);
}

void ShellController::updateExternalDragHint(const QString &label, const QString &action)
{
    beginExternalDragHint(label, action);
}

void ShellController::endExternalDragHint()
{
    if (m_dragOverlayMode == QStringLiteral("external")) {
        finishDragOverlay();
        return;
    }
    if (m_dragOverlayMode == QStringLiteral("own")) {
        if (!m_dragOverlayTarget.isEmpty() || m_dragOverlayTrash) {
            m_dragOverlayTarget.clear();
            m_dragOverlayTrash = false;
            updateDragOverlayState();
        }
        return;
    }
    finishDragOverlay();
}

void ShellController::setDragOverlayTarget(const QString &target)
{
    if (m_dragOverlayMode != QStringLiteral("own"))
        return;
    if (m_dragOverlayTarget == target)
        return;
    m_dragOverlayTarget = target;
    m_dragOverlayTrash = false;
    updateDragOverlayState();
}

void ShellController::startFileDragFrom(QObject *source, const QStringList &paths,
                                        const QString &action)
{
    if (paths.isEmpty() || !source)
        return;
    QList<QUrl> urls;
    urls.reserve(paths.size());
    for (const QString &p : paths) {
        if (!p.isEmpty())
            urls.append(QUrl::fromLocalFile(QDir::toNativeSeparators(p)));
    }
    if (urls.isEmpty())
        return;
    // Let the native OLE cursor carry copy/move/link feedback outside the
    // source window (no 1x1 transparent pixmap / cursor override); the
    // topmost non-activating DragOverlay window supplies Tender's action pill.
    auto *mime = new QMimeData;
    mime->setUrls(urls);
    QDrag drag(source);
    drag.setMimeData(mime);
    Qt::DropAction defaultAction = Qt::MoveAction;
    QString initialAction = QStringLiteral("move");
    if (action.compare(QStringLiteral("copy"), Qt::CaseInsensitive) == 0) {
        defaultAction = Qt::CopyAction;
        initialAction = QStringLiteral("copy");
    } else if (action.compare(QStringLiteral("link"), Qt::CaseInsensitive) == 0) {
        defaultAction = Qt::LinkAction;
        initialAction = QStringLiteral("link");
    }
    m_dragOverlayMode = QStringLiteral("own");
    m_dragOverlayAction = initialAction;
    m_dragOverlayTarget.clear();
    m_dragOverlayTrash = false;
    updateDragOverlayState();
    m_dragOverlayTimer.start();
    drag.exec(Qt::CopyAction | Qt::MoveAction | Qt::LinkAction, defaultAction);
    finishDragOverlay();
}

void ShellController::finishCloseFileWindow(QObject *windowObj)
{
    QQuickWindow *win = qobject_cast<QQuickWindow *>(windowObj);
    if (!win)
        win = activeOrVisibleFileWindow();
    if (!win)
        return;
    int idx = -1;
    for (int i = 0; i < m_fileWindows.size(); ++i) {
        if (m_fileWindows.at(i).window == win) {
            idx = i;
            break;
        }
    }
    if (idx < 0)
        return;
    const FileWindowEntry entry = m_fileWindows.takeAt(idx);
    QQuickWindow *w = entry.window;
    if (w->property("closingRequested").toBool())
        w->setProperty("closingRequested", false);
    if (w->isVisible()) {
        QRect g = w->geometry();
        if (w->property("maximized").toBool()) {
            const QRect normal = w->property("normalGeometry").toRect();
            if (normal.isValid() && normal.width() >= 760 && normal.height() >= 480)
                g = normal;
        }
        m_settings->setFileManagerWindowGeometry(
            QStringLiteral("%1,%2,%3,%4").arg(g.x()).arg(g.y()).arg(g.width()).arg(g.height()));
    }
    if (w->isVisible())
        w->hide();
    if (w->property("maximized").toBool()) {
        w->setProperty("maximized", false);
        w->setProperty("maxAnimating", false);
    }
    if (w->property("snapped").toBool())
        w->setProperty("snapped", false);
    const HWND hwnd = reinterpret_cast<HWND>(w->winId());
    if (m_snapAssistWindow && m_snapAssistWindow->isVisible()) {
        bool involved = m_snapAssistSourceHwnd == reinterpret_cast<quintptr>(hwnd);
        if (!involved) {
            for (const QVariant &v : m_snapAssistItems) {
                if (winutil::stringToHwnd(
                        v.toMap().value(QStringLiteral("hwnd")).toString()) == hwnd) {
                    involved = true;
                    break;
                }
            }
        }
        if (involved)
            hideSnapAssist(false);
    }
    m_fileWindowHwnds.remove(reinterpret_cast<quintptr>(hwnd));
    if (m_tracker)
        m_tracker->unregisterOwnWindow(hwnd);
    if (m_pickerFileOrigin == entry.service)
        m_pickerFileOrigin.clear();
    if (activeFileService() == entry.service) {
        FileManagerService *next = nullptr;
        for (const FileWindowEntry &other : m_fileWindows) {
            if (other.window && other.window->isVisible()) {
                next = other.service;
                break;
            }
        }
        setActiveFileService(next);
    }
    QPointer<QQmlContext> ctx = entry.context;
    QPointer<FileManagerService> svc = entry.service;
    connect(w, &QObject::destroyed, this, [ctx, svc]() {
        delete ctx.data();
        if (svc)
            svc->deleteLater();
    });
    w->deleteLater();
    updateSnapAvailability();
}

void ShellController::setSettingsScrollY(qreal value)
{
    if (qFuzzyCompare(m_settingsScrollY + 1.0, value + 1.0))
        return;
    m_settingsScrollY = value;
    emit settingsScrollYChanged();
}

void ShellController::presentPage()
{
    if (!m_pageWindow)
        return;
    m_pageWindow->setGeometry(primaryGeometry());
    m_pageWindow->show();
    forceForeground(m_pageWindow);
    if (m_page == QStringLiteral("taskmgr") && m_taskManager) {
        // Let the page paint first, then enumerate processes and sample CPU.
        QTimer::singleShot(30, this, [this]() {
            if (m_page == QStringLiteral("taskmgr") && m_pageWindow
                && m_pageWindow->isVisible())
                m_taskManager->setActive(true);
        });
    }
}

void ShellController::ensureFeelWindow()
{
    if (m_feelWindow || !m_engine)
        return;
    QQmlComponent component(m_engine, QUrl(QStringLiteral("qrc:/qt/qml/Tender/qml/FeelWindow.qml")));
    QObject *obj = component.create(m_engine->rootContext());
    auto *win = qobject_cast<QQuickWindow *>(obj);
    if (!win) {
        qWarning("Tender: failed to create FeelWindow instance: %s", qPrintable(component.errorString()));
        if (obj)
            delete obj;
        return;
    }
    QQmlEngine::setObjectOwnership(win, QQmlEngine::CppOwnership);
    m_feelWindow = win;

    const QRect avail = primaryGeometry();
    QRect target = m_feelNormalGeometry;
    if (!target.isValid()) {
        const int w = qMin(1180, qMax(760, avail.width() - 80));
        const int h = qMin(780, qMax(520, avail.height() - 80));
        target = QRect(avail.x() + (avail.width() - w) / 2,
                       avail.y() + (avail.height() - h) / 2, w, h);
    }
    cancelWindowGeometryAnimation(win);
    win->setGeometry(target);
    win->setProperty("maximized", false);
    win->setProperty("snapped", false);
    win->setProperty("fullscreen", false);
    win->setProperty("maxAnimating", false);
    win->setProperty("normalGeometry", QRectF(target));
    win->setIcon(makeFeelWindowIcon());
    win->setColor(QColor(0, 0, 0, 0));

    connect(win, &QQuickWindow::activeChanged, this, [this]() { updateSnapAvailability(); });
    connect(win, &QQuickWindow::visibleChanged, this, [this, win]() { updateSnapAvailability(); });
    connect(win, &QWindow::windowStateChanged, this, [this](Qt::WindowState) { updateSnapAvailability(); });
    connect(win, &QWindow::visibilityChanged, this, [this](QWindow::Visibility v) {
        if (m_feel)
            m_feel->setWindowVisible(v != QWindow::Hidden && v != QWindow::Minimized);
    });
    connect(win, &QObject::destroyed, this, [this, win]() {
        if (m_feelWindow == win) {
            m_feelWindow = nullptr;
            m_feelWindowHwnd = 0;
        }
        updateSnapAvailability();
    });
}

void ShellController::openFeel(const QString &path)
{
    if (lockActive())
        return;
    ensureFeelWindow();
    if (!m_feelWindow)
        return;
    const QString clean = FeelService::normalizePath(path);
    if (m_feel)
        m_feel->setWindowVisible(true);
    if (m_feel && !clean.isEmpty())
        m_feel->openPath(clean);
    if (m_pageWindow && m_pageWindow->isVisible())
        closePage();
    if (m_startWindow && m_startWindow->isVisible())
        m_startWindow->hide();
    if (m_charmsWindow && m_charmsWindow->isVisible())
        hideCharms(false);
    if (!m_feelWindow->isVisible()) {
        m_feelWindow->show();
        const HWND hwnd = reinterpret_cast<HWND>(m_feelWindow->winId());
        m_feelWindowHwnd = reinterpret_cast<quintptr>(hwnd);
        const DWORD cornerPref = 1; // DWMWCP_DONOTROUND
        DwmSetWindowAttribute(hwnd, 33, &cornerPref, sizeof(cornerPref));
        const DWORD borderColor = 0xFFFFFFFE; // DWMWA_COLOR_NONE
        DwmSetWindowAttribute(hwnd, 34, &borderColor, sizeof(borderColor));
        enableNativeSnapStyles(m_feelWindow);
        m_feelWindow->setColor(QColor(0, 0, 0, 0));
        if (m_tracker)
            m_tracker->registerOwnWindow(hwnd, m_feelWindow->title(), QStringLiteral("glyph:feel"));
    }
    forceForeground(m_feelWindow);
    updateSnapAvailability();
}

void ShellController::closeFeelWindow(QObject *windowObj)
{
    QQuickWindow *win = windowObj ? qobject_cast<QQuickWindow *>(windowObj) : m_feelWindow;
    if (!win || win != m_feelWindow || !win->isVisible())
        return;
    // Closing: pause immediately and block playlist auto-advance during the
    // fade-out so audio never continues after the window goes away.
    if (m_feel)
        m_feel->setWindowVisible(false);
    if (reducedMotion() || !win->property("closingRequested").isValid()) {
        finishCloseFeelWindow(win);
        return;
    }
    win->setProperty("closingRequested", true);
}

void ShellController::finishCloseFeelWindow(QObject *windowObj)
{
    QQuickWindow *win = windowObj ? qobject_cast<QQuickWindow *>(windowObj) : m_feelWindow;
    if (!win || win != m_feelWindow)
        return;
    if (win->property("closingRequested").toBool())
        win->setProperty("closingRequested", false);
    if (win->isVisible()) {
        QRect g = win->geometry();
        if (win->property("maximized").toBool() || win->property("fullscreen").toBool()) {
            const QRect normal = win->property("normalGeometry").toRect();
            if (normal.isValid() && normal.width() >= 760 && normal.height() >= 520)
                g = normal;
        }
        m_feelNormalGeometry = g;
    }
    if (win->isVisible())
        win->hide();
    win->setProperty("maximized", false);
    win->setProperty("snapped", false);
    win->setProperty("fullscreen", false);
    win->setProperty("maxAnimating", false);
    const HWND hwnd = reinterpret_cast<HWND>(win->winId());
    if (m_tracker)
        m_tracker->unregisterOwnWindow(hwnd);
    m_feelWindowHwnd = 0;
    updateSnapAvailability();
}

void ShellController::openPage(const QString &name)
{
    if (name == QStringLiteral("feel")) {
        openFeel(QString());
        return;
    }
    if (!m_pageWindow || lockActive() || m_pageCoverActive)
        return;
    m_pageBackPending = false;
    m_pageBackShowStart = false;
    if (m_page == name && m_pageWindow->isVisible()) {
        closePage();
        return;
    }

    const bool startWasVisible = m_startWindow && m_startWindow->isVisible();
    const bool pageWasVisible = m_pageWindow->isVisible();
    const QString previousPage = m_page;
    QString parent;
    if (startWasVisible && !pageWasVisible)
        parent = QStringLiteral("start");
    else if (pageWasVisible && !previousPage.isEmpty() && previousPage != name)
        parent = previousPage;

    if (!pageWasVisible)
        rememberForeground();
    if (startWasVisible)
        m_startWindow->hide();
    if (m_charmsWindow && m_charmsWindow->isVisible())
        hideCharms(false);
    if (name == QStringLiteral("settings") && previousPage != QStringLiteral("dyn")
        && previousPage != QStringLiteral("usage")
        && previousPage != QStringLiteral("lock")
        && previousPage != QStringLiteral("nearby")
        && previousPage != QStringLiteral("away"))
        setSettingsScrollY(0);
    if (m_taskManager)
        m_taskManager->setActive(false);

    if (!parent.isEmpty())
        m_pageBackStack.append(parent);
    m_page = name;
    if (name == QStringLiteral("usage") && m_usage)
        m_usage->refresh();
    m_pageDirection = 1;
    emit pageChanged();
    presentPage();
}

void ShellController::openPageFromCover(const QString &name, qreal x, qreal y, qreal w, qreal h,
                                       qreal radius, const QColor &color, const QString &title)
{
    if (name == QStringLiteral("feel")) {
        openFeel(QString());
        return;
    }
    if (!m_pageWindow || lockActive())
        return;
    if (m_pageWindow->isVisible() || !m_startWindow || !m_startWindow->isVisible()
        || m_settings->reducedMotion() || w <= 0 || h <= 0) {
        openPage(name);
        return;
    }
    const QRect g = primaryGeometry();
    const QString previousPage = m_page;
    if (m_charmsWindow && m_charmsWindow->isVisible())
        hideCharms(false);
    if (name == QStringLiteral("settings") && previousPage != QStringLiteral("dyn")
        && previousPage != QStringLiteral("usage")
        && previousPage != QStringLiteral("lock")
        && previousPage != QStringLiteral("nearby")
        && previousPage != QStringLiteral("away"))
        setSettingsScrollY(0);
    if (m_taskManager)
        m_taskManager->setActive(false);
    m_pageBackStack.append(QStringLiteral("start"));
    m_page = name;
    if (name == QStringLiteral("usage") && m_usage)
        m_usage->refresh();
    m_pageDirection = 1;
    m_pageFromCover = true;
    m_pageCoverPage = name;
    m_pageCover = QVariantMap{
        {QStringLiteral("x"), x - g.x()},
        {QStringLiteral("y"), y - g.y()},
        {QStringLiteral("w"), w},
        {QStringLiteral("h"), h},
        {QStringLiteral("radius"), radius},
        {QStringLiteral("color"), color},
        {QStringLiteral("title"), title},
    };
    m_pageCoverActive = true;
    m_pageCoverOut = false;
    emit pageCoverChanged();
    emit pageChanged();
    presentPage();
}

void ShellController::finishPageCoverIn()
{
    if (!m_pageCoverActive || m_pageCoverOut)
        return;
    m_pageCoverActive = false;
    if (m_startWindow && m_startWindow->isVisible())
        m_startWindow->hide();
    emit pageCoverChanged();
}

void ShellController::finishPageCoverOut()
{
    if (!m_pageCoverActive || !m_pageCoverOut)
        return;
    m_pageCoverActive = false;
    m_pageCoverOut = false;
    m_pageFromCover = false;
    m_pageCoverPage.clear();
    emit pageCoverChanged();
    if (m_taskManager)
        m_taskManager->setActive(false);
    if (m_pageWindow)
        m_pageWindow->hide();
    m_page.clear();
    m_pageBackStack.clear();
    emit pageChanged();
    if (m_startWindow && m_startWindow->isVisible())
        forceForeground(m_startWindow);
    else
        showStart();
}

void ShellController::resetPageCover()
{
    const bool changed = m_pageCoverActive || m_pageCoverOut || m_pageFromCover;
    m_pageCoverActive = false;
    m_pageCoverOut = false;
    m_pageFromCover = false;
    m_pageCoverPage.clear();
    if (changed)
        emit pageCoverChanged();
}

void ShellController::beginPageExit(bool showStartAfter)
{
    if (!m_pageWindow || !m_pageWindow->isVisible())
        return;
    if (m_settings->reducedMotion()) {
        finishPageBack();
        return;
    }
    m_pageBackPending = true;
    m_pageBackShowStart = showStartAfter;
    m_pageDirection = -1;
    QMetaObject::invokeMethod(m_pageWindow, "playExit");
}

void ShellController::finishPageBack()
{
    if (!m_pageBackPending)
        return;
    m_pageBackPending = false;
    const bool showStartAfter = m_pageBackShowStart;
    m_pageBackShowStart = false;
    if (!m_pageWindow)
        return;
    if (showStartAfter) {
        m_pageBackStack.clear();
        if (m_taskManager)
            m_taskManager->setActive(false);
        m_pageWindow->hide();
        resetPageCover();
        m_page.clear();
        emit pageChanged();
        showStart();
        return;
    }
    closePage();
}

void ShellController::pageBack()
{
    if (!m_pageWindow || !m_pageWindow->isVisible() || m_pageCoverActive)
        return;
    if (m_pageBackStack.isEmpty()) {
        // No parent page in this session (opened by hotkey): play the exit
        // transition before hiding.
        beginPageExit(false);
        return;
    }
    const QString target = m_pageBackStack.takeLast();
    if (target == QStringLiteral("start")) {
        const bool fromCover = m_pageFromCover && m_page == m_pageCoverPage
            && !m_settings->reducedMotion();
        if (fromCover) {
            if (m_taskManager)
                m_taskManager->setActive(false);
            closeFlyout();
            hideContextMenu();
            if (m_switcherWindow && m_switcherWindow->isVisible())
                hideSwitcher();
            setTaskbarSuppressed(false);
            if (m_startWindow) {
                const QRect g = primaryGeometry();
                const int barH = (m_taskbarWindow && m_taskbarWindow->isVisible()) ? 40 : 48;
                m_startWindow->setGeometry(g.x(), g.y(), g.width(), qMax(200, g.height() - barH));
                m_startWindow->show();
            }
            m_pageWindow->raise();
            m_pageCoverActive = true;
            m_pageCoverOut = true;
            emit pageCoverChanged();
            return;
        }
        // Put the parent back on the stack so a crash/mid-animation retry
        // keeps the same target; exit animation then shows the Start screen.
        m_pageBackStack.append(QStringLiteral("start"));
        beginPageExit(true);
        return;
    }
    if (lockActive())
        return;
    const QString previousPage = m_page;
    if (m_taskManager)
        m_taskManager->setActive(false);
    if (target == QStringLiteral("settings") && previousPage != QStringLiteral("dyn")
        && previousPage != QStringLiteral("usage")
        && previousPage != QStringLiteral("lock")
        && previousPage != QStringLiteral("nearby")
        && previousPage != QStringLiteral("away"))
        setSettingsScrollY(0);
    m_page = target;
    if (target == QStringLiteral("usage") && m_usage)
        m_usage->refresh();
    m_pageDirection = -1;
    emit pageChanged();
    presentPage();
}

void ShellController::closePage()
{
    closePageInternal(true);
}

void ShellController::closePageInternal(bool restoreForeground)
{
    if (!m_pageWindow || !m_pageWindow->isVisible())
        return;
    m_pageBackPending = false;
    m_pageBackShowStart = false;
    if (m_taskManager)
        m_taskManager->setActive(false);
    m_pageWindow->hide();
    resetPageCover();
    m_page.clear();
    m_pageBackStack.clear();
    setSettingsScrollY(0);
    emit pageChanged();
    if (restoreForeground)
        restorePreviousForeground();
}

// ---------------- Settings setters (QML) ----------------

void ShellController::setAccent(const QString &name)
{
    m_settings->setAccent(name);
}

void ShellController::setReducedMotion(bool value)
{
    m_settings->setReducedMotion(value);
}

void ShellController::setCloseOnLaunch(bool value)
{
    m_settings->setCloseOnLaunch(value);
}

void ShellController::setFileManagerShowHidden(bool value)
{
    if (m_settings->fileManagerShowHidden() == value)
        return;
    m_settings->setFileManagerShowHidden(value);
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.service)
            e.service->refresh();
    }
    emit settingsChanged();
}

void ShellController::setAutostart(bool value)
{
    m_settings->setAutostart(value);
}

void ShellController::setHotkeyStartEnabled(bool value)
{
    m_settings->setHotkeyStart(value ? QStringLiteral("win") : QStringLiteral("off"));
}

void ShellController::setHotkeyCharmsEnabled(bool value)
{
    m_settings->setHotkeyCharms(value ? QStringLiteral("win+c") : QStringLiteral("off"));
}

bool ShellController::hotkeySettingsEnabled() const
{
    return m_settings->hotkeySettings() == QStringLiteral("win+s");
}

void ShellController::setHotkeySettingsEnabled(bool value)
{
    m_settings->setHotkeySettings(value ? QStringLiteral("win+s") : QStringLiteral("off"));
}

void ShellController::setHotkeyNotificationsEnabled(bool value)
{
    m_settings->setHotkeyNotifications(value ? QStringLiteral("win+n") : QStringLiteral("off"));
}

void ShellController::setSwitcherAltTab(bool value)
{
    m_settings->setSwitcherAltTab(value);
}

void ShellController::setSwitcherWinTab(bool value)
{
    m_settings->setSwitcherWinTab(value);
}

void ShellController::setSwitcherThumbnails(bool value)
{
    m_settings->setSwitcherThumbnails(value);
}

void ShellController::setTaskbarMode(const QString &mode)
{
    m_settings->setTaskbarMode(mode);
}

bool ShellController::notifyTakeover() const
{
    return m_settings->notifyTakeover();
}

bool ShellController::soundEnabled() const
{
    return m_settings->soundEnabled();
}

bool ShellController::hotkeyRunEnabled() const
{
    return m_settings->hotkeyRun() == QStringLiteral("win+r");
}

QVariantList ShellController::runCandidates() const
{
    return m_runService ? m_runService->candidates() : QVariantList();
}

QString ShellController::runHintMode() const
{
    return m_runService ? m_runService->hintMode() : QString();
}

QString ShellController::runHintText() const
{
    return m_runService ? m_runService->hintText() : QString();
}

QString ShellController::runError() const
{
    return m_runService ? m_runService->error() : QString();
}

QString ShellController::runQuery() const
{
    return m_runService ? m_runService->query() : QString();
}

void ShellController::setHotkeyRunEnabled(bool enabled)
{
    m_settings->setHotkeyRun(enabled ? QStringLiteral("win+r") : QStringLiteral("off"));
}

bool ShellController::hotkeyTaskMgrEnabled() const
{
    return m_settings->hotkeyTaskMgr() == QStringLiteral("win+t");
}

void ShellController::setHotkeyTaskMgrEnabled(bool enabled)
{
    m_settings->setHotkeyTaskMgr(enabled ? QStringLiteral("win+t") : QStringLiteral("off"));
}

QVariantList ShellController::taskManagerTasks() const
{
    return m_taskManager ? m_taskManager->tasks() : QVariantList();
}

int ShellController::taskManagerCpu() const
{
    return m_taskManager ? m_taskManager->systemCpuPercent() : 0;
}

int ShellController::taskManagerMemoryUsedMb() const
{
    return m_taskManager ? m_taskManager->memoryUsedMb() : 0;
}

int ShellController::taskManagerMemoryTotalMb() const
{
    return m_taskManager ? m_taskManager->memoryTotalMb() : 0;
}

QString ShellController::taskManagerError() const
{
    return m_taskManager ? m_taskManager->error() : QString();
}

QVariantList ShellController::stateEntries() const
{
    QVariantList list = m_states ? m_states->entries() : QVariantList();
    for (QVariant &v : list) {
        QVariantMap map = v.toMap();
        const QString state = map.value(QStringLiteral("state")).toString();
        map.insert(QStringLiteral("stateLabel"), StateService::labelForState(state));
        map.insert(QStringLiteral("colorHex"),
                   metrotokens::colorFor(StateService::accentForState(state)));
        v = map;
    }
    return list;
}

QVariantList ShellController::statePresets() const
{
    QVariantList list;
    for (const StateService::StateToken &entry : StateService::states()) {
        const QString accent = QString::fromLatin1(entry.accent);
        QVariantMap map;
        map.insert(QStringLiteral("name"), QString::fromLatin1(entry.name));
        map.insert(QStringLiteral("label"), QString::fromUtf8(entry.label));
        map.insert(QStringLiteral("color"), metrotokens::colorFor(accent));
        map.insert(QStringLiteral("accent"), accent);
        map.insert(QStringLiteral("onAccent"), metrotokens::onAccentFor(accent));
        list.push_back(map);
    }
    return list;
}

QString ShellController::stateError() const
{
    return m_states ? m_states->lastError() : QString();
}

bool ShellController::addState(const QString &date, const QString &title, const QString &state)
{
    return m_states && m_states->addState(date, title, state);
}

bool ShellController::updateState(const QString &id, const QString &date, const QString &title,
                                  const QString &state)
{
    return m_states && m_states->updateState(id, date, title, state);
}

bool ShellController::removeState(const QString &id)
{
    return m_states && m_states->removeState(id);
}

bool ShellController::moveState(const QString &id, int delta)
{
    return m_states && m_states->moveState(id, delta);
}

bool ShellController::pinState(const QString &id)
{
    return m_states && m_states->pinState(id);
}

QVariantList ShellController::routines() const
{
    return m_routines ? m_routines->routines() : QVariantList();
}

QString ShellController::routineError() const
{
    return m_routines ? m_routines->lastError() : QString();
}

bool ShellController::addRoutine(const QString &title, const QString &time, const QString &repeat,
                                 const QString &date, const QVariantList &days, bool skipNext)
{
    return m_routines && m_routines->addRoutine(title, time, repeat, date, days, skipNext);
}

bool ShellController::updateRoutine(const QString &id, const QString &title, const QString &time,
                                    const QString &repeat, const QString &date,
                                    const QVariantList &days, bool skipNext)
{
    return m_routines
        && m_routines->updateRoutine(id, title, time, repeat, date, days, skipNext);
}

bool ShellController::removeRoutine(const QString &id)
{
    return m_routines && m_routines->removeRoutine(id);
}

bool ShellController::setRoutineDone(const QString &id, bool done)
{
    return m_routines && m_routines->setRoutineDone(id, done);
}

bool ShellController::completeReminder(const QString &routineId)
{
    return m_routines && m_routines->completeReminder(routineId);
}

bool ShellController::snoozeReminder(const QString &routineId, int minutes)
{
    return m_routines && m_routines->snoozeReminder(routineId, minutes);
}

bool ShellController::skipNextReminder(const QString &routineId)
{
    return m_routines && m_routines->skipNextReminder(routineId);
}

bool ShellController::endTask(int pid)
{
    return m_taskManager && m_taskManager->endTask(pid);
}

void ShellController::showRun(const QString &initialQuery)
{
    if (!m_runWindow || !m_runService || lockActive())
        return;
    if (m_runWindow->isVisible()) {
        forceForeground(m_runWindow);
        return;
    }
    closeFlyout();
    closeNotificationCenter();
    hideContextMenu();
    if (m_startWindow && m_startWindow->isVisible())
        hideStart();
    if (m_pageWindow && m_pageWindow->isVisible())
        closePage();
    rememberForeground();
    m_runService->prepare();
    if (!initialQuery.isEmpty())
        m_runService->setQuery(initialQuery);
    updateRunWindowGeometry();
    m_runWindow->show();
    forceForeground(m_runWindow);
}

void ShellController::closeRun()
{
    if (!m_runWindow || !m_runWindow->isVisible() || m_runHiding)
        return;
    if (m_runService)
        m_runService->rememberLastInput();
    m_runHiding = true;
    m_runWindow->hide();
    m_runHiding = false;
    restorePreviousForeground();
}

void ShellController::setRunQuery(const QString &query)
{
    if (m_runService)
        m_runService->setQuery(query);
}

void ShellController::browseRunHistory(int delta)
{
    if (m_runService)
        m_runService->browseHistory(delta);
}

bool ShellController::runSelectedCandidate()
{
    if (!m_runService || !m_runWindow)
        return false;
    m_runHiding = true;
    const bool ok = m_runService->executeSelected();
    if (ok) {
        if (m_runWindow->isVisible())
            m_runWindow->hide();
    } else {
        updateRunWindowGeometry();
    }
    m_runHiding = false;
    return ok;
}

bool ShellController::runRawInput(const QString &text, bool asAdmin)
{
    if (!m_runService || !m_runWindow)
        return false;
    if (m_runService->query() != text)
        m_runService->setQuery(text);
    m_runHiding = true;
    const bool ok = m_runService->executeRaw(asAdmin);
    if (ok) {
        if (m_runWindow->isVisible())
            m_runWindow->hide();
    } else {
        updateRunWindowGeometry();
    }
    m_runHiding = false;
    return ok;
}

void ShellController::updateRunWindowGeometry()
{
    if (!m_runWindow || !m_runService)
        return;
    const bool hasError = !m_runService->error().isEmpty();
    const int h = 72 + (hasError ? 28 : 0); // pad 12*2 + input 48 (+ error 20 + gap 8)
    const int w = 560;
    QRect avail;
    if (QScreen *screen = QGuiApplication::primaryScreen())
        avail = screen->availableGeometry();
    else
        avail = primaryGeometry();
    m_runWindow->setGeometry(avail.x() + 16, avail.y() + avail.height() - h - 24, w, h);
}

void ShellController::hideRunWindow(bool restoreForeground)
{
    if (!m_runWindow || !m_runWindow->isVisible())
        return;
    if (m_runService)
        m_runService->rememberLastInput();
    m_runHiding = true;
    m_runWindow->hide();
    m_runHiding = false;
    if (restoreForeground)
        restorePreviousForeground();
}

bool ShellController::notifyBusy() const
{
    return m_notifyService && m_notifyService->busy();
}

QString ShellController::notifyError() const
{
    return m_notifyService ? m_notifyService->error() : QString();
}

QVariantList ShellController::notifications() const
{
    QVariantList out;
    if (!m_transferNoticeState.isEmpty() && m_transferToastVisible)
        out.push_back(transferNoticeItem());
    if (m_routines) {
        const QVariantList reminders = m_routines->activeReminders();
        for (const QVariant &value : reminders) {
            const QVariantMap r = value.toMap();
            QVariantMap map;
            map.insert(QStringLiteral("kind"), QStringLiteral("routine"));
            map.insert(QStringLiteral("routineId"), r.value(QStringLiteral("id")));
            map.insert(QStringLiteral("id"), QVariant::fromValue<uint>(0));
            map.insert(QStringLiteral("appId"), QString());
            map.insert(QStringLiteral("appName"), QStringLiteral("提醒"));
            map.insert(QStringLiteral("title"), r.value(QStringLiteral("title")));
            map.insert(QStringLiteral("body"), r.value(QStringLiteral("body")));
            map.insert(QStringLiteral("repeat"), r.value(QStringLiteral("repeat")));
            map.insert(QStringLiteral("timeText"), r.value(QStringLiteral("time")));
            map.insert(QStringLiteral("iconKey"), QString());
            out.push_back(map);
        }
    }
    if (m_notifyService)
        out.append(m_notifyService->notifications());
    if (m_capture && m_capture->toastVisible()) {
        const QString key = QStringLiteral("capture:%1").arg(m_captureToastSerial);
        const bool captureError = m_capture->toastError();
        const QString captureBody = m_capture->toastText();
        const bool recordError = captureError && captureBody.startsWith(QStringLiteral("录屏"));
        QVariantMap map;
        map.insert(QStringLiteral("key"), key);
        map.insert(QStringLiteral("kind"), QStringLiteral("capture"));
        map.insert(QStringLiteral("id"), QVariant::fromValue<uint>(0));
        map.insert(QStringLiteral("appId"), QString());
        map.insert(QStringLiteral("appName"), captureError
                   ? QStringLiteral("截屏与录屏 · 失败") : QStringLiteral("截屏与录屏"));
        map.insert(QStringLiteral("title"), captureError
                   ? (recordError ? QStringLiteral("录屏失败") : QStringLiteral("保存失败"))
                   : QStringLiteral("Tender 截屏"));
        map.insert(QStringLiteral("body"), captureBody);
        map.insert(QStringLiteral("timeText"),
                   QDateTime::currentDateTime().toString(QStringLiteral("HH:mm")));
        map.insert(QStringLiteral("iconKey"), QString());
        map.insert(QStringLiteral("captureKey"), key);
        map.insert(QStringLiteral("captureFolder"), m_capture->toastFolder());
        map.insert(QStringLiteral("captureFileName"), m_capture->toastFileName());
        map.insert(QStringLiteral("captureError"), m_capture->toastError());
        map.insert(QStringLiteral("timestamp"), QDateTime::currentSecsSinceEpoch());
        out.push_back(map);
    }
    return out;
}

QVariantList ShellController::notificationHistory() const
{
    QVariantList out;
    if (m_routines) {
        const QVariantList reminders = m_routines->activeReminders();
        for (const QVariant &value : reminders) {
            const QVariantMap r = value.toMap();
            QVariantMap map;
            const QString routineId = r.value(QStringLiteral("id")).toString();
            map.insert(QStringLiteral("key"), QStringLiteral("routine:") + routineId);
            map.insert(QStringLiteral("kind"), QStringLiteral("routine"));
            map.insert(QStringLiteral("routineId"), routineId);
            map.insert(QStringLiteral("id"), QVariant::fromValue<uint>(0));
            map.insert(QStringLiteral("appId"), QString());
            map.insert(QStringLiteral("appName"), QStringLiteral("提醒"));
            map.insert(QStringLiteral("title"), r.value(QStringLiteral("title")));
            map.insert(QStringLiteral("body"), r.value(QStringLiteral("body")));
            map.insert(QStringLiteral("repeat"), r.value(QStringLiteral("repeat")));
            map.insert(QStringLiteral("timeText"), r.value(QStringLiteral("time")));
            map.insert(QStringLiteral("iconKey"), QString());
            map.insert(QStringLiteral("timestamp"), 0);
            out.push_back(map);
        }
    }
    if (!m_transferNoticeState.isEmpty())
        out.push_back(transferNoticeItem());
    if (m_notifyService)
        out.append(m_notifyService->history());
    return out;
}

void ShellController::setNotifyTakeover(bool enabled)
{
    if (m_notifyService)
        m_notifyService->setEnabled(enabled);
}

void ShellController::setSoundEnabled(bool enabled)
{
    m_settings->setSoundEnabled(enabled);
}

void ShellController::previewSound(const QString &kind)
{
    SoundService::playByName(kind);
}

void ShellController::playNotificationSound(SoundService::Kind kind)
{
    if (m_settings && m_settings->soundEnabled())
        SoundService::play(kind);
}

void ShellController::activateNotification(uint id)
{
    if (m_notifyService)
        m_notifyService->dismiss(id, true);
}

void ShellController::dismissNotification(uint id)
{
    if (m_notifyService)
        m_notifyService->dismiss(id, false);
}

void ShellController::hideNotification(uint id)
{
    if (m_notifyService)
        m_notifyService->hide(id);
}

void ShellController::activateCaptureNotification()
{
    if (m_capture)
        m_capture->revealToastFile();
}

void ShellController::dismissCaptureToast()
{
    if (m_capture)
        m_capture->dismissToast();
}

void ShellController::showTestNotification()
{
    if (m_notifyService)
        m_notifyService->injectTestNotification();
    MessageBeep(MB_ICONASTERISK);
}

bool ShellController::batteryTakeover() const
{
    return m_settings && m_settings->batteryTakeover();
}

int ShellController::batteryLowThreshold() const
{
    if (m_batteryAlert)
        return m_batteryAlert->effectiveThreshold();
    return m_settings ? m_settings->batteryLowThreshold()
                      : BatteryAlertState::kDefaultThreshold;
}

int ShellController::batteryLowThresholdMin() const
{
    return BatteryAlertState::minimumForCritical(m_batteryAlert ? m_batteryAlert->criticalLevel()
                                                                : -1);
}

QString ShellController::batteryAlertError() const
{
    return m_batteryAlert ? m_batteryAlert->lastError() : QString();
}

void ShellController::setBatteryTakeover(bool enabled)
{
    if (m_settings)
        m_settings->setBatteryTakeover(enabled);
}

void ShellController::setBatteryLowThreshold(int threshold)
{
    if (m_settings)
        m_settings->setBatteryLowThreshold(threshold);
}

void ShellController::testBatteryNotification()
{
    showBatterySimulation(qMax(0, batteryLowThreshold() - 1));
}

void ShellController::showBatterySimulation(int percent)
{
    const int threshold = batteryLowThreshold();
    if (m_notifyService)
        m_notifyService->injectBatteryNotification(qBound(0, percent, 100), threshold);
    playNotificationSound(SoundService::Kind::BatteryLow);
}

void ShellController::dismissTransientSurfaces()
{
    if (m_startClosing) {
        m_startClosing = false;
        m_startRestoreForeground = true;
        emit startClosingChanged();
    }
    if (m_startWindow && m_startWindow->isVisible())
        m_startWindow->hide();
    if (m_charmsClosing) {
        m_charmsClosing = false;
        emit charmsClosingChanged();
    }
    if (m_charmsWindow && m_charmsWindow->isVisible())
        m_charmsWindow->hide();
    if (m_switcherWindow && m_switcherWindow->isVisible())
        hideSwitcher();
    m_flyoutAutoHideTimer.stop();
    m_flyoutQuick = false;
    if (m_flyoutClosing) {
        m_flyoutClosing = false;
        emit flyoutClosingChanged();
    }
    if (m_flyoutWindow && m_flyoutWindow->isVisible())
        m_flyoutWindow->hide();
    if (m_trayMenuClosing) {
        m_trayMenuClosing = false;
        emit trayMenuClosingChanged();
    }
    if (m_trayMenuWindow && m_trayMenuWindow->isVisible())
        m_trayMenuWindow->hide();
    if (m_notificationCenterClosing) {
        m_notificationCenterClosing = false;
        emit notificationCenterClosingChanged();
    }
    if (m_notificationCenterWindow && m_notificationCenterWindow->isVisible())
        m_notificationCenterWindow->hide();
    if (m_runWindow && m_runWindow->isVisible())
        hideRunWindow(false);
    closePageInternal(false);
}

void ShellController::openSystemSettings(const QString &section)
{
    QString uri;
    if (section == QStringLiteral("wifi"))
        uri = QStringLiteral("ms-settings:network-wifi");
    else if (section == QStringLiteral("bluetooth"))
        uri = QStringLiteral("ms-settings:bluetooth");
    else if (section == QStringLiteral("batterysaver"))
        uri = QStringLiteral("ms-settings:batterysaver");
    else if (section == QStringLiteral("sound"))
        uri = QStringLiteral("ms-settings:sound");
    else if (section == QStringLiteral("display"))
        uri = QStringLiteral("ms-settings:display");
    else if (section == QStringLiteral("hotspot"))
        uri = QStringLiteral("ms-settings:network-mobilehotspot");
    else if (section == QStringLiteral("signinoptions"))
        uri = QStringLiteral("ms-settings:signinoptions");
    if (uri.isEmpty())
        return;
    dismissTransientSurfaces();
    winraise::launchAndRaise([uri](DWORD *) { return QDesktopServices::openUrl(QUrl(uri)); });
}

void ShellController::updateBatteryState(bool present, bool acConnected, bool charging, int percent)
{
    if (m_batteryAlert)
        m_batteryAlert->updateBattery(present, acConnected, charging, percent);
}

void ShellController::updateNotificationWindow()
{
    if (!m_notifyWindow)
        return;
    const int count = qMin(4, notifications().size());
    if (count <= 0) {
        if (m_notifyAnim)
            m_notifyAnim->stop();
        if (m_notifyWindow->isVisible())
            m_notifyWindow->hide();
        return;
    }
    constexpr int kCardHeight = 148;
    constexpr int kGap = 10;
    constexpr int kPad = 12;
    const int w = 392;
    const int h = kPad * 2 + count * kCardHeight + (count - 1) * kGap;
    QRect avail;
    if (QScreen *screen = QGuiApplication::primaryScreen())
        avail = screen->availableGeometry();
    else
        avail = primaryGeometry();
    const int marginX = 16;
    const int marginY = 24;
    const QRect target(avail.x() + avail.width() - w - marginX,
                       avail.y() + avail.height() - h - marginY, w, h);
    if (!m_notifyWindow->isVisible()) {
        if (m_notifyAnim)
            m_notifyAnim->stop();
        m_notifyWindow->setGeometry(target);
        m_notifyWindow->show();
        m_notifyWindow->raise();
        return;
    }
    const QRect current = m_notifyWindow->geometry();
    if (current == target)
        return;
    if (!m_notifyAnim) {
        m_notifyAnim = new QVariantAnimation(this);
        connect(m_notifyAnim, &QVariantAnimation::valueChanged, this,
                [this, target](const QVariant &value) {
                    if (!m_notifyWindow)
                        return;
                    const int hh = value.toInt();
                    m_notifyWindow->setGeometry(target.x(), target.bottom() + 1 - hh,
                                                target.width(), hh);
                });
    }
    m_notifyAnim->stop();
    m_notifyAnim->setDuration(m_settings->reducedMotion() ? 1 : 180);
    QEasingCurve curve(QEasingCurve::OutBack);
    curve.setOvershoot(1.04);
    m_notifyAnim->setEasingCurve(curve);
    m_notifyAnim->setStartValue(current.height());
    m_notifyAnim->setEndValue(target.height());
    m_notifyAnim->start();
}

QString ShellController::themeMode() const
{
    return m_settings->themeMode();
}

bool ShellController::darkTheme() const
{
    const QString mode = m_settings->themeMode();
    if (mode == QStringLiteral("dark"))
        return true;
    if (mode == QStringLiteral("light"))
        return false;
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
                  QSettings::NativeFormat);
    const int light = reg.value(QStringLiteral("AppsUseLightTheme"), 1).toInt();
    return light == 0;
}

void ShellController::setThemeMode(const QString &mode)
{
    m_settings->setThemeMode(mode);
}

void ShellController::applyTheme()
{
    const bool d = darkTheme();
    if (d != m_appliedDark) {
        m_appliedDark = d;
        emit themeChanged();
    }
    if (!m_engine)
        return;
    if (QObject *expressive = m_engine->singletonInstance<QObject *>(
            QStringLiteral("Tender"), QStringLiteral("Expressive"))) {
        if (expressive->property("dark").toBool() != d)
            expressive->setProperty("dark", d);
    }
}

bool ShellController::cursorCustomEnabled() const
{
    return m_settings && m_settings->cursorCustom();
}

void ShellController::setCursorCustomEnabled(bool enabled)
{
    if (m_settings && m_settings->cursorCustom() != enabled)
        m_settings->setCursorCustom(enabled);
}

bool ShellController::cursorMagnifierEnabled() const
{
    return m_settings && m_settings->magnifierEnabled();
}

void ShellController::setCursorMagnifierEnabled(bool enabled)
{
    if (m_settings && m_settings->magnifierEnabled() != enabled)
        m_settings->setMagnifierEnabled(enabled);
}

qreal ShellController::cursorMagnifierZoom() const
{
    return m_settings ? m_settings->magnifierZoom() : 2.5;
}

void ShellController::setCursorMagnifierZoom(qreal zoom)
{
    if (m_settings)
        m_settings->setMagnifierZoom(zoom);
}

int ShellController::cursorMagnifierSize() const
{
    return m_settings ? m_settings->magnifierSize() : 220;
}

void ShellController::setCursorMagnifierSize(int size)
{
    if (m_settings)
        m_settings->setMagnifierSize(size);
}

void ShellController::restoreSystemCursors()
{
    if (m_cursor)
        m_cursor->restoreSystemCursors(true);
}

void ShellController::setCursorLayerOptions(bool noApply, bool forceApplyTest)
{
    m_noCursorLayer = noApply;
    m_forceCursorApplyTest = forceApplyTest;
}

void ShellController::onSettingsChanged()
{
    emit settingsChanged();
    updateTrayIcon();
    applyTenderWindowIcons();
}

// ---------------- Switcher ----------------

int ShellController::switcherSlots(int count, int screenHeight)
{
    const int maxByScreen = qMax(1, (screenHeight - 24) / 114);
    return qMin(count, qMin(8, maxByScreen));
}

void ShellController::showSwitcher(const QString &mode, bool backward)
{
    if (!m_switcherWindow)
        return;
    closeFlyout();
    closeNotificationCenter();
    if (m_startWindow && m_startWindow->isVisible())
        hideStart();
    if (m_pageWindow && m_pageWindow->isVisible())
        closePage();

    const QVariantList items = m_tracker->snapshotForSwitcher();
    if (items.isEmpty())
        return;

    rememberForeground();
    m_switcherMode = mode;
    m_switcherItems = items;
    const int n = items.size();
    if (mode == QStringLiteral("alt"))
        m_switcherIndex = n > 1 ? (backward ? n - 1 : 1) : 0;
    else
        m_switcherIndex = 0;
    emit switcherChanged();

    const QRect g = primaryGeometry();
    if (mode == QStringLiteral("alt")) {
        const int slotCount = switcherSlots(n, g.height());
        const int h = 18 + slotCount * 114;
        const int w = 384;
        m_switcherWindow->setGeometry(g.x() + 32, g.y() + (g.height() - h) / 2, w, h);
    } else {
        m_switcherWindow->setGeometry(g);
    }
    m_switcherWindow->show();
    forceForeground(m_switcherWindow);
    updateThumbnails();
}

void ShellController::switcherStep(int delta)
{
    const int n = m_switcherItems.size();
    if (n <= 0)
        return;
    m_switcherIndex = ((m_switcherIndex + delta) % n + n) % n;
    emit switcherChanged();
    updateThumbnails();
}

void ShellController::switcherMove(int dx, int dy)
{
    const int n = m_switcherItems.size();
    if (n <= 0)
        return;
    if (m_switcherMode == QStringLiteral("alt")) {
        const int delta = dx != 0 ? dx : dy;
        switcherStep(delta);
        return;
    }
    const QRect g = primaryGeometry();
    const int cols = qMax(1, qMin(n, (g.width() - 2 * 48 + 16) / 236));
    int idx = m_switcherIndex + dx + dy * cols;
    idx = qBound(0, idx, n - 1);
    if (idx != m_switcherIndex) {
        m_switcherIndex = idx;
        emit switcherChanged();
    }
}

void ShellController::switcherSelect(int index)
{
    const int n = m_switcherItems.size();
    if (index < 0 || index >= n)
        return;
    m_switcherIndex = index;
    emit switcherChanged();
}

void ShellController::switcherCommit()
{
    const int n = m_switcherItems.size();
    HWND target = nullptr;
    if (n > 0 && m_switcherIndex >= 0 && m_switcherIndex < n) {
        target = winutil::stringToHwnd(
            m_switcherItems.at(m_switcherIndex).toMap().value(QStringLiteral("hwnd")).toString());
    }
    hideSwitcher();
    if (target && IsWindow(target))
        WindowTracker::activateWindow(target);
}

void ShellController::switcherCancel()
{
    hideSwitcher();
    restorePreviousForeground();
}

void ShellController::hideSwitcher()
{
    unregisterThumbnails();
    if (m_switcherWindow && m_switcherWindow->isVisible())
        m_switcherWindow->hide();
    m_switcherMode.clear();
    m_switcherItems.clear();
    m_switcherIndex = 0;
    emit switcherChanged();
}

void ShellController::unregisterThumbnails()
{
    for (HTHUMBNAIL thumb : m_thumbnails) {
        if (thumb)
            DwmUnregisterThumbnail(thumb);
    }
    m_thumbnails.clear();
}

void ShellController::updateThumbnails()
{
    unregisterThumbnails();
    if (!m_switcherWindow || m_switcherMode.isEmpty())
        return;
    if (!m_settings->switcherThumbnails())
        return;
    if (!m_switcherWindow->isVisible())
        return;

    const HWND dest = reinterpret_cast<HWND>(m_switcherWindow->winId());
    const int n = m_switcherItems.size();
    if (n <= 0)
        return;
    const QRect g = primaryGeometry();
    const qreal dpr = m_switcherWindow->screen() ? m_switcherWindow->screen()->devicePixelRatio() : 1.0;

    auto registerAt = [&](int itemIndex, qreal xLogical, qreal yLogical, qreal wLogical, qreal hLogical) {
        const HWND src = winutil::stringToHwnd(
            m_switcherItems.at(itemIndex).toMap().value(QStringLiteral("hwnd")).toString());
        if (!src || !IsWindow(src))
            return;
        HTHUMBNAIL thumb = nullptr;
        if (SUCCEEDED(DwmRegisterThumbnail(dest, src, &thumb)) && thumb) {
            DWM_THUMBNAIL_PROPERTIES props{};
            props.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY
                | DWM_TNP_SOURCECLIENTAREAONLY;
            props.rcDestination.left = qRound(xLogical * dpr);
            props.rcDestination.top = qRound(yLogical * dpr);
            props.rcDestination.right = props.rcDestination.left + qRound(wLogical * dpr);
            props.rcDestination.bottom = props.rcDestination.top + qRound(hLogical * dpr);
            props.fVisible = TRUE;
            props.opacity = 255;
            props.fSourceClientAreaOnly = TRUE;
            DwmUpdateThumbnailProperties(thumb, &props);
            m_thumbnails.append(thumb);
        }
    };

    if (m_switcherMode == QStringLiteral("alt")) {
        const int slotCount = switcherSlots(n, g.height());
        const int visibleStart = n <= slotCount ? 0 : qMax(0, qMin(m_switcherIndex - 3, n - slotCount));
        for (int slot = 0; slot < slotCount; ++slot) {
            const int itemIndex = visibleStart + slot;
            if (itemIndex >= n)
                break;
            registerAt(itemIndex, 24, 18 + slot * 114, 172, 96);
        }
        return;
    }

    // Win+Tab: centered grid of 220x188 tiles (pitch 236x204) with a 196x110
    // thumbnail at (12,12) in each tile — keep in sync with Switcher.qml.
    const int pitchX = 236;
    const int pitchY = 204;
    const int gap = 16;
    const int cols = qMax(1, qMin(n, (g.width() - 2 * 48 + gap) / pitchX));
    const int rows = qMax(1, (n + cols - 1) / cols);
    const double totalW = cols * pitchX - gap;
    const double totalH = rows * pitchY - gap;
    const int startX = qRound((g.width() - totalW) / 2.0);
    const int startY = qRound((g.height() - totalH) / 2.0);
    for (int i = 0; i < n; ++i) {
        const int col = i % cols;
        const int row = i / cols;
        registerAt(i, startX + col * pitchX + 12, startY + row * pitchY + 12, 196, 110);
    }
}

// ---------------- Snap Assist (Tender-owned candidate panel) ----------------

QQuickWindow *ShellController::fileWindowForHwnd(quintptr hwnd) const
{
    if (!hwnd)
        return nullptr;
    for (const FileWindowEntry &e : m_fileWindows) {
        if (e.window && e.window->isVisible()
            && static_cast<quintptr>(e.window->winId()) == hwnd)
            return e.window;
    }
    return nullptr;
}

void ShellController::showSnapAssist(QObject *sourceObject, const QString &direction)
{
    if (!m_snapAssistWindow || lockActive())
        return;
    auto *source = qobject_cast<QQuickWindow *>(sourceObject);
    if (!source || !source->isVisible())
        return;
    if (direction != QStringLiteral("left") && direction != QStringLiteral("right"))
        return;
    if (!fileServiceForWindow(source) && source != m_feelWindow)
        return;
    if (source->windowState() & Qt::WindowMinimized)
        return;

    if (m_snapAssistWindow->isVisible())
        hideSnapAssist(false);

    const HWND sourceHwnd = reinterpret_cast<HWND>(source->winId());
    if (!sourceHwnd)
        return;

    const QRect avail = screenAvailableGeometry(source->x() + source->width() / 2,
                                                source->y() + source->height() / 2);
    const int halfW = qMax(760, avail.width() / 2);
    const int oppositeX = direction == QStringLiteral("left") ? avail.x() + halfW : avail.x();
    const int oppositeW = qMax(1, avail.width() - halfW);
    const QRect opposite(oppositeX, avail.y(), oppositeW, avail.height());

    QVariantList items;
    QSet<quintptr> fileHwnds;
    for (const FileWindowEntry &e : m_fileWindows) {
        if (items.size() >= 8)
            break;
        if (!e.window || !e.window->isVisible())
            continue;
        // Minimized FileWindows are valid snap targets: snapAssistCommit
        // restores them with showNormal() before applying the snapped rect.
        const HWND h = reinterpret_cast<HWND>(e.window->winId());
        if (!h || h == sourceHwnd)
            continue;
        const quintptr key = reinterpret_cast<quintptr>(h);
        if (fileHwnds.contains(key))
            continue;
        fileHwnds.insert(key);
        QVariantMap item;
        item.insert(QStringLiteral("hwnd"), winutil::hwndToString(h));
        item.insert(QStringLiteral("title"),
                    e.service ? e.service->windowTitle() : e.window->title());
        item.insert(QStringLiteral("iconKey"), QStringLiteral("glyph:tender"));
        item.insert(QStringLiteral("fileWindow"), true);
        items.append(item);
    }
    if (m_tracker) {
        for (const QVariant &v : m_tracker->snapshotForSwitcher()) {
            if (items.size() >= 8)
                break;
            const QVariantMap entry = v.toMap();
            const QString hwndText = entry.value(QStringLiteral("hwnd")).toString();
            const HWND h = winutil::stringToHwnd(hwndText);
            // Minimized windows are valid snap targets; activateWindow()
            // restores them before the native Win+Arrow snap is injected.
            if (!h || !IsWindow(h) || !IsWindowVisible(h) || h == sourceHwnd)
                continue;
            const quintptr key = reinterpret_cast<quintptr>(h);
            if (fileHwnds.contains(key))
                continue;
            DWORD ownerPid = 0;
            GetWindowThreadProcessId(h, &ownerPid);
            if (ownerPid == GetCurrentProcessId())
                continue;
            DWORD cloaked = 0;
            DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
            if (cloaked)
                continue;
            QVariantMap item = entry;
            item.insert(QStringLiteral("fileWindow"), false);
            items.append(item);
        }
    }
    const int panelW = qMin(384, qMax(300, opposite.width() - 48));
    int panelH = 52 + items.size() * 114 + 12;
    if (items.isEmpty())
        panelH = 116;
    panelH = qMin(panelH, qMax(160, opposite.height() - 48));
    const int panelX = opposite.x() + (opposite.width() - panelW) / 2;
    const int panelY = opposite.y() + (opposite.height() - panelH) / 2;

    m_snapAssistSourceHwnd = reinterpret_cast<quintptr>(sourceHwnd);
    m_snapAssistOppositeRect = opposite;
    m_snapAssistItems = items;
    m_snapAssistIndex = 0;
    m_snapAssistHadFocus = false;
    m_snapAssistFocusRetries = 0;
    emit snapAssistChanged();

    m_snapAssistWindow->setGeometry(panelX, panelY, panelW, panelH);
    m_snapAssistWindow->show();
    m_snapAssistWindow->raise();
    forceForeground(m_snapAssistWindow);
    updateSnapAssistThumbnails();
    m_snapAssistFocusTimer.stop();
    m_snapAssistFocusTimer.start();
    m_snapAssistTimer.start();
}

void ShellController::snapAssistMove(int delta)
{
    const int n = m_snapAssistItems.size();
    if (n <= 0)
        return;
    m_snapAssistIndex = ((m_snapAssistIndex + delta) % n + n) % n;
    emit snapAssistChanged();
}

void ShellController::snapAssistSelect(int index)
{
    if (index < 0 || index >= m_snapAssistItems.size())
        return;
    if (index == m_snapAssistIndex)
        return;
    m_snapAssistIndex = index;
    emit snapAssistChanged();
}

void ShellController::snapAssistCommit()
{
    const int n = m_snapAssistItems.size();
    if (n <= 0 || m_snapAssistIndex < 0 || m_snapAssistIndex >= n) {
        hideSnapAssist(true);
        return;
    }
    const QVariantMap item = m_snapAssistItems.at(m_snapAssistIndex).toMap();
    const HWND target = winutil::stringToHwnd(item.value(QStringLiteral("hwnd")).toString());
    const bool isFile = item.value(QStringLiteral("fileWindow")).toBool();
    const QRect targetRect = m_snapAssistOppositeRect;
    hideSnapAssist(false);
    if (!target || !IsWindow(target))
        return;
    if (isFile) {
        QQuickWindow *fileWin = fileWindowForHwnd(reinterpret_cast<quintptr>(target));
        if (!fileWin)
            return;
        if (fileWin->windowState() & Qt::WindowMinimized)
            fileWin->showNormal();
        QVariantMap rect;
        rect.insert(QStringLiteral("x"), targetRect.x());
        rect.insert(QStringLiteral("y"), targetRect.y());
        rect.insert(QStringLiteral("width"), targetRect.width());
        rect.insert(QStringLiteral("height"), targetRect.height());
        QMetaObject::invokeMethod(fileWin, "applySnapGeometry", Q_ARG(QVariant, rect));
        if (FileManagerService *svc = fileServiceForWindow(fileWin))
            setActiveFileService(svc);
        forceForeground(fileWin);
        return;
    }
    // Phase 2: ask Windows itself to snap the external window (Win+Left/Right)
    // so the OS owns the native snap/restore state; dragging it away later
    // restores its pre-snap size. Fall back to direct placement when the
    // target cannot be activated (UIPI / foreground denial).
    const QScreen *screen = QGuiApplication::screenAt(targetRect.center());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    const QRect avail = screen ? screen->availableGeometry() : targetRect;
    const bool snapRight = targetRect.center().x() > avail.center().x();
    auto foregroundIsTarget = [target]() {
        const HWND fg = GetForegroundWindow();
        return fg && (fg == target || GetAncestor(fg, GA_ROOT) == target);
    };
    auto fallbackPlace = [target, targetRect]() {
        if (!IsWindow(target))
            return;
        if (IsIconic(target))
            ShowWindow(target, SW_RESTORE);
        QScreen *scr = QGuiApplication::screenAt(targetRect.center());
        if (!scr)
            scr = QGuiApplication::primaryScreen();
        const qreal dpr = scr ? scr->devicePixelRatio() : 1.0;
        const QRect pxRect(qRound(targetRect.x() * dpr), qRound(targetRect.y() * dpr),
                           qRound(targetRect.width() * dpr), qRound(targetRect.height() * dpr));
        SetWindowPos(target, nullptr, pxRect.x(), pxRect.y(), pxRect.width(), pxRect.height(),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    };
    WindowTracker::activateWindow(target);
    QTimer::singleShot(60, this, [this, target, snapRight, foregroundIsTarget, fallbackPlace]() {
        if (!IsWindow(target))
            return;
        if (foregroundIsTarget()) {
            if (HotkeyHook::synthesizeWinArrow(snapRight))
                return;
        }
        WindowTracker::activateWindow(target);
        QTimer::singleShot(90, this, [target, snapRight, foregroundIsTarget, fallbackPlace]() {
            if (!IsWindow(target))
                return;
            if (foregroundIsTarget()) {
                if (HotkeyHook::synthesizeWinArrow(snapRight))
                    return;
            }
            fallbackPlace();
        });
    });
}

void ShellController::snapAssistCancel()
{
    hideSnapAssist(true);
}

void ShellController::hideSnapAssist(bool restoreSource)
{
    m_snapAssistTimer.stop();
    m_snapAssistFocusTimer.stop();
    unregisterSnapAssistThumbnails();
    if (m_snapAssistWindow && m_snapAssistWindow->isVisible())
        m_snapAssistWindow->hide();
    const quintptr sourceKey = m_snapAssistSourceHwnd;
    const bool hadSource = sourceKey != 0;
    m_snapAssistItems.clear();
    m_snapAssistIndex = 0;
    m_snapAssistSourceHwnd = 0;
    m_snapAssistOppositeRect = QRect();
    m_snapAssistHadFocus = false;
    m_snapAssistFocusRetries = 0;
    emit snapAssistChanged();
    if (restoreSource && hadSource) {
        if (QQuickWindow *fw = fileWindowForHwnd(sourceKey))
            forceForeground(fw);
        else if (HWND source = reinterpret_cast<HWND>(sourceKey))
            if (IsWindow(source))
                WindowTracker::activateWindow(source);
    }
}

void ShellController::unregisterSnapAssistThumbnails()
{
    for (HTHUMBNAIL thumb : m_snapAssistThumbnails) {
        if (thumb)
            DwmUnregisterThumbnail(thumb);
    }
    m_snapAssistThumbnails.clear();
}

void ShellController::updateSnapAssistThumbnails()
{
    unregisterSnapAssistThumbnails();
    if (!m_snapAssistWindow || !m_snapAssistWindow->isVisible())
        return;
    if (m_settings && !m_settings->switcherThumbnails())
        return;
    const int n = m_snapAssistItems.size();
    if (n <= 0)
        return;
    const HWND dest = reinterpret_cast<HWND>(m_snapAssistWindow->winId());
    if (!dest)
        return;
    const qreal dpr = m_snapAssistWindow->screen()
        ? m_snapAssistWindow->screen()->devicePixelRatio()
        : 1.0;
    for (int i = 0; i < n && i < 8; ++i) {
        const HWND source = winutil::stringToHwnd(
            m_snapAssistItems.at(i).toMap().value(QStringLiteral("hwnd")).toString());
        if (!source || !IsWindow(source))
            continue;
        HTHUMBNAIL thumb = nullptr;
        if (SUCCEEDED(DwmRegisterThumbnail(dest, source, &thumb)) && thumb) {
            DWM_THUMBNAIL_PROPERTIES props{};
            props.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY
                | DWM_TNP_SOURCECLIENTAREAONLY;
            // Card i sits at (12, 52 + i*114); its thumbnail placeholder is
            // card-local (12, 6) size 172x96 — keep in sync with SnapAssistWindow.qml.
            const int xLogical = 24;
            const int yLogical = 52 + i * 114 + 6;
            props.rcDestination.left = qRound(xLogical * dpr);
            props.rcDestination.top = qRound(yLogical * dpr);
            props.rcDestination.right = props.rcDestination.left + qRound(172 * dpr);
            props.rcDestination.bottom = props.rcDestination.top + qRound(96 * dpr);
            props.fVisible = TRUE;
            props.opacity = 255;
            props.fSourceClientAreaOnly = TRUE;
            DwmUpdateThumbnailProperties(thumb, &props);
            m_snapAssistThumbnails.append(thumb);
        }
    }
}

// ---------------- Hotkey handlers ----------------

void ShellController::onHotkeyStart()
{
    if (lockActive())
        return;
    toggleStart();
}

void ShellController::onHotkeyCharms()
{
    if (lockActive())
        return;
    if (m_charmsWindow && m_charmsWindow->isVisible() && !m_charmsClosing)
        hideCharms(true);
    else
        showCharms();
}

void ShellController::onHotkeyNotifications()
{
    if (lockActive())
        return;
    toggleNotificationCenter();
}

void ShellController::onWinTabShow()
{
    if (lockActive())
        return;
    // Sticky toggle: first Win+Tab opens; another Win+Tab closes it.
    if (m_switcherMode == QStringLiteral("win")
        && m_switcherWindow && m_switcherWindow->isVisible()) {
        switcherCancel();
        return;
    }
    showSwitcher(QStringLiteral("win"), false);
}

void ShellController::onAltTabShow(bool backward)
{
    if (lockActive())
        return;
    showSwitcher(QStringLiteral("alt"), backward);
}

void ShellController::onAltTabStep(int delta)
{
    if (m_switcherMode == QStringLiteral("alt"))
        switcherStep(delta);
}

void ShellController::onAltTabCommit()
{
    if (m_switcherMode == QStringLiteral("alt"))
        switcherCommit();
}

void ShellController::onAltTabCancel()
{
    if (m_switcherMode == QStringLiteral("alt"))
        switcherCancel();
}

void ShellController::onHotkeyShowDesktop()
{
    if (lockActive())
        return;
    if (m_showDesktopActive) {
        m_tracker->refreshNow();
        bool reopened = false;
        for (const QVariant &v : m_tracker->windows()) {
            const QVariantMap item = v.toMap();
            if (item.value(QStringLiteral("minimized")).toBool())
                continue;
            const HWND hwnd = winutil::stringToHwnd(item.value(QStringLiteral("hwnd")).toString());
            if (hwnd && IsWindow(hwnd) && IsWindowVisible(hwnd)) {
                reopened = true;
                break;
            }
        }
        if (!reopened) {
            QQuickWindow *managed[] = {m_startWindow, m_charmsWindow, m_switcherWindow,
                                       m_pageWindow, m_flyoutWindow, m_trayMenuWindow,
                                       m_notificationCenterWindow, m_runWindow, m_unlockWindow,
                                       m_pickerWindow, m_transferWindow, m_feelWindow};
            for (QQuickWindow *w : managed) {
                if (!w || !w->isVisible())
                    continue;
                // A transfer window kept minimized across Win+D is not a
                // reopened window.
                if (w == m_transferWindow && transferWindowMinimized())
                    continue;
                reopened = true;
                break;
            }
        }
        if (reopened) {
            // Something was opened again after Show Desktop: restore the old
            // snapshot, then take a fresh one covering the current state.
            leaveShowDesktop();
            enterShowDesktop();
        } else {
            leaveShowDesktop();
        }
        return;
    }
    enterShowDesktop();
}

void ShellController::enterShowDesktop()
{
    m_showDesktopPrevForeground = GetForegroundWindow();
    QQuickWindow *focus = qobject_cast<QQuickWindow *>(QGuiApplication::focusWindow());
    m_showDesktopFocusWindow = (focus == m_desktopWindow || focus == m_taskbarWindow) ? nullptr
                                                                                     : focus;
    m_showDesktopPage.clear();
    m_showDesktopPickerVisible = false;
    m_showDesktopTransferVisible = false;
    m_showDesktopUnlockVisible = false;
    m_showDesktopMinimized.clear();
    m_showDesktopActive = true;

    // Dismiss transient shell surfaces (not restored on the second Win+D).
    if (m_startClosing) {
        m_startClosing = false;
        m_startRestoreForeground = true;
        emit startClosingChanged();
    }
    if (m_startWindow && m_startWindow->isVisible())
        m_startWindow->hide();
    if (m_charmsClosing) {
        m_charmsClosing = false;
        emit charmsClosingChanged();
    }
    if (m_charmsWindow && m_charmsWindow->isVisible())
        m_charmsWindow->hide();
    if (m_switcherWindow && m_switcherWindow->isVisible())
        hideSwitcher();
    m_flyoutAutoHideTimer.stop();
    m_flyoutQuick = false;
    if (m_flyoutClosing) {
        m_flyoutClosing = false;
        emit flyoutClosingChanged();
    }
    if (m_flyoutWindow && m_flyoutWindow->isVisible())
        m_flyoutWindow->hide();
    if (m_trayMenuClosing) {
        m_trayMenuClosing = false;
        emit trayMenuClosingChanged();
    }
    if (m_trayMenuWindow && m_trayMenuWindow->isVisible())
        m_trayMenuWindow->hide();
    if (m_notificationCenterClosing) {
        m_notificationCenterClosing = false;
        emit notificationCenterClosingChanged();
    }
    if (m_notificationCenterWindow && m_notificationCenterWindow->isVisible())
        m_notificationCenterWindow->hide();
    if (m_runWindow && m_runWindow->isVisible())
        hideRunWindow(false);

    // App-like Tender windows: remember and restore on the second Win+D.
    if (m_pageWindow && m_pageWindow->isVisible()) {
        m_showDesktopPage = m_page;
        closePage();
    }
    if (m_pickerWindow && m_pickerWindow->isVisible()) {
        if (m_externalDialogHwnd) {
            abortExternalDialogTakeover();
            if (m_pickerWindow->isVisible())
                finishHidePicker();
        } else {
            m_showDesktopPickerVisible = true;
            finishHidePicker();
        }
    }
    if (m_transferWindow && m_transferWindow->isVisible() && !transferWindowMinimized()) {
        m_showDesktopTransferVisible = true;
        QMetaObject::invokeMethod(m_transferWindow, "cancelFadeOut");
        m_transferWindow->hide();
    }
    if (m_unlockWindow && m_unlockWindow->isVisible()) {
        m_showDesktopUnlockVisible = true;
        m_unlockWindow->hide();
    }

    // Minimize every open app window; FileWindow is registered with the
    // tracker, so it participates like a regular window.
    m_tracker->refreshNow();
    for (const QVariant &v : m_tracker->windows()) {
        const QVariantMap item = v.toMap();
        if (item.value(QStringLiteral("minimized")).toBool())
            continue;
        const HWND hwnd = winutil::stringToHwnd(item.value(QStringLiteral("hwnd")).toString());
        if (!hwnd || !IsWindow(hwnd) || IsIconic(hwnd))
            continue;
        WindowTracker::minimizeWindow(hwnd);
        m_showDesktopMinimized.append(hwnd);
    }
    if (!m_showDesktopMinimized.isEmpty()) {
        m_tracker->refreshNow();
        QTimer::singleShot(260, this, [this]() {
            if (m_tracker)
                m_tracker->refreshNow();
        });
    }
}

void ShellController::leaveShowDesktop()
{
    if (!m_showDesktopActive)
        return;
    m_showDesktopActive = false;
    const QList<HWND> toRestore = m_showDesktopMinimized;
    m_showDesktopMinimized.clear();
    const QString page = m_showDesktopPage;
    m_showDesktopPage.clear();
    const bool picker = m_showDesktopPickerVisible;
    m_showDesktopPickerVisible = false;
    const bool transfer = m_showDesktopTransferVisible;
    m_showDesktopTransferVisible = false;
    const bool unlock = m_showDesktopUnlockVisible;
    m_showDesktopUnlockVisible = false;

    for (HWND hwnd : toRestore) {
        if (hwnd && IsWindow(hwnd) && IsIconic(hwnd))
            ShowWindow(hwnd, SW_RESTORE);
    }
    if (!page.isEmpty() && m_pageWindow && !m_pageWindow->isVisible())
        openPage(page);
    if (picker && m_pickerWindow) {
        m_pickerWindow->show();
        forceForeground(m_pickerWindow);
    }
    if (transfer && m_transferWindow) {
        m_transferWindow->show();
        registerTransferOwnWindow();
        forceForeground(m_transferWindow);
    }
    if (unlock && m_unlockWindow) {
        m_unlockWindow->show();
        forceForeground(m_unlockWindow);
    }

    HWND target = nullptr;
    if (m_showDesktopFocusWindow && m_showDesktopFocusWindow->isVisible())
        target = reinterpret_cast<HWND>(m_showDesktopFocusWindow->winId());
    if (!target && m_showDesktopPrevForeground
        && !winutil::isWindowOurs(m_showDesktopPrevForeground)
        && IsWindow(m_showDesktopPrevForeground)
        && IsWindowVisible(m_showDesktopPrevForeground))
        target = m_showDesktopPrevForeground;
    if (target && IsWindow(target) && IsWindowVisible(target))
        WindowTracker::activateWindow(target);
    m_showDesktopFocusWindow = nullptr;
    m_showDesktopPrevForeground = nullptr;
    m_tracker->refreshNow();
}

// ---------------- Taskbar ----------------

void ShellController::taskbarWindowClicked(const QString &hwndStr)
{
    const HWND hwnd = winutil::stringToHwnd(hwndStr);
    if (!hwnd || !IsWindow(hwnd))
        return;
    bool trackedActive = false;
    for (const QVariant &v : m_tracker->windows()) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("hwnd")).toString() == hwndStr) {
            trackedActive = m.value(QStringLiteral("active")).toBool();
            break;
        }
    }
    const HWND fg = GetForegroundWindow();
    const bool fgIsTarget = fg == hwnd
        || (fg && winutil::isWindowOurs(fg) && trackedActive);
    if (!IsIconic(hwnd) && fgIsTarget) {
        // Tender's own file window fades/scales down before minimizing; the
        // native minimizer would snap abruptly.
        QQuickWindow *ownFileWin = nullptr;
        for (const FileWindowEntry &e : m_fileWindows) {
            if (e.window && e.window->isVisible()
                && hwnd == reinterpret_cast<HWND>(e.window->winId())) {
                ownFileWin = e.window;
                break;
            }
        }
        if (ownFileWin)
            QMetaObject::invokeMethod(ownFileWin, "playMinimize");
        else if (m_feelWindow && m_feelWindow->isVisible()
                 && hwnd == reinterpret_cast<HWND>(m_feelWindow->winId()))
            QMetaObject::invokeMethod(m_feelWindow, "playMinimize");
        else {
            WindowTracker::minimizeWindow(hwnd);
            // The window may fade for ~160ms before it becomes iconic; refresh
            // once more so the taskbar active state catches up promptly.
            QTimer::singleShot(260, this, [this]() {
                if (m_tracker)
                    m_tracker->refreshNow();
            });
        }
    } else {
        WindowTracker::activateWindow(hwnd);
    }
    m_tracker->refreshNow();
}

void ShellController::activateTaskbarWindow(const QString &hwndStr)
{
    const HWND hwnd = winutil::stringToHwnd(hwndStr);
    if (!hwnd || !IsWindow(hwnd))
        return;
    WindowTracker::activateWindow(hwnd);
    m_tracker->refreshNow();
}

void ShellController::cycleTaskbarWindow(int delta)
{
    const QVariantList list = m_tracker->windows();
    const int n = list.size();
    if (n < 2 || delta == 0)
        return;
    int activeIdx = -1;
    for (int i = 0; i < n; ++i) {
        if (list.at(i).toMap().value(QStringLiteral("active")).toBool()) {
            activeIdx = i;
            break;
        }
    }
    int idx = activeIdx < 0 ? 0 : ((activeIdx + delta) % n + n) % n;
    const HWND hwnd = winutil::stringToHwnd(
        list.at(idx).toMap().value(QStringLiteral("hwnd")).toString());
    if (hwnd && IsWindow(hwnd))
        WindowTracker::activateWindow(hwnd);
    m_tracker->refreshNow();
}

void ShellController::toggleTrayOverflow()
{
    // Native tray overflow (user reverted the self-drawn panel 2026-12-19):
    // TrayProbe opens/closes the real Windows overflow island via UIA on a
    // dedicated worker thread (never blocks the GUI thread; in-flight dedup).
    if (m_trayToggleBusy)
        return;
    m_trayToggleBusy = true;
    QPointer<ShellController> self(this);
    TrayProbe::toggleNativeOverflowAsync([self](bool, const QString &) {
        if (self)
            self->m_trayToggleBusy = false;
    }, false);
}

void ShellController::toggleTrayOverflowSync()
{
    QString error;
    TrayProbe::toggleNativeOverflow(&error, true);
}

void ShellController::openDynForImage(const QString &path)
{
    if (m_wallpaper && !path.isEmpty())
        m_wallpaper->setPresetPath(path);
    openPage(QStringLiteral("dyn"));
}

// ---------------- Pinned apps ----------------

QVariantMap ShellController::pinnedAppInfo(const QString &appId) const
{
    const QVariantList apps = m_registry ? m_registry->apps() : QVariantList();
    for (const QVariant &v : apps) {
        const QVariantMap map = v.toMap();
        if (map.value(QStringLiteral("appId")).toString() == appId)
            return map;
    }
    if (!appId.startsWith(QStringLiteral("path:")))
        return {};
    const QString path = appId.mid(5);
    const QFileInfo info(path);
    if (!info.exists())
        return {};
    const QString ext = info.suffix().toLower();
    const bool appLike = !info.isDir()
        && (ext == QStringLiteral("exe") || ext == QStringLiteral("lnk"));
    QVariantMap map;
    map.insert(QStringLiteral("appId"), appId);
    map.insert(QStringLiteral("name"),
               appLike && !info.completeBaseName().isEmpty() ? info.completeBaseName()
                                                              : info.fileName());
    map.insert(QStringLiteral("group"), QStringLiteral("应用"));
    map.insert(QStringLiteral("kind"), QStringLiteral("path"));
    QString iconKey;
    if (m_icons) {
        iconKey = QStringLiteral("fp2_%1").arg(qHash(path.toLower()), 0, 16);
        if (!m_icons->contains(iconKey)) {
            QImage image;
            if (info.isDir()) {
                image = FileManagerService::shellFileTypeIcon(path, QString(), false);
            } else {
                if (appLike)
                    image = winutil::exeIcon(path, 256);
                if (image.isNull()
                    && (FileManagerService::isImageExtension(ext)
                        || FileManagerService::isVideoExtension(ext)))
                    image = FileManagerService::shellThumbnail(path, 256);
                if (image.isNull())
                    image = FileManagerService::shellFileTypeIcon(path, ext, false);
                if (image.isNull())
                    image = FileManagerService::shellFileTypeIcon(path, ext, true);
            }
            if (!image.isNull())
                m_icons->setImage(iconKey, image);
            else
                iconKey.clear();
        }
    }
    map.insert(QStringLiteral("iconKey"), iconKey);
    return map;
}

void ShellController::setFilePathPinned(const QString &path, const QString &where, bool pinOnly)
{
    if (path.isEmpty() || !m_registry || !m_settings)
        return;
    const QFileInfo info(path);
    if (!info.exists())
        return;
    const QString absolute = QDir::toNativeSeparators(QDir::cleanPath(info.absoluteFilePath()));
    const QString appId = m_registry->appIdForPath(absolute);
    const QString pathId = QStringLiteral("path:") + absolute;
    const QString canonical = absolute.toLower();
    auto equivalent = [&canonical, &appId, &pathId](const QString &id) {
        if (id.compare(appId, Qt::CaseInsensitive) == 0
            || id.compare(pathId, Qt::CaseInsensitive) == 0)
            return true;
        if (id.startsWith(QStringLiteral("path:"), Qt::CaseInsensitive)) {
            const QString p = QDir::toNativeSeparators(
                QDir::cleanPath(QDir::fromNativeSeparators(id.mid(5)))).toLower();
            return p.compare(canonical, Qt::CaseInsensitive) == 0;
        }
        return false;
    };
    const bool start = where == QStringLiteral("start");
    QStringList ids = start ? m_settings->startPinnedAppIds() : m_settings->pinnedAppIds();
    bool pinned = false;
    for (const QString &id : ids) {
        if (equivalent(id)) {
            pinned = true;
            break;
        }
    }
    if (pinned) {
        if (pinOnly)
            return;
        for (int i = ids.size() - 1; i >= 0; --i) {
            if (equivalent(ids.at(i)))
                ids.removeAt(i);
        }
    } else {
        if (appId.startsWith(QStringLiteral("lnk:"))
            || appId.startsWith(QStringLiteral("uwp:")))
            ids.append(appId);
        else
            ids.append(pathId);
    }
    if (start)
        m_settings->setStartPinnedAppIds(ids);
    else
        m_settings->setPinnedAppIds(ids);
    emit pinnedAppsChanged();
    emit startPinnedAppsChanged();
}

void ShellController::toggleFilePathPinned(const QString &path, const QString &where)
{
    setFilePathPinned(path, where, false);
}

void ShellController::pinDroppedPathsToTaskbar(const QVariantList &items)
{
    for (const QVariant &v : items) {
        QString path = v.toString().trimmed();
        if (path.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
            const QUrl url(path);
            if (url.isLocalFile())
                path = url.toLocalFile();
        }
        if (path.isEmpty() || path.startsWith(QStringLiteral("shell:"), Qt::CaseInsensitive))
            continue;
        setFilePathPinned(QDir::toNativeSeparators(path), QStringLiteral("taskbar"), true);
    }
}

bool ShellController::undoDesktopLastAction()
{
    return m_desktopUndo && m_desktopUndo->undoLastAction();
}

bool ShellController::canLockApp(const QString &appId) const
{
    return m_registry && !m_registry->lockTarget(appId).isEmpty();
}

QVariantList ShellController::pinnedApps() const
{
    QVariantList out;
    for (const QString &id : m_settings->pinnedAppIds()) {
        const QVariantMap map = pinnedAppInfo(id);
        if (!map.isEmpty())
            out.push_back(map);
    }
    return out;
}

QStringList ShellController::startCardOrder() const
{
    return m_settings->startCardOrder();
}

QStringList ShellController::trayOrder() const
{
    return m_settings->trayOrder();
}

QStringList ShellController::startCardLayout() const
{
    return m_settings->startCardLayout();
}

void ShellController::setStartCardLayout(const QStringList &layout)
{
    m_settings->setStartCardLayout(layout);
}

QStringList ShellController::startAppOrder() const
{
    return m_settings->startAppOrder();
}

void ShellController::setStartAppOrder(const QStringList &order)
{
    m_settings->setStartAppOrder(order);
}

QVariantList ShellController::startPinnedApps() const
{
    QVariantList out;
    for (const QString &id : m_settings->startPinnedAppIds()) {
        const QVariantMap map = pinnedAppInfo(id);
        if (!map.isEmpty())
            out.push_back(map);
    }
    return out;
}

bool ShellController::isStartPinnedApp(const QString &appId) const
{
    return m_settings->startPinnedAppIds().contains(appId);
}

void ShellController::toggleStartPinnedApp(const QString &appId)
{
    if (appId.isEmpty())
        return;
    QStringList ids = m_settings->startPinnedAppIds();
    if (ids.contains(appId))
        ids.removeAll(appId);
    else
        ids.append(appId);
    m_settings->setStartPinnedAppIds(ids);
}

void ShellController::moveStartPinnedApp(const QString &appId, int toIndex)
{
    if (appId.isEmpty())
        return;
    QStringList ids = m_settings->startPinnedAppIds();
    if (!ids.contains(appId))
        return;
    // 只重排当前在应用列表里可见的置顶项；不可见的残留 id 保持原位。
    QSet<QString> available;
    const QVariantList apps = m_registry->apps();
    for (const QVariant &v : apps)
        available.insert(v.toMap().value(QStringLiteral("appId")).toString());
    QStringList visible;
    for (const QString &id : ids) {
        if (available.contains(id))
            visible.append(id);
    }
    const int from = visible.indexOf(appId);
    if (from < 0)
        return;
    visible.removeAt(from);
    const int at = qBound(0, toIndex, visible.size());
    visible.insert(at, appId);
    int vi = 0;
    for (int i = 0; i < ids.size(); ++i) {
        if (available.contains(ids.at(i)))
            ids[i] = visible.at(vi++);
    }
    m_settings->setStartPinnedAppIds(ids);
}

bool ShellController::canOpenAppLocation(const QString &appId) const
{
    return m_registry->canOpenLocation(appId);
}

void ShellController::openAppLocation(const QString &appId)
{
    const bool ok = m_registry->openLocation(appId);
    if (ok && m_startWindow && m_startWindow->isVisible())
        hideStart();
}

bool ShellController::isPinnedApp(const QString &appId) const
{
    return m_settings->pinnedAppIds().contains(appId);
}

void ShellController::togglePinnedApp(const QString &appId)
{
    if (appId.isEmpty())
        return;
    QStringList ids = m_settings->pinnedAppIds();
    if (ids.contains(appId))
        ids.removeAll(appId);
    else
        ids.append(appId);
    m_settings->setPinnedAppIds(ids);
}

void ShellController::movePinnedApp(const QString &appId, int toIndex)
{
    const QVariantList visible = pinnedApps();
    QStringList order;
    for (const QVariant &v : visible)
        order.append(v.toMap().value(QStringLiteral("appId")).toString());
    const int from = order.indexOf(appId);
    if (from < 0 || order.isEmpty())
        return;
    toIndex = qBound(0, toIndex, order.size() - 1);
    if (from == toIndex)
        return;
    order.move(from, toIndex);
    const QStringList all = m_settings->pinnedAppIds();
    for (const QString &id : all) {
        if (!order.contains(id))
            order.append(id);
    }
    m_settings->setPinnedAppIds(order);
}

void ShellController::moveStartCard(const QString &cardId, int toIndex)
{
    QStringList order = m_settings->startCardOrder();
    const int from = order.indexOf(cardId);
    if (from < 0)
        return;
    toIndex = qBound(0, toIndex, order.size() - 1);
    if (from == toIndex)
        return;
    order.move(from, toIndex);
    m_settings->setStartCardOrder(order);
}

void ShellController::moveTrayItem(const QString &kind, int toIndex)
{
    QStringList order = m_settings->trayOrder();
    const int from = order.indexOf(kind);
    if (from < 0)
        return;
    toIndex = qBound(0, toIndex, order.size() - 1);
    if (from == toIndex)
        return;
    order.move(from, toIndex);
    m_settings->setTrayOrder(order);
}

void ShellController::moveTaskbarWindow(const QString &hwndStr, int toIndex)
{
    m_tracker->moveWindow(hwndStr, toIndex);
}

void ShellController::setTaskbarDrag(bool active)
{
    m_tracker->setSuspended(active);
}

bool ShellController::powerAction(const QString &action)
{
    if (action != QStringLiteral("shutdown") && action != QStringLiteral("restart"))
        return false;
    if (!enableShutdownPrivilege())
        return false;
    UINT flags = (action == QStringLiteral("restart"))
        ? (EWX_REBOOT | EWX_FORCEIFHUNG)
        : (EWX_SHUTDOWN | EWX_POWEROFF | EWX_FORCEIFHUNG);
    const BOOL ok = ExitWindowsEx(flags, SHTDN_REASON_MAJOR_APPLICATION
                                              | SHTDN_REASON_MINOR_OTHER
                                              | SHTDN_REASON_FLAG_PLANNED);
    return ok != FALSE;
}

void ShellController::seedPinnedDefaults()
{
    if (m_settings->hasPinnedKey())
        return;
    const QVariantList apps = m_registry->apps();
    if (apps.isEmpty())
        return;
    auto findExact = [&apps](const QStringList &names, bool requireUwp) -> QString {
        for (const QVariant &v : apps) {
            const QVariantMap map = v.toMap();
            const QString name = map.value(QStringLiteral("name")).toString();
            const QString id = map.value(QStringLiteral("appId")).toString();
            if (requireUwp && !id.startsWith(QStringLiteral("uwp:")))
                continue;
            for (const QString &needle : names) {
                if (name.compare(needle, Qt::CaseInsensitive) == 0 && !id.isEmpty())
                    return id;
            }
        }
        return {};
    };
    QStringList ids;
    auto add = [&ids](const QString &id) {
        if (!id.isEmpty() && !ids.contains(id))
            ids.append(id);
    };
    add(findExact({QStringLiteral("File Explorer"), QStringLiteral("文件资源管理器")}, false));
    add(findExact({QStringLiteral("Microsoft Edge")}, false));
    add(findExact({QStringLiteral("设置"), QStringLiteral("Settings")}, true));
    add(findExact({QStringLiteral("Notepad"), QStringLiteral("记事本")}, false));
    add(findExact({QStringLiteral("Everything")}, false));
    if (ids.isEmpty()) {
        // Fallback: exact "设置" even when the UWP entry is missing.
        add(findExact({QStringLiteral("设置"), QStringLiteral("Settings")}, false));
    }
    if (!ids.isEmpty())
        m_settings->setPinnedAppIds(ids);
}

// ---------------- System flyout ----------------

void ShellController::showFlyout(const QString &page)
{
    if (!m_flyoutWindow)
        return;
    if (m_flyoutClosing) {
        m_flyoutClosing = false;
        emit flyoutClosingChanged();
    }
    if (m_notificationCenterWindow && m_notificationCenterWindow->isVisible())
        closeNotificationCenter();
    hideContextMenu();
    m_flyoutAutoHideTimer.stop();
    m_flyoutQuick = false;
    m_flyoutPage = page;
    emit flyoutChanged();
    const QRect g = primaryGeometry();
    const bool compact = page == QStringLiteral("volume") || page == QStringLiteral("brightness");
    const bool batteryPage = page == QStringLiteral("battery");
    const bool weatherPage = page == QStringLiteral("weather");
    const bool hotspotPage = page == QStringLiteral("hotspot");
    const bool calendarPage = page == QStringLiteral("calendar");
    const int w = 392;
    int barH = 0;
    if (m_taskbarWindow && m_taskbarWindow->isVisible()) {
        barH = 40;
    } else if (QScreen *screen = QGuiApplication::primaryScreen()) {
        // Native taskbar: keep the flyout inside the screen work area.
        barH = qMax(0, g.height() - screen->availableGeometry().height());
    }
    const int availH = qMax(200, g.height() - barH - 20);
    int h = compact ? 164 : (batteryPage ? 276 : (weatherPage ? 460 : (hotspotPage ? 276 : (calendarPage ? 580 : 520))));
    h = qMin(h, availH);
    m_flyoutWindow->setGeometry(g.x() + g.width() - w - 16,
                                g.y() + g.height() - barH - h - 10,
                                w, h);
    m_flyoutWindow->show();
    forceForeground(m_flyoutWindow);
}

void ShellController::showQuickFlyout(const QString &page)
{
    if (!m_flyoutWindow)
        return;
    const bool alreadyShown = m_flyoutWindow->isVisible() && m_flyoutPage == page;
    if (alreadyShown && !m_flyoutQuick)
        return;
    if (!alreadyShown) {
        if (m_flyoutClosing) {
            m_flyoutClosing = false;
            emit flyoutClosingChanged();
        }
        if (m_notificationCenterWindow && m_notificationCenterWindow->isVisible())
            closeNotificationCenter();
        hideContextMenu();
        m_flyoutQuick = true;
        m_flyoutPage = page;
        emit flyoutChanged();
        const QRect g = primaryGeometry();
        const int w = 392;
        const int h = 164;
        const int barH = (m_taskbarWindow && m_taskbarWindow->isVisible()) ? 40 : 0;
        m_flyoutWindow->setGeometry(g.x() + g.width() - w - 16,
                                    g.y() + g.height() - barH - h - 10,
                                    w, h);
        m_flyoutWindow->show();
        m_flyoutWindow->raise();
    }
    m_flyoutAutoHideTimer.start();
}

void ShellController::toggleFlyout(const QString &page)
{
    if (m_flyoutWindow && m_flyoutWindow->isVisible() && m_flyoutPage == page) {
        if (m_flyoutQuick) {
            m_flyoutQuick = false;
            m_flyoutAutoHideTimer.stop();
            forceForeground(m_flyoutWindow);
            return;
        }
        closeFlyout();
        return;
    }
    showFlyout(page);
}

void ShellController::closeFlyout()
{
    m_flyoutAutoHideTimer.stop();
    m_flyoutQuick = false;
    if (!m_flyoutWindow || !m_flyoutWindow->isVisible() || m_flyoutClosing)
        return;
    if (m_settings->reducedMotion()) {
        m_flyoutWindow->hide();
        return;
    }
    m_flyoutClosing = true;
    emit flyoutClosingChanged();
}

void ShellController::finishFlyoutClose()
{
    if (!m_flyoutClosing)
        return;
    m_flyoutClosing = false;
    emit flyoutClosingChanged();
    if (m_flyoutWindow && m_flyoutWindow->isVisible())
        m_flyoutWindow->hide();
}

void ShellController::showContextMenu(const QString &kind, const QString &payload, int globalX, int globalY)
{
    if (!m_trayMenuWindow)
        return;
    if (m_trayMenuClosing) {
        m_trayMenuClosing = false;
        emit trayMenuClosingChanged();
    }
    if (m_notificationCenterWindow && m_notificationCenterWindow->isVisible())
        closeNotificationCenter();
    m_trayMenuKind = kind;
    m_trayMenuPayload = payload;
    emit trayMenuChanged();
    int items = 3;
    if (kind == QStringLiteral("app"))
        items = 4;
    else if (kind == QStringLiteral("pinned") || kind == QStringLiteral("window"))
        items = 2;
    else if (kind == QStringLiteral("start"))
        items = 1;
    const int w = 224;
    const int h = 16 + items * 44;
    const QRect g = primaryGeometry();
    if (kind == QStringLiteral("app")) {
        const int x = qBound(g.x() + 8, globalX - 12, g.x() + g.width() - w - 8);
        const int y = qBound(g.y() + 8, globalY - 12, g.y() + g.height() - h - 8);
        m_trayMenuWindow->setGeometry(x, y, w, h);
        m_trayMenuWindow->show();
        forceForeground(m_trayMenuWindow);
        return;
    }
    const int barH = (m_taskbarWindow && m_taskbarWindow->isVisible()) ? 40 : 0;
    int x = globalX - w / 2;
    x = qBound(g.x() + 8, x, g.x() + g.width() - w - 8);
    const int y = g.y() + g.height() - barH - h - 8;
    m_trayMenuWindow->setGeometry(x, y, w, h);
    m_trayMenuWindow->show();
    forceForeground(m_trayMenuWindow);
}

void ShellController::toggleConnectivity(int globalX, int globalY)
{
    if (m_trayMenuWindow && m_trayMenuWindow->isVisible() && !m_trayMenuClosing
        && m_trayMenuKind == QStringLiteral("connectivity")) {
        hideContextMenu();
        return;
    }
    if (m_flyoutWindow && m_flyoutWindow->isVisible()
        && (m_flyoutPage == QStringLiteral("wifi")
            || m_flyoutPage == QStringLiteral("bluetooth")
            || m_flyoutPage == QStringLiteral("hotspot"))) {
        closeFlyout();
        return;
    }
    closeFlyout();
    showContextMenu(QStringLiteral("connectivity"), QString(), globalX, globalY);
}

void ShellController::hideContextMenu()
{
    if (!m_trayMenuWindow || !m_trayMenuWindow->isVisible() || m_trayMenuClosing)
        return;
    if (m_settings->reducedMotion()) {
        m_trayMenuWindow->hide();
        return;
    }
    m_trayMenuClosing = true;
    emit trayMenuClosingChanged();
}

void ShellController::finishHideContextMenu()
{
    if (!m_trayMenuClosing)
        return;
    m_trayMenuClosing = false;
    emit trayMenuClosingChanged();
    if (m_trayMenuWindow && m_trayMenuWindow->isVisible())
        m_trayMenuWindow->hide();
}

void ShellController::closeTaskbarWindow(const QString &hwndStr)
{
    const HWND hwnd = winutil::stringToHwnd(hwndStr);
    if (!hwnd || !IsWindow(hwnd))
        return;
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
    m_tracker->refreshNow();
}

void ShellController::applyTaskbarMode()
{
    if (!m_taskbarWindow || m_shutdown)
        return;
    const bool metro = m_settings->taskbarMode() == QStringLiteral("metro");
    if (metro) {
        const QRect g = primaryGeometry();
        m_taskbarWindow->setGeometry(g.x(), g.y() + g.height() - 40, g.width(), 40);
        if (!m_taskbarSuppressed && !m_taskbarWindow->isVisible()) {
            m_taskbarWindow->show();
            m_taskbarWindow->raise();
        }
        if (const HWND barHwnd = reinterpret_cast<HWND>(m_taskbarWindow->winId())) {
            const LONG_PTR ex = GetWindowLongPtrW(barHwnd, GWL_EXSTYLE);
            if (!(ex & WS_EX_NOACTIVATE)) {
                SetWindowLongPtrW(barHwnd, GWL_EXSTYLE, ex | WS_EX_NOACTIVATE);
                SetWindowPos(barHwnd, nullptr, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE
                                 | SWP_FRAMECHANGED);
            }
        }
        if (!m_appBar)
            m_appBar = new AppBar(m_taskbarWindow, this);
        NativeTaskbar::hide();
        const qreal dpr = m_taskbarWindow->screen() ? m_taskbarWindow->screen()->devicePixelRatio() : 1.0;
        m_appBar->registerBottom(qRound(40 * dpr));
        if (!m_guardTimer.isActive()) {
            m_guardTimer.setInterval(1000);
            connect(&m_guardTimer, &QTimer::timeout, this, [this]() {
                if (m_settings->taskbarMode() == QStringLiteral("metro"))
                    NativeTaskbar::hide();
            });
            m_guardTimer.start();
        }
        if (!m_fullscreenTimer.isActive())
            m_fullscreenTimer.start();
        updateTaskbarVisibilityForFullscreen();
    } else {
        m_guardTimer.stop();
        m_fullscreenTimer.stop();
        m_taskbarSuppressed = false;
        if (m_appBar)
            m_appBar->unregister();
        if (m_taskbarWindow->isVisible())
            m_taskbarWindow->hide();
        NativeTaskbar::restore();
    }
}

void ShellController::updateTaskbarVisibilityForFullscreen()
{
    if (!m_taskbarWindow || m_shutdown)
        return;
    if (lockActive()) {
        if (m_taskbarWindow && m_taskbarWindow->isVisible())
            m_taskbarWindow->hide();
        return;
    }
    if (m_settings->taskbarMode() != QStringLiteral("metro"))
        return;
    const HWND barHwnd = reinterpret_cast<HWND>(m_taskbarWindow->winId());
    const HMONITOR monitor = barHwnd
        ? MonitorFromWindow(barHwnd, MONITOR_DEFAULTTONEAREST)
        : nullptr;
    bool fullscreen = isFullscreenOnMonitor(GetForegroundWindow(), monitor);
    if (m_startWindow && m_startWindow->isVisible())
        fullscreen = false;
    setTaskbarSuppressed(fullscreen);
}

void ShellController::setTaskbarSuppressed(bool suppressed)
{
    if (m_taskbarSuppressed == suppressed)
        return;
    m_taskbarSuppressed = suppressed;
    if (suppressed) {
        closeFlyout();
        hideContextMenu();
        if (m_taskbarWindow && m_taskbarWindow->isVisible())
            m_taskbarWindow->hide();
        return;
    }
    if (!m_taskbarWindow || m_shutdown || lockActive()
        || m_settings->taskbarMode() != QStringLiteral("metro"))
        return;
    m_taskbarWindow->show();
    if (const HWND hwnd = reinterpret_cast<HWND>(m_taskbarWindow->winId())) {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    if (m_appBar) {
        const qreal dpr = m_taskbarWindow->screen()
            ? m_taskbarWindow->screen()->devicePixelRatio()
            : 1.0;
        m_appBar->registerBottom(qRound(40 * dpr));
    }
}

// ---------------- Tray / lifecycle ----------------

QIcon ShellController::makeTrayIcon() const
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.fillRect(QRect(2, 2, 28, 28), QColor(accentColor()));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(onAccentColor()));
    p.drawRect(QRect(6, 6, 8, 8));
    p.drawRect(QRect(18, 6, 8, 8));
    p.drawRect(QRect(6, 18, 8, 8));
    p.drawRect(QRect(18, 18, 8, 8));
    p.end();
    return QIcon(pm);
}

QIcon ShellController::makeTenderWindowIcon() const
{
    // Native window icon matching FileGlyph "tender": accent rounded square
    // with the surface-coloured T mark. Used by Windows Alt+Tab, Task View,
    // native taskbar and Snap Assist surfaces (WM_SETICON / class icon).
    const QColor accent(accentColor());
    const QColor onAccent(onAccentColor());
    QIcon icon;
    const int sizes[] = {16, 20, 24, 32, 40, 48, 64, 128, 256};
    for (int size : sizes) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        const qreal s = size;
        p.setBrush(accent);
        p.drawRoundedRect(QRectF(2.8 / 24.0 * s, 2.8 / 24.0 * s,
                                18.4 / 24.0 * s, 18.4 / 24.0 * s),
                          6.0 / 24.0 * s, 6.0 / 24.0 * s);
        p.setBrush(onAccent);
        p.drawRoundedRect(QRectF(7.4 / 24.0 * s, 7.6 / 24.0 * s,
                                9.2 / 24.0 * s, 2.4 / 24.0 * s),
                          1.2 / 24.0 * s, 1.2 / 24.0 * s);
        p.drawRoundedRect(QRectF(10.8 / 24.0 * s, 7.6 / 24.0 * s,
                                2.4 / 24.0 * s, 8.8 / 24.0 * s),
                          1.2 / 24.0 * s, 1.2 / 24.0 * s);
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

QIcon ShellController::makeFeelWindowIcon() const
{
    // Distinct media-viewer mark: accent rounded square with a play triangle
    // punched in the on-accent ink (never reused from the file manager's T).
    const QColor accent(accentColor());
    const QColor onAccent(onAccentColor());
    QIcon icon;
    const int sizes[] = {16, 20, 24, 32, 40, 48, 64, 128, 256};
    for (int size : sizes) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        const qreal s = size;
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawRoundedRect(QRectF(2.8 / 24.0 * s, 2.8 / 24.0 * s,
                                18.4 / 24.0 * s, 18.4 / 24.0 * s),
                          6.0 / 24.0 * s, 6.0 / 24.0 * s);
        QPolygonF play;
        play << QPointF(9.4 / 24.0 * s, 7.2 / 24.0 * s)
             << QPointF(17.0 / 24.0 * s, 12.0 / 24.0 * s)
             << QPointF(9.4 / 24.0 * s, 16.8 / 24.0 * s);
        p.setBrush(onAccent);
        p.drawPolygon(play);
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

QIcon ShellController::makeTransferWindowIcon() const
{
    // Native window icon matching FileGlyph "transfer": accent rounded square
    // with two opposing arrows, so transfer surfaces never fall back to the
    // Tender.exe app mark.
    const QColor accent(accentColor());
    const QColor onAccent(onAccentColor());
    QIcon icon;
    const int sizes[] = {16, 20, 24, 32, 40, 48, 64, 128, 256};
    for (int size : sizes) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        const qreal s = size;
        p.setBrush(accent);
        p.drawRoundedRect(QRectF(2.8 / 24.0 * s, 2.8 / 24.0 * s,
                                18.4 / 24.0 * s, 18.4 / 24.0 * s),
                          6.0 / 24.0 * s, 6.0 / 24.0 * s);
        p.setPen(QPen(onAccent, 2.0 / 24.0 * s, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(6.4 / 24.0 * s, 9.4 / 24.0 * s),
                   QPointF(16.4 / 24.0 * s, 9.4 / 24.0 * s));
        p.setPen(Qt::NoPen);
        p.setBrush(onAccent);
        QPolygonF rightArrow;
        rightArrow << QPointF(18.2 / 24.0 * s, 9.4 / 24.0 * s)
                   << QPointF(14.6 / 24.0 * s, 6.9 / 24.0 * s)
                   << QPointF(14.6 / 24.0 * s, 11.9 / 24.0 * s);
        p.drawPolygon(rightArrow);
        p.setPen(QPen(onAccent, 2.0 / 24.0 * s, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(17.6 / 24.0 * s, 14.6 / 24.0 * s),
                   QPointF(7.6 / 24.0 * s, 14.6 / 24.0 * s));
        p.setPen(Qt::NoPen);
        QPolygonF leftArrow;
        leftArrow << QPointF(5.8 / 24.0 * s, 14.6 / 24.0 * s)
                  << QPointF(9.4 / 24.0 * s, 12.1 / 24.0 * s)
                  << QPointF(9.4 / 24.0 * s, 17.1 / 24.0 * s);
        p.drawPolygon(leftArrow);
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

void ShellController::applyTenderWindowIcons()
{
    const QIcon icon = makeTenderWindowIcon();
    QGuiApplication::setWindowIcon(icon);
    const QList<QWindow *> windows = QGuiApplication::topLevelWindows();
    for (QWindow *window : windows) {
        if (window && window != m_transferWindow && window != m_feelWindow)
            window->setIcon(icon);
    }
    if (m_transferWindow)
        m_transferWindow->setIcon(makeTransferWindowIcon());
    if (m_feelWindow)
        m_feelWindow->setIcon(makeFeelWindowIcon());
}

void ShellController::updateTrayIcon()
{
    if (m_tray)
        m_tray->setIcon(makeTrayIcon());
}

void ShellController::createTray()
{
    if (m_tray)
        return;
    auto *menu = new QMenu();
    menu->addAction(QStringLiteral("设置"), this, [this]() { openPage(QStringLiteral("settings")); });
    menu->addAction(QStringLiteral("锁定屏幕"), this, [this]() { lockNow(); });
    menu->addAction(QStringLiteral("进入待机"), this, [this]() { enterStandby(); });
    menu->addSeparator();
    menu->addAction(QStringLiteral("退出"), this, [this]() {
        if (m_lock && m_lock->configured())
            requestLockTrayAction(QStringLiteral("exit"));
        else
            emit quitRequested();
    });

    m_tray = new QSystemTrayIcon(this);
    m_tray->setToolTip(QStringLiteral("Tender"));
    m_tray->setContextMenu(menu);
    m_tray->setIcon(makeTrayIcon());
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger)
            toggleStart();
    });
    m_tray->show();
}

void ShellController::start(bool enableHookAndTray)
{
    m_tracker->startWatching();
    if (m_shellChange)
        m_shellChange->start();
    applyTaskbarMode();
    updateClickAwayHook();
    if (enableHookAndTray) {
        m_hook->install();
        createTray();
    }
    if (m_lock)
        m_lock->start();
    if (m_cursor)
        m_cursor->start(!m_noCursorLayer, m_forceCursorApplyTest);
    if (m_notifyService) {
        if (m_settings->notifyTakeover())
            m_notifyService->setEnabled(true);
        else
            NotificationService::restoreNativeBanners(m_settings);
    }
    if (m_batteryAlert)
        m_batteryAlert->start();
    if (m_wallpaper)
        m_wallpaper->startFromSettings();
    if (m_usage)
        m_usage->start();
    if (m_desktop && m_desktopHost && m_settings) {
        if (m_settings->desktopIconsEnabled() && !m_noDesktopLayer) {
            enableDesktopLayer(true);
        } else {
            // Crash recovery: never leave the native desktop icon layer hidden.
            if (DesktopShellHost::isDefViewHidden())
                DesktopShellHost::restoreDefView();
            if (!m_settings->desktopIconsEnabled())
                m_settings->setDesktopIconsStatus(QStringLiteral("disabled"));
        }
    }
    if (!m_noFolderRedirect && m_settings) {
        if (m_settings->folderHandler()) {
            reapplyFolderAssociation();
            if (m_settings->selfHeal())
                m_assocTimer.start();
        } else {
            m_settings->setAssocStatus(QStringLiteral("disabled"));
        }
        if (m_settings->feelTakeover()) {
            reapplyFeelTakeover();
            if (m_settings->selfHeal())
                m_assocTimer.start();
        } else {
            m_settings->setFeelTakeoverStatus(QStringLiteral("disabled"));
        }
        updateShellWatcher();
    }
    updateDialogWatcher();
    ensureDialogShieldWindow();
    disableWindowsScreensaver();
    // Keep the idle ticker running even when standby is off: the idle lock
    // has its own threshold and can be enabled independently.
    m_standbyIdleTimer.start();
}

ShellController *ShellController::s_clickAwayTarget = nullptr;

void ShellController::disableWindowsScreensaver()
{
    if (m_savedScreenSaverActive)
        return;
    BOOL active = FALSE;
    if (SystemParametersInfoW(SPI_GETSCREENSAVEACTIVE, 0, &active, 0)) {
        m_prevScreenSaverActive = active;
        m_savedScreenSaverActive = true;
        if (active
            && !SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, FALSE, nullptr,
                                      SPIF_UPDATEINIFILE | SPIF_SENDCHANGE)) {
            QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Control Panel\\Desktop"),
                          QSettings::NativeFormat);
            reg.setValue(QStringLiteral("ScreenSaveActive"), QStringLiteral("0"));
        }
    }
}

void ShellController::restoreWindowsScreensaver()
{
    if (!m_savedScreenSaverActive)
        return;
    m_savedScreenSaverActive = false;
    if (m_prevScreenSaverActive
        && !SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, TRUE, nullptr,
                                  SPIF_UPDATEINIFILE | SPIF_SENDCHANGE)) {
        QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Control Panel\\Desktop"),
                      QSettings::NativeFormat);
        reg.setValue(QStringLiteral("ScreenSaveActive"), QStringLiteral("1"));
    }
}

namespace {
bool inputDesktopIsDefault()
{
    HDESK desk = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!desk)
        return false;
    wchar_t name[64]{};
    DWORD needed = 0;
    const BOOL ok = GetUserObjectInformationW(desk, UOI_NAME, name, sizeof(name), &needed);
    CloseDesktop(desk);
    if (!ok)
        return false;
    return QString::fromWCharArray(name).compare(QStringLiteral("Default"), Qt::CaseInsensitive) == 0;
}
} // namespace

bool ShellController::idleLockSkip()
{
    if (m_lock && m_lock->overlayVisible())
        return true;
    if (m_capture && m_capture->hasActiveOverlay())
        return true;
    if (m_away && (m_away->enabled() || m_away->listening()))
        return true;
    if (!inputDesktopIsDefault())
        return true;
    const HWND fg = GetForegroundWindow();
    if (fg) {
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        if (pid != GetCurrentProcessId()) {
            const QString cls = winutil::windowClass(fg);
            if (cls != QStringLiteral("Progman") && cls != QStringLiteral("WorkerW")
                && cls != QStringLiteral("Shell_TrayWnd")) {
                const HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
                if (isFullscreenOnMonitor(fg, mon))
                    return true;
            }
        }
    }
    return false;
}

void ShellController::updateUsagePause()
{
    if (m_usage)
        m_usage->setIdlePaused(m_standbyVisible || (m_lock && m_lock->idleLockVisible()));
}

void ShellController::enterIdleLock()
{
    if (m_shutdown || !m_lock)
        return;
    if (m_lock->idleLockVisible() || m_lock->overlayVisible())
        return;
    if (!m_lock->configured())
        return;
    if (m_standbyVisible)
        exitStandby();
    m_idleLockEnterMs = static_cast<qint64>(GetTickCount64());
    if (!m_lock->showIdleLock())
        return;
    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    updateUsagePause();
}

void ShellController::lockNow()
{
    if (!m_lock || !m_lock->configured() || m_lock->overlayVisible() || m_lock->idleLockVisible())
        return;
    exitStandby();
    enterIdleLock();
}

void ShellController::enterStandby()
{
    if (m_shutdown || m_standbyVisible || lockActive())
        return;
    if (!m_standbyWindow)
        return;
    LASTINPUTINFO lii{};
    lii.cbSize = sizeof(lii);
    if (GetLastInputInfo(&lii))
        m_standbyInputTick = lii.dwTime;
    GetCursorPos(&m_standbyCursorPos);
    m_standbyEnterMs = static_cast<qint64>(GetTickCount64());
    m_standbyVisible = true;
    if (QScreen *screen = QGuiApplication::primaryScreen())
        m_standbyWindow->setGeometry(screen->geometry());
    // Keep the display and system awake while the black standby curtain is up:
    // waking is then pure overlay-hide (instant) instead of monitor/SoC resume.
    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    // Standby must not count as foreground usage time for 凤辣子.
    updateUsagePause();
    m_standbyWindow->show();
    if (HWND hwnd = reinterpret_cast<HWND>(m_standbyWindow->winId())) {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    m_standbyWakeTimer.start();
}

void ShellController::exitStandby()
{
    if (!m_standbyVisible)
        return;
    m_standbyVisible = false;
    m_standbyWakeTimer.stop();
    if (m_standbyWindow)
        m_standbyWindow->hide();
    SetThreadExecutionState(ES_CONTINUOUS);
    updateUsagePause();
}

void ShellController::onStandbyIdleTick()
{
    if (m_shutdown)
        return;
    LASTINPUTINFO lii{};
    lii.cbSize = sizeof(lii);
    if (!GetLastInputInfo(&lii))
        return;
    const qint64 idleMs = static_cast<qint64>(static_cast<DWORD>(GetTickCount() - lii.dwTime));
    IdleLockInputs inputs;
    inputs.idleMs = idleMs;
    inputs.standbyTimeoutMs =
        static_cast<qint64>(m_settings ? m_settings->standbyTimeoutSec() : 180) * 1000;
    inputs.standbyEnabled = m_settings && m_settings->standbyEnabled();
    inputs.idleLockTimeoutMs =
        static_cast<qint64>(m_lock ? m_lock->idleLockTimeoutSec() : 600) * 1000;
    inputs.idleLockEnabled = m_lock && m_lock->idleLockEnabled();
    inputs.configured = m_lock && m_lock->configured();
    inputs.standbyActive = m_standbyVisible;
    inputs.idleLockActive = m_lock && m_lock->idleLockVisible();
    inputs.skip = idleLockSkip();
    switch (decideIdleAction(inputs)) {
    case IdleLockAction::EnterIdleLock:
        enterIdleLock();
        break;
    case IdleLockAction::EnterStandby:
        enterStandby();
        break;
    case IdleLockAction::None:
        break;
    }
}

void ShellController::onStandbyWakeTick()
{
    if (!m_standbyVisible)
        return;
    LASTINPUTINFO lii{};
    lii.cbSize = sizeof(lii);
    const bool haveLii = GetLastInputInfo(&lii) != FALSE;
    if (haveLii && m_lock && m_lock->idleLockEnabled() && m_lock->configured()) {
        // While the black standby curtain is up, reaching the idle-lock
        // threshold upgrades to the lock screen instead of waking to Active.
        IdleLockInputs inputs;
        inputs.idleMs = static_cast<qint64>(static_cast<DWORD>(GetTickCount() - lii.dwTime));
        inputs.idleLockTimeoutMs = static_cast<qint64>(m_lock->idleLockTimeoutSec()) * 1000;
        inputs.idleLockEnabled = true;
        inputs.configured = true;
        inputs.standbyActive = true;
        inputs.idleLockActive = m_lock->idleLockVisible();
        if (decideIdleAction(inputs) == IdleLockAction::EnterIdleLock) {
            enterIdleLock();
            return;
        }
    }
    // Swallowed hotkey releases (Win/Shift/L) still bump the system input
    // tick; ignore them briefly so entering standby does not immediately exit.
    if (static_cast<qint64>(GetTickCount64()) - m_standbyEnterMs < 400)
        return;
    lii = LASTINPUTINFO{};
    lii.cbSize = sizeof(lii);
    if (GetLastInputInfo(&lii) && lii.dwTime != m_standbyInputTick) {
        exitStandby();
        return;
    }
    POINT pt{};
    if (GetCursorPos(&pt)) {
        const int dx = pt.x - m_standbyCursorPos.x;
        const int dy = pt.y - m_standbyCursorPos.y;
        if (dx * dx + dy * dy >= 16)
            exitStandby();
    }
}

void ShellController::updateClickAwayHook()
{
    const bool needed = (m_flyoutWindow && m_flyoutWindow->isVisible())
        || (m_trayMenuWindow && m_trayMenuWindow->isVisible())
        || (m_notificationCenterWindow && m_notificationCenterWindow->isVisible());
    if (needed)
        installClickAwayHook();
    else
        uninstallClickAwayHook();
}

void ShellController::installClickAwayHook()
{
    if (m_clickAwayHook)
        return;
    s_clickAwayTarget = this;
    m_clickAwayHook = SetWindowsHookExW(WH_MOUSE_LL, &ShellController::mouseHookProc,
                                        GetModuleHandleW(nullptr), 0);
    if (!m_clickAwayHook)
        s_clickAwayTarget = nullptr;
}

void ShellController::uninstallClickAwayHook()
{
    if (m_clickAwayHook) {
        UnhookWindowsHookEx(static_cast<HHOOK>(m_clickAwayHook));
        m_clickAwayHook = nullptr;
    }
    if (s_clickAwayTarget == this)
        s_clickAwayTarget = nullptr;
}

LRESULT CALLBACK ShellController::mouseHookProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    ShellController *self = s_clickAwayTarget;
    if (nCode < 0 || !self)
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    if (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN || wParam == WM_MBUTTONDOWN
        || wParam == WM_XBUTTONDOWN) {
        const auto *mouse = reinterpret_cast<const MSLLHOOKSTRUCT *>(lParam);
        const int x = mouse->pt.x;
        const int y = mouse->pt.y;
        const bool flyoutOpen = self->m_flyoutWindow && self->m_flyoutWindow->isVisible();
        const bool menuOpen = self->m_trayMenuWindow && self->m_trayMenuWindow->isVisible();
        const bool notifyOpen = self->m_notificationCenterWindow
            && self->m_notificationCenterWindow->isVisible();
        if (flyoutOpen || menuOpen || notifyOpen) {
            QMetaObject::invokeMethod(
                self, [self, x, y]() { self->handleGlobalMouseDown(x, y); },
                Qt::QueuedConnection);
        }
    }
    return CallNextHookEx(static_cast<HHOOK>(self->m_clickAwayHook), nCode, wParam, lParam);
}

void ShellController::handleGlobalMouseDown(int x, int y)
{
    if (m_shutdown)
        return;
    const bool flyoutVisible = m_flyoutWindow && m_flyoutWindow->isVisible();
    const bool menuVisible = m_trayMenuWindow && m_trayMenuWindow->isVisible();
    const bool notifyVisible = m_notificationCenterWindow && m_notificationCenterWindow->isVisible();
    if (!flyoutVisible && !menuVisible && !notifyVisible)
        return;

    const auto physicalRect = [](QQuickWindow *window) -> QRect {
        if (!window || !window->isVisible())
            return {};
        RECT rect{};
        const HWND hwnd = reinterpret_cast<HWND>(window->winId());
        if (!hwnd || !GetWindowRect(hwnd, &rect))
            return {};
        return QRect(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
    };

    const QPoint pos(x, y);
    const QRect taskbarRect = physicalRect(m_taskbarWindow);
    if (taskbarRect.contains(pos))
        return; // Taskbar QML handles blank clicks and tray toggles itself.

    if (flyoutVisible && !physicalRect(m_flyoutWindow).contains(pos))
        closeFlyout();
    if (menuVisible && !physicalRect(m_trayMenuWindow).contains(pos))
        hideContextMenu();
    if (notifyVisible && !physicalRect(m_notificationCenterWindow).contains(pos))
        closeNotificationCenter();
}

bool ShellController::lockActive() const
{
    return m_lock && (m_lock->overlayVisible() || m_lock->idleLockVisible());
}

void ShellController::updateLockWindowState()
{
    if (!m_lock)
        return;
    const bool locked = lockActive();
    if (m_hook)
        m_hook->setLocked(locked);
    if (locked) {
        if (m_magnifier)
            m_magnifier->cancel();
        if (m_capture) {
            CaptureLog::write(QStringLiteral("锁屏状态=locked idleLock=%1 appLock=%2 captureState=%3 recorderRunning=%4")
                                  .arg(m_lock->idleLockVisible() ? 1 : 0)
                                  .arg(m_lock->overlayVisible() ? 1 : 0)
                                  .arg(m_capture->state())
                                  .arg(m_capture->recorderRunning() ? 1 : 0));
            m_capture->handleLockState(true);
        }
        hideCaptureWindowsForLock();
        if (m_startWindow && m_startWindow->isVisible())
            m_startWindow->hide();
        if (m_pageWindow && m_pageWindow->isVisible()) {
            m_pageWindow->hide();
            m_pageBackPending = false;
            m_pageBackShowStart = false;
            if (m_taskManager)
                m_taskManager->setActive(false);
            resetPageCover();
            m_page.clear();
            m_pageBackStack.clear();
            emit pageChanged();
        }
        if (m_charmsWindow && m_charmsWindow->isVisible())
            hideCharms(false);
        if (m_switcherWindow && m_switcherWindow->isVisible())
            hideSwitcher();
        if (m_flyoutWindow && m_flyoutWindow->isVisible())
            closeFlyout();
        if (m_trayMenuWindow && m_trayMenuWindow->isVisible())
            hideContextMenu();
        if (m_runWindow && m_runWindow->isVisible())
            hideRunWindow(false);
        if (m_unlockWindow && m_unlockWindow->isVisible())
            m_unlockWindow->hide();
        abortExternalDialogTakeover();
        if (m_pickerWindow && m_pickerWindow->isVisible()) {
            if (m_picker)
                m_picker->cancel();
            m_pickerWindow->hide();
        }
        if (m_transferWindow && m_transferWindow->isVisible())
            m_transferWindow->hide();
        if (m_feelWindow && m_feelWindow->isVisible())
            m_feelWindow->hide();
        for (const FileWindowEntry &e : m_fileWindows) {
            if (!e.window || !e.window->isVisible())
                continue;
            if (e.window->property("closingRequested").toBool())
                e.window->setProperty("closingRequested", false);
            e.window->hide();
            if (m_tracker)
                m_tracker->unregisterOwnWindow(reinterpret_cast<HWND>(e.window->winId()));
        }
        if (!m_fileWindows.isEmpty())
            setActiveFileService(nullptr);
        if (m_notifyWindow && m_notifyWindow->isVisible())
            m_notifyWindow->hide();
        if (m_notificationCenterWindow && m_notificationCenterWindow->isVisible()) {
            m_notificationCenterWindow->hide();
            if (m_notificationCenterClosing) {
                m_notificationCenterClosing = false;
                emit notificationCenterClosingChanged();
            }
        }
        if (m_standbyWindow && m_standbyWindow->isVisible())
            m_standbyWindow->hide();
        if (m_taskbarWindow && m_taskbarWindow->isVisible())
            m_taskbarWindow->hide();
        return;
    }
    // Restore taskbar according to mode / fullscreen state when the lock is released.
    if (m_capture) {
        CaptureLog::write(QStringLiteral("锁屏状态=unlocked captureState=%1 recorderRunning=%2")
                              .arg(m_capture->state())
                              .arg(m_capture->recorderRunning() ? 1 : 0));
        m_capture->handleLockState(false);
    }
    showCaptureWindowsAfterLock();
    applyTaskbarMode();
}

void ShellController::shutdown()
{
    if (m_shutdown)
        return;
    m_shutdown = true;
    m_standbyIdleTimer.stop();
    m_standbyWakeTimer.stop();
    exitStandby();
    if (m_magnifier)
        m_magnifier->shutdown();
    if (m_cursor)
        m_cursor->shutdown();
    restoreWindowsScreensaver();
    if (m_nearby)
        m_nearby->shutdown();
    if (m_away)
        m_away->shutdown();
    if (m_capture)
        m_capture->shutdown();
    uninstallClickAwayHook();
    m_guardTimer.stop();
    m_assocTimer.stop();
    if (m_shellWatcher)
        m_shellWatcher->stop();
    if (m_shellChange)
        m_shellChange->stop();
    m_externalFocusTimer.stop();
    m_externalCloseTimer.stop();
    if (m_pickerIpc) {
        if (m_picker && m_picker->active()
            && m_pickerRequester == QStringLiteral("api"))
            m_pickerIpc->finish(QStringLiteral("error"), {},
                                QStringLiteral("Tender is shutting down"));
        m_pickerIpc->close();
    }
    m_externalDialogHwnd = 0;
    m_externalDialogPid = 0;
    if (m_dialogWatcher)
        m_dialogWatcher->stop();
    if (m_dialogShieldHwnd)
        ShowWindow(reinterpret_cast<HWND>(m_dialogShieldHwnd), SW_HIDE);
    restoreFolderAssociationForExit();
    restoreFeelTakeoverForExit();
    if (m_batteryAlert)
        m_batteryAlert->shutdown();
    if (m_notifyService)
        m_notifyService->shutdown();
    if (m_routines)
        m_routines->stop();
    if (m_usage)
        m_usage->shutdown();
    if (m_lock)
        m_lock->stop();
    if (m_wallpaper)
        m_wallpaper->shutdown();
    if (m_desktopHost)
        m_desktopHost->deactivate();
    if (m_desktop)
        m_desktop->stop();
    TrayProbe::shutdownOverflowWorker();
    if (m_desktopWindow && m_desktopWindow->isVisible())
        m_desktopWindow->hide();
    if (m_taskManager)
        m_taskManager->setActive(false);
    if (m_notifyWindow && m_notifyWindow->isVisible())
        m_notifyWindow->hide();
    if (m_runWindow && m_runWindow->isVisible())
        m_runWindow->hide();
    if (m_snapAssistWindow && m_snapAssistWindow->isVisible())
        hideSnapAssist(false);
    m_snapAssistTimer.stop();
    m_snapAssistFocusTimer.stop();
    unregisterSnapAssistThumbnails();
    if (m_unlockWindow && m_unlockWindow->isVisible())
        m_unlockWindow->hide();
    if (m_feelWindow) {
        const HWND fh = reinterpret_cast<HWND>(m_feelWindow->winId());
        if (m_tracker && fh)
            m_tracker->unregisterOwnWindow(fh);
        m_feelWindow->hide();
        delete m_feelWindow;
        m_feelWindow = nullptr;
        m_feelWindowHwnd = 0;
    }
    while (!m_fileWindows.isEmpty()) {
        const FileWindowEntry e = m_fileWindows.takeLast();
        if (e.window) {
            if (e.window->isVisible()) {
                QRect g = e.window->geometry();
                if (e.window->property("maximized").toBool()) {
                    const QRect normal = e.window->property("normalGeometry").toRect();
                    if (normal.isValid() && normal.width() >= 760 && normal.height() >= 480)
                        g = normal;
                }
                m_settings->setFileManagerWindowGeometry(
                    QStringLiteral("%1,%2,%3,%4")
                        .arg(g.x()).arg(g.y()).arg(g.width()).arg(g.height()));
            }
            const HWND hwnd = reinterpret_cast<HWND>(e.window->winId());
            m_fileWindowHwnds.remove(reinterpret_cast<quintptr>(hwnd));
            if (m_tracker)
                m_tracker->unregisterOwnWindow(hwnd);
            e.window->hide();
            delete e.window;
        }
        delete e.context;
        delete e.service;
    }
    setActiveFileService(nullptr);
    if (m_nativeFilter) {
        if (QCoreApplication::instance())
            QCoreApplication::instance()->removeNativeEventFilter(m_nativeFilter);
        delete m_nativeFilter;
        m_nativeFilter = nullptr;
    }
    unregisterThumbnails();
    if (m_appBar)
        m_appBar->unregister();
    NativeTaskbar::restore();
    if (m_hook)
        m_hook->uninstall();
    if (m_tray) {
        m_tray->hide();
        m_tray->deleteLater();
        m_tray = nullptr;
    }
    for (QQuickWindow *w : {m_startWindow, m_charmsWindow, m_switcherWindow, m_pageWindow, m_taskbarWindow, m_flyoutWindow, m_trayMenuWindow, m_notifyWindow, m_notificationCenterWindow, m_runWindow, m_unlockWindow, m_desktopWindow, m_dragOverlayWindow, m_snapPreviewWindow}) {
        if (w && w->isVisible())
            w->hide();
    }
}

void ShellController::handleSecondInstance(const QString &command)
{
    if (lockActive()) {
        if (m_lock)
            m_lock->reassertOverlayFocus();
        return;
    }
    if (command.startsWith(QStringLiteral("open-folder:"))) {
        const QString path = command.mid(12).trimmed();
        openFileWindow(path);
        return;
    }
    if (command.startsWith(QStringLiteral("feel-open:"))) {
        const QString path = command.mid(10).trimmed();
        openFeel(path);
        return;
    }
    if (command.startsWith(QStringLiteral("unlock:"))) {
        const int nl = command.indexOf(QLatin1Char('\n'));
        const QString hint = nl >= 0 ? command.mid(7, nl - 7).trimmed() : QString();
        const QString path = nl >= 0 ? command.mid(nl + 1).trimmed() : QString();
        openUnlockForPath(path, hint);
        return;
    }
    if (command.contains(QStringLiteral("settings")))
        openPage(QStringLiteral("settings"));
    else
        showStart();
}

void ShellController::requestQuit()
{
    emit quitRequested();
}

void ShellController::quitNow()
{
    emit quitRequested();
}

void ShellController::clearLockTrayAction()
{
    if (m_lockTrayAction.isEmpty())
        return;
    m_lockTrayAction.clear();
    emit lockTrayActionChanged();
}

void ShellController::requestLockTrayAction(const QString &action)
{
    if (!m_lock)
        return;
    if (action == QStringLiteral("exit") && !m_lock->configured()) {
        emit quitRequested();
        return;
    }
    m_lockTrayAction = action;
    openPage(QStringLiteral("lock"));
    emit lockTrayActionChanged();
}
