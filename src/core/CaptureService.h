#pragma once

#include "core/CaptureModel.h"
#include "core/CaptureWindowList.h"
#include "core/ScreenSnapshot.h"
#include "core/ScrollCapture.h"

#include <QColor>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

class OcrService;
class ScreenRecorder;
class Settings;

/// QML-facing facade for Tender Capture (PrtSc): selection, annotation,
/// save/copy, OCR and recording. Coordinates are virtual-desktop physical
/// pixels; QML overlays convert their local logical coordinates.
class CaptureService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString mode READ mode NOTIFY modeChanged)
    Q_PROPERTY(QString selectMode READ selectMode NOTIFY selectModeChanged)
    Q_PROPERTY(QRect selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList screens READ screens NOTIFY screensChanged)
    Q_PROPERTY(int primaryScreenIndex READ primaryScreenIndex NOTIFY screensChanged)
    Q_PROPERTY(int sessionToken READ sessionToken NOTIFY screensChanged)
    Q_PROPERTY(QVariantList annotations READ annotations NOTIFY annotationsChanged)
    Q_PROPERTY(QString activeTool READ activeTool NOTIFY toolChanged)
    Q_PROPERTY(int penWidth READ penWidth NOTIFY toolChanged)
    Q_PROPERTY(int textSize READ textSize NOTIFY toolChanged)
    Q_PROPERTY(QString shapeKind READ shapeKind NOTIFY toolChanged)
    Q_PROPERTY(QString activeColor READ activeColor NOTIFY colorsChanged)
    Q_PROPERTY(QString colorText READ colorText NOTIFY colorsChanged)
    Q_PROPERTY(QString colorPen READ colorPen NOTIFY colorsChanged)
    Q_PROPERTY(QString colorArrow READ colorArrow NOTIFY colorsChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY annotationsChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY annotationsChanged)
    Q_PROPERTY(QVariantList windowList READ windowList NOTIFY windowsChanged)
    Q_PROPERTY(int hoverWindowIndex READ hoverWindowIndex NOTIFY hoverChanged)
    Q_PROPERTY(QRect hoverRect READ hoverRect NOTIFY hoverChanged)
    Q_PROPERTY(bool ocrBusy READ ocrBusy NOTIFY ocrChanged)
    Q_PROPERTY(QString ocrText READ ocrText NOTIFY ocrChanged)
    Q_PROPERTY(QVariantList ocrLines READ ocrLines NOTIFY ocrChanged)
    Q_PROPERTY(QString ocrError READ ocrError NOTIFY ocrChanged)
    Q_PROPERTY(QString ocrLanguage READ ocrLanguage NOTIFY ocrChanged)
    Q_PROPERTY(bool ocrFromEditor READ ocrFromEditor NOTIFY ocrChanged)
    Q_PROPERTY(int countdownValue READ countdownValue NOTIFY countdownChanged)
    Q_PROPERTY(int countdownMs READ countdownMs WRITE setCountdownMs NOTIFY countdownChanged)
    Q_PROPERTY(bool recPaused READ recPaused NOTIFY recordingChanged)
    Q_PROPERTY(bool recMicOn READ recMicOn NOTIFY recordingChanged)
    Q_PROPERTY(bool recSystemAudioOn READ recSystemAudioOn NOTIFY recordingChanged)
    Q_PROPERTY(bool recMicAvailable READ recMicAvailable NOTIFY recordingChanged)
    Q_PROPERTY(bool recSystemAudioAvailable READ recSystemAudioAvailable NOTIFY recordingChanged)
    Q_PROPERTY(qint64 recElapsedMs READ recElapsedMs NOTIFY recordingChanged)
    Q_PROPERTY(QString recError READ recError NOTIFY recordingChanged)
    Q_PROPERTY(QPoint recordBarPos READ recordBarPos WRITE setRecordBarPos NOTIFY recordBarPosChanged)
    Q_PROPERTY(QPoint topBarPos READ topBarPos WRITE setTopBarPos NOTIFY topBarPosChanged)
    Q_PROPERTY(int scrollStep READ scrollStep NOTIFY scrollChanged)
    Q_PROPERTY(int scrollHeight READ scrollHeight NOTIFY scrollChanged)
    Q_PROPERTY(bool toastVisible READ toastVisible NOTIFY toastChanged)
    Q_PROPERTY(QString toastText READ toastText NOTIFY toastChanged)
    Q_PROPERTY(QString toastFolder READ toastFolder NOTIFY toastChanged)
    Q_PROPERTY(QString toastFileName READ toastFileName NOTIFY toastChanged)
    Q_PROPERTY(bool toastError READ toastError NOTIFY toastChanged)
    Q_PROPERTY(int selectedTextIndex READ selectedTextIndex NOTIFY toolChanged)
    Q_PROPERTY(QString previewPopover READ previewPopover WRITE setPreviewPopover NOTIFY previewPopoverChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(QString defaultSavePath READ defaultSavePath NOTIFY selectionChanged)

public:
    explicit CaptureService(Settings *settings, QObject *parent = nullptr);
    ~CaptureService() override;

    void setAccentColor(const QString &hex);

    QString state() const { return m_state; }
    QString mode() const { return m_mode; }
    QString selectMode() const { return m_selectMode; }
    QRect selection() const { return m_selection; }
    bool hasSelection() const { return m_selection.isValid() && !m_selection.isEmpty(); }
    QVariantList screens() const { return m_screenList; }
    QVector<ScreenInfo> screenLayout() const { return m_screenInfo; }
    int primaryScreenIndex() const { return m_primaryScreenIndex; }
    int sessionToken() const { return m_sessionToken; }
    QVariantList annotations() const;
    QString activeTool() const { return m_activeTool; }
    int penWidth() const { return m_penWidth; }
    int textSize() const { return m_textSize; }
    QString shapeKind() const { return m_shapeKind; }
    QString activeColor() const;
    QString colorText() const { return m_colorText.name(QColor::HexRgb); }
    QString colorPen() const { return m_colorPen.name(QColor::HexRgb); }
    QString colorArrow() const { return m_colorArrow.name(QColor::HexRgb); }
    bool canUndo() const { return m_model.canUndo(); }
    bool canRedo() const { return m_model.canRedo(); }
    QVariantList windowList() const { return m_windowVariants; }
    int hoverWindowIndex() const { return m_hoverIndex; }
    QRect hoverRect() const;
    bool ocrBusy() const { return m_ocrBusy; }
    QString ocrText() const { return m_ocrText; }
    QVariantList ocrLines() const { return m_ocrLines; }
    QString ocrError() const { return m_ocrError; }
    QString ocrLanguage() const { return m_ocrLanguage; }
    bool ocrFromEditor() const { return m_ocrFromEditor; }
    int countdownValue() const { return m_countdownValue; }
    int countdownMs() const { return m_countdownMs; }
    void setCountdownMs(int ms);
    bool recPaused() const { return m_recPaused; }
    bool recMicOn() const { return m_recMicOn; }
    bool recSystemAudioOn() const { return m_recSystemAudioOn; }
    bool recMicAvailable() const { return m_recMicAvailable; }
    bool recSystemAudioAvailable() const { return m_recSystemAudioAvailable; }
    qint64 recElapsedMs() const { return m_recElapsedMs; }
    QString recError() const { return m_recError; }
    bool recordingNested() const { return m_recordingNested; }
    bool recorderRunning() const { return m_recorderRunning; }
    QPoint recordBarPos() const;
    void setRecordBarPos(const QPoint &pos);
    QPoint topBarPos() const;
    void setTopBarPos(const QPoint &pos);
    int scrollStep() const { return m_scrollStep; }
    int scrollHeight() const { return m_scrollHeight; }
    bool toastVisible() const { return m_toastVisible; }
    QString toastText() const { return m_toastText; }
    QString toastFolder() const { return m_toastFolder; }
    QString toastFileName() const { return m_toastFileName; }
    bool toastError() const { return m_toastError; }
    int selectedTextIndex() const { return m_selectedTextIndex; }
    QString previewPopover() const { return m_previewPopover; }
    void setPreviewPopover(const QString &kind);
    QString lastError() const { return m_lastError; }
    QString defaultSavePath() const;

    /// Own-process windows to hide from the window picker (shell surfaces).
    /// Own windows absent from this set (file window, settings page, picker…)
    /// remain selectable.
    void setExcludedWindowHwnds(const QSet<quintptr> &hwnds) { m_excludedWindowHwnds = hwnds; }

    // Image provider helpers
    QImage screenImage(int screenIndex);
    QImage selectionImage() const; // cropped to selection size (window image or desktop crop)

    // Session control
    Q_INVOKABLE void begin(bool windowMode = false, const QString &modeOverride = QString());
    void beginPreview(const QString &mode, const QImage &syntheticDesktop);
    Q_INVOKABLE void abortCapture();
    Q_INVOKABLE void escape();
    Q_INVOKABLE void discard();
    Q_INVOKABLE void setMode(const QString &mode);
    Q_INVOKABLE void setSelectMode(const QString &mode);
    Q_INVOKABLE void rectPicked(double x, double y, double w, double h);
    Q_INVOKABLE void setSelectionRect(double x, double y, double w, double h);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE QString beginSelectionDrag(double px, double py);
    Q_INVOKABLE void dragSelectionTo(double px, double py, bool keepAspect);
    Q_INVOKABLE void endSelectionDrag();
    Q_INVOKABLE void cancelSelectionDrag();
    Q_INVOKABLE void nudgeSelection(double dx, double dy);
    Q_INVOKABLE QString selectionHitName(double px, double py) const;
    Q_INVOKABLE void confirmSelection();
    Q_INVOKABLE QVariantMap hoverWindowAt(int physicalX, int physicalY);
    Q_INVOKABLE void clearHoverWindow();
    Q_INVOKABLE void selectWindowHwnd(qulonglong hwnd);
    Q_INVOKABLE void selectWindowIndex(int index);
    Q_INVOKABLE void selectWindowAt(int physicalX, int physicalY);

    // Editor
    Q_INVOKABLE void setTool(const QString &tool);
    Q_INVOKABLE void setPenWidth(int width);
    Q_INVOKABLE void setTextSize(int size);
    Q_INVOKABLE void setShapeKind(const QString &kind);
    Q_INVOKABLE void setActiveColor(const QString &hex);
    Q_INVOKABLE void addText(double x, double y, const QString &text);
    Q_INVOKABLE void addPenStroke(const QVariantList &flatPoints);
    Q_INVOKABLE void addArrow(double x1, double y1, double x2, double y2);
    Q_INVOKABLE void addShape(double x1, double y1, double x2, double y2);
    Q_INVOKABLE void eraseAt(double x, double y);
    Q_INVOKABLE void eraseSegment(double x1, double y1, double x2, double y2);
    Q_INVOKABLE void endEraseStroke();
    Q_INVOKABLE void cancelEraseStroke();
    Q_INVOKABLE int hitText(double px, double py);
    Q_INVOKABLE void beginTextEdit(int index);
    Q_INVOKABLE bool commitTextEdit(int index, double x, double y, const QString &text);
    Q_INVOKABLE void cancelTextEdit();
    Q_INVOKABLE void selectText(int index);
    Q_INVOKABLE void clearSelectedText();
    Q_INVOKABLE bool moveTextItem(int index, double x, double y);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool saveToPath(const QString &path);
    Q_INVOKABLE void copyOnly();
    Q_INVOKABLE void revealToastFile();
    Q_INVOKABLE void dismissToast();
    Q_INVOKABLE QString defaultFileName() const;
    Q_INVOKABLE QString defaultDirectory() const;

    // OCR
    Q_INVOKABLE void startOcr();
    Q_INVOKABLE void startOcrFromEditor();
    Q_INVOKABLE void ocrCopyAll();
    Q_INVOKABLE void ocrBack();
    Q_INVOKABLE void ocrClose();

    // Recording
    Q_INVOKABLE void cancelCountdown();
    Q_INVOKABLE void togglePauseRecording();
    Q_INVOKABLE void stopRecording();
    Q_INVOKABLE void discardRecording();
    Q_INVOKABLE void toggleMic();
    Q_INVOKABLE void toggleSystemAudio();
    Q_INVOKABLE void setMicEnabled(bool enabled);
    Q_INVOKABLE void setSystemAudioEnabled(bool enabled);
    Q_INVOKABLE void recordingScreenshot();
    Q_INVOKABLE void recordingOcr();

    // Scrolling capture (long screenshot)
    Q_INVOKABLE void stopScrollCapture();

    /// Called when a Tender lock surface (idle lock screen or app-lock
    /// overlay) appears/disappears. An active recording is paused for the
    /// locked period and resumed on unlock instead of being discarded.
    void handleLockState(bool locked);

    // CLI probe helpers
    bool hasActiveOverlay() const { return m_state != QStringLiteral("idle"); }
    Q_INVOKABLE void debugPreviewSetup(const QString &state, double x, double y, double w,
                                       double h, const QString &tool, const QString &popover);
    void shutdown();

signals:
    void stateChanged();
    void modeChanged();
    void selectModeChanged();
    void selectionChanged();
    void screensChanged();
    void annotationsChanged();
    void toolChanged();
    void colorsChanged();
    void windowsChanged();
    void hoverChanged();
    void ocrChanged();
    void countdownChanged();
    void recordingChanged();
    void toastChanged();
    void previewPopoverChanged();
    void recordBarPosChanged();
    void topBarPosChanged();
    void scrollChanged();
    void lastErrorChanged();
    void overlayShowRequested();
    void overlayHideRequested();
    void overlayFocusRequested();
    void toastDismissRequested();
    void toastRevealRequested(const QString &folder, const QString &fileName);
    void captureRecorded(const QVariantMap &record);

private slots:
    void onCountdownTick();
    void onRecordingElapsed();
    void onScrollTimer();
    void onOcrFinished(const QVariantMap &result);
    void onRecorderFinished(bool ok, const QString &path);
    void onToastTimeout();
    void onToastDismissGuard();

private:
    void setState(const QString &state);
    void buildScreenList();
    void refreshWindows();
    void startCountdown();
    void startRecording();
    void finishSession();
    void clearSessionImages();
    void setSelectionInternal(const QRect &rect);
    bool selectionAdjustable() const;
    QRect singleScreenSnap(const QRect &rect) const;
    QPointF clampPointToSelection(const QPointF &p) const;
    QPointF clampTextAnchor(const QPointF &anchor, const QString &text, qreal fontSize) const;
    bool pointInSelection(const QPointF &p) const;
    void showToast(const QString &text, const QString &folder,
                   const QString &fileName = QString(), bool error = false);
    void setError(const QString &error);
    bool writeImage(const QString &path, const QImage &image, QString *errorOut) const;
    static void setClipboardImage(const QImage &image);
    QString uniquePath(const QString &dir, const QString &baseName, const QString &ext) const;
    void beginNestedCapture(const QString &mode);
    void returnToRecordingFromNested();
    QPoint screenshotDir() const;
    QString recordingDirectory() const;
    void recoverOrphanedRecordings();

    // Scrolling capture (long screenshot)
    void startScrollCapture();
    bool ensureScrollTargetForeground();
    void scrollProcessFrame(const QImage &frame);
    void finishScrollCapture(const QString &reason);
    void clearScrollSession();
    void restoreScrollCursor();

    Settings *m_settings = nullptr;
    CaptureModel m_model;
    OcrService *m_ocr = nullptr;
    ScreenRecorder *m_recorder = nullptr;

    QString m_state = QStringLiteral("idle");
    QString m_mode = QStringLiteral("screenshot");
    QString m_selectMode = QStringLiteral("rect");
    QRect m_selection;
    QImage m_desktop;
    QRect m_desktopRect;
    QVector<ScreenInfo> m_screenInfo;
    QVariantList m_screenList;
    QHash<int, QImage> m_screenCrops;
    int m_primaryScreenIndex = 0;
    int m_sessionToken = 0;
    QVector<CaptureWindowInfo> m_windows;
    QVariantList m_windowVariants;
    QSet<quintptr> m_excludedWindowHwnds;
    int m_hoverIndex = -1;
    quintptr m_selectedHwnd = 0;
    bool m_windowSelection = false;
    QImage m_windowImage;
    bool m_windowFromDesktop = false;

    QString m_activeTool = QStringLiteral("none");
    int m_penWidth = 4;
    int m_textSize = 24;
    QString m_shapeKind = QStringLiteral("rect");
    QColor m_colorText = QColor(QStringLiteral("#FFFFFF"));
    QColor m_colorPen = QColor(QStringLiteral("#4C8DF6"));
    QColor m_colorArrow = QColor(QStringLiteral("#FFFFFF"));
    QString m_accentColor = QStringLiteral("#4C8DF6");

    QTimer m_countdownTimer;
    int m_countdownValue = 0;
    int m_countdownMs = 3000;

    enum class ScrollPhase { Initial, Idle, WaitFirst, Polling };
    ScrollCapture m_scrollStitcher;
    QTimer m_scrollTimer;
    ScrollPhase m_scrollPhase = ScrollPhase::Idle;
    QImage m_scrollSettlePrev;
    QImage m_scrollLastFrame;
    int m_scrollSettleTicks = 0;
    int m_scrollForegroundRetries = 0;
    int m_scrollStep = 0;
    int m_scrollHeight = 0;
    quintptr m_scrollTargetHwnd = 0;
    QPoint m_scrollSavedCursor;
    bool m_scrollCursorSaved = false;
    bool m_scrollStopRequested = false;

    QTimer m_elapsedTimer;
    bool m_recPaused = false;
    bool m_recMicOn = false;
    bool m_recSystemAudioOn = true;
    bool m_recMicAvailable = true;
    bool m_recSystemAudioAvailable = true;
    qint64 m_recElapsedMs = 0;
    QString m_recError;
    bool m_discarding = false;
    bool m_shuttingDown = false;
    QStringList m_recoveredPaths;
    QString m_recordingPath;
    // Recording session stays alive while a full screenshot/OCR capture
    // session runs in the same overlays (nested capture).
    bool m_recordingNested = false;
    bool m_recorderRunning = false;
    bool m_recLockSuspended = false;
    QRect m_recSelection;
    bool m_recWindowSelection = false;
    quintptr m_recSelectedHwnd = 0;
    int m_recPrimaryScreenIndex = 0;

    bool m_ocrBusy = false;
    QString m_ocrText;
    QVariantList m_ocrLines;
    QString m_ocrError;
    QString m_ocrLanguage;
    bool m_ocrFromEditor = false;

    bool m_toastVisible = false;
    QString m_toastText;
    QString m_toastFolder;
    QString m_toastFileName;
    bool m_toastError = false;
    QString m_previewPopover;
    QTimer m_toastTimer;
    QTimer m_toastDismissGuard;
    bool m_toastDismissing = false;

    int m_selectedTextIndex = -1;
    int m_textEditIndex = -1;
    QColor m_textPrevColor = QColor(QStringLiteral("#FFFFFF"));
    int m_textPrevSize = 24;
    bool m_eraseBatchActive = false;

    bool m_selDragActive = false;
    QRect m_selDragOrig;
    QString m_selDragMode;
    QPointF m_selDragStart;

    QString m_lastError;
};
