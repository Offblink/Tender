#include "core/ProfileAvatarProvider.h"

#include "core/LockService.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>

ProfileAvatarProvider::ProfileAvatarProvider(LockService *lock)
    : QQuickImageProvider(QQuickImageProvider::Image)
    , m_lock(lock)
{
}

QImage ProfileAvatarProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    Q_UNUSED(id);
    if (!m_lock)
        return {};
    const QString path = m_lock->profileAvatar();
    if (path.isEmpty())
        return {};
    const QImage source(path);
    if (source.isNull())
        return {};
    const int side = std::min(source.width(), source.height());
    if (side <= 0)
        return {};
    const QRect crop((source.width() - side) / 2, (source.height() - side) / 2, side, side);
    int target = 256;
    if (requestedSize.isValid()) {
        const int req = std::max(requestedSize.width(), requestedSize.height());
        if (req > 0)
            target = std::clamp(req, 32, 512);
    }
    const QImage square = source.copy(crop)
                              .scaled(target, target, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                              .convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QImage out(target, target, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath clip;
    clip.addEllipse(QRectF(0.0, 0.0, target, target));
    painter.setClipPath(clip);
    painter.drawImage(QRect(0, 0, target, target), square);
    painter.end();
    if (size)
        *size = out.size();
    return out;
}
