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
void ShellController::requestCaptureMode(const QString &mode)
{
    if (lockActive() || !m_capture)
        return;
    if (m_capture->state() != QStringLiteral("idle"))
        return;
    m_capture->setExcludedWindowHwnds(captureExcludedWindowHwnds());
    m_capture->begin(false, mode);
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
