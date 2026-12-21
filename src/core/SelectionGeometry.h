#pragma once

#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QString>

#include <algorithm>
#include <cmath>

/// Pure selection-rectangle geometry shared by QML interaction (through
/// CaptureService Q_INVOKABLE wrappers) and unit tests. Coordinates are
/// virtual-desktop physical pixels.
namespace SelectionGeometry {

constexpr int MinSize = 16;
constexpr int HandleMargin = 8;

enum Handle {
    None = 0,
    Left = 1,
    Right = 2,
    Top = 4,
    Bottom = 8,
    TopLeft = Top | Left,
    TopRight = Top | Right,
    BottomLeft = Bottom | Left,
    BottomRight = Bottom | Right,
    Move = 16
};

inline QRectF toRectF(const QRect &r)
{
    return QRectF(r.x(), r.y(), r.width(), r.height());
}

inline QRect toRect(const QRectF &r)
{
    return QRect(qRound(r.x()), qRound(r.y()), qRound(r.width()), qRound(r.height()));
}

/// Normalize a drag between two points into a positive rect.
inline QRect rectFromPoints(const QPointF &a, const QPointF &b, bool keepAspect = false)
{
    qreal x1 = std::min(a.x(), b.x());
    qreal x2 = std::max(a.x(), b.x());
    qreal y1 = std::min(a.y(), b.y());
    qreal y2 = std::max(a.y(), b.y());
    if (keepAspect) {
        const qreal w = x2 - x1;
        const qreal h = y2 - y1;
        const qreal side = std::max(w, h);
        if (b.x() >= a.x())
            x2 = x1 + side;
        else
            x1 = x2 - side;
        if (b.y() >= a.y())
            y2 = y1 + side;
        else
            y1 = y2 - side;
    }
    return QRect(qRound(x1), qRound(y1), qRound(x2 - x1), qRound(y2 - y1));
}

/// Clamp a point into a rect (empty rect returns the point unchanged).
inline QPointF clampPoint(const QRect &r, const QPointF &p)
{
    if (r.isEmpty())
        return p;
    const qreal right = r.x() + r.width();
    const qreal bottom = r.y() + r.height();
    return QPointF(std::clamp(p.x(), qreal(r.x()), right),
                   std::clamp(p.y(), qreal(r.y()), bottom));
}

inline bool contains(const QRect &r, const QPointF &p)
{
    return !r.isEmpty() && p.x() >= r.x() && p.x() <= r.x() + r.width()
        && p.y() >= r.y() && p.y() <= r.y() + r.height();
}

/// Keep a rect inside bounds; if it is larger than bounds on an axis, trim it
/// to bounds. Empty bounds disables clamping.
inline QRect clampRect(const QRect &r, const QRect &bounds)
{
    if (bounds.isEmpty())
        return r;
    QRect out = r;
    if (out.width() > bounds.width()) {
        out.setWidth(bounds.width());
        out.moveLeft(bounds.left());
    }
    if (out.height() > bounds.height()) {
        out.setHeight(bounds.height());
        out.moveTop(bounds.top());
    }
    if (out.left() < bounds.left())
        out.moveLeft(bounds.left());
    if (out.top() < bounds.top())
        out.moveTop(bounds.top());
    if (out.right() > bounds.right())
        out.moveRight(bounds.right());
    if (out.bottom() > bounds.bottom())
        out.moveBottom(bounds.bottom());
    return out;
}

/// Move a rect by a delta, keeping it inside bounds.
inline QRect moveBy(const QRect &r, const QPointF &delta, const QRect &bounds)
{
    QRect out = r.translated(qRound(delta.x()), qRound(delta.y()));
    return clampRect(out, bounds);
}

/// Hit-test the 8 resize handles + interior Move on the selection rect.
inline int hitTest(const QRect &r, const QPointF &p, int margin = HandleMargin)
{
    if (!r.isValid() || r.width() <= 0 || r.height() <= 0)
        return None;
    const QRectF rf = toRectF(r);
    const qreal m = margin;
    if (p.x() < rf.left() - m || p.x() > rf.right() + m
        || p.y() < rf.top() - m || p.y() > rf.bottom() + m)
        return None;

    // Small selections: corners win, then edges, then interior.
    const qreal cornerZone = std::min<qreal>(m, std::max<qreal>(4.0, std::min(rf.width(), rf.height()) / 2.5));
    const bool nearLeft = std::abs(p.x() - rf.left()) <= cornerZone;
    const bool nearRight = std::abs(p.x() - rf.right()) <= cornerZone;
    const bool nearTop = std::abs(p.y() - rf.top()) <= cornerZone;
    const bool nearBottom = std::abs(p.y() - rf.bottom()) <= cornerZone;

    if ((nearLeft || nearRight) && (nearTop || nearBottom)) {
        int h = 0;
        h |= nearLeft ? Left : Right;
        h |= nearTop ? Top : Bottom;
        return h;
    }
    if (nearLeft)
        return Left;
    if (nearRight)
        return Right;
    if (nearTop)
        return Top;
    if (nearBottom)
        return Bottom;
    if (rf.contains(p))
        return Move;
    return None;
}

inline QString handleName(int handle)
{
    switch (handle) {
    case Move: return QStringLiteral("move");
    case Left: return QStringLiteral("left");
    case Right: return QStringLiteral("right");
    case Top: return QStringLiteral("top");
    case Bottom: return QStringLiteral("bottom");
    case TopLeft: return QStringLiteral("top-left");
    case TopRight: return QStringLiteral("top-right");
    case BottomLeft: return QStringLiteral("bottom-left");
    case BottomRight: return QStringLiteral("bottom-right");
    default: return QString();
    }
}

inline int handleFromName(const QString &name)
{
    if (name == QStringLiteral("move")) return Move;
    if (name == QStringLiteral("left")) return Left;
    if (name == QStringLiteral("right")) return Right;
    if (name == QStringLiteral("top")) return Top;
    if (name == QStringLiteral("bottom")) return Bottom;
    if (name == QStringLiteral("top-left")) return TopLeft;
    if (name == QStringLiteral("top-right")) return TopRight;
    if (name == QStringLiteral("bottom-left")) return BottomLeft;
    if (name == QStringLiteral("bottom-right")) return BottomRight;
    return None;
}

/// Resize orig by dragging `handle` to pointer p. Handles can be dragged past
/// the opposite edge (normalized orientation). Enforces MinSize, optional
/// aspect lock for corner handles, and clamps to bounds when non-empty.
inline QRect resize(const QRect &orig, int handle, const QPointF &p, bool keepAspect = false,
                    const QRect &bounds = QRect(), int minSize = MinSize)
{
    if (handle == None || handle == Move)
        return clampRect(orig, bounds);
    const bool hasLeft = (handle & Left) != 0;
    const bool hasRight = (handle & Right) != 0;
    const bool hasTop = (handle & Top) != 0;
    const bool hasBottom = (handle & Bottom) != 0;

    const qreal origLeft = orig.left();
    const qreal origRight = orig.right() + 1.0; // QRect::right is inclusive
    const qreal origTop = orig.top();
    const qreal origBottom = orig.bottom() + 1.0;

    qreal left = hasLeft ? p.x() : origLeft;
    qreal right = hasRight ? p.x() : origRight;
    qreal top = hasTop ? p.y() : origTop;
    qreal bottom = hasBottom ? p.y() : origBottom;

    // Resize one axis around the fixed (opposite) edge. Dragging past the fixed
    // edge flips the rect to the pointer's side; the moving edge never comes
    // closer than minSize to the fixed edge.
    const auto resizeAxis = [minSize](bool movesLow, qreal fixedEdge, qreal pointer,
                                      qreal &lo, qreal &hi) {
        if (!movesLow && std::abs(pointer - fixedEdge) < 1e-9)
            return;
        if (movesLow) {
            // Fixed edge is `hi`; low edge follows pointer.
            hi = fixedEdge;
            if (pointer <= fixedEdge - minSize)
                lo = pointer;
            else
                lo = (pointer > fixedEdge) ? fixedEdge : fixedEdge - minSize;
            if (pointer > fixedEdge) {
                lo = fixedEdge;
                hi = std::max(pointer, fixedEdge + minSize);
            }
        } else {
            // Fixed edge is `lo`; high edge follows pointer.
            lo = fixedEdge;
            if (pointer >= fixedEdge + minSize)
                hi = pointer;
            else
                hi = (pointer < fixedEdge) ? fixedEdge : fixedEdge + minSize;
            if (pointer < fixedEdge) {
                hi = fixedEdge;
                lo = std::min(pointer, fixedEdge - minSize);
            }
        }
    };

    if (hasLeft)
        resizeAxis(true, origRight, left, left, right);
    else if (hasRight)
        resizeAxis(false, origLeft, right, left, right);
    if (hasTop)
        resizeAxis(true, origBottom, top, top, bottom);
    else if (hasBottom)
        resizeAxis(false, origTop, bottom, top, bottom);

    if (keepAspect && ((hasLeft || hasRight) && (hasTop || hasBottom))) {
        const qreal aspect = orig.height() > 0 ? qreal(orig.width()) / orig.height() : 1.0;
        qreal w = right - left;
        qreal h = bottom - top;
        if (w / std::max<qreal>(h, 1e-6) > aspect)
            h = w / std::max<qreal>(aspect, 1e-6);
        else
            w = h * aspect;
        w = std::max<qreal>(w, minSize);
        h = std::max<qreal>(h, minSize);
        if (hasLeft)
            left = right - w;
        else
            right = left + w;
        if (hasTop)
            top = bottom - h;
        else
            bottom = top + h;
    }

    QRect out(qRound(left), qRound(top), qRound(right - left), qRound(bottom - top));
    if (out.width() < minSize)
        out.setWidth(minSize);
    if (out.height() < minSize)
        out.setHeight(minSize);
    return clampRect(out, bounds);
}

} // namespace SelectionGeometry
