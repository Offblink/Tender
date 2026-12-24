#pragma once

#include "core/ScreenSnapshot.h"

#include <QJsonObject>
#include <QObject>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QTimer>
#include <QVector>

class MagnifierItem;
class QQuickWindow;
class QVariantAnimation;
class Settings;

/// Ctrl-hold screen magnifier overlay (peek): holding Ctrl alone pops a
/// circular lens next to the cursor; releasing Ctrl retracts it. Uses the
/// keyboard hook's Ctrl state, never a mouse hook, so right clicks stay native.
class MagnifierService : public QObject
{
    Q_OBJECT
public:
    static constexpr int kHoldDelayMs = 220;
    static constexpr int kTickMs = 33;
    static constexpr int kPopMs = 220;
    static constexpr int kRetractMs = 150;
    static constexpr int kMinSize = 120;
    static constexpr int kMaxSize = 400;
    static constexpr qreal kMinZoom = 1.2;
    static constexpr qreal kMaxZoom = 6.0;
    static constexpr int kMinOffset = 0;
    static constexpr int kMaxOffset = 80;

    explicit MagnifierService(Settings *settings, QObject *parent = nullptr);
    ~MagnifierService() override;

    /// Places the overlay next to the cursor, flipping to the opposite side
    /// near screen edges and staying inside the cursor's screen.
    static QPoint overlayPosition(const QPointF &cursorLogical, const QRect &screenLogical,
                                  int size, int offset);
    /// Physical pixel size of the captured source region for `overlaySize`
    /// logical pixels at magnification `zoom` on a screen with `dpr`.
    static int grabPhysicalSize(int overlaySize, qreal zoom, qreal dpr);
    /// Square capture rect centered on the physical cursor, clamped inside
    /// the screen's physical rect.
    static QRect grabPhysicalRect(const QPoint &cursorPhysical, const QRect &screenPhysical,
                                  int physicalSize);
    static QJsonObject probeObject();
    static bool probeToFile(const QString &path);

    void setWindow(QQuickWindow *window);
    void shutdown();
    /// Scratch verification: show the lens now and retract after `durationMs`.
    void previewShow(int durationMs);
    bool active() const { return m_active; }

public slots:
    void onCtrlDown();
    void onCtrlUp();
    void cancel();

signals:
    void activeChanged();

private:
    void onHoldTimeout();
    void onTick();
    void onSettingsChanged();
    void showMagnifier();
    void retract();
    void animateProgress(qreal target, int durationMs, int easingType);
    void hideNow();
    void applySize();
    const ScreenInfo *screenFor(const QPointF &cursorLogical) const;
    void captureAt(const QPointF &cursorLogical, const ScreenInfo &info);

    Settings *m_settings = nullptr;
    QQuickWindow *m_window = nullptr;
    MagnifierItem *m_item = nullptr;
    QTimer m_holdTimer;
    QTimer m_tickTimer;
    QVariantAnimation *m_anim = nullptr;
    QVector<ScreenInfo> m_screens;
    bool m_held = false;
    bool m_active = false;
    qreal m_progress = 0.0;
    int m_lastSize = 0;
};
