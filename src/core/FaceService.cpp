#include "core/FaceService.h"

#include "core/FaceEngine.h"

#include <QMetaObject>

FaceService::FaceService(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<FaceTemplateSet>("FaceTemplateSet");
    qRegisterMetaType<QVector<QVector<float>>>("QVector<QVector<float>>");
}

FaceService::~FaceService()
{
    if (m_thread) {
        if (m_engine) {
            QMetaObject::invokeMethod(m_engine, "shutdown", Qt::BlockingQueuedConnection);
        }
        m_thread->quit();
        m_thread->wait(4000);
    }
    m_engine = nullptr;
}

bool FaceService::cameraPresent()
{
    return FaceEngine::cameraPresent();
}

void FaceService::ensureWorker()
{
    if (m_thread)
        return;
    m_thread = new QThread(this);
    m_engine = new FaceEngine();
    m_engine->moveToThread(m_thread);
    connect(m_engine, &FaceEngine::stateChanged, this, &FaceService::stateChanged);
    connect(m_engine, &FaceEngine::previewReady, this, &FaceService::previewReady);
    connect(m_engine, &FaceEngine::verified, this, &FaceService::verified);
    connect(m_engine, &FaceEngine::enrollStage, this, &FaceService::enrollStage);
    connect(m_engine, &FaceEngine::enrollDone, this, &FaceService::enrollDone);
    connect(m_thread, &QThread::finished, m_engine, &QObject::deleteLater);
    m_thread->start();
}

void FaceService::beginVerify(const FaceTemplateSet &templates)
{
    ensureWorker();
    QMetaObject::invokeMethod(m_engine, "startVerify", Qt::QueuedConnection,
                              Q_ARG(FaceTemplateSet, templates));
}

void FaceService::beginEnroll()
{
    ensureWorker();
    QMetaObject::invokeMethod(m_engine, "startEnroll", Qt::QueuedConnection);
}

void FaceService::stop()
{
    if (m_engine)
        QMetaObject::invokeMethod(m_engine, "stop", Qt::QueuedConnection);
}
