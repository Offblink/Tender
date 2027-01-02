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
#include <QImageReader>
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

void ShellController::openUnlockForPath(const QString &path, const QString &actionHint,
                                        const QString &dest)
{
    if (!m_unlock || !m_unlockWindow || lockActive())
        return;
    if (m_unlockWindow->isVisible())
        m_unlockWindow->hide();
    if (m_avatarCropWindow && m_avatarCropWindow->isVisible()) {
        m_avatarCropPath.clear();
        m_avatarCropWindow->hide();
    }
    closeFlyout();
    hideContextMenu();
    if (m_runWindow && m_runWindow->isVisible())
        hideRunWindow(false);
    if (m_startWindow && m_startWindow->isVisible())
        hideStart();
    if (m_pageWindow && m_pageWindow->isVisible())
        closePage();
    m_unlock->setContextPath(path, actionHint, dest);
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

void ShellController::openAvatarCrop(const QString &path)
{
    if (!m_lock || !m_avatarCropWindow || lockActive())
        return;
    const QString source = QDir::toNativeSeparators(path.trimmed());
    if (source.isEmpty() || !QFileInfo::exists(source))
        return;
    QImageReader reader(source);
    reader.setAutoTransform(true);
    if (!reader.canRead())
        return;
    if (m_unlockWindow && m_unlockWindow->isVisible())
        m_unlockWindow->hide();
    m_avatarCropPath = source;
    rememberForeground();
    const int w = 520;
    const int h = 584;
    QRect avail = primaryGeometry();
    if (QScreen *screen = QGuiApplication::primaryScreen())
        avail = screen->availableGeometry();
    const QPoint pos(avail.x() + (avail.width() - w) / 2,
                     avail.y() + (avail.height() - h) / 2);
    m_avatarCropWindow->setProperty("imagePath", source);
    m_avatarCropWindow->setProperty("imageUrl", QUrl::fromLocalFile(source).toString());
    m_avatarCropWindow->setProperty("cropNonce",
                                   m_avatarCropWindow->property("cropNonce").toInt() + 1);
    m_avatarCropWindow->setGeometry(pos.x(), pos.y(), w, h);
    m_avatarCropWindow->show();
    forceForeground(m_avatarCropWindow);
}

bool ShellController::applyAvatarCrop(double cxNorm, double cyNorm, double radiusNorm)
{
    if (!m_lock || m_avatarCropPath.isEmpty())
        return false;
    if (!m_lock->setProfileAvatarFromCrop(m_avatarCropPath, cxNorm, cyNorm, radiusNorm))
        return false;
    m_avatarCropPath.clear();
    if (m_avatarCropWindow && m_avatarCropWindow->isVisible())
        m_avatarCropWindow->hide();
    if (m_pageWindow && m_pageWindow->isVisible())
        forceForeground(m_pageWindow);
    else
        restorePreviousForeground();
    return true;
}

void ShellController::closeAvatarCrop()
{
    m_avatarCropPath.clear();
    if (m_avatarCropWindow && m_avatarCropWindow->isVisible())
        m_avatarCropWindow->hide();
    if (m_pageWindow && m_pageWindow->isVisible())
        forceForeground(m_pageWindow);
    else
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
    if (requester == QStringLiteral("profile.avatar")) {
        if (accepted && !path.isEmpty())
            openAvatarCrop(path);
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

void ShellController::setSettingsScrollY(qreal value)
{
    if (qFuzzyCompare(m_settingsScrollY + 1.0, value + 1.0))
        return;
    m_settingsScrollY = value;
    emit settingsScrollYChanged();
}

void ShellController::setSettingsSection(const QString &value)
{
    const QString next = value.isEmpty() ? QStringLiteral("appearance") : value;
    if (m_settingsSection == next)
        return;
    m_settingsSection = next;
    emit settingsSectionChanged();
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
    if (m_avatarCropWindow && m_avatarCropWindow->isVisible()) {
        m_avatarCropPath.clear();
        m_avatarCropWindow->hide();
    }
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
