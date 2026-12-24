#pragma once

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QQuickImageProvider>
#include <QString>

#include <list>

/// Serves Feel library thumbnails via image://feelthumb/<base64url(path)>.
/// Keeps a bounded in-memory LRU (default 256) of decoded/scaled thumbnails.
class FeelThumbProvider : public QQuickImageProvider
{
public:
    explicit FeelThumbProvider(int maxEntries = 256);

    QImage requestImage(const QString &id, QSize *size,
                        const QSize &requestedSize) override;

    static QString encodePath(const QString &path);
    static QString decodeId(const QString &id);
    static QString urlForPath(const QString &path);

    int count() const;
    void clear();

private:
    void touchLocked(const QString &key);
    void trimLocked(const QString &protectedKey);

    mutable QMutex m_mutex;
    QHash<QString, QImage> m_cache;
    std::list<QString> m_lru; // most-recent first
    QHash<QString, std::list<QString>::iterator> m_lruPos;
    int m_maxEntries = 256;
};
