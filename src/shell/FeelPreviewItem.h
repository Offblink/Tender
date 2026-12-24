#pragma once

#include <QQuickPaintedItem>

/// Paints FeelService::previewImage() (progress-bar hover preview thumbnail).
class FeelPreviewItem : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(QObject *service READ service WRITE setService NOTIFY serviceChanged)
public:
    explicit FeelPreviewItem(QQuickItem *parent = nullptr);

    QObject *service() const { return m_service; }
    void setService(QObject *service);
    void paint(QPainter *painter) override;

signals:
    void serviceChanged();

private:
    QObject *m_service = nullptr;
};
