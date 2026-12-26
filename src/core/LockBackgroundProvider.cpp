#include "core/LockBackgroundProvider.h"

#include "core/LockService.h"

#include <QImage>

LockBackgroundProvider::LockBackgroundProvider(LockService *lock)
    : QQuickImageProvider(QQuickImageProvider::Image)
    , m_lock(lock)
{
}

QImage LockBackgroundProvider::requestImage(const QString &id, QSize *size,
                                            const QSize &requestedSize)
{
    Q_UNUSED(id);
    QImage image = m_lock ? m_lock->lockScreenBackground() : QImage();
    if (image.isNull()) {
        if (size)
            *size = QSize();
        return image;
    }
    if (requestedSize.width() > 0 && requestedSize.height() > 0
        && (requestedSize.width() < image.width() || requestedSize.height() < image.height())) {
        image = image.scaled(requestedSize, Qt::KeepAspectRatioByExpanding,
                             Qt::SmoothTransformation);
    }
    if (size)
        *size = image.size();
    return image;
}
