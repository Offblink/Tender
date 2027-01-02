#pragma once

#include <QImage>
#include <QQuickImageProvider>

class LockService;

/// Serves the user's personal avatar (settings → 个人信息) as a centre-cropped,
/// circularly masked image for the idle lock screen cover and unlock card.
/// URL: image://profileavatar/<revision> (revision busts QML image caching).
class ProfileAvatarProvider : public QQuickImageProvider
{
public:
    explicit ProfileAvatarProvider(LockService *lock);

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    LockService *m_lock = nullptr;
};
