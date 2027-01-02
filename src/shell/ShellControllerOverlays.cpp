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

void ShellController::showCharms()
{
    if (!m_charmsWindow)
        return;
    if (m_charmsClosing) {
        m_charmsClosing = false;
        emit charmsClosingChanged();
    }
    const QRect g = primaryGeometry();
    const int w = 116;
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

void ShellController::charmsAction(const QString &action)
{
    // Actions that open another surface hide the strip at once so it never
    // lingers over (or inside a snapshot of) the surface that replaces it.
    const auto hideImmediately = [this]() {
        if (m_charmsClosing) {
            m_charmsClosing = false;
            emit charmsClosingChanged();
        }
        m_charmsRestoreForeground = false;
        if (m_charmsWindow && m_charmsWindow->isVisible())
            m_charmsWindow->hide();
    };
    if (action == QStringLiteral("capture-screenshot") || action == QStringLiteral("capture-record")
        || action == QStringLiteral("capture-ocr") || action == QStringLiteral("capture-scroll")) {
        hideImmediately();
        requestCaptureMode(action.mid(8));
    } else if (action == QStringLiteral("brightness")) {
        hideImmediately();
        showFlyout(QStringLiteral("brightness"));
    } else if (action == QStringLiteral("nearby") || action == QStringLiteral("away")
               || action == QStringLiteral("settings")) {
        openPage(action);
    } else if (action == QStringLiteral("lock")) {
        hideImmediately();
        lockNow();
    } else if (action == QStringLiteral("standby")) {
        hideImmediately();
        enterStandby();
    } else if (action == QStringLiteral("shutdown") || action == QStringLiteral("restart")) {
        hideImmediately();
        powerAction(action);
    }
}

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
                                       m_avatarCropWindow,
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
    if (m_avatarCropWindow && m_avatarCropWindow->isVisible()) {
        m_showDesktopAvatarCropVisible = true;
        m_avatarCropWindow->hide();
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
    const bool avatarCrop = m_showDesktopAvatarCropVisible;
    m_showDesktopAvatarCropVisible = false;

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
    if (avatarCrop && m_avatarCropWindow) {
        m_avatarCropWindow->show();
        forceForeground(m_avatarCropWindow);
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
