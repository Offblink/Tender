#pragma once

#include <QColor>
#include <QImage>
#include <QQuickPaintedItem>

/// Paints the magnifier lens: circular clip of the latest captured frame,
/// accent ring and center crosshair, scaled by progress (0..1) for the
/// pop / retract animation.
class MagnifierItem : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(qreal progress READ progress WRITE setProgress NOTIFY progressChanged)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY accentChanged)
public:
    explicit MagnifierItem(QQuickItem *parent = nullptr);

    qreal progress() const { return m_progress; }
    void setProgress(qreal value);
    QColor accent() const { return m_accent; }
    void setAccent(const QColor &color);
    void setFrame(const QImage &image);
    void paint(QPainter *painter) override;

signals:
    void progressChanged();
    void accentChanged();

private:
    QImage m_frame;
    qreal m_progress = 0.0;
    QColor m_accent = QColor(108, 160, 255);
};
