#include "core/AppRegistry.h"
#include "core/ContextMenuHost.h"
#include "core/DesktopIconService.h"
#include "core/DesktopShellHost.h"
#include "core/EverythingSearch.h"
#include "core/FaceEngine.h"
#include "core/FileContextMenuClient.h"
#include "core/FileManagerService.h"
#include "core/FilePickerService.h"
#include "core/FileTransferService.h"
#include "core/FolderAssociation.h"
#include "core/IconProvider.h"
#include "core/LockService.h"
#include "core/NearbyTransferService.h"
#include "core/AwayService.h"
#include "core/UnlockService.h"
#include "core/UsageService.h"
#include "core/WallpaperService.h"
#include "core/NotificationService.h"
#include "core/RunService.h"
#include "core/Settings.h"
#include "core/SystemStatus.h"
#include "core/TaskManagerService.h"
#include "core/WindowRaise.h"
#include "core/TrayProbe.h"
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
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QSessionManager>
#include <QQmlContext>
#include <QThread>
#include <QTimer>

namespace {

bool writeJsonFile(const QString &path, const QJsonObject &object)
{
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;
    return out.write(QJsonDocument(object).toJson(QJsonDocument::Indented)) >= 0;
}

} // namespace

int main(int argc, char **argv)
{
    // M2 helper subprocess: run headless before creating any GUI/event state.
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--context-menu-host") == 0)
            return ContextMenuHost::runCli();
    }

    QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    QCoreApplication::setApplicationName(QStringLiteral("Tender"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.2.0"));
    QCoreApplication::setOrganizationName(QStringLiteral("Tender"));

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Tender — Windows 11 expressive shell"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption restoreOpt(QStringLiteral("restore-taskbar"),
                                  QStringLiteral("Restore the Windows taskbar and exit"));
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
                               QStringLiteral("Show page on launch (settings|taskmgr|states|lock|dyn|usage|help|nearby)"),
                               QStringLiteral("page"));
    QCommandLineOption openFolderOpt(QStringLiteral("open-folder"),
                                     QStringLiteral("Open a folder in the Tender file window"),
                                     QStringLiteral("path"));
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
                                     QStringLiteral("Destination directory or new name for --unlock-action"),
                                     QStringLiteral("dest"));
    QCommandLineOption unlockAllowSystemOpt(QStringLiteral("unlock-allow-system"),
                                            QStringLiteral("Allow deleting under system directories"));
    QCommandLineOption unlockContextOpt(QStringLiteral("unlock-context"),
                                        QStringLiteral("Open the file unlock window for a path"),
                                        QStringLiteral("path"));
    QCommandLineOption unlockContextActionOpt(QStringLiteral("unlock-action-hint"),
                                              QStringLiteral("Action hint for --unlock-context (move|delete|rename)"),
                                              QStringLiteral("action"));
    QCommandLineOption unlockScheduleOpt(QStringLiteral("unlock-schedule"),
                                         QStringLiteral("Internal elevated helper: queue manifest entries for reboot"),
                                         QStringLiteral("manifest"));
    QCommandLineOption unlockLogOpt(QStringLiteral("unlock-log"),
                                    QStringLiteral("Log path for --unlock-schedule"),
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

    parser.addOptions({restoreOpt, restoreDesktopOpt, desktopProbeOpt, showDesktopOpt,
                       desktopPageOpt, noDesktopLayerOpt, restoreNotifyOpt, restoreBannersOpt, notifyProbeOpt,
                       showNotificationOpt,
                       showNotificationCenterOpt,
                       showRunOpt, runQueryOpt, runProbeOpt, runExecuteOpt,
                       taskProbeOpt, taskEndOpt,
                       galleryOpt, showStartOpt, showCharmsOpt, switcherOpt,
                       pageOpt, probeOpt, noHookOpt, quitAfterOpt, allowMultiOpt,
                       openFolderOpt, showFileWindowOpt, filePathOpt, fileProbeOpt,
                       fileContextProbeOpt, folderAssocProbeOpt, applyFolderAssocOpt,
                       restoreFolderAssocOpt, redirectProbeOpt, noFolderRedirectOpt,
                       pickerProbeOpt, showPickerOpt, pickerFilterOpt, pickerPathOpt,
                       pickerRequesterOpt,
                       showTransferOpt, transferProbeOpt, conflictProbeOpt, conflictProbeOutOpt,
                       grabWindowOpt, grabFileOpt, grabDelayOpt, statusProbeOpt, usageProbeOpt, weatherProbeOpt,
                       searchProbeOpt, searchQueryOpt,
                       showFlyoutOpt, showMenuOpt, showTrayOverflowOpt, trayProbeOpt,
                       trayActionProbeOpt,
                       lockPreviewOpt, lockPreviewNameOpt, lockTestOpt, lockTestPidOpt,
                       faceProbeImageOpt, faceProbeImage2Opt, faceProbeOutOpt,
                       unlockScanOpt, unlockScanOutOpt, unlockActionOpt, unlockPathOpt,
                       unlockDestOpt, unlockAllowSystemOpt, unlockScheduleOpt, unlockLogOpt,
                       unlockContextOpt, unlockContextActionOpt,
                       dynApplyOpt, dynCropOpt, dynProbeOpt, dynSecondsOpt,
                       dragOverlayProbeOpt, launchProbeOpt});
                       nearbyHostOpt, nearbyDirOpt, nearbySecondsOpt, nearbyAutoAcceptOpt,
                       nearbySendOpt, nearbyDeviceOpt, nearbyAutoConfirmOpt, nearbyProbeOpt,
                       nearbyFailAtOpt, nearbyLoopbackOpt, nearbyLoopbackMbOpt,
                       nearbyLoopbackInterruptOpt});
    parser.addOptions({awayProbeOpt, awayListenOpt, awayRequestOpt, awayTextOpt, awayHostOpt,
                       awaySecondsOpt, awayDirOpt, awayPortOpt, awayFakeLlmOpt, awaySendOpt});
    parser.process(app);

    if (parser.isSet(restoreOpt)) {
        NativeTaskbar::restore();
        return 0;
    }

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
            const AwayService::CliResult result =
                AwayService::runListenCli(dir, seconds, fake, probeOut, port);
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
        const AwayService::CliResult result = AwayService::runRequestCli(
            parser.value(awayRequestOpt), parser.value(awayTextOpt), host, seconds, fake, probeOut,
            sendFiles, port);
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

    const bool galleryOnly = parser.isSet(galleryOpt);
    const bool allowMultiple = parser.isSet(allowMultiOpt);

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

    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!allowMultiple && !galleryOnly) {
        QLocalSocket probe;
        probe.connectToServer(QStringLiteral("Tender.SingleInstance"));
        if (probe.waitForConnected(200)) {
            if (openFolderRequested) {
                const QString msg = QStringLiteral("open-folder:") + openFolderPath + QLatin1Char('\n');
                probe.write(msg.toUtf8());
            } else if (parser.isSet(unlockContextOpt)) {
                const QString msg = QStringLiteral("unlock:") + parser.value(unlockContextActionOpt)
                    + QLatin1Char('\n') + parser.value(unlockContextOpt) + QLatin1Char('\n');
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
    SystemStatus systemStatus;
    WeatherService weatherService(&settings);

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

    // Declared after the controller so QML windows are destroyed first.
    QQmlApplicationEngine engine;
    controller.setEngine(&engine);
    engine.addImageProvider(QStringLiteral("icon"), icons);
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
    engine.rootContext()->setContextProperty(QStringLiteral("Nearby"), controller.nearbyService());
    engine.rootContext()->setContextProperty(QStringLiteral("Away"), controller.awayService());
    if (NearbyTransferService *nearby = controller.nearbyService()) {
        QObject::connect(nearby, &NearbyTransferService::activeChanged, &systemStatus,
                         [nearby, &systemStatus]() {
                             systemStatus.setHotspotExternalBusy(
                                 nearby->busy() && nearby->role() == QStringLiteral("receive"));
                         });
        QObject::connect(nearby, &NearbyTransferService::stateChanged, &systemStatus,
                         [nearby, &systemStatus]() {
                             if (nearby->state() == QStringLiteral("done")
                                 || nearby->state() == QStringLiteral("error")
                                 || nearby->state() == QStringLiteral("idle"))
                                 systemStatus.refreshHotspot();
                         });
    }

    if (!parser.isSet(noHookOpt))
        hook.install();

    QObject::connect(&controller, &ShellController::quitRequested, &app, [&controller, &app]() {
        controller.shutdown();
        app.quit();
    });

    if (galleryOnly) {
        engine.loadFromModule(QStringLiteral("Tender"), QStringLiteral("Gallery"));
        if (engine.rootObjects().isEmpty())
            return 1;
        controller.initWindows(true);
    } else {
        for (const char *name : {"StartScreen", "Charms", "Switcher", "SnapAssistWindow", "Taskbar", "Flyout", "TrayMenu", "NotificationToast", "NotificationCenter", "RunWindow", "PageWindow", "LockOverlay", "UnlockWindow", "FilePickerWindow", "TransferWindow", "DesktopLayer", "DragOverlay", "SnapPreview"})
            engine.loadFromModule(QStringLiteral("Tender"), QString::fromLatin1(name));
        if (engine.rootObjects().isEmpty()) {
            qWarning("Tender: failed to load QML windows");
            return 1;
        }
        controller.initWindows(false);
        controller.setNoFolderRedirect(parser.isSet(noFolderRedirectOpt)
                                       || parser.isSet(redirectProbeOpt));
        controller.setNoDesktopLayer(parser.isSet(noDesktopLayerOpt));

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
        systemStatus.start();
        weatherService.start();
        registry.reloadAsync();

        if (parser.isSet(showStartOpt))
            controller.showStart();
        if (parser.isSet(showCharmsOpt))
            controller.showCharms();
        if (parser.isSet(switcherOpt))
            controller.showSwitcher(parser.value(switcherOpt), false);
        if (parser.isSet(pageOpt))
            controller.openPage(parser.value(pageOpt));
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
                                      ? parser.value(pickerRequesterOpt) : QString());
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
        if (parser.isSet(showNotificationCenterOpt))
            controller.showNotificationCenter();
        if (parser.isSet(showRunOpt))
            controller.showRun(parser.value(runQueryOpt));
        if (parser.isSet(lockTestOpt)) {
            const QString pidText = parser.value(lockTestPidOpt);
            bool pidOk = false;
            const int pid = pidText.toInt(&pidOk);
            controller.lockService()->simulateTarget(parser.value(lockTestOpt), pidOk ? pid : 0);
        }
        if (parser.isSet(lockPreviewOpt))
            controller.lockService()->previewOverlay(parser.value(lockPreviewNameOpt));
        if (parser.isSet(unlockContextOpt))
            controller.openUnlockForPath(parser.value(unlockContextOpt),
                                         parser.value(unlockContextActionOpt));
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
    controller.shutdown();
    CoUninitialize();
    return rc;
}
