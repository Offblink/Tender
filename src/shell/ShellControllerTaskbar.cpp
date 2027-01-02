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
    if (m_settings->hasPinnedKey() || !m_settings->pinnedAppIds().isEmpty())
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
