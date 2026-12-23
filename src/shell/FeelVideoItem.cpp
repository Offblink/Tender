#include "shell/FeelVideoItem.h"

#include "core/FeelService.h"

#include <QImage>
#include <QPainter>

FeelVideoItem::FeelVideoItem(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setRenderTarget(QQuickPaintedItem::FramebufferObject);
}

void FeelVideoItem::setService(QObject *service)
{
    if (m_service == service)
        return;
    if (m_service) {
        disconnect(m_service, nullptr, this, nullptr);
    }
    m_service = service;
    if (auto *feel = qobject_cast<FeelService *>(m_service)) {
        connect(feel, &FeelService::frameImageChanged, this, [this]() { update(); });
    }
    emit serviceChanged();
    update();
}

void FeelVideoItem::paint(QPainter *painter)
{
    painter->fillRect(boundingRect(), Qt::black);
    auto *feel = qobject_cast<FeelService *>(m_service);
    if (!feel)
        return;
    const QImage frame = feel->frameImage();
    if (frame.isNull())
        return;
    const QSize target = frame.size().scaled(boundingRect().size().toSize(), Qt::KeepAspectRatio);
    const QRectF dest((width() - target.width()) / 2.0, (height() - target.height()) / 2.0,
                      target.width(), target.height());
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter->drawImage(dest, frame);
}
