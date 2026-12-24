#include "shell/FeelPreviewItem.h"

#include "core/FeelService.h"

#include <QImage>
#include <QPainter>

FeelPreviewItem::FeelPreviewItem(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setRenderTarget(QQuickPaintedItem::FramebufferObject);
}

void FeelPreviewItem::setService(QObject *service)
{
    if (m_service == service)
        return;
    if (m_service)
        disconnect(m_service, nullptr, this, nullptr);
    m_service = service;
    if (auto *feel = qobject_cast<FeelService *>(m_service))
        connect(feel, &FeelService::previewImageChanged, this, [this]() { update(); });
    emit serviceChanged();
    update();
}

void FeelPreviewItem::paint(QPainter *painter)
{
    painter->fillRect(boundingRect(), Qt::black);
    auto *feel = qobject_cast<FeelService *>(m_service);
    if (!feel)
        return;
    const QImage frame = feel->previewImage();
    if (frame.isNull())
        return;
    const QSize target = frame.size().scaled(boundingRect().size().toSize(), Qt::KeepAspectRatio);
    const QRectF dest((width() - target.width()) / 2.0, (height() - target.height()) / 2.0,
                      target.width(), target.height());
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter->drawImage(dest, frame);
}
