#pragma once

#include <QHash>
#include <QImage>
#include <QQuickImageProvider>

/// Stores app/window icons and serves them to QML via image://icon/<key>.
class IconStore : public QQuickImageProvider
{
public:
    IconStore();

    void setImage(const QString &key, const QImage &image);
    QImage image(const QString &key) const;
    bool contains(const QString &key) const;

    QImage requestImage(const QString &id, QSize *size,
                        const QSize &requestedSize) override;

private:
    QHash<QString, QImage> m_images;
};
