#pragma once

#include <QQuickPaintedItem>

/// Renders frames from FeelService's Media Foundation engine.
class FeelVideoItem : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(QObject *service READ service WRITE setService NOTIFY serviceChanged)
public:
    explicit FeelVideoItem(QQuickItem *parent = nullptr);

    QObject *service() const { return m_service; }
    void setService(QObject *service);
    void paint(QPainter *painter) override;

signals:
    void serviceChanged();

private:
    QObject *m_service = nullptr;
};
