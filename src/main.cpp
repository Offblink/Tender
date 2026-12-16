#include "core/AppRegistry.h"
#include "core/EverythingSearch.h"
#include "core/IconProvider.h"
#include "core/NotificationService.h"
#include "core/RunService.h"
#include "core/Settings.h"
#include "core/SystemStatus.h"
#include "core/TaskManagerService.h"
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
#include <QQmlContext>
#include <QThread>
#include <QTimer>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    QCoreApplication::setApplicationName(QStringLiteral("Wag"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    QCoreApplication::setOrganizationName(QStringLiteral("Wag"));

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Wag — Metro shell for Windows 11"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption restoreOpt(QStringLiteral("restore-taskbar"),
                                  QStringLiteral("Restore the Windows taskbar and exit"));
    QCommandLineOption restoreNotifyOpt(QStringLiteral("restore-notifications"),
                                        QStringLiteral("Restore native Windows notification banners and exit"));
    QCommandLineOption notifyProbeOpt(QStringLiteral("notification-probe"),
                                      QStringLiteral("Read current Windows notifications and write JSON to a file"),
                                      QStringLiteral("file"));
    QCommandLineOption showNotificationOpt(QStringLiteral("show-notification"),
                                           QStringLiteral("Show a sample custom notification toast on launch"));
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
                               QStringLiteral("Show page on launch (settings|applist|taskmgr|schedule)"),
                               QStringLiteral("page"));
    QCommandLineOption probeOpt(QStringLiteral("hook-probe"),
                                QStringLiteral("Log hook decisions to a file"),
                                QStringLiteral("file"));
    QCommandLineOption noHookOpt(QStringLiteral("no-hook"),
                                 QStringLiteral("Do not install the keyboard hook"));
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

    parser.addOptions({restoreOpt, restoreNotifyOpt, notifyProbeOpt, showNotificationOpt,
                       showRunOpt, runQueryOpt, runProbeOpt, runExecuteOpt,
                       taskProbeOpt, taskEndOpt,
                       galleryOpt, showStartOpt, showCharmsOpt, switcherOpt,
                       pageOpt, probeOpt, noHookOpt, quitAfterOpt, allowMultiOpt,
                       grabWindowOpt, grabFileOpt, grabDelayOpt, statusProbeOpt, weatherProbeOpt,
                       searchProbeOpt, searchQueryOpt,
                       showFlyoutOpt, showMenuOpt, showTrayOverflowOpt});
    parser.process(app);

    if (parser.isSet(restoreOpt)) {
        NativeTaskbar::restore();
        return 0;
    }

    if (parser.isSet(restoreNotifyOpt)) {
        Settings settings;
        NotificationService::restoreNativeBanners(&settings);
        settings.setNotifyTakeover(false);
        return 0;
    }

    if (parser.isSet(notifyProbeOpt)) {
        return NotificationService::probeToFile(parser.value(notifyProbeOpt)) ? 0 : 1;
    }

    if (parser.isSet(runProbeOpt)) {
        return RunService::probeToFile(parser.value(runProbeOpt), parser.value(runQueryOpt)) ? 0 : 1;
    }

    if (parser.isSet(runExecuteOpt)) {
        Settings settings;
        RunService service(&settings);
        service.setQuery(parser.value(runExecuteOpt));
        if (!service.executeRaw(false)) {
            qWarning("Wag run: %s", qPrintable(service.error()));
            return 1;
        }
        return 0;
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
            qWarning("Wag taskmgr: %s", qPrintable(service.error()));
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

    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!allowMultiple && !galleryOnly) {
        QLocalSocket probe;
        probe.connectToServer(QStringLiteral("Wag.SingleInstance"));
        if (probe.waitForConnected(200)) {
            probe.write("show\n");
            probe.flush();
            probe.waitForBytesWritten(200);
            return 0;
        }
        QLocalServer::removeServer(QStringLiteral("Wag.SingleInstance"));
        server.listen(QStringLiteral("Wag.SingleInstance"));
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

    // Declared after the controller so QML windows are destroyed first.
    QQmlApplicationEngine engine;
    controller.setEngine(&engine);
    engine.addImageProvider(QStringLiteral("icon"), icons);
    engine.rootContext()->setContextProperty(QStringLiteral("App"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("Status"), &systemStatus);
    engine.rootContext()->setContextProperty(QStringLiteral("Weather"), &weatherService);

    if (!parser.isSet(noHookOpt))
        hook.install();

    QObject::connect(&controller, &ShellController::quitRequested, &app, [&controller, &app]() {
        controller.shutdown();
        app.quit();
    });

    if (galleryOnly) {
        engine.loadFromModule(QStringLiteral("Wag"), QStringLiteral("Gallery"));
        if (engine.rootObjects().isEmpty())
            return 1;
        controller.initWindows(true);
    } else {
        for (const char *name : {"StartScreen", "Charms", "Switcher", "Taskbar", "Flyout", "TrayMenu", "NotificationToast", "RunWindow", "PageWindow"})
            engine.loadFromModule(QStringLiteral("Wag"), QString::fromLatin1(name));
        if (engine.rootObjects().isEmpty()) {
            qWarning("Wag: failed to load QML windows");
            return 1;
        }
        controller.initWindows(false);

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
        if (parser.isSet(showFlyoutOpt))
            controller.toggleFlyout(parser.value(showFlyoutOpt));
        if (parser.isSet(showMenuOpt)) {
            const QRect g = controller.primaryGeometryPublic();
            controller.showContextMenu(parser.value(showMenuOpt), QString(), g.x() + g.width() - 120, g.y() + g.height() - 60);
        }
        if (parser.isSet(showTrayOverflowOpt))
            controller.toggleTrayOverflow();
        if (parser.isSet(showNotificationOpt))
            controller.showTestNotification();
        if (parser.isSet(showRunOpt))
            controller.showRun(parser.value(runQueryOpt));
    }

    if (parser.isSet(grabWindowOpt) && parser.isSet(grabFileOpt)) {
        const QString winName = parser.value(grabWindowOpt);
        const QString file = parser.value(grabFileOpt);
        const int delay = parser.isSet(grabDelayOpt) ? parser.value(grabDelayOpt).toInt() : 1200;
        QTimer::singleShot(delay > 0 ? delay : 500, &app,
                           [&controller, &engine, &app, winName, file]() {
            QQuickWindow *target = nullptr;
            for (QObject *o : engine.rootObjects()) {
                auto *w = qobject_cast<QQuickWindow *>(o);
                if (w && w->objectName() == winName) {
                    target = w;
                    break;
                }
            }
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
