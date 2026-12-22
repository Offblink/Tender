#include "core/IconProvider.h"

#include <QMutexLocker>

namespace {
constexpr qint64 kDefaultIconBudget = 128LL * 1024 * 1024;
constexpr int kDefaultMaxIconDimension = 160;
} // namespace

IconStore::IconStore(qint64 budgetBytes, int maxImageDimension)
    : QQuickImageProvider(QQuickImageProvider::Image)
    , m_budget(budgetBytes > 0 ? budgetBytes : kDefaultIconBudget)
    , m_maxImageDimension(maxImageDimension > 0 ? maxImageDimension
                                                : kDefaultMaxIconDimension)
{
}

bool IconStore::isEvictableKey(const QString &key)
{
    // App icons (i2_), desktop icons (dthumb2:/dicon2:/dext2:), notification
    // icons (notifyapp-), task manager icons (tm2_) and extension-agnostic
    // desktop data are populated once and cannot be regenerated on request, so
    // they stay resident. File-browser thumbnails and per-file type icons are
    // re-created by FileManagerService whenever a folder is listed again.
    return key.startsWith(QLatin1String("vthumb2:"))
        || key.startsWith(QLatin1String("fic2:"))
        || key.startsWith(QLatin1String("fext2:"));
}

void IconStore::touchLocked(const QString &key)
{
    const auto it = m_lruPos.find(key);
    if (it != m_lruPos.end()) {
        m_lru.erase(it.value());
        m_lruPos.erase(it);
    }
    m_lru.push_front(key);
    m_lruPos.insert(key, m_lru.begin());
}

void IconStore::trimToBudgetLocked(const QString &protectedKey)
{
    while (m_bytes > m_budget && m_images.size() > 1) {
        bool evicted = false;
        for (auto it = m_lru.rbegin(); it != m_lru.rend(); ++it) {
            if (*it == protectedKey || !isEvictableKey(*it))
                continue;
            const QString victim = *it;
            const auto imgIt = m_images.find(victim);
            if (imgIt != m_images.end()) {
                m_bytes -= imgIt->bytes;
                m_images.erase(imgIt);
            }
            m_lruPos.remove(victim);
            m_lru.remove(victim);
            evicted = true;
            break;
        }
        if (!evicted)
            break;
    }
}

void IconStore::setImage(const QString &key, const QImage &image)
{
    if (key.isEmpty() || image.isNull())
        return;
    QImage stored = image;
    if (m_maxImageDimension > 0
        && (stored.width() > m_maxImageDimension
            || stored.height() > m_maxImageDimension)) {
        stored = stored.scaled(m_maxImageDimension, m_maxImageDimension,
                               Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    const qint64 bytes = qint64(stored.sizeInBytes());
    QMutexLocker locker(&m_mutex);
    const auto it = m_images.find(key);
    if (it != m_images.end()) {
        m_bytes -= it->bytes;
        it->image = stored;
        it->bytes = bytes;
    } else {
        m_images.insert(key, Entry{stored, bytes});
    }
    m_bytes += bytes;
    touchLocked(key);
    trimToBudgetLocked(key);
}

QImage IconStore::image(const QString &key) const
{
    QMutexLocker locker(&m_mutex);
    return m_images.value(key).image;
}

bool IconStore::contains(const QString &key) const
{
    QMutexLocker locker(&m_mutex);
    return m_images.contains(key);
}

qint64 IconStore::bytesUsed() const
{
    QMutexLocker locker(&m_mutex);
    return m_bytes;
}

int IconStore::count() const
{
    QMutexLocker locker(&m_mutex);
    return m_images.size();
}

QImage IconStore::requestImage(const QString &id, QSize *size,
                               const QSize &requestedSize)
{
    QString key = id;
    while (key.startsWith(QLatin1Char('/')))
        key.remove(0, 1);
    QImage img;
    {
        QMutexLocker locker(&m_mutex);
        const auto it = m_images.find(key);
        if (it != m_images.end()) {
            img = it->image;
            touchLocked(key);
        }
    }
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
