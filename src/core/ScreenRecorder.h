#pragma once
#include <QObject>
#include <QRect>
#include <QString>
#include <QVariantMap>

#include <memory>

struct RecordingRequest {
    QRect rect;            // global physical pixels (single monitor) OR empty when hwnd != 0
    quintptr hwnd = 0;
    int fps = 30;
    bool mic = false;
    bool systemAudio = true;
    QString outputPath;
    bool useTemp = false;  // true: write outputPath + ".part.mp4" then rename; false: write directly
};

class ScreenRecorder : public QObject {
    Q_OBJECT
public:
    explicit ScreenRecorder(QObject *parent = nullptr);
    ~ScreenRecorder() override;
    bool begin(const RecordingRequest &request, QString *errorOut = nullptr);
    void pause();
    void resume();
    void setMicEnabled(bool enabled);
    void setSystemAudioEnabled(bool enabled);
    void stop();
    void discard();
    bool recording() const;
    bool paused() const;
    qint64 elapsedMs() const;
    bool micAvailable() const;
    bool systemAudioAvailable() const;
    QString outputPath() const;
    QString lastError() const;
    QVariantMap stats() const; // durationMs, frames, audioSamples, fileSize, width, height, fps, videoCodec, audioCodec, encoder
signals:
    void elapsed(qint64 ms);
    void finished(bool ok, const QString &path);
    void failed(const QString &error);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
