#pragma once

#include <QImage>
#include <QPoint>
#include <QRect>
#include <QRectF>
#include <QString>
#include <QVector>

/// Physical/logical display description used by capture coordinate mapping.
struct ScreenInfo {
    QString name;
    QRect logicalRect;  // Qt logical (device independent) coordinates
    QRect physicalRect; // native display pixels
    qreal dpr = 1.0;
};

/// Virtual-desktop freeze frame and window capture helpers.
///
/// Coordinates:
///  - logical: Qt widget/QML global coordinates (QScreen::geometry()).
///  - physical: native pixels (virtual desktop coordinate space, can be negative).
class ScreenSnapshot
{
public:
    static QVector<ScreenInfo> screens();
    static QRect virtualPhysicalRect();
    static QPoint physicalFromLogical(qreal logicalX, qreal logicalY, bool *ok = nullptr);
    static QRect physicalRectFromLogical(const QRectF &logical);
    static QImage captureVirtualDesktop(QRect *virtualRectOut = nullptr);
    /// Captures a physical-pixel desktop region via BitBlt, clamped to the virtual screen.
    static QImage capturePhysicalRegion(const QRect &physicalRect);
    static QRect windowFrameRect(quintptr hwnd);
    /// Captures a single window via PrintWindow(PW_RENDERFULLCONTENT), falling
    /// back to cropping the frozen desktop when PrintWindow yields a blank image
    /// (Chromium/Electron windows often do). fromDesktop reports the fallback.
    static QImage captureWindowImage(quintptr hwnd, const QRect &windowPhysicalRect,
                                     const QImage &desktop, const QPoint &desktopOrigin,
                                     bool *fromDesktop = nullptr);
};
