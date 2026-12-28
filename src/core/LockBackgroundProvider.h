#pragma once

#include <QImage>
#include <QMutex>
#include <QQuickImageProvider>

/// Serves the bundled idle-lock artwork as a small stack of pre-blurred
/// levels (0 = sharp, higher = blurrier). QML crossfades adjacent levels with
/// the reveal progress so the backdrop blurs progressively while swiping up,
/// without a shader or the Qt Quick Effects module.
class LockBackgroundProvider : public QQuickImageProvider
{
public:
    enum { LevelCount = 4 };

    LockBackgroundProvider();

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    QImage levelImage(int index);

    QMutex m_mutex;
    QImage m_levels[LevelCount];
};
