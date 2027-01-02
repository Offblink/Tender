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
#include "core/UpdateService.h"
#include "core/FeelService.h"
#include "core/ClipboardService.h"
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
#include <QElapsedTimer>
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
#include "shell/ShellControllerSupport.h"

using namespace tendershell;

namespace {
void shutdownTraceLog(const QByteArray &path, const QString &line)
{
    if (path.isEmpty())
        return;
    QFile f(QString::fromLocal8Bit(path));
    if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        f.write((QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"))
                 + QLatin1Char(' ') + line + QLatin1Char('\n'))
                    .toUtf8());
}
} // namespace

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
    connect(m_settings, &Settings::standbyEnabledChanged, this, &ShellController::settingsChanged);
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
            if (m_standbyVisible)
                exitStandby();
            else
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
    m_clipboard = new ClipboardService(m_settings, icons, this);
    connect(m_settings, &Settings::hotkeyClipboardChanged, this, [this]() {
        if (m_clipboard)
            m_clipboard->setEnabled(hotkeyClipboardEnabled());
        emit settingsChanged();
    });
    m_nearby = new NearbyTransferService(m_settings, this);
    m_nearby->setLockChecker([this]() { return lockActive(); });
    m_away = new AwayService(m_settings, this);
    m_away->setLockChecker([this]() { return lockActive(); });
    connect(m_away, &AwayService::peerMessageReceived, this,
            &ShellController::onAwayPeerMessage);
    m_update = new UpdateService(m_settings, this);
    connect(m_update, &UpdateService::restartRequested, this, &ShellController::requestQuit);
    m_feel = new FeelService(m_settings, this);
    connect(m_feel, &FeelService::pickerRequested, this,
            [this](const QString &mode, const QString &filter, const QString &startDir,
                   const QString &requester) {
                openPicker(mode, filter, startDir, requester);
            });
    m_nearby->setHotspotBusyChecker([this]() {
        return m_away && (m_away->enabled() || m_away->hotspotActive());
    });
    m_away->setNearbyHotspotBusyChecker(
        [this]() { return m_nearby && m_nearby->hotspotInUse(); });
    connect(m_nearby, &NearbyTransferService::peersChanged, m_away, [this]() {
        if (m_away)
            m_away->refresh();
    });
    // 「附近」聊天框的文件按钮：会话文件消息 -> 附近传输服务发送。
    connect(m_away, &AwayService::fileSendRequested, this,
            [this](const QString &, const QString &, const QString &peerDeviceId,
                   const QString &peerName, const QStringList &files) {
                if (!m_nearby || !m_away)
                    return;
                if (!m_nearby->enabled()) {
                    m_away->failFileSend(peerDeviceId, QStringLiteral("请先开启附近传输"));
                    return;
                }
                if (m_nearby->busy()) {
                    m_away->failFileSend(peerDeviceId,
                                         QStringLiteral("附近正在传输其他文件，请稍后重试"));
                    return;
                }
                m_nearby->clearSendFiles();
                m_nearby->setSendTarget(peerDeviceId, peerName);
                for (const QString &path : files)
                    m_nearby->addSendFile(path);
                m_nearby->startSendQueue();
                if (!m_nearby->busy()) {
                    const QString err = m_nearby->error();
                    m_away->failFileSend(peerDeviceId,
                                         err.isEmpty() ? QStringLiteral("无法启动附近传输") : err);
                }
            });
    // 附近传输完成 -> 回填会话里的文件卡片；接收完成 -> 记为对方发来的文件消息。
    connect(m_nearby, &NearbyTransferService::transferFinished, this,
            [this](bool senderSide, const QString &peerId, const QString &peerName,
                   const QVariantList &results, const QString &errorText) {
                if (!m_away)
                    return;
                if (senderSide)
                    m_away->finishFileSend(peerId, results, errorText);
                else
                    m_away->recordIncomingFiles(peerId, peerName, results);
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
    connect(m_picker, &FilePickerService::transferRequested, this,
            [this](const QString &kind, const QStringList &sources, const QString &destDir,
                   bool permanent, const QStringList &selectNames, bool clearClipboardAfter) {
                if (!m_transfer)
                    return;
                const int id = m_transfer->enqueueFromFileManager(
                    kind, sources, destDir, permanent, selectNames, clearClipboardAfter);
                if (id > 0)
                    m_pickerTransferTasks.insert(id);
            });
    connect(m_picker, &FilePickerService::renameRequested, this,
            [this](const QString &path, const QString &newName) {
                if (!m_transfer)
                    return;
                const int id = m_transfer->enqueueRename(path, newName);
                if (id > 0)
                    m_pickerTransferTasks.insert(id);
            });
    connect(m_picker, &FilePickerService::newFolderRequested, this,
            [this](const QString &dir, const QString &name) {
                if (!m_transfer)
                    return;
                const int id = m_transfer->enqueueNewFolder(dir, name);
                if (id > 0)
                    m_pickerTransferTasks.insert(id);
            });
    connect(m_picker, &FilePickerService::explorerLaunched, this,
            [this](const QString &dir) {
                if (m_shellWatcher)
                    m_shellWatcher->suppressPath(dir, 8000);
            });
    connect(m_transfer, &FileTransferService::unlockRequested, this,
            [this](const QString &path, const QString &hint, const QString &dest) {
                openUnlockForPath(path, hint, dest);
            });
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
                QPointer<FilePickerService> picker = m_lastCompletedPicker;
                m_lastCompletedPicker.clear();
                if (svc)
                    svc->finishTransfer(selectNames, clearCut, wasDelete);
                else if (picker)
                    picker->finishTransfer(selectNames, clearCut, wasDelete);
            });
    connect(m_transfer, &FileTransferService::taskCompleted, this,
            [this](int taskId, bool ok, const QString &kind, const QStringList &sources,
                   const QString &destDir, const QString &newName, bool permanent,
                   const QStringList &producedNames, const QStringList &producedPaths,
                   bool undoOrigin) {
                const bool pickerOrigin = m_pickerTransferTasks.remove(taskId);
                FileManagerService *origin = m_taskFileOrigin.take(taskId).data();
                m_lastCompletedFileService = origin;
                if (pickerOrigin)
                    m_lastCompletedPicker = m_picker;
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
    connect(m_hook, &HotkeyHook::clipboardTapped, this, [this]() { toggleClipboardPanel(); });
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
    shutdownTraceLog(qgetenv("TENDER_SHUTDOWN_TRACE").trimmed(),
                     QStringLiteral("~ShellController"));
    shutdown();
}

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
    return QCoreApplication::applicationVersion();
}

QString ShellController::qtVersion() const
{
    return QString::fromLatin1(qVersion());
}

int ShellController::doubleClickInterval() const
{
    return QGuiApplication::styleHints()->mouseDoubleClickInterval();
}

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
    for (QQuickWindow *popup : {m_flyoutWindow, m_trayMenuWindow, m_notificationCenterWindow,
                                m_charmsWindow}) {
        if (popup) {
            connect(popup, &QQuickWindow::visibleChanged, this,
                    [this]() { updateClickAwayHook(); });
        }
    }
    m_runWindow = findWindow(QStringLiteral("runWindow"));
    m_clipboardWindow = findWindow(QStringLiteral("clipboardWindow"));
    if (m_clipboardWindow) {
        connect(m_clipboardWindow, &QQuickWindow::activeChanged, this, [this]() {
            if (!m_clipboardWindow || !m_clipboardWindow->isVisible())
                return;
            if (m_clipboardWindow->isActive()) {
                m_clipboardHadFocus = true;
                return;
            }
            if (m_clipboardHadFocus && !m_clipboardPasting) {
                m_clipboardHadFocus = false;
                if (reducedMotion())
                    hideClipboardPanelInternal(true);
                else
                    QMetaObject::invokeMethod(m_clipboardWindow, "fadeOut");
            }
        });
    }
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
    m_avatarCropWindow = findWindow(QStringLiteral("avatarCropWindow"));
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
    if (m_clipboard)
        m_clipboard->setEnabled(hotkeyClipboardEnabled());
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
    applyWindowsAutoLockSetting(false);
    // Keep the idle ticker running even when standby is off: the idle lock
    // has its own threshold and can be enabled independently.
    m_standbyIdleTimer.start();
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
        if (m_clipboardWindow && m_clipboardWindow->isVisible())
            hideClipboardPanelInternal(false);
        if (m_unlockWindow && m_unlockWindow->isVisible())
            m_unlockWindow->hide();
        if (m_avatarCropWindow && m_avatarCropWindow->isVisible()) {
            m_avatarCropPath.clear();
            m_avatarCropWindow->hide();
        }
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
        if (m_standbyVisible && m_lock->idleLockVisible()) {
            // Standby covering the lock screen: keep the black curtain on top;
            // the lock window must stay armed underneath for the next wake.
            if (m_standbyWindow && m_standbyWindow->isVisible()) {
                if (HWND hwnd = reinterpret_cast<HWND>(m_standbyWindow->winId()))
                    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            }
        } else if (m_standbyWindow && m_standbyWindow->isVisible()) {
            m_standbyWindow->hide();
        }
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
    const QByteArray tracePath = qgetenv("TENDER_SHUTDOWN_TRACE").trimmed();
    QElapsedTimer traceTimer;
    if (!tracePath.isEmpty()) {
        traceTimer.start();
        shutdownTraceLog(tracePath, QStringLiteral("begin"));
    }
    auto step = [&](const char *name) {
        if (tracePath.isEmpty())
            return;
        shutdownTraceLog(tracePath, QStringLiteral("%1 +%2ms").arg(QLatin1String(name))
                                         .arg(traceTimer.elapsed()));
    };
    m_standbyIdleTimer.stop();
    m_standbyWakeTimer.stop();
    exitStandby();
    step("standby");
    if (m_magnifier)
        m_magnifier->shutdown();
    step("magnifier");
    if (m_cursor)
        m_cursor->shutdown();
    step("cursor");
    if (m_clipboard)
        m_clipboard->stop();
    step("clipboard");
    restoreWindowsScreensaver();
    step("screensaver");
    if (m_nearby)
        m_nearby->shutdown();
    step("nearby");
    if (m_away)
        m_away->shutdown();
    step("away");
    if (m_capture)
        m_capture->shutdown();
    step("capture");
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
    step("hooksTimers");
    restoreFolderAssociationForExit();
    step("folderAssoc");
    restoreFeelTakeoverForExit();
    step("feelAssoc");
    if (m_batteryAlert)
        m_batteryAlert->shutdown();
    step("batteryAlert");
    if (m_notifyService)
        m_notifyService->shutdown();
    step("notify");
    if (m_routines)
        m_routines->stop();
    step("routines");
    if (m_usage)
        m_usage->shutdown();
    step("usage");
    if (m_lock)
        m_lock->stop();
    step("lock");
    if (m_wallpaper)
        m_wallpaper->shutdown();
    step("wallpaper");
    if (m_desktopHost)
        m_desktopHost->deactivate();
    step("desktopHost");
    if (m_desktop)
        m_desktop->stop();
    step("desktop");
    TrayProbe::shutdownOverflowWorker();
    step("trayWorker");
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
    if (m_avatarCropWindow && m_avatarCropWindow->isVisible())
        m_avatarCropWindow->hide();
    if (m_feelWindow) {
        const HWND fh = reinterpret_cast<HWND>(m_feelWindow->winId());
        if (m_tracker && fh)
            m_tracker->unregisterOwnWindow(fh);
        m_feelWindow->hide();
        delete m_feelWindow;
        m_feelWindow = nullptr;
        m_feelWindowHwnd = 0;
    }
    step("windowsSmall");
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
    step("fileWindows");
    if (m_nativeFilter) {
        if (QCoreApplication::instance())
            QCoreApplication::instance()->removeNativeEventFilter(m_nativeFilter);
        delete m_nativeFilter;
        m_nativeFilter = nullptr;
    }
    step("nativeFilter");
    unregisterThumbnails();
    step("thumbnails");
    if (m_appBar)
        m_appBar->unregister();
    step("appBar");
    NativeTaskbar::restore();
    step("taskbarRestore");
    if (m_hook)
        m_hook->uninstall();
    step("hook");
    if (m_tray) {
        m_tray->hide();
        m_tray->deleteLater();
        m_tray = nullptr;
    }
    step("tray");
    for (QQuickWindow *w : {m_startWindow, m_charmsWindow, m_switcherWindow, m_pageWindow, m_taskbarWindow, m_flyoutWindow, m_trayMenuWindow, m_notifyWindow, m_notificationCenterWindow, m_runWindow, m_clipboardWindow, m_unlockWindow, m_avatarCropWindow, m_desktopWindow, m_dragOverlayWindow, m_snapPreviewWindow}) {
        if (w && w->isVisible())
            w->hide();
    }
    step("end");
}

void ShellController::handleSecondInstance(const QString &command)
{
    if (command.trimmed() == QStringLiteral("quit")) {
        // Graceful shutdown works even while a lock surface is up.
        emit quitRequested();
        return;
    }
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
        const QString rest = nl >= 0 ? command.mid(nl + 1) : QString();
        const int nl2 = rest.indexOf(QLatin1Char('\n'));
        const QString path = (nl2 >= 0 ? rest.left(nl2) : rest).trimmed();
        const QString dest = nl2 >= 0 ? rest.mid(nl2 + 1).trimmed() : QString();
        openUnlockForPath(path, hint, dest);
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
