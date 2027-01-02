#include "core/AppRegistry.h"
#include "core/CaptureModel.h"
#include "core/CaptureService.h"
#include "core/CursorService.h"
#include "core/ClipboardService.h"
#include "core/MagnifierService.h"
#include "shell/MagnifierItem.h"
#include "core/CaptureWindowList.h"
#include "core/ContextMenuHost.h"
#include "core/OcrService.h"
#include "shell/FeelVideoItem.h"
#include "shell/FeelPreviewItem.h"
#include "core/FeelThumbProvider.h"
#include "core/ScreenRecorder.h"
#include "core/ScreenSnapshot.h"
#include "core/SelectionGeometry.h"
#include "core/DesktopIconService.h"
#include "core/DesktopShellHost.h"
#include "core/EverythingSearch.h"
#include "core/FaceEngine.h"
#include "core/FeelProbe.h"
#include "core/FeelService.h"
#include "core/FileContextMenuClient.h"
#include "core/FileManagerService.h"
#include "core/FilePickerService.h"
#include "core/FileTransferService.h"
#include "core/FolderAssociation.h"
#include "core/IconProvider.h"
#include "core/FingerprintService.h"
#include "core/LockBackgroundProvider.h"
#include "core/ProfileAvatarProvider.h"
#include "core/LockService.h"
#include "core/NearbyTransferService.h"
#include "core/AwayService.h"
#include "core/IntendHttpServer.h"
#include "core/UnlockService.h"
#include "core/WindowsAutoLock.h"
#include "core/UpdateService.h"
#include "core/UsageService.h"
#include "core/VoiceService.h"
#include "core/WallpaperService.h"
#include "core/NotificationService.h"
#include "core/BatteryAlertService.h"
#include "core/SoundService.h"
#include "core/RunService.h"
#include "core/Settings.h"
#include "core/SystemStatus.h"
#include "core/TaskManagerService.h"
#include "core/WindowRaise.h"
#include "core/TrayProbe.h"
#include "core/Win32Util.h"
#include "core/WeatherService.h"
#include "core/WindowTracker.h"
#include "shell/HotkeyHook.h"
#include "shell/NativeTaskbar.h"
#include "shell/ShellController.h"

#include <objbase.h>
#include <shellapi.h>

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QPainter>
#include <QLinearGradient>
#include <QFileInfo>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QKeyEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QSessionManager>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QThread>
#include <QTimer>

#include <thread>

namespace {

bool writeJsonFile(const QString &path, const QJsonObject &object)
{
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;
    return out.write(QJsonDocument(object).toJson(QJsonDocument::Indented)) >= 0;
}

class CaptureImageProvider : public QQuickImageProvider
{
public:
    explicit CaptureImageProvider(CaptureService *service)
        : QQuickImageProvider(QQuickImageProvider::Image)
        , m_service(service)
    {
    }

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override
    {
        Q_UNUSED(requestedSize);
        if (!m_service)
            return QImage();
        const QString clean = id.section(QLatin1Char('?'), 0, 0);
        const QString query = id.section(QLatin1Char('?'), 1);
        if (!clean.startsWith(QStringLiteral("screen/")))
            return QImage();
        if (m_service->sessionToken() <= 0)
            return QImage();
        if (query.startsWith(QStringLiteral("t="))) {
            const int token = query.mid(2).section(QLatin1Char('&'), 0, 0).toInt();
            if (token != m_service->sessionToken())
                return QImage();
        }
        bool ok = false;
        const int index = clean.mid(7).toInt(&ok);
        if (!ok)
            return QImage();
        const QImage img = m_service->screenImage(index);
        if (size)
            *size = img.size();
        return img;
    }

private:
    CaptureService *m_service = nullptr;
};

} // namespace

int main(int argc, char **argv)
{
    // M2 helper subprocess: run headless before creating any GUI/event state.
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--context-menu-host") == 0)
            return ContextMenuHost::runCli();
    }

    QApplication app(argc, argv);
    // Keep the shell's UI/input path responsive under battery saver: only the
    // main thread opts out of EcoQoS; worker threads remain throttle-friendly.
    winutil::disableCurrentThreadPowerThrottling();
    QApplication::setQuitOnLastWindowClosed(false);
    QCoreApplication::setApplicationName(QStringLiteral("Tender"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.2.7"));
    QCoreApplication::setOrganizationName(QStringLiteral("Tender"));

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    qmlRegisterType<FeelVideoItem>("Tender", 1, 0, "FeelVideoItem");
    qmlRegisterType<FeelPreviewItem>("Tender", 1, 0, "FeelPreviewItem");
    qmlRegisterType<MagnifierItem>("Tender", 1, 0, "MagnifierItem");

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Tender — Windows 11 expressive shell"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption restoreOpt(QStringLiteral("restore-taskbar"),
                                  QStringLiteral("Restore the Windows taskbar and exit"));
    QCommandLineOption restoreCursorsOpt(QStringLiteral("restore-cursors"),
                                         QStringLiteral("Restore the Windows system cursors and exit"));
    QCommandLineOption cursorProbeOpt(QStringLiteral("cursor-probe"),
                                      QStringLiteral("Write cursor layer state JSON to a file and exit"),
                                      QStringLiteral("file"));
    QCommandLineOption cursorApplyTestOpt(QStringLiteral("cursor-apply-test"),
                                          QStringLiteral("Apply custom cursors for scratch verification (requires --allow-multiple)"));
    QCommandLineOption noCursorLayerOpt(QStringLiteral("no-cursor-layer"),
                                        QStringLiteral("Do not apply the custom cursor icons this run"));
    QCommandLineOption magnifierProbeOpt(QStringLiteral("magnifier-probe"),
                                         QStringLiteral("Write Ctrl-hold magnifier state JSON to a file and exit"),
                                         QStringLiteral("file"));
    QCommandLineOption magnifierDemoOpt(QStringLiteral("magnifier-demo"),
                                        QStringLiteral("Show the magnifier for N ms on launch (scratch verification)"),
                                        QStringLiteral("ms"));
    QCommandLineOption startCloseProbeOpt(QStringLiteral("start-close-probe"),
                                          QStringLiteral("Trigger the start-screen close animation and write timing JSON (scratch verification)"),
                                          QStringLiteral("file"));
    QCommandLineOption restoreDesktopOpt(QStringLiteral("restore-desktop"),
                                         QStringLiteral("Restore the native Windows desktop icons and exit"));
    QCommandLineOption desktopProbeOpt(QStringLiteral("desktop-probe"),
                                       QStringLiteral("Write desktop icon layer state JSON to a file and exit"),
                                       QStringLiteral("file"));
    QCommandLineOption showDesktopOpt(QStringLiteral("show-desktop"),
                                      QStringLiteral("Show the Tender desktop icon layer on launch (scratch verification)"));
    QCommandLineOption desktopPageOpt(QStringLiteral("desktop-page"),
                                      QStringLiteral("Jump to desktop page N on launch (paging enabled)"),
                                      QStringLiteral("page"));
    QCommandLineOption noDesktopLayerOpt(QStringLiteral("no-desktop-layer"),
                                         QStringLiteral("Do not take over the desktop icon layer this run"));
    QCommandLineOption restoreNotifyOpt(QStringLiteral("restore-notifications"),
                                        QStringLiteral("Restore native Windows notification banners and exit"));
    QCommandLineOption restoreBannersOpt(QStringLiteral("restore-banners"),
                                         QStringLiteral("Restore native Windows notification banners from backup and exit (keeps notify.takeover)"));
    QCommandLineOption notifyProbeOpt(QStringLiteral("notification-probe"),
                                      QStringLiteral("Read current Windows notifications and write JSON to a file"),
                                      QStringLiteral("file"));
    QCommandLineOption showNotificationOpt(QStringLiteral("show-notification"),
                                           QStringLiteral("Show a sample custom notification toast on launch"));
    QCommandLineOption previewSoundOpt(QStringLiteral("preview-sound"),
                                       QStringLiteral("Play a Tender ringtone and exit (reminder|transfer|capture|capture-error)"),
                                       QStringLiteral("kind"));
    QCommandLineOption showNotificationCenterOpt(QStringLiteral("show-notification-center"),
                                                 QStringLiteral("Show the Win+N notification history panel on launch"));
    QCommandLineOption showRunOpt(QStringLiteral("show-run"),
                                  QStringLiteral("Show the Win+R Run window on launch"));
    QCommandLineOption runQueryOpt(QStringLiteral("run-query"),
                                   QStringLiteral("Initial query for --show-run / --run-probe"),
                                   QStringLiteral("query"));
    QCommandLineOption runProbeOpt(QStringLiteral("run-probe"),
                                   QStringLiteral("Write Run candidate matching JSON to a file and exit"),
                                   QStringLiteral("file"));
    QCommandLineOption runExecuteOpt(QStringLiteral("run-execute"),
                                     QStringLiteral("Execute a Run command and exit (exit code 0/1)"),
                                     QStringLiteral("command"));
    QCommandLineOption taskProbeOpt(QStringLiteral("taskmgr-probe"),
                                    QStringLiteral("Write a task manager process snapshot JSON to a file and exit"),
                                    QStringLiteral("file"));
    QCommandLineOption taskEndOpt(QStringLiteral("taskmgr-end"),
                                  QStringLiteral("End a process by PID and exit (exit code 0/1)"),
                                  QStringLiteral("pid"));
    QCommandLineOption galleryOpt(QStringLiteral("gallery"),
                                  QStringLiteral("Open the component gallery"));
    QCommandLineOption showStartOpt(QStringLiteral("show-start"),
                                    QStringLiteral("Show the Start screen on launch"));
    QCommandLineOption showCharmsOpt(QStringLiteral("show-charms"),
                                     QStringLiteral("Show charms on launch"));
    QCommandLineOption switcherOpt(QStringLiteral("show-switcher"),
                                   QStringLiteral("Show switcher on launch (alt|win)"),
                                   QStringLiteral("mode"));
    QCommandLineOption pageOpt(QStringLiteral("show-page"),
                               QStringLiteral("Show page on launch (settings|taskmgr|states|lock|dyn|usage|help|nearby|away|feel)"),
                               QStringLiteral("page"));
    QCommandLineOption settingsSectionOpt(
        QStringLiteral("settings-section"),
        QStringLiteral("Initial settings section (appearance|notify|hotkeys|capture|desktop|files|extensions|away|about)"),
        QStringLiteral("section"));
    QCommandLineOption openFolderOpt(QStringLiteral("open-folder"),
                                     QStringLiteral("Open a folder in the Tender file window"),
                                     QStringLiteral("path"));
    QCommandLineOption feelOpenOpt(QStringLiteral("feel-open"),
                                   QStringLiteral("Open a media file or folder in the Feel page"),
                                   QStringLiteral("path"));
    QCommandLineOption feelSectionOpt(QStringLiteral("feel-section"),
                                      QStringLiteral("Initial Feel section: play|library|settings|help"),
                                      QStringLiteral("section"));
    QCommandLineOption feelSelectionOpt(QStringLiteral("feel-selection"),
                                        QStringLiteral("Start the Feel library in selection mode (probe)"));
    QCommandLineOption showFileWindowOpt(QStringLiteral("show-file-window"),
                                         QStringLiteral("Show the Tender file window on launch"));
    QCommandLineOption filePathOpt(QStringLiteral("file-path"),
                                   QStringLiteral("Initial path for --show-file-window / --file-probe"),
                                   QStringLiteral("path"));
    QCommandLineOption fileProbeOpt(QStringLiteral("file-probe"),
                                    QStringLiteral("Write a directory listing JSON to a file and exit"),
                                    QStringLiteral("file"));
    QCommandLineOption fileContextProbeOpt(QStringLiteral("file-context-probe"),
                                           QStringLiteral("Enumerate shell context menu (single|multi|background|recycle) and write JSON; positional: <out.json> <paths...>"),
                                           QStringLiteral("mode"));
    QCommandLineOption folderAssocProbeOpt(QStringLiteral("folder-association-probe"),
                                           QStringLiteral("Write HKCU folder verb association state JSON to a file and exit"),
                                           QStringLiteral("file"));
    QCommandLineOption applyFolderAssocOpt(QStringLiteral("apply-folder-association"),
                                           QStringLiteral("Apply the HKCU folder verb redirect and exit"));
    QCommandLineOption restoreFolderAssocOpt(QStringLiteral("restore-folder-association"),
                                             QStringLiteral("Restore the pre-Tender HKCU folder verb state and exit"));
    QCommandLineOption redirectProbeOpt(QStringLiteral("redirect-probe"),
                                        QStringLiteral("Open Explorer on --file-path, verify watcher redirect, write JSON and exit"),
                                        QStringLiteral("file"));
    QCommandLineOption noFolderRedirectOpt(QStringLiteral("no-folder-redirect"),
                                           QStringLiteral("Do not apply the folder verb or install the Explorer window watcher this run"));
    QCommandLineOption pickerProbeOpt(QStringLiteral("picker-probe"),
                                      QStringLiteral("Write picker listing JSON to a file and exit (--picker-probe <mode> <filter> <json>)"),
                                      QStringLiteral("mode"));
    QCommandLineOption showPickerOpt(QStringLiteral("show-picker"),
                                     QStringLiteral("Show the Tender file picker on launch (openExecutable|openFile|pickFolder|pickImage|pickIcon)"),
                                     QStringLiteral("mode"));
    QCommandLineOption pickerFilterOpt(QStringLiteral("picker-filter"),
                                       QStringLiteral("Extension filter for --show-picker / --picker-probe"),
                                       QStringLiteral("filter"));
    QCommandLineOption pickerPathOpt(QStringLiteral("picker-path"),
                                     QStringLiteral("Initial directory for --show-picker / --picker-probe"),
                                     QStringLiteral("path"));
    QCommandLineOption pickerRequesterOpt(QStringLiteral("picker-requester"),
                                          QStringLiteral("Requester id for --show-picker (e.g. file.openWith)"),
                                          QStringLiteral("requester"));
    QCommandLineOption pickerIpcNameOpt(QStringLiteral("picker-ipc-name"),
                                        QStringLiteral("Listen for external picker RPC requests on this local IPC name (default Tender.Picker.v1 for the primary instance; required with --allow-multiple)"),
                                        QStringLiteral("name"));
    QCommandLineOption showTransferOpt(QStringLiteral("show-transfer"),
                                       QStringLiteral("Show the transfer window with demo tasks on launch"));
    QCommandLineOption transferProbeOpt(QStringLiteral("transfer-probe"),
                                        QStringLiteral("Run scripted file transfer ops from JSON and write results"),
                                        QStringLiteral("file"));
    QCommandLineOption conflictProbeOpt(QStringLiteral("conflict-probe"),
                                        QStringLiteral("Classify conflict cases from JSON and write decisions"),
                                        QStringLiteral("file"));
    QCommandLineOption conflictProbeOutOpt(QStringLiteral("conflict-probe-out"),
                                           QStringLiteral("Output JSON path for --conflict-probe"),
                                           QStringLiteral("file"));
    QCommandLineOption probeOpt(QStringLiteral("hook-probe"),
                                QStringLiteral("Log hook decisions to a file"),
                                QStringLiteral("file"));
    QCommandLineOption noHookOpt(QStringLiteral("no-hook"),
                                 QStringLiteral("Do not install the keyboard hook"));
    QCommandLineOption faceProbeImageOpt(QStringLiteral("face-probe-image"),
                                         QStringLiteral("Detect/embed a face image, write JSON and exit"),
                                         QStringLiteral("path"));
    QCommandLineOption faceProbeImage2Opt(QStringLiteral("face-probe-image2"),
                                          QStringLiteral("Second image for similarity comparison"),
                                          QStringLiteral("path"));
    QCommandLineOption faceProbeOutOpt(QStringLiteral("face-probe-out"),
                                       QStringLiteral("Output JSON path for --face-probe-image"),
                                       QStringLiteral("file"));
    QCommandLineOption quitAfterOpt(QStringLiteral("quit-after"),
                                    QStringLiteral("Quit after N ms (smoke tests)"),
                                    QStringLiteral("ms"));
    QCommandLineOption quitOpt(QStringLiteral("quit"),
                               QStringLiteral("Ask the running Tender instance to quit gracefully (saves in-progress recording), then exit"));
    QCommandLineOption showClipboardOpt(QStringLiteral("show-clipboard"),
                                        QStringLiteral("Show Tender clipboard history on launch"));
    QCommandLineOption clipboardProbeOpt(QStringLiteral("clipboard-probe"),
                                         QStringLiteral("Write clipboard history JSON to a file and exit"),
                                         QStringLiteral("file"));
    QCommandLineOption clipboardCaptureOpt(
        QStringLiteral("clipboard-capture"),
        QStringLiteral("Capture the current system clipboard into Tender clipboard history and exit"));
    QCommandLineOption allowMultiOpt(QStringLiteral("allow-multiple"),
                                     QStringLiteral("Skip the single-instance guard"));
    QCommandLineOption grabWindowOpt(QStringLiteral("grab-window"),
                                     QStringLiteral("Grab a QML window by objectName and exit"),
                                     QStringLiteral("name"));
    QCommandLineOption grabFileOpt(QStringLiteral("grab-file"),
                                   QStringLiteral("Output PNG path for --grab-window"),
                                   QStringLiteral("path"));
    QCommandLineOption grabDelayOpt(QStringLiteral("grab-delay"),
                                    QStringLiteral("Delay before grab in ms"),
                                    QStringLiteral("ms"));
    QCommandLineOption statusProbeOpt(QStringLiteral("status-probe"),
                                      QStringLiteral("Write system status JSON to a file and exit"),
                                      QStringLiteral("file"));
    QCommandLineOption restoreBatteryNotificationOpt(
        QStringLiteral("restore-battery-notification"),
        QStringLiteral("Restore the Windows low-battery notification flag from backup and exit"));
    QCommandLineOption batteryProbeOpt(
        QStringLiteral("battery-probe"),
        QStringLiteral("Write battery status, power plan values and backup state JSON to a file and exit"),
        QStringLiteral("file"));
    QCommandLineOption batterySimulateOpt(
        QStringLiteral("battery-simulate"),
        QStringLiteral("Show a low-battery notification card with the given percent on launch"),
        QStringLiteral("percent"));
    QCommandLineOption usageProbeOpt(QStringLiteral("usage-probe"),
                                     QStringLiteral("Write usage statistics JSON to a file and exit"),
                                     QStringLiteral("file"));
    QCommandLineOption weatherProbeOpt(QStringLiteral("weather-probe"),
                                       QStringLiteral("Locate and fetch weather, write JSON to a file and exit"),
                                       QStringLiteral("file"));
    QCommandLineOption searchProbeOpt(QStringLiteral("search-probe"),
                                      QStringLiteral("Run whole-machine file search, write JSON to a file and exit"),
                                      QStringLiteral("file"));
    QCommandLineOption searchQueryOpt(QStringLiteral("search-query"),
                                      QStringLiteral("Query for --search-probe"),
                                      QStringLiteral("query"));
    QCommandLineOption showFlyoutOpt(QStringLiteral("show-flyout"),
                                     QStringLiteral("Show system flyout on launch (wifi|bluetooth|hotspot|battery|volume|brightness|weather|calendar)"),
                                     QStringLiteral("page"));
    QCommandLineOption showMenuOpt(QStringLiteral("show-menu"),
                                   QStringLiteral("Show tray context menu on launch (connectivity|wifi|bluetooth|hotspot|battery|volume|brightness|start)"),
                                   QStringLiteral("kind"));
    QCommandLineOption showTrayOverflowOpt(QStringLiteral("show-tray-overflow"),
                                           QStringLiteral("Open the native tray overflow panel on launch"));
    QCommandLineOption trayProbeOpt(QStringLiteral("tray-probe"),
                                    QStringLiteral("Probe tray UIA items (resident + overflow) and write JSON, then exit"),
                                    QStringLiteral("file"));
    QCommandLineOption trayActionProbeOpt(QStringLiteral("tray-action-probe"),
                                          QStringLiteral("Run a tray overflow action (invoke|context); positional: <item name> <out.json>"),
                                          QStringLiteral("action"));
    QCommandLineOption lockPreviewOpt(QStringLiteral("lock-preview"),
                                      QStringLiteral("Show the lock overlay preview on launch"));
    QCommandLineOption lockPreviewNameOpt(QStringLiteral("lock-preview-name"),
                                          QStringLiteral("App name shown in the lock overlay preview"),
                                          QStringLiteral("name"));
    QCommandLineOption lockTestOpt(QStringLiteral("lock-test"),
                                   QStringLiteral("Treat an exe as foreground target for lock testing"),
                                   QStringLiteral("exe"));
    QCommandLineOption lockTestPidOpt(QStringLiteral("lock-test-pid"),
                                      QStringLiteral("Target pid for --lock-test"),
                                      QStringLiteral("pid"));
    QCommandLineOption lockScreenPreviewOpt(QStringLiteral("lock-screen-preview"),
                                            QStringLiteral("Show the idle lock screen preview on launch"));
    QCommandLineOption lockScreenRevealOpt(
        QStringLiteral("lock-screen-reveal"),
        QStringLiteral("Reveal the idle lock screen unlock panel (with --lock-screen-preview)"));
    QCommandLineOption fingerprintProbeOpt(
        QStringLiteral("fingerprint-probe"),
        QStringLiteral("Probe Windows Hello fingerprint availability, write JSON and exit"));
    QCommandLineOption fingerprintProbeOutOpt(
        QStringLiteral("fingerprint-probe-out"),
        QStringLiteral("Output JSON path for --fingerprint-probe / --fingerprint-verify"),
        QStringLiteral("file"));
    QCommandLineOption fingerprintVerifyOpt(
        QStringLiteral("fingerprint-verify"),
        QStringLiteral("Wait up to <sec> seconds for a real fingerprint touch, write JSON and exit"),
        QStringLiteral("sec"));
    QCommandLineOption unlockScanOpt(QStringLiteral("unlock-scan"),
                                     QStringLiteral("Scan file/folder holders and write JSON to a file and exit"),
                                     QStringLiteral("path"));
    QCommandLineOption unlockScanOutOpt(QStringLiteral("unlock-scan-out"),
                                        QStringLiteral("Output JSON path for --unlock-scan"),
                                        QStringLiteral("file"));
    QCommandLineOption unlockActionOpt(QStringLiteral("unlock-action"),
                                       QStringLiteral("Run delete/move/rename on a path and exit (0 ok, 4 scheduled)"),
                                       QStringLiteral("action"));
    QCommandLineOption unlockPathOpt(QStringLiteral("unlock-path"),
                                     QStringLiteral("Path for --unlock-action"),
                                     QStringLiteral("path"));
    QCommandLineOption unlockDestOpt(QStringLiteral("unlock-dest"),
                                     QStringLiteral("Destination directory or new name for --unlock-action; move destination for --unlock-context"),
                                     QStringLiteral("dest"));
    QCommandLineOption unlockAllowSystemOpt(QStringLiteral("unlock-allow-system"),
                                            QStringLiteral("Allow deleting under system directories"));
    QCommandLineOption unlockContextOpt(QStringLiteral("unlock-context"),
                                        QStringLiteral("Open the file unlock window for a path"),
                                        QStringLiteral("path"));
    QCommandLineOption unlockContextActionOpt(QStringLiteral("unlock-action-hint"),
                                              QStringLiteral("Action hint for --unlock-context (move|delete|rename)"),
                                              QStringLiteral("action"));
    QCommandLineOption avatarCropOpt(QStringLiteral("avatar-crop"),
                                     QStringLiteral("Open the avatar crop window for an image on launch"),
                                     QStringLiteral("image"));
    QCommandLineOption unlockScheduleOpt(QStringLiteral("unlock-schedule"),
                                         QStringLiteral("Internal elevated helper: queue manifest entries for reboot"),
                                         QStringLiteral("manifest"));
    QCommandLineOption unlockLogOpt(QStringLiteral("unlock-log"),
                                    QStringLiteral("Log path for --unlock-schedule"),
                                    QStringLiteral("file"));
    QCommandLineOption windowsAutoLockOpt(
        QStringLiteral("windows-autolock"),
        QStringLiteral("Internal elevated helper: set Windows require-password-on-wake (AC[,DC] 0/1) and exit"),
        QStringLiteral("values"));
    QCommandLineOption windowsAutoLockLogOpt(QStringLiteral("windows-autolock-log"),
                                             QStringLiteral("Result JSON path for --windows-autolock"),
                                             QStringLiteral("file"));
    QCommandLineOption updateApplyOpt(QStringLiteral("update-apply"),
                                      QStringLiteral("Internal: apply update from this exe's folder to <dir> and restart"),
                                      QStringLiteral("dir"));
    QCommandLineOption updateOldPidOpt(QStringLiteral("update-old-pid"),
                                       QStringLiteral("Internal: wait for this pid to exit before applying"),
                                       QStringLiteral("pid"));
    QCommandLineOption updateNoRestartOpt(QStringLiteral("update-no-restart"),
                                          QStringLiteral("Internal: do not restart Tender after --update-apply"));
    QCommandLineOption updateProbeOpt(QStringLiteral("update-probe"),
                                      QStringLiteral("Check GitHub releases and write update status JSON"),
                                      QStringLiteral("file"));
    QCommandLineOption dynApplyOpt(QStringLiteral("dyn-apply"),
                                   QStringLiteral("Apply a GIF wallpaper, wait, report, and stop"),
                                   QStringLiteral("gif"));
    QCommandLineOption dynCropOpt(QStringLiteral("dyn-crop"),
                                  QStringLiteral("Normalized crop x,y,w,h for --dyn-apply"),
                                  QStringLiteral("crop"));
    QCommandLineOption dynProbeOpt(QStringLiteral("dyn-probe"),
                                   QStringLiteral("Write wallpaper status JSON for --dyn-apply"),
                                   QStringLiteral("file"));
    QCommandLineOption dynSecondsOpt(QStringLiteral("dyn-seconds"),
                                     QStringLiteral("Wait milliseconds before stopping --dyn-apply"),
                                     QStringLiteral("ms"));
    QCommandLineOption dragOverlayProbeOpt(QStringLiteral("drag-overlay-probe"),
                                           QStringLiteral("Show the global drag action pill (copy|move|link|delete) on launch"),
                                           QStringLiteral("action"));
    QCommandLineOption launchProbeOpt(QStringLiteral("launch-probe"),
                                      QStringLiteral("Launch --file-path via launchAndRaise, wait, write foreground JSON and exit"),
                                      QStringLiteral("file"));
    QCommandLineOption captureWindowListOpt(QStringLiteral("capture-window-list"),
                                            QStringLiteral("Write capturable window list JSON to a file and exit"),
                                            QStringLiteral("file"));
    QCommandLineOption capturePreviewOpt(QStringLiteral("capture-preview"),
                                         QStringLiteral("Show the capture overlay preview on launch (screenshot|record|ocr)"),
                                         QStringLiteral("mode"));
    QCommandLineOption capturePreviewFileOpt(QStringLiteral("capture-preview-file"),
                                             QStringLiteral("Synthetic background image for --capture-preview"),
                                             QStringLiteral("png"));
    QCommandLineOption capturePreviewStateOpt(QStringLiteral("capture-preview-state"),
                                              QStringLiteral("Preview overlay state: selecting|editing"),
                                              QStringLiteral("state"));
    QCommandLineOption capturePreviewSelectionOpt(QStringLiteral("capture-preview-selection"),
                                                  QStringLiteral("Preview selection x,y,w,h (physical)"),
                                                  QStringLiteral("rect"));
    QCommandLineOption capturePreviewToolOpt(QStringLiteral("capture-preview-tool"),
                                             QStringLiteral("Preview active tool (text|pen|arrow|rect|ellipse|eraser)"),
                                             QStringLiteral("tool"));
    QCommandLineOption capturePreviewPopoverOpt(QStringLiteral("capture-preview-popover"),
                                                QStringLiteral("Preview open popover (color|width|size|more)"),
                                                QStringLiteral("kind"));
    QCommandLineOption capturePreviewPopoverDelayOpt(QStringLiteral("capture-preview-popover-delay"),
                                                     QStringLiteral("Delay preview popover opening by N ms"),
                                                     QStringLiteral("ms"));
    QCommandLineOption capturePreviewKeyOpt(QStringLiteral("capture-preview-key"),
                                            QStringLiteral("Send a synthetic key to the capture preview overlay"),
                                            QStringLiteral("key"));
    QCommandLineOption capturePreviewKeyDelayOpt(QStringLiteral("capture-preview-key-delay"),
                                                 QStringLiteral("Delay before --capture-preview-key by N ms"),
                                                 QStringLiteral("ms"));
    QCommandLineOption captureRenderProbeOpt(QStringLiteral("capture-render-probe"),
                                             QStringLiteral("Render annotation test canvas to PNG and exit"),
                                             QStringLiteral("out.png"));
    QCommandLineOption captureSelectionProbeOpt(QStringLiteral("capture-selection-probe"),
                                                QStringLiteral("Run selection geometry probe JSON and exit"),
                                                QStringLiteral("out.json"));
    QCommandLineOption ocrProbeOpt(QStringLiteral("ocr-probe"),
                                   QStringLiteral("Run local OCR on an image; positional: <out.json>"),
                                   QStringLiteral("image"));
    QCommandLineOption ocrLanguageOpt(QStringLiteral("ocr-language"),
                                      QStringLiteral("OCR language preference for --ocr-probe (auto|zh-Hans-CN|en-US|en-GB)"),
                                      QStringLiteral("lang"));
    QCommandLineOption recordProbeOpt(QStringLiteral("record-probe"),
                                      QStringLiteral("Record N seconds with ScreenRecorder; positional: <out.mp4>"),
                                      QStringLiteral("seconds"));
    QCommandLineOption recordRectOpt(QStringLiteral("record-rect"),
                                     QStringLiteral("Capture rect x,y,w,h (physical) for --record-probe"),
                                     QStringLiteral("rect"));
    QCommandLineOption recordWindowOpt(QStringLiteral("record-window"),
                                       QStringLiteral("Capture window hwnd (decimal) for --record-probe"),
                                       QStringLiteral("hwnd"));
    QCommandLineOption recordMicOpt(QStringLiteral("record-mic"),
                                    QStringLiteral("Enable microphone for --record-probe"));
    QCommandLineOption recordSystemAudioOpt(QStringLiteral("record-system-audio"),
                                            QStringLiteral("Enable system audio for --record-probe"));
    QCommandLineOption recordPauseMsOpt(QStringLiteral("record-pause-ms"),
                                        QStringLiteral("Pause recording for N ms during --record-probe"),
                                        QStringLiteral("ms"));
    QCommandLineOption recordCountdownMsOpt(QStringLiteral("record-countdown-ms"),
                                            QStringLiteral("Wait N ms before recording starts (countdown simulation)"),
                                            QStringLiteral("ms"));
    QCommandLineOption captureCountdownMsOpt(QStringLiteral("capture-countdown-ms"),
                                             QStringLiteral("Countdown duration for capture preview"),
                                             QStringLiteral("ms"));
    QCommandLineOption recordProbeOutOpt(QStringLiteral("record-probe-out"),
                                         QStringLiteral("Write recording stats JSON to a file"),
                                         QStringLiteral("file"));
    QCommandLineOption feelProbeOpt(QStringLiteral("feel-probe"),
                                    QStringLiteral("Probe Media Foundation Media Engine (M0) on positional media files, write JSON and exit"),
                                    QStringLiteral("file"));
    QCommandLineOption captureProbeFileOpt(QStringLiteral("capture-probe-file"),
                                           QStringLiteral("Write last PrtSc capture record JSON to a file"),
                                           QStringLiteral("file"));
    QCommandLineOption captureNowOpt(QStringLiteral("capture-now"),
                                     QStringLiteral("Open the capture overlay immediately on launch (real desktop)"));
    QCommandLineOption captureScrollRectOpt(QStringLiteral("capture-scroll-rect"),
                                            QStringLiteral("Auto-select rect x,y,w,h in scroll mode and start (probe)"),
                                            QStringLiteral("rect"));
    QCommandLineOption captureRebeginOpt(QStringLiteral("capture-rebegin-ms"),
                                         QStringLiteral("Trigger a fresh capture request N ms after launch (probe)"),
                                         QStringLiteral("ms"));
    QCommandLineOption pickerNameOpt(QStringLiteral("picker-name"),
                                     QStringLiteral("Suggested file name for --show-picker saveFile"),
                                     QStringLiteral("name"));
    QCommandLineOption nearbyHostOpt(QStringLiteral("nearby-host"),
                                     QStringLiteral("Run headless nearby-transfer receiver host (hotspot + TCP)"));
    QCommandLineOption nearbyDirOpt(QStringLiteral("nearby-dir"),
                                    QStringLiteral("Receive directory for --nearby-host"),
                                    QStringLiteral("dir"));
    QCommandLineOption nearbySecondsOpt(QStringLiteral("nearby-seconds"),
                                        QStringLiteral("Timeout seconds for --nearby-host / --nearby-send"),
                                        QStringLiteral("seconds"));
    QCommandLineOption nearbyAutoAcceptOpt(QStringLiteral("nearby-auto-accept"),
                                           QStringLiteral("Accept nearby offers automatically (automation only)"));
    QCommandLineOption nearbySendOpt(QStringLiteral("nearby-send"),
                                     QStringLiteral("Socket sender: first file to send (extra files are positional)"),
                                     QStringLiteral("file"));
    QCommandLineOption nearbyDeviceOpt(QStringLiteral("nearby-device"),
                                       QStringLiteral("Target receiver SSID/token for --nearby-send (auto|SSID|token)"),
                                       QStringLiteral("device"));
    QCommandLineOption nearbyAutoConfirmOpt(QStringLiteral("nearby-auto-confirm"),
                                            QStringLiteral("Automatically confirm the SAS code (automation only)"));
    QCommandLineOption nearbyProbeOpt(QStringLiteral("nearby-probe"),
                                      QStringLiteral("Write nearby identity/settings JSON (or JSON output for host/send)"),
                                      QStringLiteral("file"));
    QCommandLineOption nearbyFailAtOpt(QStringLiteral("nearby-fail-at"),
                                       QStringLiteral("Test hook: drop --nearby-send after N data bytes once"),
                                       QStringLiteral("bytes"));
    QCommandLineOption nearbyLoopbackOpt(QStringLiteral("nearby-loopback"),
                                         QStringLiteral("Run in-process loopback transfer test and write JSON"),
                                         QStringLiteral("file"));
    QCommandLineOption nearbyLoopbackMbOpt(QStringLiteral("nearby-loopback-size-mb"),
                                           QStringLiteral("Size in MiB for --nearby-loopback"),
                                           QStringLiteral("mb"));
    QCommandLineOption nearbyLoopbackInterruptOpt(
        QStringLiteral("nearby-loopback-interrupt"),
        QStringLiteral("Abort once during --nearby-loopback to verify resume"));
    QCommandLineOption intendProbeOpt(QStringLiteral("intend-probe"),
                                       QStringLiteral("Write InTend status JSON (never contains token)"),
                                       QStringLiteral("file"));
    QCommandLineOption intendPortOpt(QStringLiteral("intend-port"),
                                     QStringLiteral("Override InTend HTTP port (testing)"),
                                     QStringLiteral("port"));
    QCommandLineOption awayProbeOpt(QStringLiteral("away-probe"),
                                    QStringLiteral("Write Away status JSON (never contains API key)"),
                                    QStringLiteral("file"));
    QCommandLineOption awayListenOpt(QStringLiteral("away-listen"),
                                     QStringLiteral("Run headless Away executor listener (TCP 47656 + UDP 47657)"));
    QCommandLineOption awayRequestOpt(QStringLiteral("away-request"),
                                      QStringLiteral("Run headless Away requester against trusted deviceId|name"),
                                      QStringLiteral("peer"));
    QCommandLineOption awayTextOpt(QStringLiteral("away-text"),
                                   QStringLiteral("Request text for --away-request"),
                                   QStringLiteral("text"));
    QCommandLineOption awayHostOpt(QStringLiteral("away-host"),
                                   QStringLiteral("Skip discovery and connect to this IP for --away-request"),
                                   QStringLiteral("ip"));
    QCommandLineOption awaySecondsOpt(QStringLiteral("away-seconds"),
                                      QStringLiteral("Timeout seconds for --away-listen / --away-request"),
                                      QStringLiteral("seconds"));
    QCommandLineOption awayDirOpt(QStringLiteral("away-dir"),
                                  QStringLiteral("Receive directory for --away-listen"),
                                  QStringLiteral("dir"));
    QCommandLineOption awayPortOpt(QStringLiteral("away-port"),
                                   QStringLiteral("TCP port for --away-listen / --away-request (default 47656)"),
                                   QStringLiteral("port"));
    QCommandLineOption awayFakeLlmOpt(QStringLiteral("away-fake-llm"),
                                      QStringLiteral("Automation-only fake LLM replay script JSON"),
                                      QStringLiteral("file"));
    QCommandLineOption awaySendOpt(QStringLiteral("away-send"),
                                   QStringLiteral("File to send to the executor before --away-request (repeatable)"),
                                   QStringLiteral("file"));
    QCommandLineOption awayHotspotOpt(
        QStringLiteral("away-hotspot"),
        QStringLiteral("Use Tender hotspot fallback (listen: keep hotspot; request: join hotspot instead of LAN discovery)"));
    QCommandLineOption voiceTranscribeOpt(QStringLiteral("voice-transcribe"),
                                          QStringLiteral("Run local voice VAD+ASR+punctuation on a WAV file"),
                                          QStringLiteral("wav"));
    QCommandLineOption voiceProbeOutOpt(QStringLiteral("voice-probe-out"),
                                        QStringLiteral("Write voice transcribe probe JSON to a file"),
                                        QStringLiteral("file"));
    QCommandLineOption voiceInjectFileOpt(QStringLiteral("voice-inject-file"),
                                          QStringLiteral("Inject UTF-8 text from a file into the foreground window"),
                                          QStringLiteral("file"));
    QCommandLineOption voiceInjectDelayOpt(QStringLiteral("voice-inject-delay"),
                                           QStringLiteral("Delay before --voice-inject-file (ms)"),
                                           QStringLiteral("ms"));
    QCommandLineOption voiceInjectOutOpt(QStringLiteral("voice-inject-out"),
                                         QStringLiteral("Write voice inject probe result JSON to a file"),
                                         QStringLiteral("file"));
    QCommandLineOption voiceStartOpt(QStringLiteral("voice-start"),
                                     QStringLiteral("Start Win+H voice dictation on launch (probe)"));
    QCommandLineOption voiceStartWavOpt(QStringLiteral("voice-start-wav"),
                                        QStringLiteral("Run a voice session from a WAV file and inject text (probe)"),
                                        QStringLiteral("wav"));

    parser.addOptions({restoreOpt, restoreCursorsOpt, cursorProbeOpt, cursorApplyTestOpt,
                       noCursorLayerOpt, magnifierProbeOpt, magnifierDemoOpt, startCloseProbeOpt,
                       restoreDesktopOpt, desktopProbeOpt, showDesktopOpt,
                       desktopPageOpt, noDesktopLayerOpt, restoreNotifyOpt, restoreBannersOpt, notifyProbeOpt,
                       restoreBatteryNotificationOpt, batteryProbeOpt, batterySimulateOpt,
                       showNotificationOpt, previewSoundOpt,
                       showNotificationCenterOpt,
                       showRunOpt, runQueryOpt, runProbeOpt, runExecuteOpt,
                       taskProbeOpt, taskEndOpt,
                       galleryOpt, showStartOpt, showCharmsOpt, switcherOpt,
                       showClipboardOpt, clipboardProbeOpt, clipboardCaptureOpt,
                       pageOpt, settingsSectionOpt, probeOpt, noHookOpt, quitAfterOpt, quitOpt, allowMultiOpt,
                       openFolderOpt, showFileWindowOpt, filePathOpt, fileProbeOpt,
                       fileContextProbeOpt, folderAssocProbeOpt, applyFolderAssocOpt,
                       restoreFolderAssocOpt, redirectProbeOpt, noFolderRedirectOpt,
                       pickerProbeOpt, showPickerOpt, pickerFilterOpt, pickerPathOpt,
                       pickerRequesterOpt, pickerIpcNameOpt,
                       showTransferOpt, transferProbeOpt, conflictProbeOpt, conflictProbeOutOpt,
                       grabWindowOpt, grabFileOpt, grabDelayOpt, statusProbeOpt, usageProbeOpt, weatherProbeOpt,
                       searchProbeOpt, searchQueryOpt,
                       showFlyoutOpt, showMenuOpt, showTrayOverflowOpt, trayProbeOpt,
                       trayActionProbeOpt,
                       lockPreviewOpt, lockPreviewNameOpt, lockTestOpt, lockTestPidOpt,
                       lockScreenPreviewOpt, lockScreenRevealOpt,
                       fingerprintProbeOpt, fingerprintProbeOutOpt,
                       fingerprintVerifyOpt,
                       faceProbeImageOpt, faceProbeImage2Opt, faceProbeOutOpt,
                       unlockScanOpt, unlockScanOutOpt, unlockActionOpt, unlockPathOpt,
                       unlockDestOpt, unlockAllowSystemOpt, unlockScheduleOpt, unlockLogOpt,
                       windowsAutoLockOpt, windowsAutoLockLogOpt,
                       unlockContextOpt, unlockContextActionOpt, avatarCropOpt,
                       updateApplyOpt, updateOldPidOpt, updateNoRestartOpt, updateProbeOpt,
                       dynApplyOpt, dynCropOpt, dynProbeOpt, dynSecondsOpt,
                       dragOverlayProbeOpt, launchProbeOpt,
                       captureWindowListOpt, capturePreviewOpt, capturePreviewFileOpt,
                       capturePreviewStateOpt, capturePreviewSelectionOpt, capturePreviewToolOpt,
                       capturePreviewPopoverOpt, capturePreviewPopoverDelayOpt,
                       capturePreviewKeyOpt, capturePreviewKeyDelayOpt,
                       captureRenderProbeOpt, captureSelectionProbeOpt,
                       ocrProbeOpt, ocrLanguageOpt,
                       recordProbeOpt, recordRectOpt, recordWindowOpt, recordMicOpt,
                       recordSystemAudioOpt, recordPauseMsOpt, recordCountdownMsOpt,
                       captureCountdownMsOpt, recordProbeOutOpt, feelProbeOpt, captureProbeFileOpt, captureNowOpt,
                       captureScrollRectOpt,
                       captureRebeginOpt, pickerNameOpt, feelOpenOpt, feelSectionOpt, feelSelectionOpt,
                       nearbyHostOpt, nearbyDirOpt, nearbySecondsOpt, nearbyAutoAcceptOpt,
                       nearbySendOpt, nearbyDeviceOpt, nearbyAutoConfirmOpt, nearbyProbeOpt,
                       nearbyFailAtOpt, nearbyLoopbackOpt, nearbyLoopbackMbOpt,
                       nearbyLoopbackInterruptOpt,
                       voiceTranscribeOpt, voiceProbeOutOpt, voiceInjectFileOpt,
                       voiceInjectDelayOpt, voiceInjectOutOpt, voiceStartOpt, voiceStartWavOpt});
    parser.addOptions({intendProbeOpt, intendPortOpt, awayProbeOpt, awayListenOpt, awayRequestOpt, awayTextOpt, awayHostOpt,
                       awaySecondsOpt, awayDirOpt, awayPortOpt, awayFakeLlmOpt, awaySendOpt,
                       awayHotspotOpt});
    parser.process(app);

    if (parser.isSet(updateApplyOpt)) {
        QString error;
        const qint64 oldPid = parser.isSet(updateOldPidOpt)
            ? parser.value(updateOldPidOpt).toLongLong() : 0;
        const int rc = UpdateService::applyUpdate(QCoreApplication::applicationDirPath(),
                                                  parser.value(updateApplyOpt), oldPid,
                                                  parser.isSet(updateNoRestartOpt), &error);
        if (!error.isEmpty())
            qWarning("Tender update-apply: %s", qPrintable(error));
        return rc;
    }

    if (parser.isSet(updateProbeOpt))
        return UpdateService::probeToFile(parser.value(updateProbeOpt)) ? 0 : 1;

    if (parser.isSet(fingerprintProbeOpt) || parser.isSet(fingerprintVerifyOpt)) {
        const int secs = parser.isSet(fingerprintVerifyOpt)
            ? qMax(1, parser.value(fingerprintVerifyOpt).toInt()) : 0;
        const bool ok = FingerprintService::runProbe(
            parser.isSet(fingerprintProbeOutOpt) ? parser.value(fingerprintProbeOutOpt) : QString(),
            secs);
        return ok ? 0 : 1;
    }

    if (parser.isSet(restoreOpt)) {
        NativeTaskbar::restore();
        return 0;
    }

    if (parser.isSet(restoreCursorsOpt)) {
        CursorService::restoreSystemCursorsStatic();
        return 0;
    }

    if (parser.isSet(cursorProbeOpt))
        return CursorService::probeToFile(parser.value(cursorProbeOpt)) ? 0 : 1;

    if (parser.isSet(magnifierProbeOpt))
        return MagnifierService::probeToFile(parser.value(magnifierProbeOpt)) ? 0 : 1;

    if (parser.isSet(restoreDesktopOpt)) {
        DesktopShellHost::restoreDefView();
        return 0;
    }

    if (parser.isSet(desktopProbeOpt))
        return DesktopIconService::probeToFile(parser.value(desktopProbeOpt)) ? 0 : 1;

    if (parser.isSet(restoreNotifyOpt)) {
        Settings settings;
        NotificationService::restoreNativeBanners(&settings);
        settings.setNotifyTakeover(false);
        return 0;
    }

    if (parser.isSet(restoreBannersOpt)) {
        NotificationService::restoreNativeBanners(nullptr);
        return 0;
    }

    if (parser.isSet(restoreBatteryNotificationOpt)) {
        QString error;
        const bool ok = BatteryAlertService::restoreFromBackup(&error);
        if (!ok)
            qWarning("Tender restore-battery-notification: %s", qPrintable(error));
        return ok ? 0 : 1;
    }

    if (parser.isSet(batteryProbeOpt)) {
        Settings settings;
        SYSTEM_POWER_STATUS sps{};
        const bool gotStatus = GetSystemPowerStatus(&sps) != FALSE;
        const int percent = gotStatus && sps.BatteryLifePercent != 255
            ? int(sps.BatteryLifePercent) : -1;
        const bool ac = gotStatus && sps.ACLineStatus == 1;
        const bool present = gotStatus && sps.BatteryFlag != 128 && percent >= 0;
        const bool charging = gotStatus
            && ((sps.BatteryFlag & 8) != 0 || (ac && present && percent < 100));
        const BatteryAlertService::PowerSnapshot snap = BatteryAlertService::readPowerSnapshot();
        QJsonObject status;
        status.insert(QStringLiteral("ok"), gotStatus);
        status.insert(QStringLiteral("percent"), percent);
        status.insert(QStringLiteral("present"), present);
        status.insert(QStringLiteral("acConnected"), ac);
        status.insert(QStringLiteral("charging"), charging);
        status.insert(QStringLiteral("acLineStatus"), gotStatus ? int(sps.ACLineStatus) : -1);
        status.insert(QStringLiteral("batteryFlag"), gotStatus ? int(sps.BatteryFlag) : -1);
        status.insert(QStringLiteral("batteryLifeTime"), gotStatus ? int(sps.BatteryLifeTime) : -1);
        status.insert(QStringLiteral("batteryFullLifeTime"),
                      gotStatus ? int(sps.BatteryFullLifeTime) : -1);
        QJsonObject plan;
        plan.insert(QStringLiteral("activeScheme"), snap.activeScheme);
        plan.insert(QStringLiteral("flagSlow"), snap.flagSlow);
        plan.insert(QStringLiteral("flagCrit"), snap.flagCrit);
        plan.insert(QStringLiteral("levelLow"), snap.levelLow);
        plan.insert(QStringLiteral("levelCrit"), snap.levelCrit);
        plan.insert(QStringLiteral("levelReserve"), snap.levelReserve);
        plan.insert(QStringLiteral("actionLow"), snap.actionLow);
        plan.insert(QStringLiteral("actionCrit"), snap.actionCrit);
        plan.insert(QStringLiteral("error"), snap.error);
        QJsonObject batterySettings;
        batterySettings.insert(QStringLiteral("takeover"), settings.batteryTakeover());
        batterySettings.insert(QStringLiteral("lowThreshold"), settings.batteryLowThreshold());
        const QString backupPath = BatteryAlertService::backupFilePath();
        QJsonObject root;
        root.insert(QStringLiteral("powerStatus"), status);
        root.insert(QStringLiteral("powerPlan"), plan);
        root.insert(QStringLiteral("settings"), batterySettings);
        root.insert(QStringLiteral("backupPath"), backupPath);
        root.insert(QStringLiteral("backupExists"), QFile::exists(backupPath));
        root.insert(QStringLiteral("backup"),
                    QJsonObject::fromVariantMap(BatteryAlertService::readBackup().toVariantMap()));
        return writeJsonFile(parser.value(batteryProbeOpt), root) ? 0 : 1;
    }

    auto fallbackExplorer = [](const QString &path) {
        QString native = QDir::toNativeSeparators(path);
        const QString params = QStringLiteral("/select,\"%1\"").arg(native);
        const std::wstring wparams = params.toStdWString();
        ShellExecuteW(nullptr, L"open", L"explorer.exe", wparams.c_str(), nullptr, SW_SHOWNORMAL);
    };

    if (parser.isSet(fileProbeOpt)) {
        const QString dir = parser.isSet(filePathOpt) ? parser.value(filePathOpt) : QDir::homePath();
        return FileManagerService::probeToFile(dir, parser.value(fileProbeOpt)) ? 0 : 1;
    }

    if (parser.isSet(trayProbeOpt)) {
        const bool ok = TrayProbe::probeToFile(parser.value(trayProbeOpt),
                                               QCoreApplication::applicationVersion());
        return ok ? 0 : 1;
    }

    if (parser.isSet(trayActionProbeOpt)) {
        const QString action = parser.value(trayActionProbeOpt);
        const QStringList pos = parser.positionalArguments();
        if (pos.size() < 2) {
            qWarning("Tender tray-action-probe: missing <name> <out.json>");
            return 1;
        }
        const QString name = pos.at(0);
        const QString outFile = pos.at(1);
        QString error;
        bool ok = false;
        if (action == QStringLiteral("invoke"))
            ok = TrayProbe::invokeOverflowItem(name, &error);
        else if (action == QStringLiteral("left"))
            ok = TrayProbe::leftClickOverflowItem(name, &error);
        else if (action == QStringLiteral("context"))
            ok = TrayProbe::contextOverflowItem(name, &error);
        else {
            qWarning("Tender tray-action-probe: unknown action");
            return 1;
        }
        QThread::msleep(450);
        const HWND fg = GetForegroundWindow();
        wchar_t titleBuf[256] = {};
        if (fg)
            GetWindowTextW(fg, titleBuf, 255);
        QJsonObject root;
        root.insert(QStringLiteral("action"), action);
        root.insert(QStringLiteral("name"), name);
        root.insert(QStringLiteral("ok"), ok);
        root.insert(QStringLiteral("error"), error);
        root.insert(QStringLiteral("foregroundClass"), fg ? winutil::windowClass(fg) : QString());
        root.insert(QStringLiteral("foregroundTitle"), QString::fromWCharArray(titleBuf));
        QJsonArray windows;
        EnumWindows(
            [](HWND hwnd, LPARAM lp) -> BOOL {
                auto *arr = reinterpret_cast<QJsonArray *>(lp);
                if (!IsWindowVisible(hwnd))
                    return TRUE;
                wchar_t clsBuf[128] = {};
                wchar_t txtBuf[256] = {};
                GetClassNameW(hwnd, clsBuf, 127);
                GetWindowTextW(hwnd, txtBuf, 255);
                const QString cls = QString::fromWCharArray(clsBuf);
                if (cls == QStringLiteral("Shell_TrayWnd") || cls == QStringLiteral("Progman")
                    || cls == QStringLiteral("WorkerW"))
                    return TRUE;
                QJsonObject w;
                w.insert(QStringLiteral("class"), cls);
                w.insert(QStringLiteral("title"), QString::fromWCharArray(txtBuf));
                arr->append(w);
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&windows));
        root.insert(QStringLiteral("visibleWindows"), windows);
        // Close whatever the action opened (native menu / tray app popup).
        keybd_event(VK_ESCAPE, 0, 0, 0);
        keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0);
        writeJsonFile(outFile, root);
        return ok ? 0 : 1;
    }

    if (parser.isSet(fileContextProbeOpt)) {
        const QString mode = parser.value(fileContextProbeOpt);
        const QStringList pos = parser.positionalArguments();
        if (pos.isEmpty()) {
            qWarning("Tender file-context-probe: missing output path");
            return 1;
        }
        const QString outFile = pos.at(0);
        QStringList paths = pos.mid(1);
        bool background = false;
        QString folder;
        if (mode == QStringLiteral("background")) {
            background = true;
            folder = !paths.isEmpty()
                ? paths.takeFirst()
                : (parser.isSet(filePathOpt) ? parser.value(filePathOpt) : QDir::currentPath());
        } else if (mode == QStringLiteral("recycle")) {
            folder = QStringLiteral("shell:RecycleBinFolder");
            if (paths.isEmpty() && parser.isSet(filePathOpt))
                paths.append(parser.value(filePathOpt));
        } else {
            if (paths.isEmpty() && parser.isSet(filePathOpt))
                paths.append(parser.value(filePathOpt));
            if (!paths.isEmpty())
                folder = QFileInfo(paths.first()).absolutePath();
        }
        if (mode != QStringLiteral("background") && paths.isEmpty()) {
            qWarning("Tender file-context-probe: missing path(s)");
            return 1;
        }
        FileContextMenuClient client;
        QElapsedTimer timer;
        timer.start();
        bool ok = false;
        bool needFallback = false;
        QString error;
        const QVariantList items = client.enumerateItems(folder, paths, background, &ok,
                                                         &needFallback, &error, 2500);
        QJsonObject root;
        root.insert(QStringLiteral("mode"), mode);
        root.insert(QStringLiteral("ok"), ok);
        root.insert(QStringLiteral("needFallback"), needFallback);
        root.insert(QStringLiteral("error"), error);
        root.insert(QStringLiteral("elapsedMs"), timer.elapsed());
        root.insert(QStringLiteral("paths"), QJsonArray::fromStringList(paths));
        root.insert(QStringLiteral("folder"), folder);
        root.insert(QStringLiteral("rawItemCount"), items.size());
        root.insert(QStringLiteral("rawItems"), QJsonArray::fromVariantList(items));
        const QVariantList filtered =
            FileContextMenuClient::filterDuplicateShellItems(items, background);
        root.insert(QStringLiteral("itemCount"), filtered.size());
        root.insert(QStringLiteral("items"), QJsonArray::fromVariantList(filtered));
        QFile out(outFile);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            return 1;
        out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        return ok ? 0 : 1;
    }

    if (parser.isSet(folderAssocProbeOpt)) {
        Settings settings;
        FolderAssociation assoc(nullptr,
                                QDir::toNativeSeparators(QCoreApplication::applicationFilePath()),
                                FolderAssociation::defaultBackupFile());
        const FolderAssociationResult result = assoc.probe(false);
        QJsonObject root = assoc.stateJson();
        root.insert(QStringLiteral("ok"), result.ok);
        root.insert(QStringLiteral("status"), result.status);
        root.insert(QStringLiteral("error"), result.error);
        root.insert(QStringLiteral("applied"), result.ok);
        root.insert(QStringLiteral("windowsBuild"), FolderAssociation::windowsBuildString());
        root.insert(QStringLiteral("settingFolderHandler"), settings.folderHandler());
        root.insert(QStringLiteral("settingRedirectWindows"), settings.redirectWindows());
        root.insert(QStringLiteral("settingAssocStatus"), settings.assocStatus());
        return writeJsonFile(parser.value(folderAssocProbeOpt), root) ? 0 : 1;
    }

    if (parser.isSet(applyFolderAssocOpt) || parser.isSet(restoreFolderAssocOpt)) {
        Settings settings;
        FolderAssociation assoc(nullptr,
                                QDir::toNativeSeparators(QCoreApplication::applicationFilePath()),
                                FolderAssociation::defaultBackupFile());
        FolderAssociationResult result;
        if (parser.isSet(applyFolderAssocOpt)) {
            result = assoc.apply();
            if (result.ok) {
                settings.setFolderHandler(true);
                settings.setAssocStatus(QStringLiteral("ok"));
                const QString build = FolderAssociation::windowsBuildString();
                if (!build.isEmpty())
                    settings.setEnvLastBuild(build);
            } else {
                settings.setAssocStatus(settings.redirectWindows() ? QStringLiteral("fallback")
                                                                   : QStringLiteral("failed"));
            }
        } else {
            result = assoc.restore();
            settings.setFolderHandler(false);
            settings.setAssocStatus(result.ok ? QStringLiteral("disabled")
                                              : QStringLiteral("failed"));
        }
        const QStringList pos = parser.positionalArguments();
        if (!pos.isEmpty()) {
            QJsonObject root = assoc.stateJson();
            root.insert(QStringLiteral("ok"), result.ok);
            root.insert(QStringLiteral("status"), result.status);
            root.insert(QStringLiteral("error"), result.error);
            if (!writeJsonFile(pos.first(), root))
                return 1;
        }
        if (!result.ok)
            qWarning("Tender folder-association: %s", qPrintable(result.error));
        return result.ok ? 0 : 1;
    }

    if (parser.isSet(pickerProbeOpt)) {
        const QString mode = parser.value(pickerProbeOpt);
        const QStringList pos = parser.positionalArguments();
        QString filter;
        QString outFile;
        if (pos.size() >= 2) {
            filter = pos.at(0);
            outFile = pos.at(1);
        } else if (pos.size() == 1) {
            filter = parser.isSet(pickerFilterOpt) ? parser.value(pickerFilterOpt) : QString();
            outFile = pos.at(0);
        }
        if (outFile.isEmpty()) {
            qWarning("Tender picker-probe: missing output path");
            return 1;
        }
        const QString dir = parser.isSet(pickerPathOpt) ? parser.value(pickerPathOpt)
                                                        : QDir::homePath();
        return FilePickerService::probeToFile(mode, filter, dir, outFile) ? 0 : 1;
    }

    if (parser.isSet(transferProbeOpt))
        return FileTransferService::probeTransferToFile(parser.value(transferProbeOpt)) ? 0 : 1;

    if (parser.isSet(conflictProbeOpt)) {
        const bool ok = FileTransferService::probeConflictToFile(
            parser.value(conflictProbeOpt),
            parser.isSet(conflictProbeOutOpt) ? parser.value(conflictProbeOutOpt) : QString());
        return ok ? 0 : 1;
    }

    if (parser.isSet(notifyProbeOpt)) {
        return NotificationService::probeToFile(parser.value(notifyProbeOpt)) ? 0 : 1;
    }

    if (parser.isSet(previewSoundOpt)) {
        if (!SoundService::playByName(parser.value(previewSoundOpt))) {
            qWarning("Tender preview-sound: kind must be reminder|transfer|capture|capture-error|battery-low|away-message");
            return 2;
        }
        // PlaySound(SND_ASYNC) returns immediately; keep the process alive for the clip.
        QThread::msleep(1700);
        return 0;
    }

    if (parser.isSet(launchProbeOpt)) {
        const QString target = QDir::toNativeSeparators(parser.value(filePathOpt));
        if (target.isEmpty()) {
            qWarning("Tender launch-probe: --file-path required");
            return 1;
        }
        const HWND beforeFg = GetForegroundWindow();
        DWORD launchedPid = 0;
        const bool ok = winraise::launchAndRaise([&](DWORD *pid) -> bool {
            SHELLEXECUTEINFOW sei{};
            sei.cbSize = sizeof(sei);
            sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
            sei.lpVerb = L"open";
            const std::wstring wfile = target.toStdWString();
            sei.lpFile = wfile.c_str();
            sei.nShow = SW_SHOWNORMAL;
            if (!ShellExecuteExW(&sei))
                return false;
            if (sei.hProcess) {
                const DWORD p = GetProcessId(sei.hProcess);
                if (pid)
                    *pid = p;
                launchedPid = p;
                CloseHandle(sei.hProcess);
            }
            return true;
        });
        if (ok) {
            QEventLoop loop;
            QTimer::singleShot(3200, &loop, &QEventLoop::quit);
            loop.exec();
        }
        const HWND afterFg = GetForegroundWindow();
        DWORD fgPid = 0;
        if (afterFg)
            GetWindowThreadProcessId(afterFg, &fgPid);
        QJsonObject root;
        root.insert(QStringLiteral("ok"), ok);
        root.insert(QStringLiteral("target"), target);
        root.insert(QStringLiteral("launchedPid"), static_cast<int>(launchedPid));
        root.insert(QStringLiteral("foregroundPid"), static_cast<int>(fgPid));
        root.insert(QStringLiteral("foregroundTitle"), afterFg ? winraise::windowTitle(afterFg) : QString());
        root.insert(QStringLiteral("foregroundClass"), afterFg ? winutil::windowClass(afterFg) : QString());
        root.insert(QStringLiteral("beforeTitle"), beforeFg ? winraise::windowTitle(beforeFg) : QString());
        root.insert(QStringLiteral("raised"), afterFg && afterFg != beforeFg
                    && (launchedPid == 0 || fgPid == launchedPid
                        || !winutil::isWindowOurs(afterFg)));
        writeJsonFile(parser.value(launchProbeOpt), root);
        return ok ? 0 : 1;
    }

    if (parser.isSet(captureWindowListOpt)) {
        const QVector<CaptureWindowInfo> list = CaptureWindowList::enumerate();
        QJsonObject root;
        root.insert(QStringLiteral("ok"), true);
        root.insert(QStringLiteral("count"), list.size());
        root.insert(QStringLiteral("windows"),
                    QJsonArray::fromVariantList(CaptureWindowList::toVariantList(list)));
        return writeJsonFile(parser.value(captureWindowListOpt), root) ? 0 : 1;
    }

    if (parser.isSet(captureRenderProbeOpt)) {
        CaptureModel model;
        model.addText(QPointF(40, 40), QStringLiteral("Tender 标注测试"), QColor("#FF5A5F"), 36);
        model.addPenStroke({QPointF(60, 180), QPointF(160, 240), QPointF(260, 190)},
                           QColor("#30D158"), 6);
        model.addArrow(QPointF(320, 180), QPointF(520, 240), QColor("#4C8DF6"), 6);
        model.addShape(false, QPointF(560, 120), QPointF(740, 240), QColor("#FFD60A"), 4);
        model.addShape(true, QPointF(320, 320), QPointF(520, 460), QColor("#BF5AF2"), 4);
        const int erased = model.eraseAt(QPointF(420, 210));
        const bool undoOk = model.undo();
        const bool redoOk = model.redo();
        // Round 2: multiline text, update (text/color/size) + move, selection clip.
        model.addText(QPointF(120, 300), QStringLiteral("第一行\nSecond line"), QColor("#FFFFFF"), 24);
        const int textIdx = model.count() - 1;
        const QRectF boundsBefore = CaptureModel::textBounds(model.itemAt(textIdx));
        const bool multiLine = boundsBefore.height() > 24.0 * 1.5;
        const bool updated = model.updateText(textIdx, QStringLiteral("改色\n改字号"), QColor("#FF9F0A"), 36);
        const bool moved = model.moveItem(textIdx, QPointF(140, 310));
        model.addShape(false, QPointF(-40, -40), QPointF(40, 40), QColor("#30D158"), 4);
        QImage base(800, 600, QImage::Format_ARGB32_Premultiplied);
        base.fill(QColor("#202124"));
        const QImage out = model.render(QRect(0, 0, 800, 600), base);
        const bool saved = !out.isNull() && out.save(parser.value(captureRenderProbeOpt), "PNG");
        const QImage cropped = model.render(QRect(100, 100, 400, 300));
        QJsonObject root;
        root.insert(QStringLiteral("ok"), saved && multiLine && updated && moved);
        root.insert(QStringLiteral("erased"), erased);
        root.insert(QStringLiteral("undo"), undoOk);
        root.insert(QStringLiteral("redo"), redoOk);
        root.insert(QStringLiteral("width"), out.width());
        root.insert(QStringLiteral("height"), out.height());
        root.insert(QStringLiteral("items"), model.count());
        root.insert(QStringLiteral("multiLine"), multiLine);
        root.insert(QStringLiteral("textHeight"), boundsBefore.height());
        root.insert(QStringLiteral("updated"), updated);
        root.insert(QStringLiteral("moved"), moved);
        root.insert(QStringLiteral("cropWidth"), cropped.width());
        root.insert(QStringLiteral("cropHeight"), cropped.height());
        writeJsonFile(parser.value(captureRenderProbeOpt) + QStringLiteral(".json"), root);
        return saved ? 0 : 1;
    }

    if (parser.isSet(captureSelectionProbeOpt)) {
        using namespace SelectionGeometry;
        const QRect bounds(0, 0, 1000, 800);
        const QRect base(100, 100, 200, 150);
        const QRect movedClamped = moveBy(base, QPointF(-500, -500), bounds);
        const QRect movedFree = moveBy(base, QPointF(50, 25), bounds);
        const QRect resizedRight = resize(base, Right, QPointF(400, 175), false, bounds);
        const QRect resizedMin = resize(base, Right, QPointF(110, 175), false, bounds);
        const QRect resizedFlip = resize(base, Left, QPointF(320, 175), false, bounds);
        const QRect resizedAspect = resize(QRect(0, 0, 200, 100), BottomRight,
                                           QPointF(400, 150), true, bounds);
        const QRect dragged = rectFromPoints(QPointF(300, 250), QPointF(120, 90));
        const bool hitCorner = hitTest(base, QPointF(102, 101)) == TopLeft;
        const bool hitCenter = hitTest(base, QPointF(200, 175)) == Move;
        const bool hitOutside = hitTest(base, QPointF(500, 500)) == None;
        const QPointF clampedPoint = clampPoint(base, QPointF(-10, 400));
        QJsonObject checks;
        checks.insert(QStringLiteral("moveClamped"), movedClamped == QRect(0, 0, 200, 150));
        checks.insert(QStringLiteral("moveFree"), movedFree == QRect(150, 125, 200, 150));
        checks.insert(QStringLiteral("resizeRight"), resizedRight == QRect(100, 100, 300, 150));
        checks.insert(QStringLiteral("resizeMin"), resizedMin.width() == MinSize);
        checks.insert(QStringLiteral("resizeFlip"), resizedFlip.left() == 300 && resizedFlip.width() >= MinSize);
        checks.insert(QStringLiteral("resizeAspect"), resizedAspect.width() == 400 && resizedAspect.height() == 200);
        checks.insert(QStringLiteral("dragNormalized"), dragged == QRect(120, 90, 180, 160));
        checks.insert(QStringLiteral("hitCorner"), hitCorner);
        checks.insert(QStringLiteral("hitCenter"), hitCenter);
        checks.insert(QStringLiteral("hitOutside"), hitOutside);
        checks.insert(QStringLiteral("clampedPoint"), clampedPoint == QPointF(100, 250));
        bool allOk = true;
        for (auto it = checks.constBegin(); it != checks.constEnd(); ++it)
            allOk = allOk && it.value().toBool();
        QJsonObject root;
        root.insert(QStringLiteral("ok"), allOk);
        root.insert(QStringLiteral("checks"), checks);
        return writeJsonFile(parser.value(captureSelectionProbeOpt), root) ? 0 : 1;
    }

    if (parser.isSet(ocrProbeOpt)) {
        const QString imagePath = parser.value(ocrProbeOpt);
        const QString lang = parser.isSet(ocrLanguageOpt) ? parser.value(ocrLanguageOpt)
                                                          : QStringLiteral("auto");
        QVariantMap result;
        std::thread worker([&result, imagePath, lang]() {
            result = OcrService::recognizeFile(imagePath, lang);
        });
        worker.join();
        QJsonObject root = QJsonObject::fromVariantMap(result);
        const QStringList pos = parser.positionalArguments();
        if (!pos.isEmpty())
            return writeJsonFile(pos.first(), root) ? 0 : 1;
        fputs(QJsonDocument(root).toJson(QJsonDocument::Indented).constData(), stdout);
        return result.value(QStringLiteral("ok")).toBool() ? 0 : 1;
    }

    if (parser.isSet(feelProbeOpt)) {
        const QString outFile = parser.value(feelProbeOpt);
        const QString frameDir = QFileInfo(outFile).absoluteDir().absoluteFilePath(
            QStringLiteral("feel-probe-frames"));
        const QJsonObject root = FeelProbe::run(parser.positionalArguments(), frameDir);
        return writeJsonFile(outFile, root) ? 0 : 1;
    }

    if (parser.isSet(recordProbeOpt)) {
        const double seconds = parser.value(recordProbeOpt).toDouble();
        const QStringList pos = parser.positionalArguments();
        const QString outPath = !pos.isEmpty() ? pos.first() : QString();
        const QString jsonPath = parser.isSet(recordProbeOutOpt)
            ? parser.value(recordProbeOutOpt) : (outPath + QStringLiteral(".json"));
        QJsonObject root;
        if (outPath.isEmpty() || seconds <= 0.0) {
            root.insert(QStringLiteral("ok"), false);
            root.insert(QStringLiteral("error"), QStringLiteral("usage: --record-probe <seconds> <out.mp4>"));
            writeJsonFile(jsonPath, root);
            return 1;
        }
        QRect rect;
        if (parser.isSet(recordRectOpt)) {
            const QStringList parts = parser.value(recordRectOpt).split(QLatin1Char(','));
            if (parts.size() == 4) {
                rect = QRect(parts.at(0).toInt(), parts.at(1).toInt(),
                             parts.at(2).toInt(), parts.at(3).toInt());
            }
        }
        quintptr hwnd = 0;
        if (parser.isSet(recordWindowOpt))
            hwnd = parser.value(recordWindowOpt).toULongLong();
        if (!rect.isValid() && hwnd == 0) {
            const QVector<ScreenInfo> screens = ScreenSnapshot::screens();
            if (!screens.isEmpty())
                rect = screens.first().physicalRect;
        }
        const int countdownMs = parser.isSet(recordCountdownMsOpt)
            ? parser.value(recordCountdownMsOpt).toInt() : 0;
        qint64 countdownWallMs = 0;
        if (countdownMs > 0) {
            QElapsedTimer cd;
            cd.start();
            QEventLoop loop;
            QTimer::singleShot(countdownMs, &loop, &QEventLoop::quit);
            loop.exec();
            countdownWallMs = cd.elapsed();
        }
        ScreenRecorder recorder;
        RecordingRequest req;
        req.rect = hwnd ? QRect() : rect;
        req.hwnd = hwnd;
        req.fps = 30;
        req.mic = parser.isSet(recordMicOpt);
        req.systemAudio = parser.isSet(recordSystemAudioOpt);
        req.outputPath = outPath;
        req.useTemp = false;
        QString beginError;
        QElapsedTimer wall;
        wall.start();
        if (!recorder.begin(req, &beginError)) {
            root.insert(QStringLiteral("ok"), false);
            root.insert(QStringLiteral("error"), beginError);
            root.insert(QStringLiteral("countdownWallMs"), static_cast<double>(countdownWallMs));
            writeJsonFile(jsonPath, root);
            return 1;
        }
        const int pauseMs = parser.isSet(recordPauseMsOpt)
            ? parser.value(recordPauseMsOpt).toInt() : 0;
        QEventLoop loop;
        bool finished = false;
        bool ok = false;
        QString finishedPath;
        QObject::connect(&recorder, &ScreenRecorder::finished, &loop,
                         [&](bool success, const QString &path) {
                             finished = true;
                             ok = success;
                             finishedPath = path;
                             loop.quit();
                         });
        const qint64 totalWall = qRound64(seconds * 1000.0) + pauseMs;
        if (pauseMs > 0) {
            QTimer::singleShot(250, &recorder, [&recorder]() { recorder.pause(); });
            QTimer::singleShot(250 + pauseMs, &recorder, [&recorder]() { recorder.resume(); });
        }
        QTimer::singleShot(qMax<qint64>(100, totalWall), &loop, [&]() {
            if (!finished)
                recorder.stop();
        });
        QTimer::singleShot(totalWall + 4000, &loop, [&]() {
            if (!finished) {
                if (recorder.recording())
                    recorder.discard();
                loop.quit();
            }
        });
        loop.exec();
        const QVariantMap stats = recorder.stats();
        root = QJsonObject::fromVariantMap(stats);
        root.insert(QStringLiteral("ok"), ok && finished);
        root.insert(QStringLiteral("path"), finishedPath);
        root.insert(QStringLiteral("error"), recorder.lastError());
        root.insert(QStringLiteral("wallMs"), static_cast<double>(wall.elapsed()));
        root.insert(QStringLiteral("countdownWallMs"), static_cast<double>(countdownWallMs));
        root.insert(QStringLiteral("countdownRequestedMs"), countdownMs);
        root.insert(QStringLiteral("pauseMs"), pauseMs);
        writeJsonFile(jsonPath, root);
        return ok ? 0 : 1;
    }

    if (parser.isSet(runProbeOpt)) {
        return RunService::probeToFile(parser.value(runProbeOpt), parser.value(runQueryOpt)) ? 0 : 1;
    }

    if (parser.isSet(runExecuteOpt)) {
        Settings settings;
        RunService service(&settings);
        service.setQuery(parser.value(runExecuteOpt));
        if (!service.executeRaw(false)) {
            qWarning("Tender run: %s", qPrintable(service.error()));
            return 1;
        }
        return 0;
    }

    if (parser.isSet(unlockScheduleOpt)) {
        QString err;
        const int rc = UnlockService::runScheduleSync(parser.value(unlockScheduleOpt),
                                                      parser.value(unlockLogOpt), &err);
        if (!err.isEmpty())
            qWarning("Tender unlock-schedule: %s", qPrintable(err));
        return rc;
    }

    if (parser.isSet(windowsAutoLockOpt)) {
        int ac = 0;
        int dc = 0;
        if (!WindowsAutoLock::parsePair(parser.value(windowsAutoLockOpt), &ac, &dc)) {
            qWarning("Tender windows-autolock: expected 0, 1 or ac,dc");
            return 2;
        }
        return WindowsAutoLock::runCli(
            ac, dc, parser.isSet(windowsAutoLockLogOpt)
                       ? parser.value(windowsAutoLockLogOpt)
                       : QString());
    }

    if (parser.isSet(unlockScanOpt)) {
        const QVariantMap result = UnlockService::scanSync(parser.value(unlockScanOpt), 6000);
        QJsonObject root;
        root.insert(QStringLiteral("ok"), result.value(QStringLiteral("ok")).toBool());
        root.insert(QStringLiteral("error"), result.value(QStringLiteral("error")).toString());
        root.insert(QStringLiteral("note"), result.value(QStringLiteral("note")).toString());
        root.insert(QStringLiteral("timedOut"), result.value(QStringLiteral("timedOut")).toBool());
        root.insert(QStringLiteral("path"), result.value(QStringLiteral("path")).toString());
        root.insert(QStringLiteral("name"), result.value(QStringLiteral("name")).toString());
        root.insert(QStringLiteral("isDir"), result.value(QStringLiteral("isDir")).toBool());
        QJsonArray rows;
        for (const QVariant &v : result.value(QStringLiteral("holders")).toList()) {
            const QVariantMap m = v.toMap();
            QJsonObject row;
            row.insert(QStringLiteral("pid"), m.value(QStringLiteral("pid")).toInt());
            row.insert(QStringLiteral("name"), m.value(QStringLiteral("name")).toString());
            row.insert(QStringLiteral("imagePath"), m.value(QStringLiteral("imagePath")).toString());
            row.insert(QStringLiteral("sessionId"), m.value(QStringLiteral("sessionId")).toInt());
            row.insert(QStringLiteral("restartable"), m.value(QStringLiteral("restartable")).toBool());
            row.insert(QStringLiteral("source"), m.value(QStringLiteral("source")).toString());
            row.insert(QStringLiteral("heldPath"), m.value(QStringLiteral("heldPath")).toString());
            row.insert(QStringLiteral("critical"), m.value(QStringLiteral("critical")).toBool());
            rows.append(row);
        }
        root.insert(QStringLiteral("holders"), rows);
        if (parser.isSet(unlockScanOutOpt)) {
            QFile out(parser.value(unlockScanOutOpt));
            if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                return 1;
            out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        }
        return result.value(QStringLiteral("ok")).toBool() ? 0 : 1;
    }

    if (parser.isSet(unlockActionOpt)) {
        QString message;
        const int rc = UnlockService::runSync(parser.value(unlockActionOpt),
                                              parser.value(unlockPathOpt),
                                              parser.value(unlockDestOpt),
                                              parser.isSet(unlockAllowSystemOpt), &message);
        if (!message.isEmpty())
            qWarning("Tender unlock: %s", qPrintable(message));
        return rc;
    }

    if (parser.isSet(dynApplyOpt)) {
        Settings settings;
        WallpaperService wallpaper(&settings);
        const bool ok = wallpaper.apply(parser.value(dynApplyOpt), parser.value(dynCropOpt));
        const int ms = parser.isSet(dynSecondsOpt) ? parser.value(dynSecondsOpt).toInt() : 1500;
        QEventLoop loop;
        QTimer::singleShot(ms > 0 ? ms : 500, &loop, &QEventLoop::quit);
        loop.exec();
        if (parser.isSet(dynProbeOpt)) {
            QJsonObject root;
            root.insert(QStringLiteral("ok"), ok);
            root.insert(QStringLiteral("active"), wallpaper.active());
            root.insert(QStringLiteral("error"), wallpaper.error());
            root.insert(QStringLiteral("status"), wallpaper.statusText());
            root.insert(QStringLiteral("gifPath"), wallpaper.gifPath());
            QFile out(parser.value(dynProbeOpt));
            if (out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        }
        wallpaper.stop();
        return ok ? 0 : 1;
    }

    if (parser.isSet(taskProbeOpt)) {
        TaskManagerService service(nullptr);
        service.refresh();
        QThread::msleep(250);
        service.refresh();
        QJsonObject root;
        root.insert(QStringLiteral("systemCpuPercent"), service.systemCpuPercent());
        root.insert(QStringLiteral("memoryUsedMb"), service.memoryUsedMb());
        root.insert(QStringLiteral("memoryTotalMb"), service.memoryTotalMb());
        QJsonArray rows;
        for (const QVariant &v : service.tasks()) {
            const QVariantMap task = v.toMap();
            QJsonObject row;
            row.insert(QStringLiteral("pid"), task.value(QStringLiteral("pid")).toInt());
            row.insert(QStringLiteral("parentPid"), task.value(QStringLiteral("parentPid")).toInt());
            row.insert(QStringLiteral("name"), task.value(QStringLiteral("name")).toString());
            row.insert(QStringLiteral("cpu"), task.value(QStringLiteral("cpu")).toDouble());
            row.insert(QStringLiteral("memoryMb"), task.value(QStringLiteral("memoryMb")).toInt());
            rows.append(row);
        }
        root.insert(QStringLiteral("tasks"), rows);
        QFile out(parser.value(taskProbeOpt));
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            return 1;
        out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        return 0;
    }

    if (parser.isSet(taskEndOpt)) {
        bool parsed = false;
        const int pid = parser.value(taskEndOpt).toInt(&parsed);
        TaskManagerService service(nullptr);
        if (!parsed || !service.endTask(pid)) {
            qWarning("Tender taskmgr: %s", qPrintable(service.error()));
            return 1;
        }
        return 0;
    }

    if (parser.isSet(statusProbeOpt)) {
        SystemStatus probe;
        probe.refreshAll();
        QFile out(parser.value(statusProbeOpt));
        if (out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            const QByteArray data = probe.dumpJson().toUtf8();
            out.write(data);
            return 0;
        }
        return 1;
    }

    if (parser.isSet(nearbyHostOpt) || parser.isSet(nearbySendOpt)) {
        const QString probeOut = parser.isSet(nearbyProbeOpt) ? parser.value(nearbyProbeOpt) : QString();
        if (parser.isSet(nearbyHostOpt)) {
            const QString dir = parser.isSet(nearbyDirOpt) ? parser.value(nearbyDirOpt) : QString();
            const int seconds = parser.isSet(nearbySecondsOpt) ? parser.value(nearbySecondsOpt).toInt() : 0;
            const NearbyTransferService::CliResult result =
                NearbyTransferService::runHostCli(dir, seconds, parser.isSet(nearbyAutoAcceptOpt), probeOut);
            if (probeOut.isEmpty())
                fputs(QJsonDocument(result.json).toJson(QJsonDocument::Indented).constData(), stdout);
            else if (!result.ok)
                qWarning("Tender nearby-host: %s", qPrintable(result.error));
            return result.ok ? 0 : 1;
        }
        QStringList files;
        files.append(parser.value(nearbySendOpt));
        files.append(parser.positionalArguments());
        const QString device = parser.isSet(nearbyDeviceOpt) ? parser.value(nearbyDeviceOpt)
                                                             : QStringLiteral("auto");
        const int seconds = parser.isSet(nearbySecondsOpt) ? parser.value(nearbySecondsOpt).toInt() : 0;
        const quint64 failAt = parser.isSet(nearbyFailAtOpt)
            ? parser.value(nearbyFailAtOpt).toULongLong() : 0;
        const NearbyTransferService::CliResult result = NearbyTransferService::runSendCli(
            files, device, seconds, parser.isSet(nearbyAutoConfirmOpt), probeOut, failAt);
        if (probeOut.isEmpty())
            fputs(QJsonDocument(result.json).toJson(QJsonDocument::Indented).constData(), stdout);
        else if (!result.ok)
            qWarning("Tender nearby-send: %s", qPrintable(result.error));
        return result.ok ? 0 : 1;
    }

    if (parser.isSet(nearbyLoopbackOpt)) {
        const int mb = parser.isSet(nearbyLoopbackMbOpt)
            ? parser.value(nearbyLoopbackMbOpt).toInt() : 2;
        return NearbyTransferService::runLoopbackCli(parser.value(nearbyLoopbackOpt), mb,
                                                     parser.isSet(nearbyLoopbackInterruptOpt));
    }

    if (parser.isSet(nearbyProbeOpt)) {
        Settings settings;
        const QJsonObject root = NearbyTransferService::probeJson(settings);
        return writeJsonFile(parser.value(nearbyProbeOpt), root) ? 0 : 1;
    }

    if (parser.isSet(awayListenOpt) || parser.isSet(awayRequestOpt)) {
        const QString probeOut = parser.isSet(awayProbeOpt) ? parser.value(awayProbeOpt) : QString();
        bool portOk = true;
        quint16 port = AwayProtocol::kTcpPort;
        if (parser.isSet(awayPortOpt)) {
            const int parsedPort = parser.value(awayPortOpt).toInt(&portOk);
            portOk = portOk && parsedPort >= 1 && parsedPort <= 65535;
            if (portOk)
                port = quint16(parsedPort);
        }
        if (!portOk) {
            qWarning("Tender away: invalid --away-port");
            return 2;
        }
        if (parser.isSet(awayListenOpt)) {
            const QString dir = parser.isSet(awayDirOpt) ? parser.value(awayDirOpt) : QString();
            const int seconds = parser.isSet(awaySecondsOpt) ? parser.value(awaySecondsOpt).toInt() : 0;
            const QString fake = parser.isSet(awayFakeLlmOpt) ? parser.value(awayFakeLlmOpt) : QString();
            const bool hotspot = parser.isSet(awayHotspotOpt);
            const AwayService::CliResult result =
                AwayService::runListenCli(dir, seconds, fake, probeOut, port, hotspot);
            if (probeOut.isEmpty()) {
                fputs(QJsonDocument(result.json).toJson(QJsonDocument::Indented).constData(), stdout);
            } else if (!result.ok) {
                qWarning("Tender away-listen: %s", qPrintable(result.error));
            }
            return result.ok ? 0 : 1;
        }
        if (!parser.isSet(awayTextOpt)) {
            qWarning("Tender away-request: --away-text is required");
            return 2;
        }
        QStringList sendFiles;
        if (parser.isSet(awaySendOpt))
            sendFiles = parser.values(awaySendOpt);
        const QString fake = parser.isSet(awayFakeLlmOpt) ? parser.value(awayFakeLlmOpt) : QString();
        const int seconds = parser.isSet(awaySecondsOpt) ? parser.value(awaySecondsOpt).toInt() : 0;
        const QString host = parser.isSet(awayHostOpt) ? parser.value(awayHostOpt) : QString();
        const bool hotspot = parser.isSet(awayHotspotOpt);
        const AwayService::CliResult result = AwayService::runRequestCli(
            parser.value(awayRequestOpt), parser.value(awayTextOpt), host, seconds, fake, probeOut,
            sendFiles, port, hotspot);
        if (probeOut.isEmpty()) {
            fputs(QJsonDocument(result.json).toJson(QJsonDocument::Indented).constData(), stdout);
        } else if (!result.ok) {
            qWarning("Tender away-request: %s", qPrintable(result.error));
        }
        return result.ok ? 0 : 1;
    }

    if (parser.isSet(awayProbeOpt)) {
        Settings settings;
        const QJsonObject root = AwayService::probeJson(settings);
        return writeJsonFile(parser.value(awayProbeOpt), root) ? 0 : 1;
    }

    if (parser.isSet(intendProbeOpt)) {
        Settings settings;
        IntendHttpServer probeServer(&settings, nullptr);
        if (parser.isSet(intendPortOpt)) {
            bool ok = false;
            const int port = parser.value(intendPortOpt).toInt(&ok);
            if (ok && port >= 1 && port <= 65535)
                probeServer.setPortOverride(port);
        }
        const QJsonObject root = probeServer.probeJson();
        return writeJsonFile(parser.value(intendProbeOpt), root) ? 0 : 1;
    }

    if (parser.isSet(clipboardProbeOpt) || parser.isSet(clipboardCaptureOpt)) {
        Settings settings;
        IconStore icons;
        ClipboardService clipboard(&settings, &icons);
        if (parser.isSet(clipboardCaptureOpt))
            clipboard.captureCurrent(true);
        if (parser.isSet(clipboardProbeOpt))
            return writeJsonFile(parser.value(clipboardProbeOpt), clipboard.probeJson()) ? 0 : 1;
        return 0;
    }

    if (parser.isSet(usageProbeOpt))
        return UsageService::probeToFile(parser.value(usageProbeOpt)) ? 0 : 1;
    if (parser.isSet(faceProbeImageOpt)) {
        const FaceImageProbeResult r = probeFaceImages(parser.value(faceProbeImageOpt),
                                                       parser.value(faceProbeImage2Opt));
        QJsonObject o;
        o.insert(QStringLiteral("ok"), r.ok);
        o.insert(QStringLiteral("error"), r.error);
        o.insert(QStringLiteral("detected"), r.detected);
        o.insert(QStringLiteral("score"), static_cast<double>(r.score));
        o.insert(QStringLiteral("box"), QJsonArray{r.box.x(), r.box.y(), r.box.width(), r.box.height()});
        o.insert(QStringLiteral("norm"), static_cast<double>(r.norm));
        o.insert(QStringLiteral("secondDetected"), r.detected2);
        o.insert(QStringLiteral("similarity"), static_cast<double>(r.similarity));
        o.insert(QStringLiteral("threshold"), static_cast<double>(FaceTemplates::kMatchThreshold));
        o.insert(QStringLiteral("consecutive"), FaceTemplates::kConsecutiveMatches);
        if (parser.isSet(faceProbeOutOpt))
            writeJsonFile(parser.value(faceProbeOutOpt), o);
        else
            fputs(QJsonDocument(o).toJson(QJsonDocument::Indented).constData(), stdout);
        return r.ok ? 0 : 1;
    }

    if (parser.isSet(weatherProbeOpt)) {
        Settings settings;
        WeatherService weather(&settings);
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        auto writeProbe = [&weather](const QString &file) {
            QFile out(file);
            if (out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                out.write(weather.dumpJson().toUtf8());
        };
        QObject::connect(&weather, &WeatherService::refreshFinished, &loop,
                         [&](bool) {
                             writeProbe(parser.value(weatherProbeOpt));
                             loop.quit();
                         });
        QObject::connect(&timeout, &QTimer::timeout, &loop, [&]() {
            writeProbe(parser.value(weatherProbeOpt));
            loop.quit();
        });
        timeout.start(25000);
        weather.refresh();
        loop.exec();
        return 0;
    }

    if (parser.isSet(searchProbeOpt)) {
        EverythingSearch search;
        const QString query = parser.value(searchQueryOpt);
        const QString file = parser.value(searchProbeOpt);
        auto writeProbe = [&]() {
            QJsonObject root;
            root.insert(QStringLiteral("query"), query);
            root.insert(QStringLiteral("available"), search.available());
            root.insert(QStringLiteral("status"), search.status());
            QJsonArray rows;
            for (const QVariant &v : search.fileResults()) {
                const QVariantMap m = v.toMap();
                QJsonObject row;
                row.insert(QStringLiteral("name"), m.value(QStringLiteral("name")).toString());
                row.insert(QStringLiteral("parent"), m.value(QStringLiteral("parent")).toString());
                row.insert(QStringLiteral("fullPath"), m.value(QStringLiteral("fullPath")).toString());
                row.insert(QStringLiteral("isDir"), m.value(QStringLiteral("isDir")).toBool());
                rows.append(row);
            }
            root.insert(QStringLiteral("results"), rows);
            QFile out(file);
            if (out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        };
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        bool armed = false;
        QObject::connect(&search, &EverythingSearch::stateChanged, &loop, [&]() {
            if (armed && !search.busy()) {
                writeProbe();
                loop.quit();
            }
        });
        QObject::connect(&timeout, &QTimer::timeout, &loop, [&]() {
            writeProbe();
            loop.quit();
        });
        search.searchFiles(query);
        armed = true;
        if (!search.busy()) {
            writeProbe();
            return 0;
        }
        timeout.start(4000);
        loop.exec();
        return 0;
    }

    if (parser.isSet(voiceTranscribeOpt)) {
        QString error;
        const QVariantMap result = VoiceService::transcribeWavForProbe(
            parser.value(voiceTranscribeOpt), true, &error);
        const QString out = parser.value(voiceProbeOutOpt);
        if (!out.isEmpty())
            writeJsonFile(out, QJsonObject::fromVariantMap(result));
        return error.isEmpty() ? 0 : 1;
    }

    if (parser.isSet(voiceInjectFileOpt)) {
        QFile file(parser.value(voiceInjectFileOpt));
        if (!file.open(QIODevice::ReadOnly))
            return 2;
        const QString text = QString::fromUtf8(file.readAll());
        if (parser.isSet(voiceInjectDelayOpt))
            QThread::msleep(parser.value(voiceInjectDelayOpt).toUInt());
        QString error;
        const bool ok = VoiceService::injectTextProbe(text, &error);
        const QString out = parser.value(voiceInjectOutOpt);
        if (!out.isEmpty()) {
            QJsonObject root;
            root.insert(QStringLiteral("ok"), ok);
            root.insert(QStringLiteral("error"), error);
            root.insert(QStringLiteral("chars"), text.size());
            writeJsonFile(out, root);
        }
        return ok ? 0 : 1;
    }

    const bool galleryOnly = parser.isSet(galleryOpt);
    const bool allowMultiple = parser.isSet(allowMultiOpt);

    if (parser.isSet(quitOpt)) {
        // Graceful remote quit: ask the running primary instance to shut down
        // (CaptureService finalizes an active recording on the way out) and
        // wait briefly for it to exit. Never starts a new shell instance.
        QLocalSocket probe;
        probe.connectToServer(QStringLiteral("Tender.SingleInstance"));
        if (!probe.waitForConnected(500))
            return 0;
        probe.write("quit\n");
        probe.flush();
        probe.waitForBytesWritten(500);
        probe.waitForDisconnected(10000);
        return 0;
    }

    QString openFolderPath;
    const bool openFolderRequested = parser.isSet(openFolderOpt);
    if (openFolderRequested) {
        const QString rawInput = parser.value(openFolderOpt);
        openFolderPath = FileManagerService::normalizeInputPath(rawInput);
        const bool exists = !openFolderPath.isEmpty()
            && (FileManagerService::isRecyclePath(openFolderPath) || QFileInfo::exists(openFolderPath));
        if (!exists) {
            fallbackExplorer(rawInput);
            return 3;
        }
    }

    QString feelOpenPath;
    if (parser.isSet(feelOpenOpt)) {
        feelOpenPath = FeelService::normalizePath(parser.value(feelOpenOpt));
    } else if (!galleryOnly && !allowMultiple && !parser.isSet(redirectProbeOpt)) {
        const QStringList pos = parser.positionalArguments();
        if (!pos.isEmpty() && pos.first().trimmed().length() > 0) {
            const QString candidate = FeelService::normalizePath(pos.first());
            if (!candidate.isEmpty() && QFileInfo::exists(candidate))
                feelOpenPath = candidate;
        }
    }

    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!allowMultiple && !galleryOnly) {
        QLocalSocket probe;
        probe.connectToServer(QStringLiteral("Tender.SingleInstance"));
        if (probe.waitForConnected(200)) {
            if (openFolderRequested) {
                const QString msg = QStringLiteral("open-folder:") + openFolderPath + QLatin1Char('\n');
                probe.write(msg.toUtf8());
            } else if (!feelOpenPath.isEmpty()) {
                const QString msg = QStringLiteral("feel-open:") + feelOpenPath + QLatin1Char('\n');
                probe.write(msg.toUtf8());
            } else if (parser.isSet(unlockContextOpt)) {
                QString msg = QStringLiteral("unlock:") + parser.value(unlockContextActionOpt)
                    + QLatin1Char('\n') + parser.value(unlockContextOpt) + QLatin1Char('\n');
                if (parser.isSet(unlockDestOpt))
                    msg += parser.value(unlockDestOpt) + QLatin1Char('\n');
                probe.write(msg.toUtf8());
            } else {
                probe.write("show\n");
            }
            probe.flush();
            probe.waitForBytesWritten(200);
            return 0;
        }
        QLocalServer::removeServer(QStringLiteral("Tender.SingleInstance"));
        server.listen(QStringLiteral("Tender.SingleInstance"));
    }

    auto *icons = new IconStore();

    Settings settings;
    AppRegistry registry(icons);
    WindowTracker tracker(icons);
    HotkeyHook hook(&settings);
    if (parser.isSet(probeOpt))
        hook.setProbeFile(parser.value(probeOpt));

    ShellController controller(&settings, &registry, &tracker, &hook, icons);
    IntendHttpServer intendServer(&settings, controller.awayService(), controller.lockService(),
                                  [&controller]() { controller.lockNow(); });
    if (parser.isSet(intendPortOpt)) {
        bool portOk = false;
        const int parsedPort = parser.value(intendPortOpt).toInt(&portOk);
        if (portOk && parsedPort >= 1 && parsedPort <= 65535)
            intendServer.setPortOverride(parsedPort);
        else
            qWarning("Tender intend: invalid --intend-port");
    }
    SystemStatus systemStatus;
    WeatherService weatherService(&settings);
    VoiceService voice(&settings);
    QObject::connect(&hook, &HotkeyHook::voiceTapped, &voice, [&voice, &controller]() {
        if (controller.lockService() && controller.lockService()->overlayVisible())
            return;
        voice.toggle();
    });
    QObject::connect(&hook, &HotkeyHook::voiceCancelTapped, &voice, &VoiceService::cancel);
    QObject::connect(&voice, &VoiceService::stateChanged, &hook, [&voice, &hook]() {
        hook.setVoiceActive(voice.state() == QStringLiteral("listening"));
    });
    QObject::connect(controller.lockService(), &LockService::overlayVisibleChanged, &voice,
                     [&voice, &controller]() {
                         if (controller.lockService() && controller.lockService()->overlayVisible())
                             voice.cancel();
                     });

    // Hardware volume keys: the low-level hook swallows the native key before
    // Windows handles it (no native OSD, no endpoint change), then Tender
    // applies the step and shows its own quick card. Mute only toggles the
    // endpoint so the taskbar glyph updates without a card.
    QObject::connect(&hook, &HotkeyHook::volumeUpTapped, &controller, [&controller, &systemStatus]() {
        systemStatus.stepVolume(2);
        if (!controller.lockService()->overlayVisible())
            controller.showQuickFlyout(QStringLiteral("volume"));
    });
    QObject::connect(&hook, &HotkeyHook::volumeDownTapped, &controller, [&controller, &systemStatus]() {
        systemStatus.stepVolume(-2);
        if (!controller.lockService()->overlayVisible())
            controller.showQuickFlyout(QStringLiteral("volume"));
    });
    QObject::connect(&hook, &HotkeyHook::muteTapped, &systemStatus, &SystemStatus::toggleMute);
    QObject::connect(&hook, &HotkeyHook::captureTapped, &controller, &ShellController::requestCapture);

    // Declared after the controller so QML windows are destroyed first.
    QQmlApplicationEngine engine;
    controller.setEngine(&engine);
    engine.addImageProvider(QStringLiteral("icon"), icons);
    engine.addImageProvider(QStringLiteral("intendqr"), new IntendQrProvider(&intendServer));
    engine.addImageProvider(QStringLiteral("feelthumb"), new FeelThumbProvider(256));
    engine.addImageProvider(QStringLiteral("lockbackground"), new LockBackgroundProvider());
    engine.addImageProvider(QStringLiteral("profileavatar"),
                            new ProfileAvatarProvider(controller.lockService()));
    engine.addImageProvider(QStringLiteral("capture"),
                            new CaptureImageProvider(controller.captureService()));
    engine.rootContext()->setContextProperty(QStringLiteral("App"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("Status"), &systemStatus);
    engine.rootContext()->setContextProperty(QStringLiteral("Weather"), &weatherService);
    engine.rootContext()->setContextProperty(QStringLiteral("Lock"), controller.lockService());
    engine.rootContext()->setContextProperty(QStringLiteral("Wallpaper"), controller.wallpaperService());
    engine.rootContext()->setContextProperty(QStringLiteral("Unlock"), controller.unlockService());
    engine.rootContext()->setContextProperty(QStringLiteral("Usage"), controller.usageService());
    engine.rootContext()->setContextProperty(QStringLiteral("File"), controller.fileManagerService());
    engine.rootContext()->setContextProperty(QStringLiteral("Picker"), controller.filePickerService());
    engine.rootContext()->setContextProperty(QStringLiteral("Transfer"), controller.transferService());
    engine.rootContext()->setContextProperty(QStringLiteral("Desktop"), controller.desktopIconService());
    engine.rootContext()->setContextProperty(QStringLiteral("Capture"), controller.captureService());
    engine.rootContext()->setContextProperty(QStringLiteral("Voice"), &voice);
    engine.rootContext()->setContextProperty(QStringLiteral("Nearby"), controller.nearbyService());
    engine.rootContext()->setContextProperty(QStringLiteral("Away"), controller.awayService());
    engine.rootContext()->setContextProperty(QStringLiteral("Intend"), &intendServer);
    engine.rootContext()->setContextProperty(QStringLiteral("Update"), controller.updateService());
    engine.rootContext()->setContextProperty(QStringLiteral("Feel"), controller.feelService());
    engine.rootContext()->setContextProperty(QStringLiteral("Clipboard"), controller.clipboardService());
    if (NearbyTransferService *nearby = controller.nearbyService()) {
        AwayService *away = controller.awayService();
        auto syncHotspotBusy = [nearby, away, &systemStatus]() {
            const bool nearbyBusy =
                nearby && nearby->busy() && nearby->role() == QStringLiteral("receive");
            const bool awayBusy =
                away && (away->enabled() || away->hotspotActive());
            systemStatus.setHotspotExternalBusy(nearbyBusy || awayBusy);
        };
        QObject::connect(nearby, &NearbyTransferService::activeChanged, &systemStatus,
                         [syncHotspotBusy]() { syncHotspotBusy(); });
        if (away) {
            QObject::connect(away, &AwayService::stateChanged, &systemStatus,
                             [syncHotspotBusy]() { syncHotspotBusy(); });
            QObject::connect(away, &AwayService::configChanged, &systemStatus,
                             [syncHotspotBusy]() { syncHotspotBusy(); });
        }
        QObject::connect(nearby, &NearbyTransferService::stateChanged, &systemStatus,
                         [nearby, away, &systemStatus]() {
                             if (nearby->state() == QStringLiteral("done")
                                 || nearby->state() == QStringLiteral("error")
                                 || nearby->state() == QStringLiteral("idle"))
                                 systemStatus.refreshHotspot();
                             if (away && (away->state() == QStringLiteral("stopped")
                                          || away->state() == QStringLiteral("error")))
                                 systemStatus.refreshHotspot();
                         });
        if (away) {
            QObject::connect(away, &AwayService::stateChanged, &systemStatus,
                             [away, &systemStatus]() {
                                 if (away->state() == QStringLiteral("stopped")
                                     || away->state() == QStringLiteral("listening"))
                                     systemStatus.refreshHotspot();
                             });
        }
    }

    if (!parser.isSet(noHookOpt))
        hook.install();

    const QByteArray shutdownTracePath = qgetenv("TENDER_SHUTDOWN_TRACE").trimmed();
    auto traceMain = [&shutdownTracePath](const QString &line) {
        if (shutdownTracePath.isEmpty())
            return;
        QFile f(QString::fromLocal8Bit(shutdownTracePath));
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            f.write((QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"))
                     + QStringLiteral(" [main] ") + line + QLatin1Char('\n'))
                        .toUtf8());
    };
    QObject::connect(&controller, &ShellController::quitRequested, &app,
                     [&controller, &app, &traceMain]() {
                         traceMain(QStringLiteral("quitRequested -> shutdown"));
                         controller.shutdown();
                         traceMain(QStringLiteral("shutdown done -> app.quit"));
                         app.quit();
                         traceMain(QStringLiteral("app.quit returned"));
                     });

    if (galleryOnly) {
        engine.loadFromModule(QStringLiteral("Tender"), QStringLiteral("Gallery"));
        if (engine.rootObjects().isEmpty())
            return 1;
        engine.loadFromModule(QStringLiteral("Tender"), QStringLiteral("ThemeBridge"));
        controller.initWindows(true);
    } else {
        for (const char *name : {"StartScreen", "Charms", "Switcher", "SnapAssistWindow", "Taskbar", "Flyout", "TrayMenu", "NotificationToast", "NotificationCenter", "RunWindow", "ClipboardPanel", "PageWindow", "LockOverlay", "LockScreenWindow", "UnlockWindow", "AvatarCropWindow", "StandbyWindow", "FilePickerWindow", "TransferWindow", "DesktopLayer", "DragOverlay", "SnapPreview", "CaptureOverlay", "VoiceHud", "MagnifierOverlay"})
            engine.loadFromModule(QStringLiteral("Tender"), QString::fromLatin1(name));
        if (engine.rootObjects().isEmpty()) {
            qWarning("Tender: failed to load QML windows");
            return 1;
        }
        engine.loadFromModule(QStringLiteral("Tender"), QStringLiteral("ThemeBridge"));
        controller.initWindows(false);
        for (QObject *obj : engine.rootObjects()) {
            if (auto *win = qobject_cast<QQuickWindow *>(obj)) {
                if (win->objectName() == QStringLiteral("voiceHudWindow"))
                    voice.setHudWindow(win);
            }
        }
        controller.setNoFolderRedirect(parser.isSet(noFolderRedirectOpt)
                                       || parser.isSet(redirectProbeOpt));
        controller.setNoDesktopLayer(parser.isSet(noDesktopLayerOpt));
        const bool cursorApplyTest = parser.isSet(cursorApplyTestOpt) && parser.isSet(allowMultiOpt);
        const bool cursorScratch = parser.isSet(allowMultiOpt) || parser.isSet(noHookOpt);
        const bool cursorNoApply = parser.isSet(noCursorLayerOpt)
            || (cursorScratch && !cursorApplyTest);
        controller.setCursorLayerOptions(cursorNoApply, cursorApplyTest);

        // Windows logoff/shutdown: WM_QUERYENDSESSION/WM_ENDSESSION surface as
        // QGuiApplication session signals; drop the HKCU folder verb override
        // before the session ends so opening a folder without Tender stays native.
        QObject::connect(&app, &QGuiApplication::commitDataRequest, &controller,
                         [&controller](QSessionManager &) {
                             controller.restoreFolderAssociationForExit();
                         },
                         Qt::DirectConnection);
        QObject::connect(&app, &QGuiApplication::saveStateRequest, &controller,
                         [&controller](QSessionManager &) {
                             controller.restoreFolderAssociationForExit();
                         },
                         Qt::DirectConnection);
        QObject::connect(&app, &QCoreApplication::aboutToQuit, &intendServer,
                         [&intendServer]() { intendServer.stop(); });
        QObject::connect(&app, &QCoreApplication::aboutToQuit, &controller,
                         [&controller]() { controller.shutdown(); });

        QObject::connect(&server, &QLocalServer::newConnection, &controller, [&server, &controller]() {
            while (QLocalSocket *sock = server.nextPendingConnection()) {
                sock->waitForReadyRead(150);
                const QString cmd = QString::fromUtf8(sock->readAll()).trimmed();
                controller.handleSecondInstance(cmd);
                sock->deleteLater();
            }
        });

        controller.start(!parser.isSet(noHookOpt));
        if (intendServer.enabled())
            intendServer.start();
        const QString pickerIpcName = parser.isSet(pickerIpcNameOpt)
            ? parser.value(pickerIpcNameOpt).trimmed()
            : ((!allowMultiple && !galleryOnly) ? QStringLiteral("Tender.Picker.v1")
                                                : QString());
        if (!pickerIpcName.isEmpty()) {
            QString ipcError;
            if (!controller.startPickerIpc(pickerIpcName, &ipcError))
                qWarning("Tender picker IPC listen failed: %s", qPrintable(ipcError));
        }
        QObject::connect(&systemStatus, &SystemStatus::batteryChanged, &controller,
                         [&controller, &systemStatus]() {
                             controller.updateBatteryState(systemStatus.batteryPresent(),
                                                           systemStatus.batteryAcConnected(),
                                                           systemStatus.batteryCharging(),
                                                           systemStatus.batteryPercent());
                         });
        systemStatus.start();
        controller.updateBatteryState(systemStatus.batteryPresent(),
                                      systemStatus.batteryAcConnected(),
                                      systemStatus.batteryCharging(),
                                      systemStatus.batteryPercent());
        weatherService.start();
        registry.reloadAsync();

        if (parser.isSet(showStartOpt))
            controller.showStart();
        if (parser.isSet(showClipboardOpt))
            controller.showClipboardPanel();
        if (parser.isSet(startCloseProbeOpt)) {
            const QString probeFile = parser.value(startCloseProbeOpt);
            QTimer::singleShot(900, &app, [&controller, &app, probeFile]() {
                QQuickWindow *win = controller.findQmlWindow(QStringLiteral("startWindow"));
                QObject *root = win ? win->findChild<QObject *>(QStringLiteral("startRoot")) : nullptr;
                QJsonObject result;
                result.insert(QStringLiteral("windowFound"), win != nullptr);
                result.insert(QStringLiteral("rootFound"), root != nullptr);
                const qreal opacityBefore = root ? root->property("opacity").toReal() : -1.0;
                const qreal scaleBefore = root ? root->property("scale").toReal() : -1.0;
                result.insert(QStringLiteral("opacityBefore"), opacityBefore);
                result.insert(QStringLiteral("scaleBefore"), scaleBefore);
                result.insert(QStringLiteral("visibleBefore"), win && win->isVisible());
                controller.hideStartAnimated(false);
                result.insert(QStringLiteral("closingImmediately"), controller.startClosing());
                auto *timer = new QTimer(&app);
                auto *elapsed = new QElapsedTimer();
                elapsed->start();
                qreal minOpacity = opacityBefore;
                qreal minScale = scaleBefore;
                bool sawMid = false;
                auto finish = [&app](QTimer *t, QElapsedTimer *e, const QJsonObject &obj,
                                     const QString &file) {
                    t->stop();
                    writeJsonFile(file, obj);
                    delete e;
                    t->deleteLater();
                };
                QObject::connect(timer, &QTimer::timeout, &app,
                                 [timer, elapsed, win, root, result, probeFile, &controller,
                                  minOpacity, minScale, sawMid, finish]() mutable {
                    const bool visible = win && win->isVisible();
                    if (visible && root) {
                        const qreal op = root->property("opacity").toReal();
                        const qreal sc = root->property("scale").toReal();
                        minOpacity = qMin(minOpacity, op);
                        minScale = qMin(minScale, sc);
                        if (op > 0.001 && op < 0.999)
                            sawMid = true;
                    }
                    if (!visible || elapsed->elapsed() >= 1500) {
                        QJsonObject out = result;
                        out.insert(QStringLiteral("hidden"), !visible);
                        out.insert(QStringLiteral("hiddenAfterMs"), elapsed->elapsed());
                        out.insert(QStringLiteral("minOpacity"), minOpacity);
                        out.insert(QStringLiteral("minScale"), minScale);
                        out.insert(QStringLiteral("sawMidTransition"), sawMid);
                        finish(timer, elapsed, out, probeFile);
                    }
                });
                timer->start(10);
            });
        }
        if (parser.isSet(showCharmsOpt))
            controller.showCharms();
        if (parser.isSet(switcherOpt))
            controller.showSwitcher(parser.value(switcherOpt), false);
        if (parser.isSet(settingsSectionOpt) && !parser.value(settingsSectionOpt).isEmpty())
            controller.setSettingsSection(parser.value(settingsSectionOpt));
        if (parser.isSet(pageOpt))
            controller.openPage(parser.value(pageOpt));
        if (parser.isSet(feelSectionOpt) && controller.feelService())
            controller.feelService()->setInitialSection(parser.value(feelSectionOpt));
        if (!feelOpenPath.isEmpty())
            controller.openFeel(feelOpenPath);
        if (parser.isSet(feelSelectionOpt) && controller.feelService())
            controller.feelService()->setSelectionMode(true);
        if (parser.isSet(dragOverlayProbeOpt)) {
            const QString act = parser.value(dragOverlayProbeOpt).trimmed().toLower();
            controller.beginExternalDragHint(QStringLiteral("桌面"), act.isEmpty() ? QStringLiteral("copy") : act);
        }
        if (parser.isSet(showFileWindowOpt))
            controller.openFileWindow(parser.isSet(filePathOpt) ? parser.value(filePathOpt) : QString());
        if (parser.isSet(showPickerOpt))
            controller.openPicker(parser.value(showPickerOpt),
                                  parser.isSet(pickerFilterOpt) ? parser.value(pickerFilterOpt)
                                                                : QString(),
                                  parser.isSet(pickerPathOpt) ? parser.value(pickerPathOpt)
                                                              : QString(),
                                  parser.isSet(pickerRequesterOpt)
                                      ? parser.value(pickerRequesterOpt) : QString(),
                                  parser.isSet(pickerNameOpt) ? parser.value(pickerNameOpt)
                                                              : QString());
        if (parser.isSet(showTransferOpt))
            controller.seedDemoTransfer();
        if (openFolderRequested)
            controller.openFileWindow(openFolderPath);
        if (parser.isSet(redirectProbeOpt)) {
            const QString target = parser.isSet(filePathOpt)
                ? parser.value(filePathOpt)
                : (parser.positionalArguments().isEmpty()
                       ? QString() : parser.positionalArguments().first());
            controller.runRedirectProbe(target, parser.value(redirectProbeOpt));
        }
        if (parser.isSet(showFlyoutOpt))
            controller.toggleFlyout(parser.value(showFlyoutOpt));
        if (parser.isSet(showMenuOpt)) {
            const QRect g = controller.primaryGeometryPublic();
            controller.showContextMenu(parser.value(showMenuOpt), QString(), g.x() + g.width() - 120, g.y() + g.height() - 60);
        }
        if (parser.isSet(showTrayOverflowOpt))
            controller.toggleTrayOverflowSync();
        if (parser.isSet(showDesktopOpt))
            controller.showDesktopForCli();
        if (parser.isSet(desktopPageOpt))
            controller.desktopPageGo(parser.value(desktopPageOpt).toInt());
        if (parser.isSet(showNotificationOpt))
            controller.showTestNotification();
        if (parser.isSet(batterySimulateOpt))
            controller.showBatterySimulation(parser.value(batterySimulateOpt).toInt());
        if (parser.isSet(showNotificationCenterOpt))
            controller.showNotificationCenter();
        if (parser.isSet(showRunOpt))
            controller.showRun(parser.value(runQueryOpt));
        if (parser.isSet(voiceStartWavOpt))
            voice.startWithWavForProbe(parser.value(voiceStartWavOpt));
        else if (parser.isSet(voiceStartOpt))
            voice.start();
        if (parser.isSet(lockTestOpt)) {
            const QString pidText = parser.value(lockTestPidOpt);
            bool pidOk = false;
            const int pid = pidText.toInt(&pidOk);
            controller.lockService()->simulateTarget(parser.value(lockTestOpt), pidOk ? pid : 0);
        }
        if (parser.isSet(lockPreviewOpt))
            controller.lockService()->previewOverlay(parser.value(lockPreviewNameOpt));
        if (parser.isSet(lockScreenPreviewOpt))
            controller.lockService()->previewIdleLock();
        if (parser.isSet(lockScreenRevealOpt))
            controller.lockService()->revealLockScreen();
        if (parser.isSet(magnifierDemoOpt) && controller.magnifierService()) {
            const int ms = parser.value(magnifierDemoOpt).toInt();
            QTimer::singleShot(150, &controller, [&controller, ms]() {
                if (controller.magnifierService())
                    controller.magnifierService()->previewShow(ms);
            });
        }
        if (parser.isSet(unlockContextOpt))
            controller.openUnlockForPath(parser.value(unlockContextOpt),
                                         parser.value(unlockContextActionOpt),
                                         parser.isSet(unlockDestOpt)
                                             ? parser.value(unlockDestOpt)
                                             : QString());
        if (parser.isSet(avatarCropOpt))
            controller.openAvatarCrop(parser.value(avatarCropOpt));

        if (parser.isSet(captureCountdownMsOpt) && controller.captureService())
            controller.captureService()->setCountdownMs(parser.value(captureCountdownMsOpt).toInt());

        if (parser.isSet(captureProbeFileOpt) && controller.captureService()) {
            const QString probeFile = parser.value(captureProbeFileOpt);
            CaptureService *cap = controller.captureService();
            auto writeProbe = [cap, probeFile, &controller]() {
                QJsonObject root;
                root.insert(QStringLiteral("state"), cap->state());
                root.insert(QStringLiteral("mode"), cap->mode());
                root.insert(QStringLiteral("selectMode"), cap->selectMode());
                root.insert(QStringLiteral("activeTool"), cap->activeTool());
                const QRect sel = cap->selection();
                QJsonObject selObj;
                selObj.insert(QStringLiteral("x"), sel.x());
                selObj.insert(QStringLiteral("y"), sel.y());
                selObj.insert(QStringLiteral("w"), sel.width());
                selObj.insert(QStringLiteral("h"), sel.height());
                root.insert(QStringLiteral("selection"), selObj);
                root.insert(QStringLiteral("toastVisible"), cap->toastVisible());
                root.insert(QStringLiteral("toastText"), cap->toastText());
                root.insert(QStringLiteral("toastFolder"), cap->toastFolder());
                root.insert(QStringLiteral("toastFileName"), cap->toastFileName());
                root.insert(QStringLiteral("toastError"), cap->toastError());
                root.insert(QStringLiteral("nestedCapture"), cap->recordingNested());
                root.insert(QStringLiteral("ocrBusy"), cap->ocrBusy());
                root.insert(QStringLiteral("ocrText"), cap->ocrText());
                root.insert(QStringLiteral("ocrError"), cap->ocrError());
                const QPoint recordBarPos = cap->recordBarPos();
                root.insert(QStringLiteral("recordBarPosSaved"),
                            recordBarPos.x() > -90000 && recordBarPos.y() > -90000);
                const QPoint topBarPos = cap->topBarPos();
                root.insert(QStringLiteral("topBarPosSaved"),
                            topBarPos.x() > -90000 && topBarPos.y() > -90000);
                root.insert(QStringLiteral("scrollStep"), cap->scrollStep());
                root.insert(QStringLiteral("scrollHeight"), cap->scrollHeight());
                QJsonArray winTitles;
                const QVariantList capWindows = cap->windowList();
                for (const QVariant &value : capWindows) {
                    const QVariantMap m = value.toMap();
                    winTitles.append(m.value(QStringLiteral("process")).toString()
                                     + QStringLiteral("|")
                                     + m.value(QStringLiteral("title")).toString());
                }
                root.insert(QStringLiteral("windowTitles"), winTitles);
                if (QQuickWindow *toastWin = controller.findQmlWindow(QStringLiteral("notificationToastWindow")))
                    root.insert(QStringLiteral("toastWindowVisible"), toastWin->isVisible());
                if (QQuickWindow *fr = controller.findQmlWindow(QStringLiteral("captureFrameWindow"))) {
                    QJsonObject frameObj;
                    frameObj.insert(QStringLiteral("x"), fr->x());
                    frameObj.insert(QStringLiteral("y"), fr->y());
                    frameObj.insert(QStringLiteral("w"), fr->width());
                    frameObj.insert(QStringLiteral("h"), fr->height());
                    frameObj.insert(QStringLiteral("visible"), fr->isVisible());
                    root.insert(QStringLiteral("frame"), frameObj);
                }
                if (QQuickWindow *ov = controller.findQmlWindow(QStringLiteral("captureOverlayWindow"))) {
                    QJsonObject overlayObj;
                    overlayObj.insert(QStringLiteral("x"), ov->x());
                    overlayObj.insert(QStringLiteral("y"), ov->y());
                    overlayObj.insert(QStringLiteral("w"), ov->width());
                    overlayObj.insert(QStringLiteral("h"), ov->height());
                    overlayObj.insert(QStringLiteral("visible"), ov->isVisible());
                    root.insert(QStringLiteral("overlay"), overlayObj);
                    root.insert(QStringLiteral("popover"), ov->property("popover").toString());
                    root.insert(QStringLiteral("textEditing"), ov->property("textEditing").toBool());
                    root.insert(QStringLiteral("recording"), ov->property("isRecording").toBool());
                    root.insert(QStringLiteral("windowDropdownOpen"),
                                ov->property("windowDropdownOpen").toBool());
                    root.insert(QStringLiteral("discardConfirmOpen"),
                                ov->property("discardConfirmOpen").toBool());
                    if (QObject *dc = ov->findChild<QObject *>(
                            QStringLiteral("captureDiscardConfirm"))) {
                        QJsonObject dcObj;
                        dcObj.insert(QStringLiteral("x"), dc->property("x").toDouble());
                        dcObj.insert(QStringLiteral("y"), dc->property("y").toDouble());
                        dcObj.insert(QStringLiteral("w"), dc->property("width").toDouble());
                        dcObj.insert(QStringLiteral("h"), dc->property("height").toDouble());
                        dcObj.insert(QStringLiteral("visible"), dc->property("visible").toBool());
                        root.insert(QStringLiteral("discardConfirm"), dcObj);
                    }
                    QObject *focusObj = QGuiApplication::focusObject();
                    root.insert(QStringLiteral("focusObject"),
                                focusObj ? focusObj->objectName() : QString());
                    if (QObject *bar = ov->findChild<QObject *>(QStringLiteral("captureEditorBar"))) {
                        QJsonObject barObj;
                        barObj.insert(QStringLiteral("x"), bar->property("x").toDouble());
                        barObj.insert(QStringLiteral("y"), bar->property("y").toDouble());
                        barObj.insert(QStringLiteral("w"), bar->property("width").toDouble());
                        barObj.insert(QStringLiteral("h"), bar->property("height").toDouble());
                        barObj.insert(QStringLiteral("visible"), bar->property("visible").toBool());
                        root.insert(QStringLiteral("editorBar"), barObj);
                    }
                    if (QObject *rec = ov->findChild<QObject *>(QStringLiteral("captureRecBar"))) {
                        QJsonObject recObj;
                        recObj.insert(QStringLiteral("x"), rec->property("x").toDouble());
                        recObj.insert(QStringLiteral("y"), rec->property("y").toDouble());
                        recObj.insert(QStringLiteral("w"), rec->property("width").toDouble());
                        recObj.insert(QStringLiteral("h"), rec->property("height").toDouble());
                        recObj.insert(QStringLiteral("visible"), rec->property("visible").toBool());
                        root.insert(QStringLiteral("recBar"), recObj);
                    }
                    if (QObject *top = ov->findChild<QObject *>(QStringLiteral("captureTopBar"))) {
                        QJsonObject topObj;
                        topObj.insert(QStringLiteral("x"), top->property("x").toDouble());
                        topObj.insert(QStringLiteral("y"), top->property("y").toDouble());
                        topObj.insert(QStringLiteral("w"), top->property("width").toDouble());
                        topObj.insert(QStringLiteral("h"), top->property("height").toDouble());
                        topObj.insert(QStringLiteral("visible"), top->property("visible").toBool());
                        root.insert(QStringLiteral("topBar"), topObj);
                    }
                    if (QObject *sb = ov->findChild<QObject *>(QStringLiteral("captureScrollBar"))) {
                        QJsonObject sbObj;
                        sbObj.insert(QStringLiteral("x"), sb->property("x").toDouble());
                        sbObj.insert(QStringLiteral("y"), sb->property("y").toDouble());
                        sbObj.insert(QStringLiteral("w"), sb->property("width").toDouble());
                        sbObj.insert(QStringLiteral("h"), sb->property("height").toDouble());
                        sbObj.insert(QStringLiteral("visible"), sb->property("visible").toBool());
                        root.insert(QStringLiteral("scrollBar"), sbObj);
                    }
                    root.insert(QStringLiteral("scrollShrunk"),
                                ov->property("scrollShrunk").toBool());
                }
                root.insert(QStringLiteral("timestamp"),
                            QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
                writeJsonFile(probeFile, root);
            };
            QObject::connect(cap, &CaptureService::stateChanged, &controller, writeProbe);
            QObject::connect(cap, &CaptureService::selectionChanged, &controller, writeProbe);
            QObject::connect(cap, &CaptureService::toastChanged, &controller, writeProbe);
            QObject::connect(cap, &CaptureService::scrollChanged, &controller, writeProbe);
            auto *probeTimer = new QTimer(&controller);
            probeTimer->setInterval(150);
            QObject::connect(probeTimer, &QTimer::timeout, &controller, writeProbe);
            probeTimer->start();
            writeProbe();
        }

        if (parser.isSet(captureNowOpt))
            controller.requestCapture(false);

        if (parser.isSet(captureScrollRectOpt) && controller.captureService()) {
            CaptureService *cap = controller.captureService();
            const QStringList parts =
                parser.value(captureScrollRectOpt).split(QLatin1Char(','));
            if (parts.size() == 4) {
                const QRect rect(parts.at(0).toInt(), parts.at(1).toInt(),
                                 parts.at(2).toInt(), parts.at(3).toInt());
                controller.requestCapture(false);
                auto *boot = new QTimer(&controller);
                boot->setInterval(100);
                QObject::connect(boot, &QTimer::timeout, &controller,
                                 [cap, rect, boot, tries = 0]() mutable {
                    if (cap->state() != QStringLiteral("selecting")) {
                        if (++tries > 50)
                            boot->stop();
                        return;
                    }
                    boot->stop();
                    boot->deleteLater();
                    cap->setMode(QStringLiteral("scroll"));
                    cap->rectPicked(rect.x(), rect.y(), rect.width(), rect.height());
                    cap->confirmSelection();
                });
                boot->start();
            }
        }

        if (parser.isSet(captureRebeginOpt)) {
            const int rebeginMs = qMax(50, parser.value(captureRebeginOpt).toInt());
            QTimer::singleShot(rebeginMs, &controller,
                               [&controller]() { controller.requestCapture(false); });
        }

        if (parser.isSet(capturePreviewOpt)) {
            const QString mode = parser.value(capturePreviewOpt);
            QImage bg;
            if (parser.isSet(capturePreviewFileOpt))
                bg = QImage(parser.value(capturePreviewFileOpt));
            if (bg.isNull()) {
                bg = QImage(1280, 800, QImage::Format_RGB32);
                QPainter painter(&bg);
                QLinearGradient grad(0, 0, bg.width(), bg.height());
                grad.setColorAt(0.0, QColor("#1E3A5F"));
                grad.setColorAt(0.5, QColor("#3A2B5F"));
                grad.setColorAt(1.0, QColor("#5F2B4A"));
                painter.fillRect(bg.rect(), grad);
                painter.setPen(QColor("#FFFFFF"));
                QFont font = painter.font();
                font.setPixelSize(44);
                font.setWeight(QFont::DemiBold);
                painter.setFont(font);
                painter.drawText(QRect(0, 220, bg.width(), 80), Qt::AlignCenter,
                                 QStringLiteral("Tender Capture Preview"));
                font.setPixelSize(22);
                font.setWeight(QFont::Normal);
                painter.setFont(font);
                painter.drawText(QRect(0, 310, bg.width(), 60), Qt::AlignCenter,
                                 QStringLiteral("合成测试背景 · 截屏 / 录屏 / OCR"));
                painter.end();
            }
            controller.beginCapturePreview(mode, bg);
            CaptureService *cap = controller.captureService();
            if (cap) {
                const QString previewState = parser.isSet(capturePreviewStateOpt)
                    ? parser.value(capturePreviewStateOpt) : QStringLiteral("selecting");
                double sx = 0, sy = 0, sw = 0, sh = 0;
                if (parser.isSet(capturePreviewSelectionOpt)) {
                    const QStringList parts = parser.value(capturePreviewSelectionOpt)
                                                  .split(QLatin1Char(','));
                    if (parts.size() == 4) {
                        sx = parts.at(0).toDouble();
                        sy = parts.at(1).toDouble();
                        sw = parts.at(2).toDouble();
                        sh = parts.at(3).toDouble();
                    }
                } else if (previewState == QStringLiteral("editing")
                           || previewState == QStringLiteral("recording")) {
                    sx = 320;
                    sy = 160;
                    sw = 640;
                    sh = 360;
                }
                const QString tool = parser.isSet(capturePreviewToolOpt)
                    ? parser.value(capturePreviewToolOpt) : QString();
                const QString popover = parser.isSet(capturePreviewPopoverOpt)
                    ? parser.value(capturePreviewPopoverOpt) : QString();
                const int popoverDelay = parser.isSet(capturePreviewPopoverDelayOpt)
                    ? parser.value(capturePreviewPopoverDelayOpt).toInt() : 0;
                cap->debugPreviewSetup(previewState, sx, sy, sw, sh, tool,
                                       popoverDelay > 0 ? QString() : popover);
                if (!popover.isEmpty() && popoverDelay > 0) {
                    QTimer::singleShot(popoverDelay, &controller,
                                       [cap, popover]() { cap->setPreviewPopover(popover); });
                }
                if (parser.isSet(capturePreviewKeyOpt)) {
                    const QStringList keyNames = parser.values(capturePreviewKeyOpt);
                    const QStringList delayStrs = parser.values(capturePreviewKeyDelayOpt);
                    int prevDelay = 0;
                    for (int ki = 0; ki < keyNames.size(); ++ki) {
                        const QString keyName = keyNames.at(ki);
                        Qt::Key key = Qt::Key_unknown;
                        if (keyName.compare(QStringLiteral("Escape"), Qt::CaseInsensitive) == 0)
                            key = Qt::Key_Escape;
                        else if (keyName.compare(QStringLiteral("Return"), Qt::CaseInsensitive) == 0
                                 || keyName.compare(QStringLiteral("Enter"), Qt::CaseInsensitive) == 0)
                            key = Qt::Key_Return;
                        else if (keyName.compare(QStringLiteral("Tab"), Qt::CaseInsensitive) == 0)
                            key = Qt::Key_Tab;
                        else if (keyName.size() == 1 && keyName.at(0).isLetter())
                            key = static_cast<Qt::Key>(keyName.at(0).toUpper().unicode());
                        if (key == Qt::Key_unknown)
                            continue;
                        const int keyDelay = ki < delayStrs.size()
                            ? qMax(0, delayStrs.at(ki).toInt())
                            : (ki == 0 ? 350 : prevDelay + 500);
                        prevDelay = keyDelay;
                        QTimer::singleShot(keyDelay, &controller, [&controller, key]() {
                            QQuickWindow *ov = controller.findQmlWindow(
                                QStringLiteral("captureOverlayWindow"));
                            if (!ov)
                                return;
                            if (auto *root = qobject_cast<QQuickItem *>(ov->findChild<QObject *>(
                                    QStringLiteral("captureRootItem"))))
                                root->forceActiveFocus();
                            QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
                            QCoreApplication::sendEvent(ov, &press);
                            QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
                            QCoreApplication::sendEvent(ov, &release);
                        });
                    }
                }
            }
        }
    }

    if (parser.isSet(grabWindowOpt) && parser.isSet(grabFileOpt)) {
        const QString winName = parser.value(grabWindowOpt);
        const QString file = parser.value(grabFileOpt);
        const int delay = parser.isSet(grabDelayOpt) ? parser.value(grabDelayOpt).toInt() : 1200;
        QTimer::singleShot(delay > 0 ? delay : 500, &app,
                           [&controller, &engine, &app, winName, file]() {
            QQuickWindow *target = controller.findQmlWindow(winName);
            if (target) {
                const QImage img = target->grabWindow();
                if (!img.isNull())
                    img.save(file);
            }
            controller.shutdown();
            app.quit();
        });
    }

    if (parser.isSet(quitAfterOpt)) {
        const int ms = parser.value(quitAfterOpt).toInt();
        QTimer::singleShot(ms > 0 ? ms : 2000, &app, [&controller, &app]() {
            controller.shutdown();
            app.quit();
        });
    }

    const int rc = app.exec();
    traceMain(QStringLiteral("exec returned"));
    controller.shutdown();
    traceMain(QStringLiteral("final shutdown done"));
    CoUninitialize();
    traceMain(QStringLiteral("main returning (engine/controller/server teardown next)"));
    return rc;
}
