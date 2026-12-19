#pragma once

#include "core/FaceTemplates.h"

#include <QImage>
#include <QMetaType>
#include <QObject>
#include <QRectF>
#include <QString>
#include <QVector>

#include <memory>

Q_DECLARE_METATYPE(QVector<QVector<float>>)

struct FaceImageProbeResult
{
    bool ok = false;
    QString error;
    bool detected = false;
    float score = 0.0f;
    float norm = 0.0f;
    QRectF box;
    bool detected2 = false;
    float similarity = 0.0f;
    int templatesCount = 0;
};

/// Worker object (lives on a dedicated QThread): opens the webcam, runs YuNet
/// (FaceDetectorYN) + SFace (FaceRecognizerSF), verifies or enrolls embeddings.
class FaceEngine : public QObject
{
    Q_OBJECT
public:
    explicit FaceEngine(QObject *parent = nullptr);
    ~FaceEngine() override;

    static bool cameraPresent();

public slots:
    void startVerify(const FaceTemplateSet &templates);
    void startEnroll();
    void stop();
    void shutdown();

signals:
    void stateChanged(const QString &state, const QString &text);
    void previewReady(const QImage &image);
    void verified(float similarity);
    void enrollStage(int stage, const QString &message, int captured);
    void enrollDone(const QVector<QVector<float>> &templates);

private slots:
    void tick();

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

/// Offline probe: detect + embed one (or compare two) image file(s) without a camera.
FaceImageProbeResult probeFaceImages(const QString &imagePath, const QString &secondImagePath = QString());
