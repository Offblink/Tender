#include "core/FeelThumbProvider.h"

#include <QImageReader>
#include <QMutexLocker>
#include <QUrl>

namespace {
QImage placeholder()
{
    QImage img(1, 1, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    return img;
}
} // namespace

FeelThumbProvider::FeelThumbProvider(int maxEntries)
    : QQuickImageProvider(QQuickImageProvider::Image)
    , m_maxEntries(qMax(1, maxEntries))
{
}

QString FeelThumbProvider::encodePath(const QString &path)
{
    if (path.isEmpty())
        return QString();
    return QString::fromLatin1(path.toUtf8().toBase64(QByteArray::Base64UrlEncoding
                                                      | QByteArray::OmitTrailingEquals));
}

QString FeelThumbProvider::decodeId(const QString &id)
{
    QString key = id;
    while (key.startsWith(QLatin1Char('/')))
        key.remove(0, 1);
    if (key.isEmpty())
        return QString();
    const QByteArray raw = QByteArray::fromBase64(
        key.toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::AbortOnBase64DecodingErrors);
    if (raw.isEmpty())
        return QString();
    return QString::fromUtf8(raw);
}

QString FeelThumbProvider::urlForPath(const QString &path)
{
    const QString id = encodePath(path);
    return id.isEmpty() ? QString() : (QStringLiteral("image://feelthumb/") + id);
}

void FeelThumbProvider::touchLocked(const QString &key)
{
    const auto it = m_lruPos.find(key);
    if (it != m_lruPos.end()) {
        m_lru.erase(it.value());
        m_lruPos.erase(it);
    }
    m_lru.push_front(key);
    m_lruPos.insert(key, m_lru.begin());
}

void FeelThumbProvider::trimLocked(const QString &protectedKey)
{
    while (m_cache.size() > m_maxEntries && !m_lru.empty()) {
        const QString victim = m_lru.back();
        if (victim == protectedKey && m_lru.size() > 1) {
            // Move current to front and retry from the real LRU tail.
            touchLocked(victim);
            continue;
        }
        m_lru.pop_back();
        m_lruPos.remove(victim);
        m_cache.remove(victim);
    }
}

QImage FeelThumbProvider::requestImage(const QString &id, QSize *size,
                                       const QSize &requestedSize)
{
    const QString key = id.startsWith(QLatin1Char('/')) ? id.mid(1) : id;
    const QString path = decodeId(key);
    if (path.isEmpty()) {
        if (size)
            *size = QSize(1, 1);
        return placeholder();
    }
    QString local = path;
    if (local.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
        const QUrl url(local);
        if (url.isLocalFile())
            local = url.toLocalFile();
    }

    QImage img;
    {
        QMutexLocker locker(&m_mutex);
        const auto it = m_cache.find(key);
        if (it != m_cache.end()) {
            img = it.value();
            touchLocked(key);
        }
    }
    if (img.isNull()) {
        const QSize target = (requestedSize.isValid() && requestedSize.width() > 0
                              && requestedSize.height() > 0)
                                 ? requestedSize
                                 : QSize(320, 180);
        QImageReader reader(local);
        reader.setAutoTransform(true);
        const QSize native = reader.size();
        if (native.isValid() && (native.width() > target.width() || native.height() > target.height()))
            reader.setScaledSize(native.scaled(target, Qt::KeepAspectRatio));
        img = reader.read();
        if (img.isNull()) {
            QImage fallback(local);
            if (!fallback.isNull()) {
                fallback = fallback.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                img = fallback;
            }
        }
        if (img.isNull()) {
            if (size)
                *size = QSize(1, 1);
            return placeholder();
        }
        if (img.width() > target.width() || img.height() > target.height())
            img = img.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QMutexLocker locker(&m_mutex);
        m_cache.insert(key, img);
        touchLocked(key);
        trimLocked(key);
    }
    if (size)
        *size = img.size();
    return img;
}

int FeelThumbProvider::count() const
{
    QMutexLocker locker(&m_mutex);
    return m_cache.size();
}

void FeelThumbProvider::clear()
{
    QMutexLocker locker(&m_mutex);
    m_cache.clear();
    m_lru.clear();
    m_lruPos.clear();
}
