#include "core/LockBackgroundProvider.h"

#include <QColor>
#include <QMutexLocker>

#include <algorithm>
#include <cmath>

namespace {

// Blur sigma per level, in source-image pixels (the artwork is 2848x1600 and
// is drawn full-screen with PreserveAspectCrop, so on a 2240x1400 display
// these read as roughly 12 / 31 / 66 physical px of blur).
constexpr double kLevelSigma[LockBackgroundProvider::LevelCount] = {0.0, 14.0, 36.0, 76.0};

void boxBlurHorizontal(const QImage &src, QImage &dst, int radius)
{
    const int w = src.width();
    const int h = src.height();
    const int window = radius * 2 + 1;
    for (int y = 0; y < h; ++y) {
        const QRgb *in = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        QRgb *out = reinterpret_cast<QRgb *>(dst.scanLine(y));
        int sr = 0, sg = 0, sb = 0;
        for (int x = -radius; x <= radius; ++x) {
            const QRgb p = in[std::clamp(x, 0, w - 1)];
            sr += qRed(p);
            sg += qGreen(p);
            sb += qBlue(p);
        }
        for (int x = 0; x < w; ++x) {
            out[x] = qRgb(sr / window, sg / window, sb / window);
            const QRgb drop = in[std::clamp(x - radius, 0, w - 1)];
            const QRgb add = in[std::clamp(x + radius + 1, 0, w - 1)];
            sr += qRed(add) - qRed(drop);
            sg += qGreen(add) - qGreen(drop);
            sb += qBlue(add) - qBlue(drop);
        }
    }
}

void boxBlurVertical(const QImage &src, QImage &dst, int radius)
{
    const int w = src.width();
    const int h = src.height();
    const int window = radius * 2 + 1;
    for (int x = 0; x < w; ++x) {
        int sr = 0, sg = 0, sb = 0;
        for (int y = -radius; y <= radius; ++y) {
            const QRgb p = reinterpret_cast<const QRgb *>(src.constScanLine(std::clamp(y, 0, h - 1)))[x];
            sr += qRed(p);
            sg += qGreen(p);
            sb += qBlue(p);
        }
        for (int y = 0; y < h; ++y) {
            reinterpret_cast<QRgb *>(dst.scanLine(y))[x] = qRgb(sr / window, sg / window, sb / window);
            const QRgb drop = reinterpret_cast<const QRgb *>(src.constScanLine(std::clamp(y - radius, 0, h - 1)))[x];
            const QRgb add = reinterpret_cast<const QRgb *>(src.constScanLine(std::clamp(y + radius + 1, 0, h - 1)))[x];
            sr += qRed(add) - qRed(drop);
            sg += qGreen(add) - qGreen(drop);
            sb += qBlue(add) - qBlue(drop);
        }
    }
}

QImage blurredLevel(const QImage &source, double sigma)
{
    // Blurred output carries no fine detail: work at half resolution to keep
    // both the cost and the cached image (and GPU texture) small.
    const QSize halfSize(std::max(1, source.width() / 2), std::max(1, source.height() / 2));
    QImage work = source.scaled(halfSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                      .convertToFormat(QImage::Format_RGB32);
    // Three box passes approximate a gaussian of sigma ~= sqrt(r * (r + 1)).
    const double halfSigma = sigma / 2.0;
    const int radius = std::max(1, int(std::lround((std::sqrt(1.0 + 4.0 * halfSigma * halfSigma) - 1.0) / 2.0)));
    QImage scratch(work.size(), QImage::Format_RGB32);
    for (int pass = 0; pass < 3; ++pass) {
        boxBlurHorizontal(work, scratch, radius);
        boxBlurVertical(scratch, work, radius);
    }
    return work;
}

} // namespace

LockBackgroundProvider::LockBackgroundProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

QImage LockBackgroundProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    Q_UNUSED(requestedSize);
    bool ok = false;
    const int requested = id.toInt(&ok);
    const QImage image = levelImage(ok ? std::clamp(requested, 0, int(LevelCount) - 1) : 0);
    if (size)
        *size = image.size();
    return image;
}

QImage LockBackgroundProvider::levelImage(int index)
{
    QMutexLocker locker(&m_mutex);
    if (m_levels[0].isNull()) {
        const QImage source(QStringLiteral(":/assets/lock_background.jpg"));
        if (!source.isNull())
            m_levels[0] = source.convertToFormat(QImage::Format_RGB32);
    }
    if (index > 0 && m_levels[index].isNull() && !m_levels[0].isNull())
        m_levels[index] = blurredLevel(m_levels[0], kLevelSigma[index]);
    return m_levels[index];
}
