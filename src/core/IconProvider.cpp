#include "core/IconProvider.h"

IconStore::IconStore()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

void IconStore::setImage(const QString &key, const QImage &image)
{
    if (key.isEmpty() || image.isNull())
        return;
    m_images.insert(key, image);
}

QImage IconStore::image(const QString &key) const
{
    return m_images.value(key);
}

bool IconStore::contains(const QString &key) const
{
    return m_images.contains(key);
}

QImage IconStore::requestImage(const QString &id, QSize *size,
                               const QSize &requestedSize)
{
    QString key = id;
    while (key.startsWith(QLatin1Char('/')))
        key.remove(0, 1);
    QImage img = m_images.value(key);
    if (img.isNull()) {
        QImage placeholder(1, 1, QImage::Format_ARGB32_Premultiplied);
        placeholder.fill(Qt::transparent);
        if (size)
            *size = placeholder.size();
        return placeholder;
    }
    if (requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0
        && (requestedSize.width() < img.width() || requestedSize.height() < img.height())) {
        img = img.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (size)
        *size = img.size();
    return img;
}
