#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

#include <memory>

class Settings;

/// Dyn integration: GIF desktop wallpaper rendered behind the icons via D3D11 + DirectComposition.
class WallpaperService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(QString gifPath READ gifPath NOTIFY changed)
    Q_PROPERTY(QString gifUrl READ gifUrl NOTIFY changed)
    Q_PROPERTY(QString crop READ crop NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(qreal screenAspect READ screenAspect NOTIFY changed)

public:
    explicit WallpaperService(Settings *settings, QObject *parent = nullptr);
    ~WallpaperService() override;

    bool active() const;
    QString gifPath() const;
    QString gifUrl() const;
    QString crop() const;
    QString error() const;
    QString statusText() const;
    qreal screenAspect() const;
    QString presetPath() const;

    void startFromSettings();
    void shutdown();

    Q_INVOKABLE void setPresetPath(const QString &path);
    Q_INVOKABLE QString takePresetPath();

    Q_INVOKABLE void pickGif();
    Q_INVOKABLE QVariantMap inspectGif(const QString &path) const;
    Q_INVOKABLE bool apply(const QString &path, const QString &crop = QString());
    Q_INVOKABLE void stop();

signals:
    void changed();
    void pickerRequested(const QString &mode, const QString &filter, const QString &startDir,
                         const QString &requester);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
    Settings *m_settings = nullptr;
};
