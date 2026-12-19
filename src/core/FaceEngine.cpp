#include "core/FaceEngine.h"

#include "core/Settings.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfobjects.h>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/objdetect.hpp>
#include <opencv2/objdetect/face.hpp>
#include <opencv2/videoio.hpp>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QThread>
#include <QTimer>

#include <cmath>
#include <vector>

namespace {

const char kYunetResource[] = ":/face/face_detection_yunet_2023mar.onnx";
const char kSfaceResource[] = ":/face/face_recognition_sface_2021dec.onnx";
const char kYunetFile[] = "face_detection_yunet_2023mar.onnx";
const char kSfaceFile[] = "face_recognition_sface_2021dec.onnx";

constexpr int kFrameWidth = 640;
constexpr int kFrameHeight = 480;
constexpr int kPreviewWidth = 240;
constexpr int kPreviewHeight = 180;
constexpr int kTickMs = 80;
constexpr int kEnrollSamples = 3;

struct Models
{
    cv::Ptr<cv::FaceDetectorYN> detector;
    cv::Ptr<cv::FaceRecognizerSF> recognizer;
    bool loaded = false;
    bool tried = false;
};

bool copyResourceToFile(const QString &resource, const QString &target, QString *error)
{
    QFile src(resource);
    if (!src.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("缺少人脸模型资源");
        return false;
    }
    const qint64 size = src.size();
    QFileInfo info(target);
    if (info.exists() && info.size() == size)
        return true;
    QDir().mkpath(info.absolutePath());
    QSaveFile out(target);
    if (!out.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("无法写入人脸模型缓存");
        return false;
    }
    const QByteArray data = src.readAll();
    if (data.size() != size || out.write(data) != data.size() || !out.commit()) {
        if (error)
            *error = QStringLiteral("无法写入人脸模型缓存");
        return false;
    }
    return true;
}

bool ensureModelFiles(QString *error)
{
    const QString dir = QDir(Settings::configDir()).filePath(QStringLiteral("face-models"));
    if (!copyResourceToFile(QString::fromLatin1(kYunetResource),
                            QDir(dir).filePath(QString::fromLatin1(kYunetFile)), error))
        return false;
    if (!copyResourceToFile(QString::fromLatin1(kSfaceResource),
                            QDir(dir).filePath(QString::fromLatin1(kSfaceFile)), error))
        return false;
    return true;
}

bool loadModels(Models &models, QString *error)
{
    if (models.loaded)
        return true;
    if (models.tried)
        return false;
    models.tried = true;
    if (!ensureModelFiles(error))
        return false;
    try {
        const QString dir = QDir(Settings::configDir()).filePath(QStringLiteral("face-models"));
        const QByteArray yunet = QDir(dir).filePath(QString::fromLatin1(kYunetFile)).toLocal8Bit();
        const QByteArray sface = QDir(dir).filePath(QString::fromLatin1(kSfaceFile)).toLocal8Bit();
        models.detector = cv::FaceDetectorYN::create(yunet.constData(), "", cv::Size(kFrameWidth, kFrameHeight),
                                                     0.8f, 0.3f, 5000);
        models.recognizer = cv::FaceRecognizerSF::create(sface.constData(), "");
        if (!models.detector || !models.recognizer) {
            if (error)
                *error = QStringLiteral("人脸模型初始化失败");
            models.tried = true;
            return false;
        }
        models.loaded = true;
        return true;
    } catch (const cv::Exception &e) {
        if (error)
            *error = QString::fromUtf8(e.what());
        return false;
    }
}

QImage previewImage(const cv::Mat &frame)
{
    if (frame.empty())
        return {};
    cv::Mat small;
    cv::resize(frame, small, cv::Size(kPreviewWidth, kPreviewHeight), 0, 0, cv::INTER_AREA);
    cv::Mat rgb;
    cv::cvtColor(small, rgb, cv::COLOR_BGR2RGB);
    QImage raw(static_cast<const uchar *>(rgb.data), rgb.cols, rgb.rows,
               static_cast<int>(rgb.step), QImage::Format_RGB888);
    const QImage copy = raw.copy();
    QImage rounded(copy.width(), copy.height(), QImage::Format_ARGB32_Premultiplied);
    rounded.fill(Qt::transparent);
    QPainter painter(&rounded);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    path.addRoundedRect(QRectF(0, 0, copy.width(), copy.height()), 16, 16);
    painter.setClipPath(path);
    painter.drawImage(0, 0, copy);
    painter.end();
    return rounded;
}

QVector<float> matToEmbedding(const cv::Mat &feat)
{
    QVector<float> out;
    if (feat.empty())
        return out;
    cv::Mat flat = feat.reshape(1, 1);
    if (flat.cols != FaceTemplates::kDimension)
        return out;
    out.resize(FaceTemplates::kDimension);
    const float *p = flat.ptr<float>(0);
    for (int i = 0; i < FaceTemplates::kDimension; ++i)
        out[i] = p[i];
    return FaceTemplates::normalize(out);
}

// Pick the largest face that passes minimum score / width filters.
bool detectBest(Models &models, const cv::Mat &frame, float minScore, float minWidthRatio,
                cv::Mat *faceRow, cv::Rect2f *box, float *score)
{
    if (!models.detector || frame.empty())
        return false;
    models.detector->setInputSize(cv::Size(frame.cols, frame.rows));
    cv::Mat faces;
    try {
        models.detector->detect(frame, faces);
    } catch (const cv::Exception &) {
        return false;
    }
    if (faces.empty())
        return false;
    int best = -1;
    double bestArea = 0.0;
    for (int i = 0; i < faces.rows; ++i) {
        const float *f = faces.ptr<float>(i);
        const float s = f[14];
        const float w = f[2];
        const float h = f[3];
        if (s < minScore || w < frame.cols * minWidthRatio || h <= 0.0f)
            continue;
        const double area = static_cast<double>(w) * h;
        if (area > bestArea) {
            bestArea = area;
            best = i;
        }
    }
    if (best < 0)
        return false;
    *faceRow = faces.row(best).clone();
    const float *f = faceRow->ptr<float>(0);
    *box = cv::Rect2f(f[0], f[1], f[2], f[3]);
    *score = f[14];
    return true;
}

bool extractEmbedding(Models &models, const cv::Mat &frame, const cv::Mat &faceRow,
                      QVector<float> *embedding)
{
    if (!models.recognizer)
        return false;
    try {
        cv::Mat aligned;
        models.recognizer->alignCrop(frame, faceRow, aligned);
        if (aligned.empty())
            return false;
        cv::Mat feat;
        models.recognizer->feature(aligned, feat);
        const QVector<float> e = matToEmbedding(feat);
        if (e.size() != FaceTemplates::kDimension)
            return false;
        *embedding = e;
        return true;
    } catch (const cv::Exception &) {
        return false;
    }
}

float boxIou(const cv::Rect2f &a, const cv::Rect2f &b)
{
    const float x1 = std::max(a.x, b.x);
    const float y1 = std::max(a.y, b.y);
    const float x2 = std::min(a.x + a.width, b.x + b.width);
    const float y2 = std::min(a.y + a.height, b.y + b.height);
    const float inter = std::max(0.0f, x2 - x1) * std::max(0.0f, y2 - y1);
    const float uni = a.width * a.height + b.width * b.height - inter;
    return uni > 1e-6f ? inter / uni : 0.0f;
}

QString stageMessage(int stage)
{
    switch (stage) {
    case 0: return QStringLiteral("请正对摄像头，保持片刻");
    case 1: return QStringLiteral("很好，请将头稍向左转");
    case 2: return QStringLiteral("很好，请将头稍向右转");
    default: return QStringLiteral("人脸已录入");
    }
}

} // namespace

struct FaceEngine::Impl
{
    Models models;
    cv::VideoCapture capture;
    QTimer *timer = nullptr;
    bool comInitialized = false;
    int mode = 0; // 0 idle, 1 verify, 2 enroll

    FaceTemplateSet targets;
    QElapsedTimer clock;
    int consecutive = 0;
    int mismatchFrames = 0;
    int failedReads = 0;
    int previewSkip = 0;
    bool sawFace = false;
    QString lastState;
    QString lastText;

    // enroll state
    int stage = 0;
    int captured = 0;
    QVector<QVector<float>> templates;
    QVector<QVector<float>> samples;
    QVector<float> lastSample;
    cv::Rect2f lastBox;
    bool hasLastBox = false;
    int stableFrames = 0;

    void emitState(const QString &state, const QString &text, FaceEngine *self)
    {
        if (state == lastState && text == lastText)
            return;
        lastState = state;
        lastText = text;
        emit self->stateChanged(state, text);
    }

    void releaseCamera()
    {
        if (timer)
            timer->stop();
        if (capture.isOpened())
            capture.release();
        mode = 0;
        consecutive = 0;
        mismatchFrames = 0;
        failedReads = 0;
        sawFace = false;
        samples.clear();
        lastSample.clear();
        hasLastBox = false;
        stableFrames = 0;
    }
};

FaceEngine::FaceEngine(QObject *parent)
    : QObject(parent)
    , d(std::make_unique<Impl>())
{
}

FaceEngine::~FaceEngine()
{
    if (d->timer) {
        d->timer->stop();
        delete d->timer;
        d->timer = nullptr;
    }
    if (d->capture.isOpened())
        d->capture.release();
    if (d->comInitialized)
        CoUninitialize();
}

bool FaceEngine::cameraPresent()
{
    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool coInit = SUCCEEDED(coHr);
    if (FAILED(coHr) && coHr != RPC_E_CHANGED_MODE)
        return false;
    bool present = false;
    if (SUCCEEDED(MFStartup(MF_VERSION))) {
        IMFAttributes *attrs = nullptr;
        if (SUCCEEDED(MFCreateAttributes(&attrs, 1)) && attrs) {
            attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                           MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
            IMFActivate **devices = nullptr;
            UINT32 count = 0;
            if (SUCCEEDED(MFEnumDeviceSources(attrs, &devices, &count)) && devices) {
                present = count > 0;
                for (UINT32 i = 0; i < count; ++i) {
                    if (devices[i])
                        devices[i]->Release();
                }
                CoTaskMemFree(devices);
            }
            attrs->Release();
        }
        MFShutdown();
    }
    if (coInit)
        CoUninitialize();
    return present;
}

void FaceEngine::startVerify(const FaceTemplateSet &templates)
{
    d->releaseCamera();
    d->models.tried = false;
    d->targets = templates;
    d->lastState.clear();
    d->lastText.clear();
    if (!templates.isValid()) {
        emit stateChanged(QStringLiteral("error"), QStringLiteral("尚未录入人脸模板"));
        return;
    }
    d->emitState(QStringLiteral("starting"), QStringLiteral("正在启动人脸识别…"), this);
    QString error;
    if (!loadModels(d->models, &error)) {
        d->emitState(QStringLiteral("error"), QStringLiteral("人脸模型加载失败，请输入 PIN"), this);
        return;
    }
    if (!d->comInitialized) {
        const HRESULT coHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        d->comInitialized = SUCCEEDED(coHr);
    }
    d->capture.open(0, cv::CAP_DSHOW);
    if (!d->capture.isOpened())
        d->capture.open(0, cv::CAP_MSMF);
    if (!d->capture.isOpened()) {
        d->emitState(QStringLiteral("unavailable"), QStringLiteral("未检测到摄像头，请输入 PIN"), this);
        return;
    }
    d->capture.set(cv::CAP_PROP_FRAME_WIDTH, kFrameWidth);
    d->capture.set(cv::CAP_PROP_FRAME_HEIGHT, kFrameHeight);
    if (!d->timer) {
        d->timer = new QTimer(this);
        connect(d->timer, &QTimer::timeout, this, &FaceEngine::tick);
    }
    d->timer->start(kTickMs);
    d->mode = 1;
    d->consecutive = 0;
    d->mismatchFrames = 0;
    d->failedReads = 0;
    d->sawFace = false;
    d->previewSkip = 0;
    d->clock.start();
    d->emitState(QStringLiteral("scanning"), QStringLiteral("正在识别人脸…"), this);
}

void FaceEngine::startEnroll()
{
    d->releaseCamera();
    d->models.tried = false;
    d->targets = FaceTemplateSet();
    d->lastState.clear();
    d->lastText.clear();
    d->emitState(QStringLiteral("starting"), QStringLiteral("正在启动摄像头…"), this);
    QString error;
    if (!loadModels(d->models, &error)) {
        emit stateChanged(QStringLiteral("error"), QStringLiteral("人脸模型加载失败"));
        return;
    }
    if (!d->comInitialized) {
        const HRESULT coHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        d->comInitialized = SUCCEEDED(coHr);
    }
    d->capture.open(0, cv::CAP_DSHOW);
    if (!d->capture.isOpened())
        d->capture.open(0, cv::CAP_MSMF);
    if (!d->capture.isOpened()) {
        d->emitState(QStringLiteral("unavailable"), QStringLiteral("未检测到摄像头"), this);
        return;
    }
    d->capture.set(cv::CAP_PROP_FRAME_WIDTH, kFrameWidth);
    d->capture.set(cv::CAP_PROP_FRAME_HEIGHT, kFrameHeight);
    if (!d->timer) {
        d->timer = new QTimer(this);
        connect(d->timer, &QTimer::timeout, this, &FaceEngine::tick);
    }
    d->timer->start(kTickMs);
    d->mode = 2;
    d->stage = 0;
    d->captured = 0;
    d->templates.clear();
    d->samples.clear();
    d->lastSample.clear();
    d->hasLastBox = false;
    d->stableFrames = 0;
    d->failedReads = 0;
    d->clock.start();
    d->emitState(QStringLiteral("enrolling"), stageMessage(0), this);
    emit enrollStage(0, stageMessage(0), 0);
}

void FaceEngine::stop()
{
    d->releaseCamera();
}

void FaceEngine::shutdown()
{
    d->releaseCamera();
    if (d->timer) {
        d->timer->stop();
        delete d->timer;
        d->timer = nullptr;
    }
    if (d->comInitialized) {
        CoUninitialize();
        d->comInitialized = false;
    }
}

void FaceEngine::tick()
{
    if (d->mode == 0)
        return;
    cv::Mat frame;
    if (!d->capture.isOpened() || !d->capture.read(frame) || frame.empty()) {
        ++d->failedReads;
        if (d->failedReads > 60) {
            const bool enrolling = d->mode == 2;
            d->releaseCamera();
            const QString text = enrolling ? QStringLiteral("摄像头读取失败")
                                           : QStringLiteral("摄像头不可用，请输入 PIN");
            d->emitState(QStringLiteral("unavailable"), text, this);
        }
        return;
    }
    d->failedReads = 0;

    const bool enrolling = d->mode == 2;
    const float minWidthRatio = enrolling ? 0.16f : 0.07f;
    cv::Mat faceRow;
    cv::Rect2f box;
    float score = 0.0f;
    const bool found = detectBest(d->models, frame, 0.85f, minWidthRatio, &faceRow, &box, &score);

    if (d->previewSkip % 2 == 0)
        emit previewReady(previewImage(frame));
    ++d->previewSkip;

    const qint64 elapsed = d->clock.isValid() ? d->clock.elapsed() : 0;

    if (!enrolling) {
        if (found) {
            d->sawFace = true;
            QVector<float> embedding;
            if (extractEmbedding(d->models, frame, faceRow, &embedding)) {
                float sim = -1.0f;
                if (FaceTemplates::isMatch(d->targets, embedding, &sim)) {
                    ++d->consecutive;
                    if (d->consecutive >= FaceTemplates::kConsecutiveMatches) {
                        d->releaseCamera();
                        d->emitState(QStringLiteral("matched"), QStringLiteral("已识别"), this);
                        emit verified(sim);
                        return;
                    }
                } else {
                    d->consecutive = 0;
                    ++d->mismatchFrames;
                }
            }
        } else {
            d->consecutive = 0;
        }
        if (d->mismatchFrames >= 36) {
            d->releaseCamera();
            d->emitState(QStringLiteral("mismatch"), QStringLiteral("未识别到本人，请输入 PIN 或重试"), this);
            return;
        }
        if (elapsed > 8000) {
            d->releaseCamera();
            const QString text = d->sawFace
                ? QStringLiteral("未识别到本人，请输入 PIN 或重试")
                : QStringLiteral("未检测到人脸，请输入 PIN 或重试");
            d->emitState(QStringLiteral("timeout"), text, this);
            return;
        }
        return;
    }

    // ---------------- Enrollment ----------------
    if (!found) {
        d->hasLastBox = false;
        d->stableFrames = 0;
        d->samples.clear();
        d->lastSample.clear();
        if (elapsed > 60000) {
            d->releaseCamera();
            d->emitState(QStringLiteral("error"), QStringLiteral("超时未完成录入，请重试"), this);
        }
        return;
    }
    if (d->hasLastBox && boxIou(d->lastBox, box) < 0.55f) {
        d->stableFrames = 0;
        d->samples.clear();
        d->lastSample.clear();
    }
    d->lastBox = box;
    d->hasLastBox = true;

    QVector<float> embedding;
    if (!extractEmbedding(d->models, frame, faceRow, &embedding))
        return;
    if (!d->lastSample.isEmpty()
        && FaceTemplates::cosine(d->lastSample, embedding) < 0.70f) {
        d->samples.clear();
        d->stableFrames = 0;
    }
    d->lastSample = embedding;
    ++d->stableFrames;
    if (d->stableFrames < 2)
        return;
    d->samples.append(embedding);
    if (d->samples.size() < kEnrollSamples)
        return;

    QVector<double> avg(FaceTemplates::kDimension, 0.0);
    for (const QVector<float> &s : d->samples) {
        for (int i = 0; i < FaceTemplates::kDimension; ++i)
            avg[i] += s[i];
    }
    QVector<float> mean(FaceTemplates::kDimension);
    for (int i = 0; i < FaceTemplates::kDimension; ++i)
        mean[i] = static_cast<float>(avg[i] / d->samples.size());
    const QVector<float> normalized = FaceTemplates::normalize(mean);
    if (normalized.size() != FaceTemplates::kDimension) {
        d->samples.clear();
        d->stableFrames = 0;
        return;
    }
    d->templates.append(normalized);
    d->captured = d->templates.size();
    d->samples.clear();
    d->lastSample.clear();
    d->hasLastBox = false;
    d->stableFrames = 0;
    d->clock.restart();
    ++d->stage;
    if (d->stage >= 3) {
        d->releaseCamera();
        emit enrollStage(3, stageMessage(3), 3);
        d->emitState(QStringLiteral("done"), QStringLiteral("人脸已录入"), this);
        emit enrollDone(d->templates);
        return;
    }
    d->emitState(QStringLiteral("enrolling"), stageMessage(d->stage), this);
    emit enrollStage(d->stage, stageMessage(d->stage), d->captured);
}

FaceImageProbeResult probeFaceImages(const QString &imagePath, const QString &secondImagePath)
{
    FaceImageProbeResult result;
    Models models;
    QString error;
    if (!loadModels(models, &error)) {
        result.error = error;
        return result;
    }
    auto loadImage = [](const QString &path, cv::Mat *out) -> bool {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            return false;
        const QByteArray bytes = f.readAll();
        if (bytes.isEmpty())
            return false;
        const std::vector<uchar> buf(bytes.begin(), bytes.end());
        *out = cv::imdecode(buf, cv::IMREAD_COLOR);
        return !out->empty();
    };
    auto process = [&](const QString &path, float *score, QRectF *box, float *norm,
                       QVector<float> *embedding) -> bool {
        cv::Mat img;
        if (!loadImage(path, &img)) {
            result.error = QStringLiteral("无法读取图片：") + path;
            return false;
        }
        cv::Mat faceRow;
        cv::Rect2f b;
        float s = 0.0f;
        if (!detectBest(models, img, 0.5f, 0.03f, &faceRow, &b, &s))
            return false;
        QVector<float> e;
        if (!extractEmbedding(models, img, faceRow, &e))
            return false;
        *score = s;
        *box = QRectF(b.x, b.y, b.width, b.height);
        *norm = 1.0f;
        *embedding = e;
        return true;
    };

    QVector<float> e1;
    result.detected = process(imagePath, &result.score, &result.box, &result.norm, &e1);
    if (!result.detected) {
        if (result.error.isEmpty())
            result.error = QStringLiteral("未检测到人脸");
        return result;
    }
    FaceTemplateSet set;
    set.templates.append(e1);
    result.templatesCount = set.count();
    if (!secondImagePath.isEmpty()) {
        float s2 = 0.0f;
        float n2 = 0.0f;
        QRectF b2;
        QVector<float> e2;
        result.detected2 = process(secondImagePath, &s2, &b2, &n2, &e2);
        if (result.detected2)
            result.similarity = FaceTemplates::cosine(e1, e2);
    }
    result.ok = true;
    return result;
}
