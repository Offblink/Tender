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
#include "core/WindowsAutoLock.h"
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

bool ShellController::replaceWindowsAutoLock() const
{
    return m_settings && m_settings->replaceWindowsAutoLock();
}

bool ShellController::standbyEnabled() const
{
    return m_settings && m_settings->standbyEnabled();
}

void ShellController::setStandbyEnabled(bool enabled)
{
    if (m_settings)
        m_settings->setStandbyEnabled(enabled);
}

void ShellController::refreshWindowsAutoLockStatus(const QString &extra)
{
    const WindowsAutoLock::State st = WindowsAutoLock::read();
    QString text;
    if (!st.ok)
        text = QStringLiteral("无法读取 Windows 电源设置（错误 %1）").arg(st.error);
    else if (st.ac == 0 && st.dc == 0)
        text = QStringLiteral("当前：Windows 唤醒无需登录（保留 PIN）");
    else
        text = QStringLiteral("当前：Windows 唤醒后需要登录");
    if (!extra.isEmpty())
        text += QStringLiteral(" · ") + extra;
    m_windowsAutoLockStatus = text;
    emit windowsAutoLockChanged();
}

bool ShellController::applyConsoleLock(int ac, int dc, QString *error, bool *cancelled)
{
    if (cancelled)
        *cancelled = false;
    const quint32 err = WindowsAutoLock::writeDirectPair(ac, dc);
    if (err == 0)
        return true;
    if (err == ERROR_ACCESS_DENIED || err == ERROR_PRIVILEGE_NOT_HELD) {
        QString elevatedError;
        const WindowsAutoLock::Result result =
            WindowsAutoLock::applyElevated(ac, dc, &elevatedError);
        if (result == WindowsAutoLock::Result::Ok)
            return true;
        if (result == WindowsAutoLock::Result::Cancelled) {
            if (cancelled)
                *cancelled = true;
            if (error)
                *error = QStringLiteral("已取消管理员许可");
            return false;
        }
        if (error) {
            *error = elevatedError.isEmpty() ? QStringLiteral("管理员进程未能修改电源设置")
                                             : elevatedError;
        }
        return false;
    }
    if (error)
        *error = QStringLiteral("写入电源设置失败（错误 %1）").arg(err);
    return false;
}

void ShellController::applyWindowsAutoLockSetting(bool interactive)
{
    if (!m_settings)
        return;
    if (!m_settings->replaceWindowsAutoLock()) {
        refreshWindowsAutoLockStatus();
        return;
    }
    const WindowsAutoLock::State st = WindowsAutoLock::read();
    if (!st.ok) {
        refreshWindowsAutoLockStatus(QStringLiteral("读取失败"));
        return;
    }
    if (st.ac == 0 && st.dc == 0) {
        m_settings->setWindowsAutoLockDeclined(false);
        refreshWindowsAutoLockStatus(QStringLiteral("已生效"));
        return;
    }
    if (!interactive && m_settings->windowsAutoLockDeclined()) {
        refreshWindowsAutoLockStatus(QStringLiteral("需要管理员授权，可在设置页重新开启"));
        return;
    }
    m_settings->setWindowsAutoLockPrev(st.ac, st.dc);
    QString error;
    bool cancelled = false;
    if (applyConsoleLock(0, 0, &error, &cancelled)) {
        m_settings->setWindowsAutoLockDeclined(false);
        refreshWindowsAutoLockStatus(QStringLiteral("已关闭"));
        return;
    }
    if (cancelled) {
        m_settings->setWindowsAutoLockDeclined(true);
        refreshWindowsAutoLockStatus(QStringLiteral("需要管理员授权（已取消）"));
    } else {
        refreshWindowsAutoLockStatus(QStringLiteral("设置失败：%1").arg(error));
    }
}

void ShellController::setReplaceWindowsAutoLock(bool enabled)
{
    if (!m_settings)
        return;
    m_settings->setReplaceWindowsAutoLock(enabled);
    m_settings->setWindowsAutoLockDeclined(false);
    if (enabled) {
        applyWindowsAutoLockSetting(true);
        return;
    }
    int ac = m_settings->windowsAutoLockPrevAc();
    int dc = m_settings->windowsAutoLockPrevDc();
    if (ac < 0)
        ac = 1;
    if (dc < 0)
        dc = 1;
    const WindowsAutoLock::State st = WindowsAutoLock::read();
    if (st.ok && st.ac == ac && st.dc == dc) {
        refreshWindowsAutoLockStatus();
        return;
    }
    QString error;
    bool cancelled = false;
    if (applyConsoleLock(ac, dc, &error, &cancelled)) {
        refreshWindowsAutoLockStatus(QStringLiteral("已恢复 Windows 唤醒锁屏"));
        return;
    }
    refreshWindowsAutoLockStatus(cancelled ? QStringLiteral("恢复已取消，需要管理员授权")
                                           : QStringLiteral("恢复失败：%1").arg(error));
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
    // Idle lock / standby are independent of Away: courier on/off (and the
    // always-on receive channel) must not change whether they trigger.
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
    if (m_standbyVisible) {
        // Callers that reach here while the black curtain is up must not
        // light the screen with the lock window; arm it behind the curtain
        // and let the next input reveal it via exitStandby().
        m_standbyLockPending = true;
        return;
    }
    m_standbyLockPending = false;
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
    if (m_shutdown || m_standbyVisible || (m_lock && m_lock->overlayVisible()))
        return;
    if (!m_standbyWindow)
        return;
    LASTINPUTINFO lii{};
    lii.cbSize = sizeof(lii);
    if (GetLastInputInfo(&lii))
        m_standbyInputTick = lii.dwTime;
    GetCursorPos(&m_standbyCursorPos);
    m_standbyEnterMs = static_cast<qint64>(GetTickCount64());
    m_standbyWaitHotkeyRelease = m_hook && m_hook->standbyChordDown();
    m_standbyVisible = true;
    // A lock screen that idled into standby stays active underneath: the
    // curtain is only a black cover, so waking reveals the lock again.
    if (m_lock && m_lock->idleLockVisible())
        m_lock->setIdleLockStandbyCovered(true);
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
    const bool lockPending = m_standbyLockPending;
    m_standbyLockPending = false;
    const bool lockShowing = m_lock && m_lock->idleLockVisible();
    m_standbyVisible = false;
    m_standbyWaitHotkeyRelease = false;
    m_standbyWakeTimer.stop();
    if (m_standbyWindow)
        m_standbyWindow->hide();
    if (lockShowing) {
        // Waking from standby-over-lock only reveals the lock screen; the
        // lock stays active and the next standby countdown restarts now.
        m_idleLockEnterMs = static_cast<qint64>(GetTickCount64());
        m_lock->setIdleLockStandbyCovered(false);
        m_lock->reassertOverlayFocus();
        SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
        updateUsagePause();
        return;
    }
    SetThreadExecutionState(ES_CONTINUOUS);
    updateUsagePause();
    if (lockPending && !m_shutdown && m_lock && m_lock->configured()
        && m_lock->idleLockEnabled())
        enterIdleLock();
}

void ShellController::onStandbyIdleTick()
{
    if (m_shutdown)
        return;
    LASTINPUTINFO lii{};
    lii.cbSize = sizeof(lii);
    if (!GetLastInputInfo(&lii))
        return;
    const qint64 nowMs = static_cast<qint64>(GetTickCount64());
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
    inputs.lockScreenMs = (m_idleLockEnterMs > 0 && nowMs >= m_idleLockEnterMs)
        ? nowMs - m_idleLockEnterMs : 0;
    inputs.skip = idleLockSkip();
    switch (decideIdleAction(inputs)) {
    case IdleLockAction::EnterIdleLock:
        if (m_standbyVisible)
            m_standbyLockPending = true; // arm behind the curtain, stay black
        else
            enterIdleLock();
        break;
    case IdleLockAction::EnterStandby:
        enterStandby(); // Active -> standby, or lock screen -> standby cover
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
    const bool lockShowing = m_lock && m_lock->idleLockVisible();
    if (!m_standbyLockPending && haveLii && m_lock && m_lock->idleLockEnabled()
        && m_lock->configured()) {
        // While the black standby curtain is up, reaching the idle-lock
        // threshold arms the lock behind it: the curtain stays black and never
        // exits (or lights the screen) on its own. The next real input reveals
        // the lock screen through exitStandby().
        IdleLockInputs inputs;
        inputs.idleMs = static_cast<qint64>(static_cast<DWORD>(GetTickCount() - lii.dwTime));
        inputs.idleLockTimeoutMs = static_cast<qint64>(m_lock->idleLockTimeoutSec()) * 1000;
        inputs.idleLockEnabled = true;
        inputs.configured = true;
        inputs.standbyActive = true;
        inputs.idleLockActive = lockShowing;
        if (decideIdleAction(inputs) == IdleLockAction::EnterIdleLock) {
            m_standbyLockPending = true;
            return;
        }
    }
    // Swallowed hotkey releases (Win/Shift/L) still bump the system input
    // tick. Wait for the chord to be fully released, then re-baseline the
    // input tick and cursor so those releases cannot wake standby.
    const qint64 now64 = static_cast<qint64>(GetTickCount64());
    if (m_standbyWaitHotkeyRelease) {
        if (m_hook && m_hook->standbyChordDown() && now64 - m_standbyEnterMs < 3000)
            return;
        m_standbyWaitHotkeyRelease = false;
        lii = LASTINPUTINFO{};
        lii.cbSize = sizeof(lii);
        if (GetLastInputInfo(&lii))
            m_standbyInputTick = lii.dwTime;
        POINT pt{};
        if (GetCursorPos(&pt))
            m_standbyCursorPos = pt;
        m_standbyEnterMs = now64;
        return;
    }
    // Ignore any residual tick bumps right after entering / re-baselining.
    if (now64 - m_standbyEnterMs < 400)
        return;
    lii = LASTINPUTINFO{};
    lii.cbSize = sizeof(lii);
    bool woke = false;
    if (GetLastInputInfo(&lii) && lii.dwTime != m_standbyInputTick)
        woke = true;
    if (!woke) {
        POINT pt{};
        if (GetCursorPos(&pt)) {
            const int dx = pt.x - m_standbyCursorPos.x;
            const int dy = pt.y - m_standbyCursorPos.y;
            if (dx * dx + dy * dy >= 16)
                woke = true;
        }
    }
    if (woke)
        exitStandby();
}

void ShellController::updateClickAwayHook()
{
    const bool needed = (m_flyoutWindow && m_flyoutWindow->isVisible())
        || (m_trayMenuWindow && m_trayMenuWindow->isVisible())
        || (m_notificationCenterWindow && m_notificationCenterWindow->isVisible())
        || (m_charmsWindow && m_charmsWindow->isVisible());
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
        const bool charmsOpen = self->m_charmsWindow && self->m_charmsWindow->isVisible();
        if (flyoutOpen || menuOpen || notifyOpen || charmsOpen) {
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
    const bool charmsVisible = m_charmsWindow && m_charmsWindow->isVisible();
    if (!flyoutVisible && !menuVisible && !notifyVisible && !charmsVisible)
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
    if (charmsVisible && !physicalRect(m_charmsWindow).contains(pos))
        hideCharms(true);
}
