#include "shell/MagnifierItem.h"

#include <QPainter>
#include <QPainterPath>
#include <QPen>

MagnifierItem::MagnifierItem(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setRenderTarget(QQuickPaintedItem::FramebufferObject);
    setAntialiasing(true);
}

void MagnifierItem::setProgress(qreal value)
{
    const qreal clamped = qBound(0.0, value, 1.0);
    if (qFuzzyCompare(clamped + 1.0, m_progress + 1.0))
        return;
    m_progress = clamped;
    update();
    emit progressChanged();
}

void MagnifierItem::setAccent(const QColor &color)
{
    if (m_accent == color)
        return;
    m_accent = color;
    update();
    emit accentChanged();
}

void MagnifierItem::setFrame(const QImage &image)
{
    m_frame = image;
    update();
}

void MagnifierItem::paint(QPainter *painter)
{
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

    const qreal w = width();
    const qreal h = height();
    const qreal size = qMin(w, h);
    if (size <= 1.0)
        return;
    const QPointF c(w / 2.0, h / 2.0);
    const qreal eased = qBound(0.0, m_progress, 1.0);
    const qreal d = size * (0.6 + 0.4 * eased);
    const qreal scale = size / 220.0;

    if (!m_frame.isNull() && d > 1.0) {
        QPainterPath path;
        path.addEllipse(c, d / 2.0, d / 2.0);
        painter->save();
        painter->setClipPath(path);
        const QRectF target(c.x() - d / 2.0, c.y() - d / 2.0, d, d);
        painter->drawImage(target, m_frame, QRectF(m_frame.rect()));
        painter->restore();
    }

    if (eased <= 0.02)
        return;

    QColor ring = m_accent;
    ring.setAlpha(int(230 * eased));
    QPen ringPen(ring, qMax(1.5, 3.0 * scale));
    ringPen.setJoinStyle(Qt::RoundJoin);
    painter->setPen(ringPen);
    painter->setBrush(Qt::NoBrush);
    painter->drawEllipse(c, d / 2.0, d / 2.0);

    QColor cross = m_accent;
    cross.setAlpha(int(185 * eased));
    QPen crossPen(cross, qMax(1.0, 1.2 * scale));
    crossPen.setCapStyle(Qt::RoundCap);
    painter->setPen(crossPen);
    const qreal r = 6.0 * scale;
    const qreal g = 12.0 * scale;
    painter->drawLine(QPointF(c.x() - g, c.y()), QPointF(c.x() - r, c.y()));
    painter->drawLine(QPointF(c.x() + r, c.y()), QPointF(c.x() + g, c.y()));
    painter->drawLine(QPointF(c.x(), c.y() - g), QPointF(c.x(), c.y() - r));
    painter->drawLine(QPointF(c.x(), c.y() + r), QPointF(c.x(), c.y() + g));
}
