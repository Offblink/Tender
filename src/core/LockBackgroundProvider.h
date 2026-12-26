#pragma once

#include <QQuickImageProvider>

class LockService;

/// Serves the in-memory desktop snapshot captured right before the idle lock
/// screen appears. Never persisted to disk. QML requests a small sourceSize to
/// get a soft (downscaled + smooth-upscaled) backdrop.
class LockBackgroundProvider : public QQuickImageProvider
{
public:
    explicit LockBackgroundProvider(LockService *lock);

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    LockService *m_lock = nullptr;
};
