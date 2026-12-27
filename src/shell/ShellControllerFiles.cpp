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
#include "shell/ShellControllerSupport.h"

using namespace tendershell;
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
