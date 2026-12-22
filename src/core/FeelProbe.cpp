#include "core/FeelProbe.h"

#include <windows.h>

#include <d3d11.h>
#include <d3d11_1.h>
#include <dxgi.h>
#include <propkey.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfmediaengine.h>
#include <mmdeviceapi.h>
#include <oleauto.h>

#include <wrl/client.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>

#include <cmath>

using Microsoft::WRL::ComPtr;

namespace {

QString hrHex(HRESULT hr)
{
    return QStringLiteral("0x%1").arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
}

void pumpSleep(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(5);
    }
}

template <typename Pred>
bool waitFor(Pred pred, int timeoutMs, int stepMs = 10)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (pred())
            return true;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(stepMs);
    }
    return pred();
}

class EngineNotify final : public IMFMediaEngineNotify
{
public:
    EngineNotify() = default;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMFMediaEngineNotify)) {
            *ppv = static_cast<IMFMediaEngineNotify *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs_); }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG n = InterlockedDecrement(&refs_);
        if (n == 0)
            delete this;
        return n;
    }

    HRESULT STDMETHODCALLTYPE EventNotify(DWORD event, DWORD_PTR param1, DWORD param2) override
    {
        QMutexLocker lock(&mutex_);
        counts_[static_cast<quint32>(event)] += 1;
        lastEvent_ = static_cast<quint32>(event);
        if (event == MF_MEDIA_ENGINE_EVENT_ENDED)
            ended_ = true;
        if (event == MF_MEDIA_ENGINE_EVENT_ERROR) {
            errorEvent_ = true;
            errorCode_ = static_cast<long long>(param1);
        }
        Q_UNUSED(param2);
        return S_OK;
    }

    int count(quint32 event) const
    {
        QMutexLocker lock(&mutex_);
        return counts_.value(event, 0);
    }

    bool ended() const
    {
        QMutexLocker lock(&mutex_);
        return ended_;
    }

    void clearEnded()
    {
        QMutexLocker lock(&mutex_);
        ended_ = false;
    }

    bool errorEvent() const
    {
        QMutexLocker lock(&mutex_);
        return errorEvent_;
    }

    long long errorCode() const
    {
        QMutexLocker lock(&mutex_);
        return errorCode_;
    }

    quint32 lastEvent() const
    {
        QMutexLocker lock(&mutex_);
        return lastEvent_;
    }

    QJsonObject countsJson() const
    {
        QMutexLocker lock(&mutex_);
        QJsonObject out;
        for (auto it = counts_.constBegin(); it != counts_.constEnd(); ++it)
            out.insert(QString::number(it.key()), it.value());
        return out;
    }

private:
    volatile LONG refs_ = 1;
    mutable QMutex mutex_;
    QHash<quint32, int> counts_;
    bool ended_ = false;
    bool errorEvent_ = false;
    long long errorCode_ = 0;
    quint32 lastEvent_ = 0;
};

struct GraphicsEnv {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IMFDXGIDeviceManager> manager;
    UINT resetToken = 0;
    HRESULT deviceHr = E_FAIL;
    HRESULT managerHr = E_FAIL;
};

HRESULT initGraphics(GraphicsEnv &env)
{
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifdef D3D11_CREATE_DEVICE_VIDEO_SUPPORT
    flags |= D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
#endif
    env.deviceHr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0,
                                     D3D11_SDK_VERSION, &env.device, nullptr, &env.context);
    if (FAILED(env.deviceHr))
        return env.deviceHr;

    env.managerHr = MFCreateDXGIDeviceManager(&env.resetToken, &env.manager);
    if (FAILED(env.managerHr))
        return env.managerHr;
    env.managerHr = env.manager->ResetDevice(env.device.Get(), env.resetToken);
    return env.managerHr;
}

HRESULT createEngine(const GraphicsEnv &env, ComPtr<EngineNotify> &notify,
                     ComPtr<IMFMediaEngine> &engine)
{
    ComPtr<IMFMediaEngineClassFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(&factory));
    if (FAILED(hr))
        return hr;

    ComPtr<IMFAttributes> attrs;
    hr = MFCreateAttributes(&attrs, 3);
    if (FAILED(hr))
        return hr;
    notify.Attach(new EngineNotify());
    hr = attrs->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, notify.Get());
    if (FAILED(hr))
        return hr;
    if (env.manager) {
        hr = attrs->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, env.manager.Get());
        if (FAILED(hr))
            return hr;
    }
    return factory->CreateInstance(0, attrs.Get(), &engine);
}

QString defaultRenderEndpointName()
{
    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(&enumerator));
    if (FAILED(hr))
        return QStringLiteral("<no-enumerator:%1>").arg(hrHex(hr));
    ComPtr<IMMDevice> device;
    hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
    if (FAILED(hr))
        return QStringLiteral("<none:%1>").arg(hrHex(hr));
    ComPtr<IPropertyStore> store;
    hr = device->OpenPropertyStore(STGM_READ, &store);
    if (FAILED(hr))
        return QStringLiteral("<no-store:%1>").arg(hrHex(hr));
    PROPVARIANT value;
    PropVariantInit(&value);
    static const PROPERTYKEY kFriendlyName = {
        {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
    hr = store->GetValue(kFriendlyName, &value);
    QString name;
    if (SUCCEEDED(hr) && value.vt == VT_LPWSTR && value.pwszVal)
        name = QString::fromWCharArray(value.pwszVal);
    PropVariantClear(&value);
    return name.isEmpty() ? QStringLiteral("<unnamed>") : name;
}

QString mediaKindGuess(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    static const QStringList images = {
        QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"),
        QStringLiteral("bmp"), QStringLiteral("gif"), QStringLiteral("webp"),
        QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("ico"),
        QStringLiteral("avif")};
    static const QStringList videos = {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("avi"),
        QStringLiteral("mov"), QStringLiteral("wmv"), QStringLiteral("flv"),
        QStringLiteral("webm"), QStringLiteral("m4v"), QStringLiteral("mpg"),
        QStringLiteral("mpeg"), QStringLiteral("ts")};
    static const QStringList audios = {
        QStringLiteral("mp3"), QStringLiteral("wav"), QStringLiteral("flac"),
        QStringLiteral("aac"), QStringLiteral("m4a"), QStringLiteral("wma"),
        QStringLiteral("ogg"), QStringLiteral("opus"), QStringLiteral("aiff")};
    if (images.contains(ext))
        return QStringLiteral("image");
    if (videos.contains(ext))
        return QStringLiteral("video");
    if (audios.contains(ext))
        return QStringLiteral("audio");
    return QStringLiteral("none");
}

struct FrameResult {
    bool ok = false;
    HRESULT tickHr = S_FALSE;
    HRESULT transferHr = E_FAIL;
    int width = 0;
    int height = 0;
    double meanLuma = 0.0;
    double nonBlackRatio = 0.0;
    double meanR = 0.0;
    double meanG = 0.0;
    double meanB = 0.0;
    QString png;

    QJsonObject toJson() const
    {
        QJsonObject o;
        o.insert(QStringLiteral("ok"), ok);
        o.insert(QStringLiteral("tickHr"), hrHex(tickHr));
        o.insert(QStringLiteral("transferHr"), hrHex(transferHr));
        o.insert(QStringLiteral("width"), width);
        o.insert(QStringLiteral("height"), height);
        o.insert(QStringLiteral("meanLuma"), meanLuma);
        o.insert(QStringLiteral("nonBlackRatio"), nonBlackRatio);
        o.insert(QStringLiteral("meanR"), meanR);
        o.insert(QStringLiteral("meanG"), meanG);
        o.insert(QStringLiteral("meanB"), meanB);
        o.insert(QStringLiteral("png"), png);
        return o;
    }
};

FrameResult grabFrame(IMFMediaEngine *engine, const GraphicsEnv &env, const QString &pngPath,
                      int timeoutMs = 1500)
{
    FrameResult result;
    if (!engine || !env.device || !env.context)
        return result;

    DWORD vw = 0;
    DWORD vh = 0;
    if (FAILED(engine->GetNativeVideoSize(&vw, &vh)) || vw == 0 || vh == 0)
        return result;

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = vw;
    desc.Height = vh;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    ComPtr<ID3D11Texture2D> target;
    HRESULT hr = env.device->CreateTexture2D(&desc, nullptr, &target);
    if (FAILED(hr)) {
        result.transferHr = hr;
        return result;
    }

    QElapsedTimer timer;
    timer.start();
    ComPtr<ID3D11Texture2D> staging;
    while (timer.elapsed() < timeoutMs) {
        LONGLONG timestamp = 0;
        result.tickHr = engine->OnVideoStreamTick(&timestamp);
        result.transferHr = engine->TransferVideoFrame(target.Get(), nullptr, nullptr, nullptr);
        if (SUCCEEDED(result.transferHr))
            break;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(10);
    }
    if (FAILED(result.transferHr))
        return result;

    D3D11_TEXTURE2D_DESC stagingDesc = desc;
    stagingDesc.Usage = D3D11_USAGE_STAGING;
    stagingDesc.BindFlags = 0;
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = env.device->CreateTexture2D(&stagingDesc, nullptr, &staging);
    if (FAILED(hr)) {
        result.transferHr = hr;
        return result;
    }
    env.context->CopyResource(staging.Get(), target.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = env.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        result.transferHr = hr;
        return result;
    }

    QImage image(static_cast<int>(vw), static_cast<int>(vh), QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        memcpy(image.scanLine(y), static_cast<const uchar *>(mapped.pData) + y * mapped.RowPitch,
               static_cast<size_t>(image.width()) * 4);
    }
    env.context->Unmap(staging.Get(), 0);

    double sumR = 0.0;
    double sumG = 0.0;
    double sumB = 0.0;
    double sumLuma = 0.0;
    qint64 nonBlack = 0;
    const qint64 pixels = static_cast<qint64>(image.width()) * image.height();
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb px = line[x];
            const int r = qRed(px);
            const int g = qGreen(px);
            const int b = qBlue(px);
            sumR += r;
            sumG += g;
            sumB += b;
            sumLuma += 0.299 * r + 0.587 * g + 0.114 * b;
            if (r + g + b > 24)
                ++nonBlack;
        }
    }
    result.ok = true;
    result.width = image.width();
    result.height = image.height();
    if (pixels > 0) {
        result.meanR = sumR / pixels;
        result.meanG = sumG / pixels;
        result.meanB = sumB / pixels;
        result.meanLuma = sumLuma / pixels;
        result.nonBlackRatio = static_cast<double>(nonBlack) / pixels;
    }
    if (!pngPath.isEmpty()) {
        QDir().mkpath(QFileInfo(pngPath).absolutePath());
        if (image.save(pngPath, "PNG"))
            result.png = pngPath;
    }
    return result;
}

struct VideoPump {
    ComPtr<ID3D11Texture2D> target;
    int width = 0;
    int height = 0;
    int tickOk = 0;
    int transferred = 0;
    HRESULT lastTransfer = S_OK;

    bool create(IMFMediaEngine *engine, const GraphicsEnv &env)
    {
        DWORD w = 0;
        DWORD h = 0;
        if (FAILED(engine->GetNativeVideoSize(&w, &h)) || w == 0 || h == 0)
            return false;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(env.device->CreateTexture2D(&desc, nullptr, &target)))
            return false;
        width = static_cast<int>(w);
        height = static_cast<int>(h);
        return true;
    }

    void poll(IMFMediaEngine *engine, const GraphicsEnv &env)
    {
        Q_UNUSED(env);
        if (!target)
            return;
        LONGLONG timestamp = 0;
        if (engine->OnVideoStreamTick(&timestamp) == S_OK) {
            ++tickOk;
            lastTransfer = engine->TransferVideoFrame(target.Get(), nullptr, nullptr, nullptr);
            if (SUCCEEDED(lastTransfer))
                ++transferred;
        }
    }
};

QJsonObject probeFileDetailed(const QString &sourcePath, GraphicsEnv &env, const QString &frameDir)
{
    QStringList errors;
    auto fail = [&](const QString &msg) { errors.append(msg); };
    QJsonObject failure;
    failure.insert(QStringLiteral("path"), QDir::fromNativeSeparators(sourcePath));
    failure.insert(QStringLiteral("kind"), mediaKindGuess(sourcePath));

    const QFileInfo info(sourcePath);
    if (!info.exists() || !info.isFile()) {
        fail(QStringLiteral("file missing"));
        failure.insert(QStringLiteral("ok"), false);
        failure.insert(QStringLiteral("errors"), QJsonArray::fromStringList(errors));
        return failure;
    }

    // Work on a copy so the handle-release check can rename it without touching the source.
    const QString copyPath = info.absoluteDir().absoluteFilePath(
        info.completeBaseName() + QStringLiteral(".feelprobe.") + info.suffix());
    QFile::remove(copyPath);
    if (!QFile::copy(sourcePath, copyPath)) {
        fail(QStringLiteral("copy failed"));
        failure.insert(QStringLiteral("ok"), false);
        failure.insert(QStringLiteral("errors"), QJsonArray::fromStringList(errors));
        return failure;
    }

    ComPtr<EngineNotify> notify;
    ComPtr<IMFMediaEngine> engine;
    HRESULT hr = createEngine(env, notify, engine);
    if (FAILED(hr)) {
        fail(QStringLiteral("createEngine: %1").arg(hrHex(hr)));
        QFile::remove(copyPath);
        failure.insert(QStringLiteral("ok"), false);
        failure.insert(QStringLiteral("errors"), QJsonArray::fromStringList(errors));
        return failure;
    }

    const std::wstring wpath = QDir::toNativeSeparators(copyPath).toStdWString();
    BSTR bstr = SysAllocString(wpath.c_str());
    hr = engine->SetSource(bstr);
    SysFreeString(bstr);
    if (FAILED(hr))
        fail(QStringLiteral("SetSource: %1").arg(hrHex(hr)));
    hr = engine->Load();
    if (FAILED(hr))
        fail(QStringLiteral("Load: %1").arg(hrHex(hr)));

    // --- load / metadata ---
    const bool metaReady = waitFor(
        [&]() {
            return engine->GetReadyState() >= 1 || notify->count(MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA) > 0
                || notify->errorEvent();
        },
        4000);
    const bool canPlay = waitFor(
        [&]() {
            return engine->GetReadyState() >= 3 || notify->count(MF_MEDIA_ENGINE_EVENT_CANPLAY) > 0
                || notify->count(MF_MEDIA_ENGINE_EVENT_LOADEDDATA) > 0 || notify->errorEvent();
        },
        4000);

    const double duration = engine->GetDuration();
    const bool hasVideo = engine->HasVideo() != FALSE;
    const bool hasAudio = engine->HasAudio() != FALSE;
    DWORD videoWidth = 0;
    DWORD videoHeight = 0;
    const HRESULT sizeHr = engine->GetNativeVideoSize(&videoWidth, &videoHeight);
    const bool metadataOk = metaReady && canPlay && duration > 0.0 && !notify->errorEvent();
    if (!metadataOk) {
        fail(QStringLiteral("load/metadata: readyState=%1 duration=%2 errorEvent=%3 errCode=%4")
                 .arg(engine->GetReadyState())
                 .arg(duration)
                 .arg(notify->errorEvent() ? 1 : 0)
                 .arg(notify->errorCode()));
    }
    if (sizeHr == S_OK && hasVideo && (videoWidth == 0 || videoHeight == 0))
        fail(QStringLiteral("GetNativeVideoSize returned zero size"));

    QJsonObject loadJson;
    loadJson.insert(QStringLiteral("metaReady"), metaReady);
    loadJson.insert(QStringLiteral("canPlay"), canPlay);
    loadJson.insert(QStringLiteral("readyState"), engine->GetReadyState());
    loadJson.insert(QStringLiteral("duration"), duration);
    loadJson.insert(QStringLiteral("hasVideo"), hasVideo);
    loadJson.insert(QStringLiteral("hasAudio"), hasAudio);
    loadJson.insert(QStringLiteral("videoWidth"), static_cast<int>(videoWidth));
    loadJson.insert(QStringLiteral("videoHeight"), static_cast<int>(videoHeight));
    loadJson.insert(QStringLiteral("pausedOnLoad"), engine->IsPaused() != FALSE);
    ComPtr<IMFMediaEngineEx> engineEx;
    bool hasEx = false;
    if (SUCCEEDED(engine.As(&engineEx)) && engineEx) {
        hasEx = true;
        loadJson.insert(QStringLiteral("rateSupported05"), engineEx->IsPlaybackRateSupported(0.5) != FALSE);
        loadJson.insert(QStringLiteral("rateSupported075"), engineEx->IsPlaybackRateSupported(0.75) != FALSE);
        loadJson.insert(QStringLiteral("rateSupported125"), engineEx->IsPlaybackRateSupported(1.25) != FALSE);
        loadJson.insert(QStringLiteral("rateSupported15"), engineEx->IsPlaybackRateSupported(1.5) != FALSE);
        loadJson.insert(QStringLiteral("rateSupported20"), engineEx->IsPlaybackRateSupported(2.0) != FALSE);
    }
    loadJson.insert(QStringLiteral("hasEx"), hasEx);

    const QString baseName = info.completeBaseName() + QLatin1Char('-') + info.suffix().toLower();
    QJsonObject root;
    root.insert(QStringLiteral("path"), QDir::fromNativeSeparators(sourcePath));
    root.insert(QStringLiteral("copyPath"), QDir::fromNativeSeparators(copyPath));
    root.insert(QStringLiteral("kind"), mediaKindGuess(sourcePath));
    root.insert(QStringLiteral("load"), loadJson);

    VideoPump pump;
    if (hasVideo)
        pump.create(engine.Get(), env);
    auto pumpFor = [&](int ms, int stepMs = 8) {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < ms) {
            if (hasVideo)
                pump.poll(engine.Get(), env);
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(static_cast<unsigned long>(stepMs));
        }
    };

    // --- paused first frame ---
    FrameResult firstPausedFrame;
    bool pausedFirstFrameOk = false;
    bool firstFrameEvent = false;
    if (hasVideo) {
        firstFrameEvent = waitFor(
            [&]() { return notify->count(MF_MEDIA_ENGINE_EVENT_FIRSTFRAMEREADY) > 0; }, 1500);
        firstPausedFrame = grabFrame(engine.Get(), env, frameDir + QLatin1Char('/') + baseName + QStringLiteral("-paused0.png"), 1200);
        if (!firstPausedFrame.ok || firstPausedFrame.nonBlackRatio <= 0.01) {
            // Some builds only decode once playback has been kicked; play briefly (pumping
            // frame-server ticks) then pause and seek back to 0.
            engine->Play();
            pumpFor(300);
            engine->Pause();
            engine->SetCurrentTime(0.0);
            pumpSleep(200);
            firstPausedFrame = grabFrame(engine.Get(), env, frameDir + QLatin1Char('/') + baseName + QStringLiteral("-paused0.png"), 1200);
        }
        Q_UNUSED(firstFrameEvent);
        pausedFirstFrameOk = firstPausedFrame.ok && firstPausedFrame.nonBlackRatio > 0.01;
        if (!pausedFirstFrameOk)
            fail(QStringLiteral("paused first frame: ok=%1 nonBlack=%2 transfer=%3")
                     .arg(firstPausedFrame.ok ? 1 : 0)
                     .arg(firstPausedFrame.nonBlackRatio)
                     .arg(hrHex(firstPausedFrame.transferHr)));
    }
    QJsonObject firstFrameJson = firstPausedFrame.toJson();
    firstFrameJson.insert(QStringLiteral("firstFrameEvent"), firstFrameEvent);
    firstFrameJson.insert(QStringLiteral("pausedFirstFrameOk"), pausedFirstFrameOk);
    root.insert(QStringLiteral("firstFramePaused"), firstFrameJson);

    // --- play / progress ---
    engine->SetCurrentTime(0.0);
    const double playStart = engine->GetCurrentTime();
    const int transferredBeforePlay = pump.transferred;
    engine->Play();
    pumpFor(1000);
    const double playEnd = engine->GetCurrentTime();
    engine->Pause();
    const double advanced = playEnd - playStart;
    const bool playOk = advanced > 0.35 && notify->count(MF_MEDIA_ENGINE_EVENT_PLAYING) > 0;
    if (!playOk)
        fail(QStringLiteral("play: advanced=%1 playingEvents=%2")
                 .arg(advanced)
                 .arg(notify->count(MF_MEDIA_ENGINE_EVENT_PLAYING)));
    QJsonObject playJson;
    playJson.insert(QStringLiteral("ok"), playOk);
    playJson.insert(QStringLiteral("startSec"), playStart);
    playJson.insert(QStringLiteral("after1sSec"), playEnd);
    playJson.insert(QStringLiteral("advancedSec"), advanced);
    playJson.insert(QStringLiteral("playingEvents"), notify->count(MF_MEDIA_ENGINE_EVENT_PLAYING));
    playJson.insert(QStringLiteral("framesTransferred"), pump.transferred - transferredBeforePlay);
    root.insert(QStringLiteral("play"), playJson);

    // --- pause stability ---
    pumpSleep(200);
    const double pauseA = engine->GetCurrentTime();
    pumpSleep(350);
    const double pauseB = engine->GetCurrentTime();
    const bool pauseStable = std::fabs(pauseB - pauseA) < 0.05;
    if (!pauseStable)
        fail(QStringLiteral("pause not stable: %1 -> %2").arg(pauseA).arg(pauseB));
    QJsonObject pauseJson;
    pauseJson.insert(QStringLiteral("ok"), pauseStable);
    pauseJson.insert(QStringLiteral("posA"), pauseA);
    pauseJson.insert(QStringLiteral("posB"), pauseB);
    pauseJson.insert(QStringLiteral("isPaused"), engine->IsPaused() != FALSE);
    root.insert(QStringLiteral("pause"), pauseJson);

    // --- seek (paused) ---
    const double seekTarget = qBound(0.1, duration * 0.5, qMax(0.1, duration - 0.1));
    const int seekedBefore = notify->count(MF_MEDIA_ENGINE_EVENT_SEEKED);
    const HRESULT seekHr = engine->SetCurrentTime(seekTarget);
    waitFor(
        [&]() { return notify->count(MF_MEDIA_ENGINE_EVENT_SEEKED) > seekedBefore; }, 1500);
    pumpSleep(300);
    const double seekPos = engine->GetCurrentTime();
    pumpSleep(400);
    const double seekPos2 = engine->GetCurrentTime();
    const bool seekOk = SUCCEEDED(seekHr) && std::fabs(seekPos - seekTarget) <= 0.35
        && std::fabs(seekPos2 - seekPos) < 0.05;
    if (!seekOk)
        fail(QStringLiteral("seek: hr=%1 target=%2 pos=%3 pos2=%4")
                 .arg(hrHex(seekHr))
                 .arg(seekTarget)
                 .arg(seekPos)
                 .arg(seekPos2));
    QJsonObject seekJson;
    seekJson.insert(QStringLiteral("ok"), seekOk);
    seekJson.insert(QStringLiteral("hr"), hrHex(seekHr));
    seekJson.insert(QStringLiteral("targetSec"), seekTarget);
    seekJson.insert(QStringLiteral("positionSec"), seekPos);
    seekJson.insert(QStringLiteral("positionAfter400msSec"), seekPos2);
    seekJson.insert(QStringLiteral("seekedEvents"), notify->count(MF_MEDIA_ENGINE_EVENT_SEEKED));
    root.insert(QStringLiteral("seek"), seekJson);

    // --- playback rate 2.0 / 0.5 ---
    auto measureRate = [&](double rate, double windowMs) -> QJsonObject {
        QJsonObject o;
        o.insert(QStringLiteral("requested"), rate);
        if (engineEx) {
            const bool supported = engineEx->IsPlaybackRateSupported(rate) != FALSE;
            o.insert(QStringLiteral("engineSupported"), supported);
            if (!supported) {
                o.insert(QStringLiteral("ok"), true);
                o.insert(QStringLiteral("supported"), false);
                return o;
            }
        }
        const double seekTo = qMin(0.5, qMax(0.05, duration * 0.1));
        // Play first so a paused frame-server pipeline never stalls the seek.
        engine->Play();
        pumpFor(200);
        engine->SetCurrentTime(seekTo);
        {
            QElapsedTimer settle;
            settle.start();
            while (settle.elapsed() < 2000
                   && (engine->IsSeeking() || std::fabs(engine->GetCurrentTime() - seekTo) > 0.4)) {
                pumpFor(20, 4);
            }
        }
        pumpFor(150);
        const HRESULT defaultRateHr = engine->SetDefaultPlaybackRate(rate);
        o.insert(QStringLiteral("setDefaultRateHr"), hrHex(defaultRateHr));
        const HRESULT rateHr = engine->SetPlaybackRate(rate);
        o.insert(QStringLiteral("requested"), rate);
        o.insert(QStringLiteral("setRateHr"), hrHex(rateHr));
        o.insert(QStringLiteral("reportedRate"), engine->GetPlaybackRate());
        if (FAILED(rateHr)) {
            o.insert(QStringLiteral("ok"), false);
            engine->Pause();
            return o;
        }
        // Rate changes rebuffer briefly; wait until media time actually moves again.
        const double preSettle = engine->GetCurrentTime();
        QElapsedTimer settleTimer;
        settleTimer.start();
        while (settleTimer.elapsed() < 2500
               && std::fabs(engine->GetCurrentTime() - preSettle) < 0.08) {
            pumpFor(20, 4);
        }
        o.insert(QStringLiteral("rateSettleMs"), static_cast<double>(settleTimer.elapsed()));
        o.insert(QStringLiteral("reportedRateWhilePlaying"), engine->GetPlaybackRate());
        pumpFor(100);
        const double t0 = engine->GetCurrentTime();
        QElapsedTimer wall;
        wall.start();
        QJsonArray samples;
        QElapsedTimer sampleClock;
        sampleClock.start();
        double t1 = t0;
        while (wall.elapsed() < static_cast<qint64>(windowMs)) {
            pumpFor(10, 3);
            if (sampleClock.elapsed() >= 100) {
                sampleClock.restart();
                t1 = engine->GetCurrentTime();
                QJsonObject smp;
                smp.insert(QStringLiteral("wallMs"), static_cast<double>(wall.elapsed()));
                smp.insert(QStringLiteral("mediaSec"), t1);
                smp.insert(QStringLiteral("rate"), engine->GetPlaybackRate());
                samples.append(smp);
            }
        }
        t1 = engine->GetCurrentTime();
        const double elapsed = wall.elapsed() / 1000.0;
        engine->Pause();
        const double measured = elapsed > 0.001 ? (t1 - t0) / elapsed : 0.0;
        const double tolerance = qMax(0.25, rate * 0.25);
        o.insert(QStringLiteral("ok"), std::fabs(measured - rate) <= tolerance);
        o.insert(QStringLiteral("elapsedSec"), elapsed);
        o.insert(QStringLiteral("mediaDeltaSec"), t1 - t0);
        o.insert(QStringLiteral("measuredRate"), measured);
        o.insert(QStringLiteral("rateChangeEvents"), notify->count(MF_MEDIA_ENGINE_EVENT_RATECHANGE));
        o.insert(QStringLiteral("samples"), samples);
        return o;
    };
    const QJsonObject rate20 = measureRate(2.0, 1500);
    if (!rate20.value(QStringLiteral("ok")).toBool())
        fail(QStringLiteral("rate 2.0: measured=%1 hr=%2")
                 .arg(rate20.value(QStringLiteral("measuredRate")).toDouble())
                 .arg(rate20.value(QStringLiteral("setRateHr")).toString()));
    const QJsonObject rate05 = measureRate(0.5, 1500);
    if (!rate05.value(QStringLiteral("ok")).toBool())
        fail(QStringLiteral("rate 0.5: measured=%1 hr=%2")
                 .arg(rate05.value(QStringLiteral("measuredRate")).toDouble())
                 .arg(rate05.value(QStringLiteral("setRateHr")).toString()));
    engine->SetPlaybackRate(1.0);
    QJsonObject ratesJson;
    ratesJson.insert(QStringLiteral("rate2"), rate20);
    ratesJson.insert(QStringLiteral("rate05"), rate05);
    root.insert(QStringLiteral("rates"), ratesJson);

    // --- volume / mute ---
    engine->SetVolume(0.3);
    const double volumeAfter = engine->GetVolume();
    engine->SetMuted(TRUE);
    const bool mutedAfter = engine->GetMuted() != FALSE;
    engine->SetMuted(FALSE);
    const bool unmutedAfter = engine->GetMuted() != FALSE;
    engine->SetVolume(0.8);
    const bool volumeOk = std::fabs(volumeAfter - 0.3) < 0.02 && mutedAfter && !unmutedAfter;
    if (!volumeOk)
        fail(QStringLiteral("volume/mute: vol=%1 muted=%2 unmuted=%3")
                 .arg(volumeAfter)
                 .arg(mutedAfter ? 1 : 0)
                 .arg(unmutedAfter ? 1 : 0));
    QJsonObject volumeJson;
    volumeJson.insert(QStringLiteral("ok"), volumeOk);
    volumeJson.insert(QStringLiteral("volumeSet"), 0.3);
    volumeJson.insert(QStringLiteral("volumeGet"), volumeAfter);
    volumeJson.insert(QStringLiteral("mutedGet"), mutedAfter);
    volumeJson.insert(QStringLiteral("unmutedGet"), unmutedAfter);
    volumeJson.insert(QStringLiteral("nudgeVolumeTo"), 0.8);
    volumeJson.insert(QStringLiteral("volumeChangeEvents"),
                      notify->count(MF_MEDIA_ENGINE_EVENT_VOLUMECHANGE));
    root.insert(QStringLiteral("volumeMute"), volumeJson);

    // --- ended event ---
    notify->clearEnded();
    engine->SetPlaybackRate(1.0);
    engine->Play();
    pumpFor(150);
    const double tailStart = qMax(0.0, duration - 0.5);
    engine->SetCurrentTime(tailStart);
    {
        QElapsedTimer seekTimer;
        seekTimer.start();
        while (seekTimer.elapsed() < 2000
               && (engine->IsSeeking() || engine->GetCurrentTime() < tailStart - 0.5)) {
            if (hasVideo)
                pump.poll(engine.Get(), env);
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(6);
        }
    }
    {
        QElapsedTimer endedTimer;
        endedTimer.start();
        while (endedTimer.elapsed() < 4500 && !notify->ended() && !notify->errorEvent()) {
            if (hasVideo)
                pump.poll(engine.Get(), env);
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(6);
        }
    }
    const bool endedOk = notify->ended() || notify->errorEvent();
    pumpSleep(120);
    const double endedPos = engine->GetCurrentTime();
    if (!endedOk)
        fail(QStringLiteral("ended event not received (pos=%1 duration=%2)").arg(endedPos).arg(duration));
    QJsonObject endedJson;
    endedJson.insert(QStringLiteral("ok"), endedOk && notify->ended());
    endedJson.insert(QStringLiteral("endedEvents"), notify->count(MF_MEDIA_ENGINE_EVENT_ENDED));
    endedJson.insert(QStringLiteral("positionSec"), endedPos);
    endedJson.insert(QStringLiteral("isPausedAfterEnded"), engine->IsPaused() != FALSE);
    root.insert(QStringLiteral("ended"), endedJson);

    // --- once-mode reset: pause at 0 and draw the first frame again ---
    engine->Pause();
    engine->SetCurrentTime(0.0);
    {
        QElapsedTimer resetTimer;
        resetTimer.start();
        while (resetTimer.elapsed() < 1500
               && (engine->IsSeeking() || std::fabs(engine->GetCurrentTime()) > 0.1)) {
            if (hasVideo)
                pump.poll(engine.Get(), env);
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(6);
        }
    }
    pumpSleep(150);
    const double resetPos = engine->GetCurrentTime();
    FrameResult resetFrame;
    bool resetFrameOk = true;
    if (hasVideo) {
        resetFrame = grabFrame(engine.Get(), env, frameDir + QLatin1Char('/') + baseName + QStringLiteral("-reset0.png"), 1200);
        resetFrameOk = resetFrame.ok && resetFrame.nonBlackRatio > 0.01;
        if (!resetFrameOk)
            fail(QStringLiteral("reset first frame: ok=%1 nonBlack=%2 transfer=%3")
                     .arg(resetFrame.ok ? 1 : 0)
                     .arg(resetFrame.nonBlackRatio)
                     .arg(hrHex(resetFrame.transferHr)));
    }
    const bool resetOk = engine->IsPaused() != FALSE && std::fabs(resetPos) < 0.1 && resetFrameOk;
    if (!resetOk)
        fail(QStringLiteral("reset: paused=%1 pos=%2").arg(engine->IsPaused() ? 1 : 0).arg(resetPos));
    QJsonObject resetJson;
    resetJson.insert(QStringLiteral("ok"), resetOk);
    resetJson.insert(QStringLiteral("isPaused"), engine->IsPaused() != FALSE);
    resetJson.insert(QStringLiteral("positionSec"), resetPos);
    resetJson.insert(QStringLiteral("frame"), resetFrame.toJson());
    root.insert(QStringLiteral("reset"), resetJson);

    // --- events / errors ---
    QJsonObject frameServerJson;
    frameServerJson.insert(QStringLiteral("width"), pump.width);
    frameServerJson.insert(QStringLiteral("height"), pump.height);
    frameServerJson.insert(QStringLiteral("tickOk"), pump.tickOk);
    frameServerJson.insert(QStringLiteral("transferred"), pump.transferred);
    frameServerJson.insert(QStringLiteral("lastTransferHr"), hrHex(pump.lastTransfer));
    root.insert(QStringLiteral("frameServer"), frameServerJson);
    root.insert(QStringLiteral("events"), notify->countsJson());
    root.insert(QStringLiteral("errorEvent"), notify->errorEvent());
    root.insert(QStringLiteral("errorCode"), notify->errorCode());

    // --- release + handle check ---
    engine->Shutdown();
    engine.Reset();
    notify.Reset();
    pumpSleep(80);
    const QString renamed = copyPath + QStringLiteral(".renamed");
    QFile::remove(renamed);
    const bool renameOk = QFile::rename(copyPath, renamed);
    QJsonObject releaseJson;
    releaseJson.insert(QStringLiteral("renameAfterShutdownOk"), renameOk);
    if (!renameOk)
        releaseJson.insert(QStringLiteral("error"), QStringLiteral("rename failed (errno %1)").arg(GetLastError()));
    root.insert(QStringLiteral("release"), releaseJson);
    if (renameOk)
        QFile::remove(renamed);
    else
        QFile::remove(copyPath);
    if (!renameOk)
        fail(QStringLiteral("file handle not released after Shutdown"));

    root.insert(QStringLiteral("errors"), QJsonArray::fromStringList(errors));
    root.insert(QStringLiteral("ok"), errors.isEmpty());
    return root;
}

} // namespace

namespace FeelProbe {

QJsonObject run(const QStringList &mediaFiles, const QString &frameDir)
{
    QJsonObject root;
    QElapsedTimer total;
    total.start();
    const HRESULT mfHr = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    root.insert(QStringLiteral("mfStartupHr"), hrHex(mfHr));
    if (FAILED(mfHr)) {
        root.insert(QStringLiteral("ok"), false);
        return root;
    }

    const QString endpoint = defaultRenderEndpointName();
    root.insert(QStringLiteral("audioEndpoint"), endpoint);

    GraphicsEnv env;
    const HRESULT gfxHr = initGraphics(env);
    root.insert(QStringLiteral("d3dDeviceHr"), hrHex(env.deviceHr));
    root.insert(QStringLiteral("dxgiManagerHr"), hrHex(env.managerHr));
    root.insert(QStringLiteral("graphicsOk"), SUCCEEDED(gfxHr));
    if (FAILED(gfxHr)) {
        root.insert(QStringLiteral("ok"), false);
        MFShutdown();
        return root;
    }

    root.insert(QStringLiteral("frameDir"), frameDir);

    QJsonArray files;
    bool allOk = true;
    for (const QString &file : mediaFiles) {
        const QJsonObject json = probeFileDetailed(file, env, frameDir);
        files.append(json);
        if (!json.value(QStringLiteral("ok")).toBool())
            allOk = false;
    }
    root.insert(QStringLiteral("files"), files);
    root.insert(QStringLiteral("ok"), allOk && !mediaFiles.isEmpty());
    root.insert(QStringLiteral("elapsedMs"), static_cast<double>(total.elapsed()));

    env.manager.Reset();
    env.context.Reset();
    env.device.Reset();
    MFShutdown();
    return root;
}

} // namespace FeelProbe
