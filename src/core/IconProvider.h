#pragma once

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QQuickImageProvider>

#include <list>

/// Stores app/window icons and serves them to QML via image://icon/<key>.
/// Keeps a bounded LRU cache so long file-browser sessions cannot grow the
/// process without limit.
class IconStore : public QQuickImageProvider
{
public:
    explicit IconStore(qint64 budgetBytes = 128LL * 1024 * 1024,
                       int maxImageDimension = 160);

    void setImage(const QString &key, const QImage &image);
    QImage image(const QString &key) const;
    bool contains(const QString &key) const;

    qint64 bytesUsed() const;
    int count() const;

    QImage requestImage(const QString &id, QSize *size,
                        const QSize &requestedSize) override;

private:
    struct Entry {
        QImage image;
        qint64 bytes = 0;
    };

    static bool isEvictableKey(const QString &key);
    void touchLocked(const QString &key);
    void trimToBudgetLocked(const QString &protectedKey);

    QHash<QString, Entry> m_images;
    std::list<QString> m_lru; // most-recently-touched first
    QHash<QString, std::list<QString>::iterator> m_lruPos;
    qint64 m_bytes = 0;
    qint64 m_budget = 128LL * 1024 * 1024;
    int m_maxImageDimension = 160;
    mutable QMutex m_mutex;
};
