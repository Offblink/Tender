#pragma once

#include <QImage>
#include <QSize>
#include <QObject>
#include <QString>

#include <memory>

class QTimer;

/// Media Foundation Media Engine wrapper (frame-server mode) for Feel.
/// Handles audio/video playback, seek, playback rate, volume/mute and video frames.
class FeelMediaEngine : public QObject
{
    Q_OBJECT
public:
    explicit FeelMediaEngine(QObject *parent = nullptr);
    ~FeelMediaEngine() override;

    bool open(const QString &path, bool videoOutput);
    void close();
    bool isOpen() const;
    bool isVideo() const;
    QString sourcePath() const;

    void play();
    void pause();
    void toggle();
    void seek(qint64 ms);
    /// Seek used by thumbnail preview: drops the old frame and waits for the
    /// decoder to present the frame at the target position (no stale/black frame).
    void seekPreview(qint64 ms);
    void setVolume(int percent);
    int volume() const;
    void setMuted(bool muted);
    bool muted() const;
    void setRate(double rate);
    double rate() const;
    bool isRateSupported(double rate) const;

    qint64 position() const;
    qint64 duration() const;
    bool playing() const;
    bool paused() const;
    QImage currentFrame() const;
    QSize videoSize() const;

    void handleEngineEvent(unsigned long event, quint64 generation);

signals:
    void frameChanged();
    void positionChanged();
    void durationChanged();
    void stateChanged();
    void ended();
    void errorOccurred(const QString &message);

private:
    void tick();
    struct Impl;
    std::unique_ptr<Impl> d;
    QTimer *m_timer = nullptr;
};
