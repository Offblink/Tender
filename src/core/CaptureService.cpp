#include "core/CaptureService.h"

#include "core/CaptureLog.h"
#include "core/OcrService.h"
#include "core/RecordingRecovery.h"
#include "core/ScreenRecorder.h"
#include "core/SelectionGeometry.h"
#include "core/Settings.h"

#include <QClipboard>
#include <QCursor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include <QStandardPaths>
#include <QUrl>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <dwmapi.h>
#include <windows.h>

#include <algorithm>

namespace {

// Brings a selected capture target to the top and foreground before it is
// captured. While the PrtSc overlay is up Tender is the foreground process,
// so SetForegroundWindow is normally allowed; fall back to AttachThreadInput
// when Windows still blocks the switch.
void raiseWindowForCapture(quintptr hwndValue)
{
    const HWND hwnd = reinterpret_cast<HWND>(hwndValue);
    if (!hwnd || !IsWindow(hwnd))
        return;
    if (IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    if (!SetForegroundWindow(hwnd)) {
        const HWND fg = GetForegroundWindow();
        const DWORD fgTid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
        const DWORD tid = GetCurrentThreadId();
        const bool attach = fgTid != 0 && fgTid != tid;
        if (attach)
            AttachThreadInput(tid, fgTid, TRUE);
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
        if (attach)
            AttachThreadInput(tid, fgTid, FALSE);
    } else {
        BringWindowToTop(hwnd);
    }
    // Wait for the compositor to reflect the new z-order before re-freezing.
    DwmFlush();
}

QString timestamp()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
}

bool validMode(const QString &mode)
{
    return mode == QStringLiteral("screenshot") || mode == QStringLiteral("record")
        || mode == QStringLiteral("ocr") || mode == QStringLiteral("scroll");
}

// Scrolling capture tuning (long screenshot).
constexpr int kScrollMaxFrames = 25;
constexpr int kScrollMaxHeight = 16000;
constexpr int kScrollMinSelectionHeight = 120;
constexpr int kScrollFirstDelayMs = 280;   // overlay shrink + raised target paint
constexpr int kScrollNextStepMs = 40;
constexpr int kScrollForegroundRetryMs = 120;
constexpr int kScrollSettleDelayMs = 170;  // first look after the wheel input
constexpr int kScrollSettlePollMs = 55;
constexpr int kScrollSettleMaxPolls = 16;
constexpr int kScrollWheelDelta = -WHEEL_DELTA;

bool sendWheelDown()
{
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = MOUSEEVENTF_WHEEL;
    input.mi.mouseData = static_cast<DWORD>(kScrollWheelDelta);
    return SendInput(1, &input, sizeof(INPUT)) == 1;
}

bool validSelect(const QString &mode)
{
    return mode == QStringLiteral("rect") || mode == QStringLiteral("window");
}

} // namespace

CaptureService::CaptureService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_ocr(new OcrService(this))
    , m_recorder(new ScreenRecorder(this))
{
    m_countdownTimer.setSingleShot(false);
    connect(&m_countdownTimer, &QTimer::timeout, this, &CaptureService::onCountdownTick);
    m_elapsedTimer.setInterval(100);
    connect(&m_elapsedTimer, &QTimer::timeout, this, &CaptureService::onRecordingElapsed);
    connect(m_ocr, &OcrService::finished, this, &CaptureService::onOcrFinished);
    connect(m_recorder, &ScreenRecorder::finished, this, &CaptureService::onRecorderFinished);
    m_toastTimer.setSingleShot(true);
    m_toastTimer.setInterval(2500);
    connect(&m_toastTimer, &QTimer::timeout, this, &CaptureService::onToastTimeout);
    m_toastDismissGuard.setSingleShot(true);
    m_toastDismissGuard.setInterval(600);
    connect(&m_toastDismissGuard, &QTimer::timeout, this, &CaptureService::onToastDismissGuard);
    m_scrollTimer.setSingleShot(true);
    connect(&m_scrollTimer, &QTimer::timeout, this, &CaptureService::onScrollTimer);

    if (m_settings) {
        const QString textColor = m_settings->captureColor(QStringLiteral("text"));
        if (!textColor.isEmpty())
            m_colorText = QColor(textColor);
        const QString arrowColor = m_settings->captureColor(QStringLiteral("arrow"));
        if (!arrowColor.isEmpty())
            m_colorArrow = QColor(arrowColor);
        const QString penColor = m_settings->captureColor(QStringLiteral("pen"));
        if (!penColor.isEmpty())
            m_colorPen = QColor(penColor);
    }
    recoverOrphanedRecordings();
}

QString CaptureService::recordingDirectory() const
{
    QString dir = m_settings ? m_settings->captureRecordDir() : QString();
    if (dir.trimmed().isEmpty())
        dir = QDir(QDir::homePath()).filePath(QStringLiteral("Videos/Captures"));
    return dir;
}

void CaptureService::recoverOrphanedRecordings()
{
    const RecordingRecovery::Result result =
        RecordingRecovery::recoverInDirectory(recordingDirectory());
    for (const QString &path : result.recovered)
        CaptureLog::write(QStringLiteral("恢复未完成的录屏（上次进程异常结束）：path=%1").arg(path));
    for (const QString &path : result.unrecoverable)
        CaptureLog::write(QStringLiteral("遗留未完成录屏无法恢复（缺少 moov 初始化段）：path=%1").arg(path));
    if (result.recovered.isEmpty())
        return;
    m_recoveredPaths = result.recovered;
    // QML toast windows and their connections are created after this
    // constructor returns; announce the recovery once the shell is up.
    QTimer::singleShot(1800, this, [this]() {
        if (m_recoveredPaths.isEmpty())
            return;
        const QString path = m_recoveredPaths.last();
        CaptureLog::write(QStringLiteral("提示已恢复未完成的录屏：path=%1").arg(path));
        showToast(QStringLiteral("已恢复未完成的录屏"),
                  QFileInfo(path).absolutePath(), QFileInfo(path).fileName(), false);
        m_recoveredPaths.clear();
    });
}

CaptureService::~CaptureService()
{
    shutdown();
}

void CaptureService::shutdown()
{
    m_countdownTimer.stop();
    m_elapsedTimer.stop();
    m_toastTimer.stop();
    m_toastDismissGuard.stop();
    m_scrollTimer.stop();
    restoreScrollCursor();
    m_scrollPhase = ScrollPhase::Idle;
    m_scrollStep = 0;
    m_scrollHeight = 0;
    m_scrollTargetHwnd = 0;
    m_scrollStopRequested = false;
    if (m_ocr)
        m_ocr->cancel();
    if (m_recorder && m_recorder->recording()) {
        if (m_discarding) {
            CaptureLog::write(QStringLiteral("shutdown：丢弃正在进行的录屏 path=%1 state=%2")
                                  .arg(m_recordingPath, m_state));
            m_recorder->discard();
        } else {
            // Quitting Tender (tray Quit, `Tender.exe --quit`, Windows session
            // end) must keep an in-progress recording: stop() blocks until the
            // writer is finalized and the .part.mp4 is renamed to .mp4.
            CaptureLog::write(QStringLiteral("shutdown：结束并保存正在进行的录屏 path=%1 state=%2")
                                  .arg(m_recordingPath, m_state));
            m_elapsedTimer.stop();
            m_shuttingDown = true;
            m_recorder->stop(); // emits finished synchronously -> onRecorderFinished
            m_shuttingDown = false;
        }
    }
    if (m_state != QStringLiteral("idle")) {
        CaptureLog::write(QStringLiteral("shutdown：关闭捕获会话 state=%1").arg(m_state));
        m_state = QStringLiteral("idle");
        emit stateChanged();
        emit overlayHideRequested();
    }
}

void CaptureService::setAccentColor(const QString &hex)
{
    if (hex.isEmpty())
        return;
    m_accentColor = hex;
    if (!m_settings || m_settings->captureColor(QStringLiteral("pen")).isEmpty())
        m_colorPen = QColor(hex);
    emit colorsChanged();
}

void CaptureService::setPreviewPopover(const QString &kind)
{
    if (m_previewPopover == kind)
        return;
    m_previewPopover = kind;
    emit previewPopoverChanged();
}

void CaptureService::debugPreviewSetup(const QString &state, double x, double y, double w,
                                       double h, const QString &tool, const QString &popover)
{
    if (m_state != QStringLiteral("selecting"))
        return;
    if (w > 0 && h > 0)
        setSelectionRect(x, y, w, h);
    if (state == QStringLiteral("editing"))
        confirmSelection();
    if (state == QStringLiteral("recording")) {
        setMode(QStringLiteral("record"));
        confirmSelection();
    }
    if (!tool.isEmpty())
        setTool(tool);
    if (!popover.isEmpty())
        setPreviewPopover(popover);
}

void CaptureService::setCountdownMs(int ms)
{
    const int clamped = qBound(100, ms, 60000);
    if (m_countdownMs == clamped)
        return;
    m_countdownMs = clamped;
    emit countdownChanged();
}

QVariantList CaptureService::annotations() const
{
    return m_model.toVariantList();
}

QString CaptureService::activeColor() const
{
    if (m_activeTool == QStringLiteral("text"))
        return colorText();
    if (m_activeTool == QStringLiteral("arrow"))
        return colorArrow();
    return colorPen();
}

QRect CaptureService::hoverRect() const
{
    if (m_hoverIndex >= 0 && m_hoverIndex < m_windows.size())
        return m_windows.at(m_hoverIndex).rect;
    return QRect();
}

QString CaptureService::defaultDirectory() const
{
    const QString configured = m_settings ? m_settings->captureScreenshotDir() : QString();
    if (!configured.trimmed().isEmpty())
        return configured;
    return QDir(QDir::homePath()).filePath(QStringLiteral("Pictures/Screenshots"));
}

QString CaptureService::defaultFileName() const
{
    return QStringLiteral("Screenshot_%1.png").arg(timestamp());
}

QString CaptureService::defaultSavePath() const
{
    return QDir(defaultDirectory()).filePath(defaultFileName());
}

QPoint CaptureService::recordBarPos() const
{
    return m_settings ? m_settings->captureRecBarPos() : QPoint(-100000, -100000);
}

void CaptureService::setRecordBarPos(const QPoint &pos)
{
    if (!m_settings)
        return;
    if (recordBarPos() == pos)
        return;
    m_settings->setCaptureRecBarPos(pos);
    emit recordBarPosChanged();
}

QPoint CaptureService::topBarPos() const
{
    return m_settings ? m_settings->captureTopBarPos() : QPoint(-100000, -100000);
}

void CaptureService::setTopBarPos(const QPoint &pos)
{
    if (!m_settings)
        return;
    if (topBarPos() == pos)
        return;
    m_settings->setCaptureTopBarPos(pos);
    emit topBarPosChanged();
}

QImage CaptureService::screenImage(int screenIndex)
{
    if (m_sessionToken <= 0)
        return QImage();
    if (screenIndex < 0 || screenIndex >= m_screenInfo.size())
        return QImage();
    auto it = m_screenCrops.constFind(screenIndex);
    if (it != m_screenCrops.constEnd())
        return it.value();
    if (m_desktop.isNull())
        return QImage();
    const QRect phys = m_screenInfo.at(screenIndex).physicalRect;
    const QRect local = phys.translated(-m_desktopRect.topLeft());
    const QRect clipped = local.intersected(m_desktop.rect());
    QImage crop = clipped.isEmpty() ? QImage() : m_desktop.copy(clipped);
    m_screenCrops.insert(screenIndex, crop);
    return crop;
}

QImage CaptureService::selectionImage() const
{
    if (!hasSelection())
        return QImage();
    if (m_windowSelection && !m_windowImage.isNull()) {
        if (m_windowImage.size() == m_selection.size())
            return m_windowImage;
        return m_windowImage.scaled(m_selection.size(), Qt::IgnoreAspectRatio,
                                    Qt::SmoothTransformation);
    }
    if (m_desktop.isNull())
        return QImage();
    const QRect local = m_selection.translated(-m_desktopRect.topLeft())
                            .intersected(m_desktop.rect());
    if (local.isEmpty())
        return QImage();
    QImage crop = m_desktop.copy(local);
    if (crop.size() != m_selection.size())
        crop = crop.scaled(m_selection.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return crop;
}

void CaptureService::clearSessionImages()
{
    m_sessionToken = 0;
    m_desktop = QImage();
    m_desktopRect = QRect();
    m_screenCrops.clear();
    m_screenInfo.clear();
    m_screenList.clear();
    m_windowImage = QImage();
    emit screensChanged();
}

void CaptureService::setState(const QString &state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged();
}

void CaptureService::setError(const QString &error)
{
    if (m_lastError == error)
        return;
    m_lastError = error;
    emit lastErrorChanged();
}

void CaptureService::buildScreenList()
{
    m_screenList.clear();
    for (const ScreenInfo &info : m_screenInfo) {
        QVariantMap map;
        map.insert(QStringLiteral("name"), info.name);
        map.insert(QStringLiteral("logicalX"), info.logicalRect.x());
        map.insert(QStringLiteral("logicalY"), info.logicalRect.y());
        map.insert(QStringLiteral("logicalW"), info.logicalRect.width());
        map.insert(QStringLiteral("logicalH"), info.logicalRect.height());
        map.insert(QStringLiteral("physX"), info.physicalRect.x());
        map.insert(QStringLiteral("physY"), info.physicalRect.y());
        map.insert(QStringLiteral("physW"), info.physicalRect.width());
        map.insert(QStringLiteral("physH"), info.physicalRect.height());
        map.insert(QStringLiteral("dpr"), info.dpr);
        m_screenList.push_back(map);
    }
    emit screensChanged();
}

void CaptureService::refreshWindows()
{
    m_windows = CaptureWindowList::enumerate(m_excludedWindowHwnds);
    m_windowVariants = CaptureWindowList::toVariantList(m_windows);
    m_hoverIndex = -1;
    emit windowsChanged();
    emit hoverChanged();
}

void CaptureService::begin(bool windowMode, const QString &modeOverride)
{
    if (m_state != QStringLiteral("idle"))
        return;
    // Clear every trace of the previous session before capturing anything; the
    // overlay stays hidden until a fresh frame + token are published in one go.
    clearScrollSession();
    clearSessionImages();
    m_model.clear();
    m_selection = QRect();
    m_selDragActive = false;
    m_eraseBatchActive = false;
    m_selectedTextIndex = -1;
    m_textEditIndex = -1;
    m_windowSelection = false;
    m_windowFromDesktop = false;
    m_selectedHwnd = 0;
    m_hoverIndex = -1;
    m_activeTool = QStringLiteral("none");
    setPreviewPopover(QString());
    m_ocrBusy = false;
    m_ocrText.clear();
    m_ocrLines.clear();
    m_ocrError.clear();
    m_ocrFromEditor = false;
    m_recordingNested = false;
    dismissToast();
    setError(QString());
    emit selectionChanged();
    emit annotationsChanged();
    emit toolChanged();

    m_desktop = ScreenSnapshot::captureVirtualDesktop(&m_desktopRect);
    if (m_desktop.isNull()) {
        setError(QStringLiteral("无法截取屏幕"));
        return;
    }
    m_screenInfo = ScreenSnapshot::screens();
    m_primaryScreenIndex = 0;
    const QPoint cursor = QCursor::pos();
    for (int i = 0; i < m_screenInfo.size(); ++i) {
        if (m_screenInfo.at(i).logicalRect.contains(cursor)) {
            m_primaryScreenIndex = i;
            break;
        }
    }
    m_screenCrops.clear();
    ++m_sessionToken;
    buildScreenList();
    refreshWindows();

    QString mode = windowMode ? QStringLiteral("screenshot")
                              : (m_settings ? m_settings->captureLastMode() : QStringLiteral("screenshot"));
    if (!modeOverride.isEmpty() && validMode(modeOverride)) {
        mode = modeOverride;
        if (m_settings)
            m_settings->setCaptureLastMode(mode);
    }
    if (!validMode(mode))
        mode = QStringLiteral("screenshot");
    m_mode = mode;
    QString select = windowMode ? QStringLiteral("window")
                                : (m_settings ? m_settings->captureLastSelect() : QStringLiteral("rect"));
    if (!validSelect(select))
        select = QStringLiteral("rect");
    m_selectMode = select;
    emit modeChanged();
    emit selectModeChanged();
    emit colorsChanged();
    setState(QStringLiteral("selecting"));
    emit overlayShowRequested();
}

void CaptureService::beginPreview(const QString &mode, const QImage &syntheticDesktop)
{
    if (m_state != QStringLiteral("idle"))
        return;
    clearScrollSession();
    clearSessionImages();
    m_model.clear();
    m_selection = QRect();
    m_selDragActive = false;
    m_eraseBatchActive = false;
    m_selectedTextIndex = -1;
    m_textEditIndex = -1;
    m_windowSelection = false;
    m_selectedHwnd = 0;
    m_activeTool = QStringLiteral("none");
    dismissToast();
    setError(QString());
    m_desktop = syntheticDesktop.isNull()
        ? QImage(QSize(1280, 800), QImage::Format_RGB32)
        : syntheticDesktop.convertToFormat(QImage::Format_RGB32);
    m_desktopRect = QRect(0, 0, m_desktop.width(), m_desktop.height());
    m_screenCrops.clear();
    ++m_sessionToken;
    qreal dpr = 1.0;
    if (QScreen *screen = QGuiApplication::primaryScreen())
        dpr = screen->devicePixelRatio() > 0.0 ? screen->devicePixelRatio() : 1.0;
    ScreenInfo info;
    info.name = QStringLiteral("preview");
    info.dpr = dpr;
    info.physicalRect = m_desktopRect;
    info.logicalRect = QRect(0, 0, qRound(m_desktop.width() / dpr), qRound(m_desktop.height() / dpr));
    m_screenInfo = {info};
    m_screenList.clear();
    m_primaryScreenIndex = 0;
    buildScreenList();
    m_windows.clear();
    m_windowVariants.clear();
    emit windowsChanged();
    m_mode = validMode(mode) ? mode : QStringLiteral("screenshot");
    m_selectMode = QStringLiteral("rect");
    emit modeChanged();
    emit selectModeChanged();
    emit selectionChanged();
    emit annotationsChanged();
    emit colorsChanged();
    emit toolChanged();
    setState(QStringLiteral("selecting"));
    emit overlayShowRequested();
}

void CaptureService::abortCapture()
{
    if (m_recordingNested) {
        returnToRecordingFromNested();
        return;
    }
    clearScrollSession();
    m_countdownTimer.stop();
    m_countdownValue = 0;
    m_elapsedTimer.stop();
    if (m_recorder && m_recorder->recording()) {
        CaptureLog::write(QStringLiteral("abortCapture：丢弃录屏 path=%1 state=%2")
                              .arg(m_recordingPath, m_state));
        m_discarding = true;
        m_recorder->discard();
        m_discarding = false;
    }
    if (m_ocr)
        m_ocr->cancel();
    m_recorderRunning = false;
    m_recordingNested = false;
    m_recLockSuspended = false;
    m_ocrBusy = false;
    m_selection = QRect();
    m_selDragActive = false;
    m_eraseBatchActive = false;
    m_selectedTextIndex = -1;
    m_textEditIndex = -1;
    m_model.clear();
    clearSessionImages();
    m_windowSelection = false;
    m_windowFromDesktop = false;
    m_selectedHwnd = 0;
    emit selectionChanged();
    emit annotationsChanged();
    emit countdownChanged();
    emit recordingChanged();
    emit ocrChanged();
    setState(QStringLiteral("idle"));
    emit overlayHideRequested();
}

void CaptureService::discard()
{
    abortCapture();
}

void CaptureService::finishSession()
{
    if (m_recordingNested) {
        returnToRecordingFromNested();
        return;
    }
    clearScrollSession();
    m_countdownTimer.stop();
    m_countdownValue = 0;
    m_elapsedTimer.stop();
    m_ocrBusy = false;
    m_selection = QRect();
    m_selDragActive = false;
    m_eraseBatchActive = false;
    m_selectedTextIndex = -1;
    m_textEditIndex = -1;
    m_model.clear();
    clearSessionImages();
    m_windowSelection = false;
    m_windowFromDesktop = false;
    m_selectedHwnd = 0;
    emit selectionChanged();
    emit annotationsChanged();
    emit countdownChanged();
    emit recordingChanged();
    setState(QStringLiteral("idle"));
    emit overlayHideRequested();
}

void CaptureService::escape()
{
    if (m_selDragActive) {
        cancelSelectionDrag();
        return;
    }
    if (m_state == QStringLiteral("selecting")) {
        abortCapture();
    } else if (m_state == QStringLiteral("editing")) {
        if (m_activeTool != QStringLiteral("none")) {
            setTool(QStringLiteral("none"));
            return;
        }
        discard();
    } else if (m_state == QStringLiteral("countdown")) {
        cancelCountdown();
    } else if (m_state == QStringLiteral("recording")) {
        CaptureLog::write(QStringLiteral("Esc：录制中触发放弃（路径：CaptureService::escape）path=%1")
                              .arg(m_recordingPath));
        discardRecording();
    } else if (m_state == QStringLiteral("scrolling")) {
        abortCapture();
    } else if (m_state == QStringLiteral("ocrRunning")) {
        if (m_ocr)
            m_ocr->cancel();
        m_ocrBusy = false;
        emit ocrChanged();
        if (m_ocrFromEditor) {
            m_ocrFromEditor = false;
            setState(QStringLiteral("editing"));
            emit ocrChanged();
        } else {
            abortCapture();
        }
    } else if (m_state == QStringLiteral("ocrResult")) {
        ocrClose();
    }
}

void CaptureService::setMode(const QString &mode)
{
    if (!validMode(mode))
        return;
    if (m_state != QStringLiteral("selecting"))
        return;
    if (m_mode == mode)
        return;
    m_mode = mode;
    if (m_settings)
        m_settings->setCaptureLastMode(mode);
    emit modeChanged();
}

void CaptureService::setSelectMode(const QString &mode)
{
    if (!validSelect(mode))
        return;
    if (m_state != QStringLiteral("selecting"))
        return;
    if (m_selectMode == mode)
        return;
    m_selectMode = mode;
    if (m_settings)
        m_settings->setCaptureLastSelect(mode);
    m_hoverIndex = -1;
    emit selectModeChanged();
    emit hoverChanged();
}

void CaptureService::setSelectionInternal(const QRect &rect)
{
    if (m_selection == rect)
        return;
    m_selection = rect;
    m_windowSelection = false;
    m_windowImage = QImage();
    m_windowFromDesktop = false;
    m_selectedHwnd = 0;
    emit selectionChanged();
}

QRect CaptureService::singleScreenSnap(const QRect &rect) const
{
    if (rect.isEmpty() || m_screenInfo.isEmpty())
        return rect;
    int best = -1;
    qint64 bestArea = 0;
    for (int i = 0; i < m_screenInfo.size(); ++i) {
        const QRect inter = rect.intersected(m_screenInfo.at(i).physicalRect);
        const qint64 area = qint64(inter.width()) * inter.height();
        if (area > bestArea) {
            bestArea = area;
            best = i;
        }
    }
    if (best < 0)
        return rect;
    return rect.intersected(m_screenInfo.at(best).physicalRect);
}

bool CaptureService::selectionAdjustable() const
{
    if (m_state == QStringLiteral("selecting"))
        return m_selectMode == QStringLiteral("rect");
    if (m_state == QStringLiteral("editing"))
        return m_mode == QStringLiteral("screenshot") && m_selectMode == QStringLiteral("rect")
            && !m_windowSelection;
    return false;
}

void CaptureService::setSelectionRect(double x, double y, double w, double h)
{
    if (!selectionAdjustable())
        return;
    QRect rect(qRound(qMin(x, x + w)), qRound(qMin(y, y + h)),
               qRound(qAbs(w)), qRound(qAbs(h)));
    const QRect bounds = m_desktopRect.isEmpty() ? ScreenSnapshot::virtualPhysicalRect()
                                                : m_desktopRect;
    if (!bounds.isEmpty())
        rect = rect.intersected(bounds);
    if (rect.width() <= 0 || rect.height() <= 0)
        return;
    setSelectionInternal(rect);
}

void CaptureService::rectPicked(double x, double y, double w, double h)
{
    if (m_state != QStringLiteral("selecting"))
        return;
    setSelectionRect(x, y, w, h);
    if (m_selection.width() < 8 || m_selection.height() < 8) {
        clearSelection();
        return;
    }
    if (m_mode == QStringLiteral("record")) {
        const QRect snapped = singleScreenSnap(m_selection);
        if (snapped.width() < 16 || snapped.height() < 16)
            clearSelection();
        else
            setSelectionInternal(snapped);
    }
}

void CaptureService::clearSelection()
{
    m_selDragActive = false;
    m_selDragMode.clear();
    if (!hasSelection() && !m_windowSelection)
        return;
    m_selection = QRect();
    m_windowSelection = false;
    m_windowImage = QImage();
    m_windowFromDesktop = false;
    m_selectedHwnd = 0;
    emit selectionChanged();
}

QString CaptureService::beginSelectionDrag(double px, double py)
{
    if (!selectionAdjustable())
        return QString();
    const QPointF p(px, py);
    const int handle = SelectionGeometry::hitTest(m_selection, p);
    m_selDragOrig = m_selection;
    m_selDragStart = p;
    m_selDragActive = true;
    if (handle == SelectionGeometry::None)
        m_selDragMode = QStringLiteral("new");
    else
        m_selDragMode = SelectionGeometry::handleName(handle);
    return m_selDragMode;
}

void CaptureService::dragSelectionTo(double px, double py, bool keepAspect)
{
    if (!m_selDragActive || m_selDragMode.isEmpty() || m_selDragMode == QStringLiteral("new"))
        return;
    const QRect bounds = m_desktopRect.isEmpty() ? ScreenSnapshot::virtualPhysicalRect()
                                                : m_desktopRect;
    QRect next;
    if (m_selDragMode == QStringLiteral("move")) {
        next = SelectionGeometry::moveBy(m_selDragOrig, QPointF(px, py) - m_selDragStart, bounds);
    } else {
        const int handle = SelectionGeometry::handleFromName(m_selDragMode);
        next = SelectionGeometry::resize(m_selDragOrig, handle, QPointF(px, py), keepAspect, bounds);
    }
    setSelectionInternal(next);
}

void CaptureService::endSelectionDrag()
{
    if (!m_selDragActive)
        return;
    m_selDragActive = false;
    m_selDragMode.clear();
    if (m_state == QStringLiteral("editing")) {
        if (m_selection.width() < 8 || m_selection.height() < 8)
            setSelectionInternal(m_selDragOrig);
        return;
    }
    if (m_state != QStringLiteral("selecting"))
        return;
    if (m_selection.width() < 8 || m_selection.height() < 8) {
        clearSelection();
        return;
    }
    if (m_mode == QStringLiteral("record")) {
        const QRect snapped = singleScreenSnap(m_selection);
        if (snapped.width() >= 16 && snapped.height() >= 16)
            setSelectionInternal(snapped);
        else
            clearSelection();
    }
}

void CaptureService::cancelSelectionDrag()
{
    if (!m_selDragActive)
        return;
    m_selDragActive = false;
    m_selDragMode.clear();
    setSelectionInternal(m_selDragOrig);
}

void CaptureService::nudgeSelection(double dx, double dy)
{
    if (!selectionAdjustable() || !hasSelection())
        return;
    const QRect bounds = m_desktopRect.isEmpty() ? ScreenSnapshot::virtualPhysicalRect()
                                                : m_desktopRect;
    QRect next = SelectionGeometry::moveBy(m_selection, QPointF(dx, dy), bounds);
    if (m_mode == QStringLiteral("record")) {
        const QRect snapped = singleScreenSnap(next);
        if (snapped.width() >= 16 && snapped.height() >= 16)
            next = snapped;
    }
    setSelectionInternal(next);
}

QString CaptureService::selectionHitName(double px, double py) const
{
    if (!selectionAdjustable() || !hasSelection())
        return QString();
    return SelectionGeometry::handleName(SelectionGeometry::hitTest(m_selection, QPointF(px, py)));
}

void CaptureService::confirmSelection()
{
    if (!hasSelection())
        return;
    if (m_mode == QStringLiteral("record") && !m_windowSelection) {
        const QRect snapped = singleScreenSnap(m_selection);
        if (snapped.width() < 16 || snapped.height() < 16)
            return;
        setSelectionInternal(snapped);
    }
    m_selDragActive = false;
    m_selDragMode.clear();
    if (m_mode == QStringLiteral("screenshot")) {
        m_activeTool = QStringLiteral("none");
        m_selectedTextIndex = -1;
        m_textEditIndex = -1;
        emit toolChanged();
        emit colorsChanged();
        setState(QStringLiteral("editing"));
    } else if (m_mode == QStringLiteral("record")) {
        startCountdown();
    } else if (m_mode == QStringLiteral("ocr")) {
        m_ocrFromEditor = false;
        startOcr();
    } else if (m_mode == QStringLiteral("scroll")) {
        startScrollCapture();
    }
}

QVariantMap CaptureService::hoverWindowAt(int physicalX, int physicalY)
{
    if (m_state != QStringLiteral("selecting") || m_selectMode != QStringLiteral("window"))
        return QVariantMap();
    const int idx = CaptureWindowList::indexAt(m_windows, QPoint(physicalX, physicalY));
    if (idx != m_hoverIndex) {
        m_hoverIndex = idx;
        emit hoverChanged();
    }
    if (idx < 0 || idx >= m_windowVariants.size())
        return QVariantMap();
    return m_windowVariants.at(idx).toMap();
}

void CaptureService::clearHoverWindow()
{
    if (m_hoverIndex == -1)
        return;
    m_hoverIndex = -1;
    emit hoverChanged();
}

void CaptureService::selectWindowHwnd(qulonglong hwnd)
{
    if (m_state != QStringLiteral("selecting"))
        return;
    const int idx = CaptureWindowList::indexOfHwnd(m_windows, static_cast<quintptr>(hwnd));
    if (idx < 0)
        return;
    selectWindowIndex(idx);
}

void CaptureService::selectWindowIndex(int index)
{
    if (m_state != QStringLiteral("selecting"))
        return;
    if (index < 0 || index >= m_windows.size())
        return;
    CaptureWindowInfo info = m_windows.at(index);
    // R26: raise the chosen window to the top before capturing it, then
    // re-read its frame in case the restore/activation moved it.
    raiseWindowForCapture(info.hwnd);
    const QRect raisedRect = ScreenSnapshot::windowFrameRect(info.hwnd);
    if (raisedRect.isValid() && !raisedRect.isEmpty())
        info.rect = raisedRect;
    m_windows[index] = info;
    m_windowVariants = CaptureWindowList::toVariantList(m_windows);

    // Re-freeze the desktop with the raised window on top so the overlay's
    // preview/countdown reflects what is actually being captured.
    QRect freshDesktopRect;
    const QImage freshDesktop = ScreenSnapshot::captureVirtualDesktop(&freshDesktopRect);
    if (!freshDesktop.isNull()) {
        m_desktop = freshDesktop;
        m_desktopRect = freshDesktopRect;
        m_screenCrops.clear();
        ++m_sessionToken;
        emit screensChanged();
    }
    emit windowsChanged();

    m_selection = info.rect;
    m_windowSelection = true;
    m_selectedHwnd = info.hwnd;
    m_windowImage = QImage();
    m_windowFromDesktop = false;
    if (m_mode != QStringLiteral("record")) {
        m_windowImage = ScreenSnapshot::captureWindowImage(info.hwnd, info.rect, m_desktop,
                                                           m_desktopRect.topLeft(),
                                                           &m_windowFromDesktop);
        if (!m_windowImage.isNull() && m_windowImage.size() != m_selection.size()) {
            m_windowImage = m_windowImage.scaled(m_selection.size(), Qt::IgnoreAspectRatio,
                                                 Qt::SmoothTransformation);
        }
    }
    m_hoverIndex = index;
    emit selectionChanged();
    emit hoverChanged();
    confirmSelection();
    if (m_state != QStringLiteral("scrolling"))
        emit overlayFocusRequested();
}

void CaptureService::selectWindowAt(int physicalX, int physicalY)
{
    if (m_state != QStringLiteral("selecting") || m_selectMode != QStringLiteral("window"))
        return;
    const int idx = CaptureWindowList::indexAt(m_windows, QPoint(physicalX, physicalY));
    if (idx < 0)
        return;
    selectWindowIndex(idx);
}

// ---------------- Editor ----------------

QPointF CaptureService::clampPointToSelection(const QPointF &p) const
{
    if (!hasSelection())
        return p;
    return SelectionGeometry::clampPoint(m_selection, p);
}

bool CaptureService::pointInSelection(const QPointF &p) const
{
    if (!hasSelection())
        return false;
    return SelectionGeometry::contains(m_selection, p);
}

QPointF CaptureService::clampTextAnchor(const QPointF &anchor, const QString &text, qreal fontSize) const
{
    if (!hasSelection())
        return anchor;
    CaptureItem probe;
    probe.type = CaptureItem::Text;
    probe.text = text;
    probe.fontSize = fontSize;
    probe.points = {QPointF(0, 0)};
    const QRectF b = CaptureModel::textBounds(probe);
    const QRect sel = m_selection;
    const qreal left = sel.x();
    const qreal top = sel.y();
    const qreal right = sel.x() + sel.width();
    const qreal bottom = sel.y() + sel.height();
    qreal x = anchor.x();
    qreal y = anchor.y();
    if (b.width() >= sel.width())
        x = left;
    else
        x = std::clamp(x, left, right - b.width());
    if (b.height() >= sel.height())
        y = top;
    else
        y = std::clamp(y, top, bottom - b.height());
    return QPointF(x, y);
}

void CaptureService::setTool(const QString &tool)
{
    static const QStringList tools = {
        QStringLiteral("none"), QStringLiteral("text"), QStringLiteral("pen"),
        QStringLiteral("arrow"), QStringLiteral("rect"), QStringLiteral("ellipse"),
        QStringLiteral("eraser")
    };
    if (!tools.contains(tool))
        return;
    endEraseStroke();
    if (m_activeTool == tool)
        return;
    m_activeTool = tool;
    if (tool == QStringLiteral("rect") || tool == QStringLiteral("ellipse"))
        m_shapeKind = tool;
    if (tool != QStringLiteral("text")) {
        m_selectedTextIndex = -1;
        m_textEditIndex = -1;
    }
    emit toolChanged();
    emit colorsChanged();
}

void CaptureService::setPenWidth(int width)
{
    endEraseStroke();
    const int clamped = qBound(1, width, 32);
    if (m_penWidth == clamped)
        return;
    m_penWidth = clamped;
    emit toolChanged();
}

void CaptureService::setTextSize(int size)
{
    endEraseStroke();
    const int clamped = qBound(8, size, 128);
    if (m_textSize == clamped)
        return;
    m_textSize = clamped;
    if (m_selectedTextIndex >= 0 && m_textEditIndex < 0
        && m_selectedTextIndex < m_model.count()) {
        const CaptureItem &item = m_model.itemAt(m_selectedTextIndex);
        if (item.type == CaptureItem::Text) {
            m_model.updateText(m_selectedTextIndex, item.text, item.color, m_textSize);
            emit annotationsChanged();
        }
    }
    emit toolChanged();
}

void CaptureService::setShapeKind(const QString &kind)
{
    if (kind != QStringLiteral("rect") && kind != QStringLiteral("ellipse"))
        return;
    if (m_shapeKind == kind)
        return;
    m_shapeKind = kind;
    emit toolChanged();
}

void CaptureService::setActiveColor(const QString &hex)
{
    const QColor color(hex);
    if (!color.isValid())
        return;
    endEraseStroke();
    if (m_activeTool == QStringLiteral("text")) {
        m_colorText = color;
        if (m_settings)
            m_settings->setCaptureColor(QStringLiteral("text"), color.name(QColor::HexRgb));
        if (m_selectedTextIndex >= 0 && m_textEditIndex < 0
            && m_selectedTextIndex < m_model.count()) {
            const CaptureItem &item = m_model.itemAt(m_selectedTextIndex);
            if (item.type == CaptureItem::Text && item.color != color) {
                m_model.updateText(m_selectedTextIndex, item.text, color, item.fontSize);
            }
        }
    } else if (m_activeTool == QStringLiteral("arrow")) {
        m_colorArrow = color;
        if (m_settings)
            m_settings->setCaptureColor(QStringLiteral("arrow"), color.name(QColor::HexRgb));
    } else {
        m_colorPen = color;
        if (m_settings)
            m_settings->setCaptureColor(QStringLiteral("pen"), color.name(QColor::HexRgb));
    }
    emit colorsChanged();
    emit annotationsChanged();
}

void CaptureService::addText(double x, double y, const QString &text)
{
    if (text.trimmed().isEmpty() || m_state != QStringLiteral("editing"))
        return;
    const QPointF raw(x, y);
    if (!pointInSelection(raw))
        return;
    const QPointF anchor = clampTextAnchor(raw, text, m_textSize);
    m_model.addText(anchor, text, m_colorText, m_textSize);
    m_selectedTextIndex = m_model.count() - 1;
    emit annotationsChanged();
    emit toolChanged();
}

void CaptureService::addPenStroke(const QVariantList &flatPoints)
{
    if (m_state != QStringLiteral("editing") || !hasSelection())
        return;
    QVector<QPointF> points;
    points.reserve(flatPoints.size() / 2);
    for (int i = 0; i + 1 < flatPoints.size(); i += 2) {
        const QPointF raw(flatPoints.at(i).toDouble(), flatPoints.at(i + 1).toDouble());
        if (points.isEmpty() && !pointInSelection(raw))
            return;
        points.push_back(clampPointToSelection(raw));
    }
    if (points.size() < 2)
        return;
    m_model.addPenStroke(points, m_colorPen, m_penWidth);
    emit annotationsChanged();
}

void CaptureService::addArrow(double x1, double y1, double x2, double y2)
{
    if (m_state != QStringLiteral("editing"))
        return;
    const QPointF start(x1, y1);
    if (!pointInSelection(start))
        return;
    const QPointF a = clampPointToSelection(start);
    const QPointF b = clampPointToSelection(QPointF(x2, y2));
    if (std::abs(a.x() - b.x()) < 1.0 && std::abs(a.y() - b.y()) < 1.0)
        return;
    m_model.addArrow(a, b, m_colorArrow, m_penWidth);
    emit annotationsChanged();
}

void CaptureService::addShape(double x1, double y1, double x2, double y2)
{
    if (m_state != QStringLiteral("editing"))
        return;
    const QPointF start(x1, y1);
    if (!pointInSelection(start))
        return;
    const QPointF a = clampPointToSelection(start);
    const QPointF b = clampPointToSelection(QPointF(x2, y2));
    if (std::abs(a.x() - b.x()) < 2.0 || std::abs(a.y() - b.y()) < 2.0)
        return;
    const bool ellipse = m_activeTool == QStringLiteral("ellipse");
    m_model.addShape(ellipse, a, b, m_colorPen, m_penWidth);
    emit annotationsChanged();
}

void CaptureService::eraseAt(double x, double y)
{
    if (m_state != QStringLiteral("editing"))
        return;
    const QPointF p(x, y);
    if (!pointInSelection(p))
        return;
    if (!m_eraseBatchActive) {
        m_model.beginBatch();
        m_eraseBatchActive = true;
    }
    if (m_model.eraseAt(p) > 0)
        emit annotationsChanged();
}

void CaptureService::eraseSegment(double x1, double y1, double x2, double y2)
{
    if (m_state != QStringLiteral("editing") || !hasSelection())
        return;
    const QPointF rawA(x1, y1);
    const QPointF rawB(x2, y2);
    const QPointF a = clampPointToSelection(rawA);
    const QPointF b = clampPointToSelection(rawB);
    if (!pointInSelection(rawA) && !pointInSelection(rawB)
        && std::abs(a.x() - b.x()) < 0.5 && std::abs(a.y() - b.y()) < 0.5)
        return;
    if (!m_eraseBatchActive) {
        m_model.beginBatch();
        m_eraseBatchActive = true;
    }
    if (m_model.eraseAlong(a, b) > 0)
        emit annotationsChanged();
}

void CaptureService::endEraseStroke()
{
    if (!m_eraseBatchActive)
        return;
    m_eraseBatchActive = false;
    m_model.endBatch();
}

void CaptureService::cancelEraseStroke()
{
    if (!m_eraseBatchActive)
        return;
    m_eraseBatchActive = false;
    m_model.cancelBatch();
    emit annotationsChanged();
}

int CaptureService::hitText(double px, double py)
{
    if (m_state != QStringLiteral("editing"))
        return -1;
    return m_model.hitTestTextIndex(QPointF(px, py));
}

void CaptureService::beginTextEdit(int index)
{
    if (m_state != QStringLiteral("editing"))
        return;
    endEraseStroke();
    m_textPrevColor = m_colorText;
    m_textPrevSize = m_textSize;
    if (index >= 0 && index < m_model.count()
        && m_model.itemAt(index).type == CaptureItem::Text) {
        const CaptureItem item = m_model.itemAt(index);
        m_textEditIndex = index;
        m_selectedTextIndex = index;
        m_activeTool = QStringLiteral("text");
        m_colorText = item.color;
        m_textSize = qBound(8, qRound(item.fontSize), 128);
    } else {
        m_textEditIndex = -1;
        m_selectedTextIndex = -1;
        m_activeTool = QStringLiteral("text");
    }
    emit toolChanged();
    emit colorsChanged();
}

bool CaptureService::commitTextEdit(int index, double x, double y, const QString &text)
{
    if (m_state != QStringLiteral("editing"))
        return false;
    endEraseStroke();
    if (text.trimmed().isEmpty()) {
        m_textEditIndex = -1;
        m_colorText = m_textPrevColor;
        m_textSize = m_textPrevSize;
        emit toolChanged();
        emit colorsChanged();
        return false;
    }
    const QPointF anchor = clampTextAnchor(QPointF(x, y), text, m_textSize);
    if (index >= 0 && index < m_model.count()
        && m_model.itemAt(index).type == CaptureItem::Text) {
        CaptureItem item = m_model.itemAt(index);
        item.text = text;
        item.color = m_colorText;
        item.fontSize = m_textSize;
        if (item.points.isEmpty())
            item.points.append(anchor);
        else
            item.points[0] = anchor;
        m_model.updateItem(index, item);
        m_selectedTextIndex = index;
    } else {
        m_model.addText(anchor, text, m_colorText, m_textSize);
        m_selectedTextIndex = m_model.count() - 1;
    }
    m_textEditIndex = -1;
    emit annotationsChanged();
    emit toolChanged();
    emit colorsChanged();
    return true;
}

void CaptureService::cancelTextEdit()
{
    m_textEditIndex = -1;
    m_colorText = m_textPrevColor;
    m_textSize = m_textPrevSize;
    emit toolChanged();
    emit colorsChanged();
}

void CaptureService::selectText(int index)
{
    if (index < 0 || index >= m_model.count()
        || m_model.itemAt(index).type != CaptureItem::Text) {
        clearSelectedText();
        return;
    }
    const CaptureItem item = m_model.itemAt(index);
    m_selectedTextIndex = index;
    if (m_activeTool == QStringLiteral("text") && m_textEditIndex < 0) {
        m_colorText = item.color;
        m_textSize = qBound(8, qRound(item.fontSize), 128);
    }
    emit toolChanged();
    emit colorsChanged();
}

void CaptureService::clearSelectedText()
{
    if (m_selectedTextIndex == -1)
        return;
    m_selectedTextIndex = -1;
    emit toolChanged();
}

bool CaptureService::moveTextItem(int index, double x, double y)
{
    if (m_state != QStringLiteral("editing") || index < 0 || index >= m_model.count())
        return false;
    endEraseStroke();
    const CaptureItem item = m_model.itemAt(index);
    if (item.type != CaptureItem::Text)
        return false;
    const QPointF anchor = clampTextAnchor(QPointF(x, y), item.text, item.fontSize);
    if (!m_model.moveItem(index, anchor))
        return false;
    emit annotationsChanged();
    return true;
}

void CaptureService::undo()
{
    if (m_state != QStringLiteral("editing"))
        return;
    endEraseStroke();
    if (m_model.undo())
        emit annotationsChanged();
}

void CaptureService::redo()
{
    if (m_state != QStringLiteral("editing"))
        return;
    endEraseStroke();
    if (m_model.redo())
        emit annotationsChanged();
}

bool CaptureService::writeImage(const QString &path, const QImage &image, QString *errorOut) const
{
    const QFileInfo info(path);
    QDir dir = info.absoluteDir();
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        if (errorOut)
            *errorOut = QStringLiteral("无法创建目录");
        return false;
    }
    const QString suffix = info.suffix().toLower();
    if (suffix == QStringLiteral("jpg") || suffix == QStringLiteral("jpeg")) {
        if (image.save(path, "JPG", 95))
            return true;
    } else if (image.save(path, "PNG")) {
        return true;
    }
    if (errorOut)
        *errorOut = QStringLiteral("无法写入文件");
    return false;
}

void CaptureService::setClipboardImage(const QImage &image)
{
    if (QClipboard *clipboard = QGuiApplication::clipboard())
        clipboard->setImage(image);
}

QString CaptureService::uniquePath(const QString &dir, const QString &baseName, const QString &ext) const
{
    QDir d(dir);
    QString candidate = d.filePath(baseName + ext);
    int n = 2;
    while (QFileInfo::exists(candidate) && n < 1000)
        candidate = d.filePath(QStringLiteral("%1_%2%3").arg(baseName).arg(n++).arg(ext));
    return candidate;
}

bool CaptureService::save()
{
    if (m_state != QStringLiteral("editing"))
        return false;
    endEraseStroke();
    const QImage base = selectionImage();
    if (base.isNull()) {
        setError(QStringLiteral("无法读取选区图像"));
        showToast(QStringLiteral("保存失败：无法读取选区"), QString(), QString(), true);
        return false;
    }
    const QImage composed = m_model.render(m_selection, base);
    const QString dir = defaultDirectory();
    QDir().mkpath(dir);
    const QString path = uniquePath(dir, QStringLiteral("Screenshot_") + timestamp(),
                                    QStringLiteral(".png"));
    QString error;
    if (!writeImage(path, composed, &error)) {
        setError(error);
        showToast(QStringLiteral("保存失败：%1").arg(error), QString(), QString(), true);
        return false;
    }
    setClipboardImage(composed);
    showToast(QStringLiteral("截图已保存"), dir, QFileInfo(path).fileName(), false);
    finishSession();
    return true;
}

bool CaptureService::saveToPath(const QString &rawPath)
{
    if (m_state != QStringLiteral("editing"))
        return false;
    endEraseStroke();
    QString path = rawPath.trimmed();
    if (path.isEmpty())
        return false;
    path = QDir::fromNativeSeparators(path);
    QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix.isEmpty()) {
        path += QStringLiteral(".png");
        suffix = QStringLiteral("png");
    }
    if (suffix != QStringLiteral("png") && suffix != QStringLiteral("jpg")
        && suffix != QStringLiteral("jpeg")) {
        const QString error = QStringLiteral("仅支持 PNG / JPG 格式");
        setError(error);
        showToast(QStringLiteral("保存失败：%1").arg(error), QString(), QString(), true);
        return false;
    }
    const QImage base = selectionImage();
    if (base.isNull()) {
        setError(QStringLiteral("无法读取选区图像"));
        showToast(QStringLiteral("保存失败：无法读取选区"), QString(), QString(), true);
        return false;
    }
    const QImage composed = m_model.render(m_selection, base);
    QString error;
    if (!writeImage(path, composed, &error)) {
        setError(error);
        showToast(QStringLiteral("保存失败：%1").arg(error), QString(), QString(), true);
        return false;
    }
    setClipboardImage(composed);
    showToast(QStringLiteral("截图已保存"),
              QFileInfo(path).absolutePath(), QFileInfo(path).fileName(), false);
    finishSession();
    return true;
}

void CaptureService::copyOnly()
{
    if (m_state != QStringLiteral("editing"))
        return;
    endEraseStroke();
    const QImage base = selectionImage();
    if (base.isNull())
        return;
    const QImage composed = m_model.render(m_selection, base);
    setClipboardImage(composed);
    showToast(QStringLiteral("已复制到剪贴板"), QString(), QString(), false);
    finishSession();
}

void CaptureService::showToast(const QString &text, const QString &folder,
                               const QString &fileName, bool error)
{
    m_toastText = text;
    m_toastFolder = folder;
    m_toastFileName = fileName;
    m_toastError = error;
    m_toastVisible = true;
    m_toastDismissing = false;
    m_toastDismissGuard.stop();
    // Drives the visible lifetime (2.5s / 4.5s error). On timeout we ask the
    // QML card to fade out; it calls App.dismissCaptureToast() when done.
    m_toastTimer.setInterval(error ? 4500 : 2500);
    m_toastTimer.start();
    emit toastChanged();
}

void CaptureService::onToastTimeout()
{
    if (m_toastVisible && !m_toastDismissing) {
        m_toastDismissing = true;
        m_toastDismissGuard.start();
        emit toastDismissRequested();
        return;
    }
    m_toastVisible = false;
    emit toastChanged();
}

void CaptureService::onToastDismissGuard()
{
    // Safety net if the QML fade never called back: resync the window.
    if (!m_toastVisible)
        return;
    m_toastDismissing = false;
    m_toastVisible = false;
    emit toastChanged();
}

void CaptureService::dismissToast()
{
    m_toastTimer.stop();
    m_toastDismissGuard.stop();
    m_toastDismissing = false;
    const bool wasVisible = m_toastVisible;
    m_toastVisible = false;
    if (wasVisible)
        emit toastChanged();
}

void CaptureService::revealToastFile()
{
    const QString folder = m_toastFolder;
    const QString fileName = m_toastFileName;
    dismissToast();
    if (!folder.isEmpty())
        emit toastRevealRequested(folder, fileName);
}

// ---------------- OCR ----------------

void CaptureService::startOcr()
{
    if (m_ocrBusy || !hasSelection())
        return;
    QImage img = selectionImage();
    if (img.isNull()) {
        m_ocrError = QStringLiteral("无法读取选区图像");
        emit ocrChanged();
        return;
    }
    m_ocrBusy = true;
    m_ocrError.clear();
    m_ocrText.clear();
    m_ocrLines.clear();
    m_ocrLanguage.clear();
    setState(QStringLiteral("ocrRunning"));
    emit ocrChanged();
    m_ocr->recognize(img, m_settings ? m_settings->captureOcrLanguage() : QStringLiteral("auto"));
}

void CaptureService::startOcrFromEditor()
{
    if (m_state != QStringLiteral("editing"))
        return;
    // OCR runs on the unannotated selection; returning to editing should land
    // back in selection move/resize state rather than a stale annotation tool.
    setTool(QStringLiteral("none"));
    m_ocrFromEditor = true;
    startOcr();
}

void CaptureService::onOcrFinished(const QVariantMap &result)
{
    if (m_state != QStringLiteral("ocrRunning"))
        return;
    m_ocrBusy = false;
    if (result.value(QStringLiteral("ok")).toBool()) {
        m_ocrText = result.value(QStringLiteral("text")).toString();
        m_ocrLines = result.value(QStringLiteral("lines")).toList();
        m_ocrLanguage = result.value(QStringLiteral("language")).toString();
        m_ocrError.clear();
    } else {
        m_ocrError = result.value(QStringLiteral("error")).toString();
        if (m_ocrError.isEmpty())
            m_ocrError = QStringLiteral("识别失败");
    }
    setState(QStringLiteral("ocrResult"));
    emit ocrChanged();
}

void CaptureService::ocrCopyAll()
{
    if (m_ocrText.isEmpty())
        return;
    if (QClipboard *clipboard = QGuiApplication::clipboard())
        clipboard->setText(m_ocrText);
    m_ocrFromEditor = false;
    finishSession();
}

void CaptureService::ocrBack()
{
    if (!m_ocrFromEditor)
        return;
    if (m_ocr)
        m_ocr->cancel();
    m_ocrBusy = false;
    m_ocrFromEditor = false;
    setState(QStringLiteral("editing"));
    emit ocrChanged();
}

void CaptureService::ocrClose()
{
    if (m_ocrFromEditor) {
        if (m_ocr)
            m_ocr->cancel();
        m_ocrBusy = false;
        m_ocrFromEditor = false;
        setState(QStringLiteral("editing"));
        emit ocrChanged();
        return;
    }
    abortCapture();
}

// ---------------- Recording ----------------

void CaptureService::startCountdown()
{
    m_countdownValue = 3;
    const int step = qMax(1, m_countdownMs / 3);
    m_countdownTimer.setInterval(step);
    m_countdownTimer.start();
    setState(QStringLiteral("countdown"));
    emit countdownChanged();
}

void CaptureService::onCountdownTick()
{
    --m_countdownValue;
    if (m_countdownValue <= 0) {
        m_countdownTimer.stop();
        m_countdownValue = 0;
        emit countdownChanged();
        startRecording();
        return;
    }
    emit countdownChanged();
}

void CaptureService::cancelCountdown()
{
    if (m_state != QStringLiteral("countdown"))
        return;
    CaptureLog::write(QStringLiteral("用户取消录屏倒计时"));
    m_countdownTimer.stop();
    m_countdownValue = 0;
    emit countdownChanged();
    abortCapture();
}

void CaptureService::startRecording()
{
    if (!hasSelection()) {
        CaptureLog::write(QStringLiteral("startRecording：无有效选区，中止"));
        abortCapture();
        return;
    }
    QString dir = recordingDirectory();
    QDir().mkpath(dir);
    const QString path = uniquePath(dir, QStringLiteral("Tender_Recording_") + timestamp(),
                                    QStringLiteral(".mp4"));
    RecordingRequest request;
    request.rect = m_windowSelection ? QRect() : m_selection;
    request.hwnd = m_windowSelection ? m_selectedHwnd : 0;
    request.fps = m_settings ? m_settings->captureRecordFps() : 30;
    request.mic = m_settings ? m_settings->captureRecordMic() : false;
    request.systemAudio = m_settings ? m_settings->captureRecordSystemAudio() : true;
    request.outputPath = path;
    request.useTemp = true;

    m_recPaused = false;
    m_recMicOn = request.mic;
    m_recSystemAudioOn = request.systemAudio;
    m_recMicAvailable = true;
    m_recSystemAudioAvailable = true;
    m_recElapsedMs = 0;
    m_recError.clear();
    m_discarding = false;
    m_recLockSuspended = false;
    m_recordingPath = path;
    m_recordingNested = false;
    m_recSelection = m_selection;
    m_recWindowSelection = m_windowSelection;
    m_recSelectedHwnd = m_selectedHwnd;
    m_recPrimaryScreenIndex = m_primaryScreenIndex;

    QString error;
    if (!m_recorder->begin(request, &error)) {
        CaptureLog::write(QStringLiteral("录屏启动失败：%1 | path=%2 rect=%3,%4,%5x%6 hwnd=%7 fps=%8 mic=%9 sys=%10")
                              .arg(error, path)
                              .arg(request.rect.x()).arg(request.rect.y())
                              .arg(request.rect.width()).arg(request.rect.height())
                              .arg(request.hwnd).arg(request.fps)
                              .arg(request.mic ? 1 : 0).arg(request.systemAudio ? 1 : 0));
        m_recError = QStringLiteral("录屏初始化失败：%1").arg(error);
        setError(m_recError);
        emit recordingChanged();
        showToast(m_recError, QString(), QString(), true);
        abortCapture();
        return;
    }
    m_recMicAvailable = m_recorder->micAvailable();
    m_recSystemAudioAvailable = m_recorder->systemAudioAvailable();
    if (!m_recMicAvailable)
        m_recMicOn = false;
    if (!m_recSystemAudioAvailable)
        m_recSystemAudioOn = false;
    m_recorderRunning = true;
    m_elapsedTimer.start();
    CaptureLog::write(QStringLiteral("录屏开始：path=%1 rect=%2,%3,%4x%5 hwnd=%6 fps=%7 mic=%8/%9 sys=%10/%11")
                          .arg(path)
                          .arg(request.rect.x()).arg(request.rect.y())
                          .arg(request.rect.width()).arg(request.rect.height())
                          .arg(request.hwnd).arg(request.fps)
                          .arg(request.mic ? 1 : 0).arg(m_recMicAvailable ? 1 : 0)
                          .arg(request.systemAudio ? 1 : 0).arg(m_recSystemAudioAvailable ? 1 : 0));
    setState(QStringLiteral("recording"));
    emit recordingChanged();
}

void CaptureService::onRecordingElapsed()
{
    if (!m_recorder)
        return;
    const qint64 ms = m_recorder->elapsedMs();
    if (ms == m_recElapsedMs)
        return;
    m_recElapsedMs = ms;
    emit recordingChanged();
}

void CaptureService::onRecorderFinished(bool ok, const QString &path)
{
    m_elapsedTimer.stop();
    m_recorderRunning = false;
    m_recLockSuspended = false;
    if (m_recordingNested) {
        // Recorder stopped while a nested capture/OCR session is open: keep
        // the nested session as a normal standalone capture.
        CaptureLog::write(QStringLiteral("录屏在嵌套捕获期间结束：ok=%1 error=%2 state=%3")
                              .arg(ok ? 1 : 0)
                              .arg(m_recorder ? m_recorder->lastError() : QString(), m_state));
        m_recordingNested = false;
        emit recordingChanged();
        return;
    }
    const bool discarding = m_discarding;
    m_discarding = false;
    const QString error = m_recorder ? m_recorder->lastError() : QString();
    const QVariantMap stats = m_recorder ? m_recorder->stats() : QVariantMap();
    if (m_state == QStringLiteral("recording")) {
        setState(QStringLiteral("idle"));
        emit overlayHideRequested();
    }
    if (discarding) {
        CaptureLog::write(QStringLiteral("录屏已放弃（未保存）：path=%1").arg(m_recordingPath));
        m_selection = QRect();
        emit selectionChanged();
        emit recordingChanged();
        return;
    }
    if (ok) {
        m_recordingPath = path;
        CaptureLog::write(QStringLiteral("录屏结束并保存：path=%1 duration=%2ms frames=%3 size=%4")
                              .arg(path,
                                   QString::number(stats.value(QStringLiteral("durationMs")).toLongLong()),
                                   QString::number(stats.value(QStringLiteral("frames")).toLongLong()),
                                   QString::number(QFileInfo(path).size())));
        if (!m_shuttingDown)
            showToast(QStringLiteral("录屏已保存"),
                      QFileInfo(path).absolutePath(), QFileInfo(path).fileName(), false);
    } else {
        const QString reason = error.isEmpty() ? QStringLiteral("未知错误") : error;
        CaptureLog::write(QStringLiteral("录屏失败：%1 | path=%2 duration=%3ms frames=%4")
                              .arg(reason, m_recordingPath,
                                   QString::number(stats.value(QStringLiteral("durationMs")).toLongLong()),
                                   QString::number(stats.value(QStringLiteral("frames")).toLongLong())));
        m_recError = reason;
        setError(reason);
        showToast(QStringLiteral("录屏失败：%1").arg(reason), QString(), QString(), true);
    }
    m_selection = QRect();
    m_model.clear();
    m_windowImage = QImage();
    m_windowSelection = false;
    m_windowFromDesktop = false;
    m_selectedHwnd = 0;
    emit selectionChanged();
    emit annotationsChanged();
    emit recordingChanged();
}

void CaptureService::togglePauseRecording()
{
    if (m_state != QStringLiteral("recording") || !m_recorder)
        return;
    m_recPaused = !m_recPaused;
    if (m_recPaused)
        m_recorder->pause();
    else if (!m_recLockSuspended)
        m_recorder->resume();
    CaptureLog::write(QStringLiteral("用户%1录屏（锁屏挂起=%2）")
                          .arg(m_recPaused ? QStringLiteral("暂停") : QStringLiteral("继续"))
                          .arg(m_recLockSuspended ? 1 : 0));
    emit recordingChanged();
}

void CaptureService::stopRecording()
{
    if (m_state != QStringLiteral("recording") || !m_recorder)
        return;
    CaptureLog::write(QStringLiteral("用户结束录屏 path=%1").arg(m_recordingPath));
    m_elapsedTimer.stop();
    m_recElapsedMs = m_recorder->elapsedMs();
    m_recorder->stop(); // emits finished synchronously -> onRecorderFinished
}

void CaptureService::discardRecording()
{
    if (m_state != QStringLiteral("recording") || !m_recorder)
        return;
    CaptureLog::write(QStringLiteral("用户放弃录屏 path=%1").arg(m_recordingPath));
    m_elapsedTimer.stop();
    m_discarding = true;
    m_recorder->discard();
}

void CaptureService::handleLockState(bool locked)
{
    if (locked) {
        // A lock surface appearing must never destroy an active recording:
        // return from a nested screenshot/OCR capture first, then keep the
        // recorder session alive and simply pause its timeline while locked.
        if (m_recordingNested) {
            CaptureLog::write(QStringLiteral("锁屏出现：从嵌套捕获退回录屏 path=%1")
                                  .arg(m_recordingPath));
            returnToRecordingFromNested();
        }
        if (m_state == QStringLiteral("recording") && m_recorder && m_recorder->recording()) {
            if (!m_recLockSuspended) {
                m_recLockSuspended = true;
                if (!m_recPaused)
                    m_recorder->pause();
                CaptureLog::write(QStringLiteral("锁屏出现：暂停录屏并保留会话 path=%1 userPaused=%2")
                                      .arg(m_recordingPath).arg(m_recPaused ? 1 : 0));
            }
            return;
        }
        if (m_state != QStringLiteral("idle")) {
            CaptureLog::write(QStringLiteral("锁屏出现：中止非录屏捕获会话 state=%1").arg(m_state));
            abortCapture();
        }
        return;
    }
    if (!m_recLockSuspended)
        return;
    m_recLockSuspended = false;
    if (m_state == QStringLiteral("recording") && m_recorder && m_recorder->recording()) {
        if (!m_recPaused)
            m_recorder->resume();
        CaptureLog::write(QStringLiteral("锁屏解除：恢复录屏 path=%1 userPaused=%2")
                              .arg(m_recordingPath).arg(m_recPaused ? 1 : 0));
    } else {
        CaptureLog::write(QStringLiteral("锁屏解除：录屏会话已不存在 state=%1 running=%2 path=%3")
                              .arg(m_state)
                              .arg(m_recorder && m_recorder->recording() ? 1 : 0)
                              .arg(m_recordingPath));
    }
}

void CaptureService::toggleMic()
{
    if (m_state != QStringLiteral("recording") || !m_recorder || !m_recMicAvailable)
        return;
    m_recMicOn = !m_recMicOn;
    m_recorder->setMicEnabled(m_recMicOn);
    if (m_settings)
        m_settings->setCaptureRecordMic(m_recMicOn);
    emit recordingChanged();
}

void CaptureService::toggleSystemAudio()
{
    if (m_state != QStringLiteral("recording") || !m_recorder || !m_recSystemAudioAvailable)
        return;
    m_recSystemAudioOn = !m_recSystemAudioOn;
    m_recorder->setSystemAudioEnabled(m_recSystemAudioOn);
    emit recordingChanged();
}

void CaptureService::setMicEnabled(bool enabled)
{
    if (m_state != QStringLiteral("recording") || !m_recorder || !m_recMicAvailable)
        return;
    if (m_recMicOn == enabled)
        return;
    m_recMicOn = enabled;
    m_recorder->setMicEnabled(enabled);
    if (m_settings)
        m_settings->setCaptureRecordMic(enabled);
    emit recordingChanged();
}

void CaptureService::setSystemAudioEnabled(bool enabled)
{
    if (m_state != QStringLiteral("recording") || !m_recorder || !m_recSystemAudioAvailable)
        return;
    if (m_recSystemAudioOn == enabled)
        return;
    m_recSystemAudioOn = enabled;
    m_recorder->setSystemAudioEnabled(enabled);
    emit recordingChanged();
}

void CaptureService::recordingScreenshot()
{
    if (m_state != QStringLiteral("recording") || m_recordingNested)
        return;
    beginNestedCapture(QStringLiteral("screenshot"));
}

void CaptureService::recordingOcr()
{
    if (m_state != QStringLiteral("recording") || m_recordingNested)
        return;
    beginNestedCapture(QStringLiteral("ocr"));
}

void CaptureService::beginNestedCapture(const QString &mode)
{
    if (m_state != QStringLiteral("recording") || m_recordingNested)
        return;
    CaptureLog::write(QStringLiteral("录屏中进入嵌套捕获 mode=%1 path=%2")
                          .arg(mode, m_recordingPath));
    m_recordingNested = true;

    clearSessionImages();
    m_model.clear();
    m_selection = QRect();
    m_selDragActive = false;
    m_eraseBatchActive = false;
    m_selectedTextIndex = -1;
    m_textEditIndex = -1;
    m_windowSelection = false;
    m_windowFromDesktop = false;
    m_selectedHwnd = 0;
    m_hoverIndex = -1;
    m_activeTool = QStringLiteral("none");
    setPreviewPopover(QString());
    m_ocrBusy = false;
    m_ocrText.clear();
    m_ocrLines.clear();
    m_ocrError.clear();
    m_ocrFromEditor = false;
    dismissToast();
    setError(QString());
    emit selectionChanged();
    emit annotationsChanged();
    emit toolChanged();
    emit ocrChanged();

    m_desktop = ScreenSnapshot::captureVirtualDesktop(&m_desktopRect);
    if (m_desktop.isNull()) {
        m_recordingNested = false;
        m_selection = m_recSelection;
        m_windowSelection = m_recWindowSelection;
        m_selectedHwnd = m_recSelectedHwnd;
        emit selectionChanged();
        showToast(QStringLiteral("截屏失败：无法截取屏幕"), QString(), QString(), true);
        return;
    }
    m_screenInfo = ScreenSnapshot::screens();
    m_primaryScreenIndex = 0;
    const QPoint cursor = QCursor::pos();
    for (int i = 0; i < m_screenInfo.size(); ++i) {
        if (m_screenInfo.at(i).logicalRect.contains(cursor)) {
            m_primaryScreenIndex = i;
            break;
        }
    }
    m_screenCrops.clear();
    ++m_sessionToken;
    buildScreenList();
    refreshWindows();

    m_mode = validMode(mode) && mode != QStringLiteral("record") ? mode
                                                                 : QStringLiteral("screenshot");
    m_selectMode = QStringLiteral("rect");
    emit modeChanged();
    emit selectModeChanged();
    emit colorsChanged();
    // OCR during recording prefills the recorded region so Enter confirms
    // immediately, while the full selection UI stays adjustable.
    if (m_mode == QStringLiteral("ocr") && m_recSelection.isValid()
        && !m_recSelection.isEmpty()) {
        setSelectionInternal(m_recSelection);
    }
    setState(QStringLiteral("selecting"));
    emit overlayShowRequested();
}

void CaptureService::returnToRecordingFromNested()
{
    if (!m_recordingNested)
        return;
    m_recordingNested = false;
    m_countdownTimer.stop();
    m_countdownValue = 0;
    if (m_ocr)
        m_ocr->cancel();
    m_ocrBusy = false;
    m_ocrFromEditor = false;
    m_ocrText.clear();
    m_ocrLines.clear();
    m_ocrError.clear();
    m_selDragActive = false;
    m_eraseBatchActive = false;
    m_selectedTextIndex = -1;
    m_textEditIndex = -1;
    m_windowImage = QImage();
    m_windowFromDesktop = false;
    m_model.clear();
    clearSessionImages();
    m_selection = m_recSelection;
    m_windowSelection = m_recWindowSelection;
    m_selectedHwnd = m_recSelectedHwnd;
    m_primaryScreenIndex = m_recPrimaryScreenIndex;
    emit selectionChanged();
    emit annotationsChanged();
    emit countdownChanged();
    emit ocrChanged();
    setState(QStringLiteral("recording"));
    emit recordingChanged();
}

// ---------------- Scrolling capture (long screenshot) ----------------

void CaptureService::restoreScrollCursor()
{
    if (!m_scrollCursorSaved)
        return;
    m_scrollCursorSaved = false;
    SetCursorPos(m_scrollSavedCursor.x(), m_scrollSavedCursor.y());
}

void CaptureService::clearScrollSession()
{
    const bool hadState = m_scrollTimer.isActive() || m_scrollPhase != ScrollPhase::Idle
        || m_scrollStep != 0 || m_scrollHeight != 0 || m_scrollTargetHwnd != 0
        || m_scrollCursorSaved || m_scrollStopRequested;
    m_scrollTimer.stop();
    m_scrollPhase = ScrollPhase::Idle;
    m_scrollStep = 0;
    m_scrollHeight = 0;
    m_scrollSettleTicks = 0;
    m_scrollForegroundRetries = 0;
    m_scrollTargetHwnd = 0;
    m_scrollStopRequested = false;
    m_scrollSettlePrev = QImage();
    m_scrollLastFrame = QImage();
    restoreScrollCursor();
    m_scrollStitcher = ScrollCapture(kScrollMaxFrames, kScrollMaxHeight);
    if (hadState)
        emit scrollChanged();
}

void CaptureService::startScrollCapture()
{
    if (m_state != QStringLiteral("selecting") || !hasSelection())
        return;
    if (m_selection.height() < kScrollMinSelectionHeight) {
        showToast(QStringLiteral("选区太矮，请选择至少 %1 px 高的区域")
                      .arg(kScrollMinSelectionHeight),
                  QString(), QString(), true);
        return;
    }
    quintptr target = m_windowSelection ? m_selectedHwnd : 0;
    if (!target) {
        const QPoint center = m_selection.center();
        const QVector<CaptureWindowInfo> windows =
            CaptureWindowList::enumerate(m_excludedWindowHwnds);
        for (const CaptureWindowInfo &info : windows) {
            if (info.rect.contains(center)) {
                target = info.hwnd;
                break;
            }
        }
    }
    if (!target) {
        showToast(QStringLiteral("未找到可滚动的窗口，请选择窗口或页面区域"), QString(), QString(),
                  true);
        return;
    }
    clearScrollSession();
    m_scrollTargetHwnd = target;
    m_scrollSavedCursor = QCursor::pos();
    m_scrollCursorSaved = true;
    m_scrollStopRequested = false;
    m_scrollForegroundRetries = 0;
    m_scrollStep = 1;
    m_scrollHeight = m_selection.height();
    emit scrollChanged();
    raiseWindowForCapture(target);
    setState(QStringLiteral("scrolling"));
    m_scrollPhase = ScrollPhase::Initial;
    m_scrollTimer.start(kScrollFirstDelayMs);
}

bool CaptureService::ensureScrollTargetForeground()
{
    const HWND target = reinterpret_cast<HWND>(m_scrollTargetHwnd);
    if (!target || !IsWindow(target)) {
        finishScrollCapture(QStringLiteral("target-lost"));
        return false;
    }
    const HWND fg = GetForegroundWindow();
    if (fg && GetAncestor(fg, GA_ROOT) == target) {
        m_scrollForegroundRetries = 0;
        return true;
    }
    if (m_scrollForegroundRetries >= 3) {
        finishScrollCapture(QStringLiteral("target-lost"));
        return false;
    }
    ++m_scrollForegroundRetries;
    raiseWindowForCapture(m_scrollTargetHwnd);
    m_scrollTimer.start(kScrollForegroundRetryMs);
    return false;
}

void CaptureService::onScrollTimer()
{
    if (m_state != QStringLiteral("scrolling"))
        return;
    if (m_scrollStopRequested) {
        stopScrollCapture();
        return;
    }
    switch (m_scrollPhase) {
    case ScrollPhase::Initial: {
        if (!ensureScrollTargetForeground())
            return;
        const QPoint center = m_selection.center();
        if (QCursor::pos() != center)
            SetCursorPos(center.x(), center.y());
        const QImage first = ScreenSnapshot::capturePhysicalRegion(m_selection);
        if (first.isNull() || first.size() != m_selection.size()
            || !m_scrollStitcher.start(first)) {
            finishScrollCapture(QStringLiteral("capture-failed"));
            return;
        }
        m_scrollLastFrame = first;
        m_scrollStep = m_scrollStitcher.frameCount();
        m_scrollHeight = m_scrollStitcher.totalHeight();
        emit scrollChanged();
        m_scrollPhase = ScrollPhase::Idle;
        m_scrollTimer.start(kScrollNextStepMs);
        break;
    }
    case ScrollPhase::Idle: {
        if (!m_scrollStitcher.active()) {
            finishScrollCapture(QStringLiteral("capture-failed"));
            return;
        }
        if (!ensureScrollTargetForeground())
            return;
        const QPoint center = m_selection.center();
        if (QCursor::pos() != center)
            SetCursorPos(center.x(), center.y());
        if (!sendWheelDown()) {
            finishScrollCapture(QStringLiteral("input-failed"));
            return;
        }
        m_scrollPhase = ScrollPhase::WaitFirst;
        m_scrollTimer.start(kScrollSettleDelayMs);
        break;
    }
    case ScrollPhase::WaitFirst: {
        const QImage cur = ScreenSnapshot::capturePhysicalRegion(m_selection);
        if (cur.isNull() || cur.size() != m_selection.size()) {
            finishScrollCapture(cur.isNull() ? QStringLiteral("capture-failed")
                                             : QStringLiteral("resized"));
            return;
        }
        m_scrollSettlePrev = cur;
        m_scrollSettleTicks = 0;
        m_scrollPhase = ScrollPhase::Polling;
        m_scrollTimer.start(kScrollSettlePollMs);
        break;
    }
    case ScrollPhase::Polling: {
        const QImage cur = ScreenSnapshot::capturePhysicalRegion(m_selection);
        if (cur.isNull() || cur.size() != m_selection.size()) {
            finishScrollCapture(cur.isNull() ? QStringLiteral("capture-failed")
                                             : QStringLiteral("resized"));
            return;
        }
        ++m_scrollSettleTicks;
        const bool moved = !m_scrollLastFrame.isNull()
            && !ScrollCapture::framesSimilar(m_scrollLastFrame, cur);
        const bool stable = ScrollCapture::framesSimilar(m_scrollSettlePrev, cur);
        if (m_scrollSettleTicks < kScrollSettleMaxPolls && (!moved || !stable)) {
            m_scrollSettlePrev = cur;
            m_scrollTimer.start(kScrollSettlePollMs);
            return;
        }
        scrollProcessFrame(cur);
        break;
    }
    }
}

void CaptureService::scrollProcessFrame(const QImage &frame)
{
    const ScrollCapture::Step step = m_scrollStitcher.addFrame(frame);
    switch (step.status) {
    case ScrollCapture::StepStatus::Appended:
        m_scrollLastFrame = frame;
        m_scrollStep = m_scrollStitcher.frameCount();
        m_scrollHeight = m_scrollStitcher.totalHeight();
        emit scrollChanged();
        m_scrollPhase = ScrollPhase::Idle;
        m_scrollForegroundRetries = 0;
        m_scrollTimer.start(kScrollNextStepMs);
        break;
    case ScrollCapture::StepStatus::Unchanged:
        finishScrollCapture(m_scrollStitcher.frameCount() <= 1 ? QStringLiteral("none")
                                                               : QStringLiteral("bottom"));
        break;
    case ScrollCapture::StepStatus::NoOverlap:
        finishScrollCapture(m_scrollStitcher.frameCount() <= 1 ? QStringLiteral("none")
                                                               : QStringLiteral("no-overlap"));
        break;
    case ScrollCapture::StepStatus::LimitReached:
        finishScrollCapture(QStringLiteral("limit"));
        break;
    }
}

void CaptureService::stopScrollCapture()
{
    if (m_state != QStringLiteral("scrolling"))
        return;
    m_scrollTimer.stop();
    finishScrollCapture(m_scrollStitcher.frameCount() > 1 ? QStringLiteral("stopped")
                                                          : QStringLiteral("none"));
}

void CaptureService::finishScrollCapture(const QString &reason)
{
    if (m_state != QStringLiteral("scrolling"))
        return;
    m_scrollTimer.stop();
    m_scrollPhase = ScrollPhase::Idle;
    m_scrollStopRequested = false;
    const bool hadFrames = m_scrollStitcher.active() && m_scrollStitcher.frameCount() > 1;
    QImage stitched;
    if (hadFrames)
        stitched = m_scrollStitcher.result();
    clearScrollSession();
    if (hadFrames && !stitched.isNull()) {
        const QString dir = defaultDirectory();
        QDir().mkpath(dir);
        const QString path = uniquePath(dir, QStringLiteral("Screenshot_") + timestamp(),
                                        QStringLiteral(".png"));
        QString error;
        if (writeImage(path, stitched, &error)) {
            setClipboardImage(stitched);
            showToast(QStringLiteral("长截图已保存"), dir, QFileInfo(path).fileName(), false);
        } else {
            setError(error);
            showToast(QStringLiteral("长截图保存失败：%1").arg(error), QString(), QString(), true);
        }
        finishSession();
        return;
    }
    QString message = QStringLiteral("滚动截屏失败");
    if (reason == QStringLiteral("none"))
        message = QStringLiteral("未检测到滚动（已到页底或该区域不可滚动）");
    else if (reason == QStringLiteral("input-failed"))
        message = QStringLiteral("无法发送滚动输入（目标窗口可能以管理员身份运行）");
    else if (reason == QStringLiteral("capture-failed"))
        message = QStringLiteral("无法读取屏幕，滚动截屏已结束");
    else if (reason == QStringLiteral("resized"))
        message = QStringLiteral("窗口尺寸发生变化，滚动截屏已结束");
    else if (reason == QStringLiteral("target-lost"))
        message = QStringLiteral("无法滚动目标窗口（已失去焦点或已关闭）");
    else if (reason == QStringLiteral("no-overlap"))
        message = QStringLiteral("页面变化过大，无法继续拼接");
    showToast(message, QString(), QString(), true);
    setState(QStringLiteral("editing"));
    emit overlayFocusRequested();
}
