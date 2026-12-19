#pragma once

#include "core/FaceTemplates.h"

#include <QImage>
#include <QObject>
#include <QThread>
#include <QVector>

class FaceEngine;

/// GUI-thread facade for the face worker thread. The camera is only opened on
/// demand (overlay unlock / PIN-modal verify / enrollment) and released on stop.
class FaceService : public QObject
{
    Q_OBJECT
public:
    explicit FaceService(QObject *parent = nullptr);
    ~FaceService() override;

    static bool cameraPresent();

    void beginVerify(const FaceTemplateSet &templates);
    void beginEnroll();
    void stop();

signals:
    void stateChanged(const QString &state, const QString &text);
    void previewReady(const QImage &image);
    void verified(float similarity);
    void enrollStage(int stage, const QString &message, int captured);
    void enrollDone(const QVector<QVector<float>> &templates);

private:
    void ensureWorker();

    QThread *m_thread = nullptr;
    FaceEngine *m_engine = nullptr;
};
