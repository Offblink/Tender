#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <d3d11.h>
#include <d3d11_1.h>
#include <d3d10.h>
#include <dxgi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfmediaengine.h>

#include <wrl/client.h>

#include "core/FeelMediaEngine.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QMutex>
#include <QThread>
#include <QMutexLocker>
#include <QPointer>
#include <QTimer>
#include <QDebug>

#include <atomic>
#include <cmath>
#include <memory>
#include <cstring>

using Microsoft::WRL::ComPtr;

static bool mediaDebugLog()
{
    static const bool on = qEnvironmentVariableIsSet("FEEL_MEDIA_LOG");
    return on;
}
#define MLOG(msg) do { if (mediaDebugLog()) qInfo().noquote() << QStringLiteral("[feel-media] ") << msg; } while (0)

namespace {

constexpr DWORD kEventFirstFrameReady = 1009;

class EngineNotify final : public IMFMediaEngineNotify
{
public:
    EngineNotify(QPointer<FeelMediaEngine> target,
                 std::shared_ptr<std::atomic<quint64>> generation)
        : target_(std::move(target))
        , generation_(std::move(generation))
    {
    }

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
        Q_UNUSED(param1);
        Q_UNUSED(param2);
        QPointer<FeelMediaEngine> target = target_;
        const quint64 generation = generation_ ? generation_->load() : 0;
        if (target) {
            QMetaObject::invokeMethod(
                target.data(), [target, event, generation]() {
                    if (target)
                        target->handleEngineEvent(event, generation);
                },
                Qt::QueuedConnection);
        }
        return S_OK;
    }

private:
    LONG refs_ = 1;
    QPointer<FeelMediaEngine> target_;
    std::shared_ptr<std::atomic<quint64>> generation_;
};

} // namespace

struct FeelMediaEngine::Impl {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IMFDXGIDeviceManager> manager;
    UINT resetToken = 0;
    HANDLE deviceHandle = nullptr;
    bool graphicsReady = false;
    bool comInit = false;
    bool mfInit = false;

    ComPtr<IMFMediaEngine> engine;
    ComPtr<IMFMediaEngineEx> engineEx;
    ComPtr<EngineNotify> notify;
    ComPtr<ID3D11Texture2D> target;
    ComPtr<ID3D11Texture2D> staging;
    int width = 0;
    int height = 0;
    bool video = false;
    bool firstFrameReady = false;
    bool seekFramePending = false;
    bool shuttingDown = false;
    bool seenPlaying = false;
    std::shared_ptr<std::atomic<quint64>> generation =
        std::make_shared<std::atomic<quint64>>(0);
    QString path;

    QImage frame;
    mutable QMutex frameMutex;
    bool hasFrame = false;

    QElapsedTimer clock;
    qint64 lastPosMs = -1;
    qint64 lastDurMs = -1;

    bool pendingPause = false;
    qint64 seekTargetMs = 0;
    QElapsedTimer pendingPauseTimer;

    int volume = 80;
    bool muted = false;
    double rate = 1.0;

    bool ensureGraphics();
    bool ensureEngine(FeelMediaEngine *owner);
    void ensureTarget();
    void readFrame();
};

bool FeelMediaEngine::Impl::ensureGraphics()
{
    if (graphicsReady)
        return true;
    if (!comInit) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        comInit = true;
    }
    if (!mfInit) {
        if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET)))
            return false;
        mfInit = true;
    }
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifdef D3D11_CREATE_DEVICE_VIDEO_SUPPORT
    flags |= D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
#endif
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0,
                                   D3D11_SDK_VERSION, &device, nullptr, &context);
    if (FAILED(hr))
        return false;
    // The Media Engine shares this device from its own worker threads while
    // our frame pump copies from it on the GUI thread; without multithread
    // protection the immediate context races and crashes the decoder.
    ComPtr<ID3D10Multithread> multithread;
    if (SUCCEEDED(device.As(&multithread)) && multithread)
        multithread->SetMultithreadProtected(TRUE);
    hr = MFCreateDXGIDeviceManager(&resetToken, &manager);
    if (FAILED(hr))
        return false;
    hr = manager->ResetDevice(device.Get(), resetToken);
    if (FAILED(hr))
        return false;
    if (FAILED(manager->OpenDeviceHandle(&deviceHandle)))
        deviceHandle = nullptr;
    graphicsReady = true;
    return true;
}

bool FeelMediaEngine::Impl::ensureEngine(FeelMediaEngine *owner)
{
    if (engine)
        return true;
    if (!ensureGraphics())
        return false;
    ComPtr<IMFMediaEngineClassFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(&factory));
    if (FAILED(hr))
        return false;
    ComPtr<IMFAttributes> attrs;
    hr = MFCreateAttributes(&attrs, 3);
    if (FAILED(hr))
        return false;
    notify.Attach(new EngineNotify(QPointer<FeelMediaEngine>(owner), generation));
    hr = attrs->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, notify.Get());
    if (FAILED(hr))
        return false;
    hr = attrs->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, manager.Get());
    if (FAILED(hr))
        return false;
    hr = factory->CreateInstance(0, attrs.Get(), &engine);
    if (FAILED(hr) || !engine)
        return false;
    engine.As(&engineEx);
    return true;
}

void FeelMediaEngine::Impl::ensureTarget()
{
    if (!engine || !video || target)
        return;
    DWORD w = 0;
    DWORD h = 0;
    MLOG("ensureTarget begin");
    if (FAILED(engine->GetNativeVideoSize(&w, &h)) || w == 0 || h == 0)
        return;
    MLOG(QString("ensureTarget size %1x%2").arg(w).arg(h));
    ID3D11Device *useDev = device.Get();
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    MLOG("ensureTarget creating target");
    HRESULT hr = useDev->CreateTexture2D(&desc, nullptr, &target);
    MLOG("ensureTarget target done");
    if (SUCCEEDED(hr)) {
        D3D11_TEXTURE2D_DESC stagingDesc = desc;
        stagingDesc.Usage = D3D11_USAGE_STAGING;
        stagingDesc.BindFlags = 0;
        stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        hr = useDev->CreateTexture2D(&stagingDesc, nullptr, &staging);
        if (FAILED(hr))
            target.Reset();
    }
    if (FAILED(hr))
        return;
    width = static_cast<int>(w);
    height = static_cast<int>(h);
}

void FeelMediaEngine::Impl::readFrame()
{
    if (!engine || !video || !target || !staging || !firstFrameReady || seekFramePending)
        return;
    LONGLONG timestamp = 0;
    MLOG("readFrame tick");
    if (engine->OnVideoStreamTick(&timestamp) != S_OK)
        return;
    MLOG("readFrame transfer");
    if (FAILED(engine->TransferVideoFrame(target.Get(), nullptr, nullptr, nullptr)))
        return;
    MLOG("readFrame copy");
    ID3D11DeviceContext *useCtx = context.Get();
    useCtx->CopyResource(staging.Get(), target.Get());
    MLOG("readFrame copy done");
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(useCtx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        QMutexLocker lock(&frameMutex);
        if (frame.width() != width || frame.height() != height)
            frame = QImage(width, height, QImage::Format_RGB32);
        for (int y = 0; y < height; ++y) {
            memcpy(frame.scanLine(y),
                   static_cast<const uchar *>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                   static_cast<size_t>(width) * 4);
        }
        hasFrame = true;
        useCtx->Unmap(staging.Get(), 0);
    }
    MLOG("readFrame done");
}

FeelMediaEngine::FeelMediaEngine(QObject *parent)
    : QObject(parent)
    , d(std::make_unique<Impl>())
{
    m_timer = new QTimer(this);
    m_timer->setInterval(33);
    connect(m_timer, &QTimer::timeout, this, &FeelMediaEngine::tick);
}

FeelMediaEngine::~FeelMediaEngine()
{
    close();
    if (d->manager && d->deviceHandle) {
        d->manager->CloseDeviceHandle(d->deviceHandle);
        d->deviceHandle = nullptr;
    }
    if (d->mfInit) {
        d->mfInit = false;
        MFShutdown();
    }
}

bool FeelMediaEngine::open(const QString &path, bool videoOutput)
{
    MLOG(QString("open ") + path);
    const QFileInfo fi(path);
    if (path.isEmpty() || !fi.exists()) {
        close();
        return false;
    }
    if (m_timer)
        m_timer->stop();
    // Reuse the existing Media Engine instance for source switches: tearing
    // down and recreating the engine on every next/previous crashed inside
    // the hardware decoder after a handful of rapid video switches.
    if (!d->engine && !d->ensureEngine(this)) {
        close();
        return false;
    }
    d->generation->fetch_add(1);
    d->shuttingDown = false;
    d->seenPlaying = false;
    d->video = videoOutput;
    d->firstFrameReady = false;
    d->seekFramePending = false;
    d->path = path;
    d->hasFrame = false;
    d->width = 0;
    d->height = 0;
    d->lastPosMs = -1;
    d->lastDurMs = -1;
    d->pendingPause = false;
    d->target.Reset();
    d->staging.Reset();
    {
        QMutexLocker lock(&d->frameMutex);
        d->frame = QImage();
    }
    const std::wstring wpath = QDir::toNativeSeparators(path).toStdWString();
    BSTR bstr = SysAllocStringLen(wpath.data(), static_cast<UINT>(wpath.size()));
    const HRESULT hr = d->engine->SetSource(bstr);
    SysFreeString(bstr);
    if (FAILED(hr)) {
        close();
        emit errorOccurred(QStringLiteral("无法打开媒体"));
        return false;
    }
    d->engine->Load();
    d->engine->Pause();
    d->engine->SetVolume(d->volume / 100.0);
    d->engine->SetMuted(d->muted ? TRUE : FALSE);
    if (d->engineEx)
        d->engineEx->SetPlaybackRate(d->rate);
    d->engine->Pause();
    d->clock.restart();
    m_timer->start();
    emit stateChanged();
    return true;
}

void FeelMediaEngine::close()
{
    if (m_timer)
        m_timer->stop();
    d->generation->fetch_add(1);
    if (d->engine) {
        d->shuttingDown = true;
        MLOG("close shutdown");
        d->engine->Shutdown();
        MLOG("close shutdown done");
        d->engine.Reset();
        d->engineEx.Reset();
        d->shuttingDown = false;
    }
    d->target.Reset();
    d->staging.Reset();
    d->video = false;
    d->firstFrameReady = false;
    d->seekFramePending = false;
    d->hasFrame = false;
    {
        QMutexLocker lock(&d->frameMutex);
        d->frame = QImage();
    }
    d->path.clear();
    emit stateChanged();
}

bool FeelMediaEngine::isOpen() const
{
    return d->engine && !d->path.isEmpty();
}

bool FeelMediaEngine::isVideo() const
{
    return d->video;
}

QString FeelMediaEngine::sourcePath() const
{
    return d->path;
}

void FeelMediaEngine::play()
{
    if (!d->engine)
        return;
    d->pendingPause = false;
    d->engine->Play();
    emit stateChanged();
}

void FeelMediaEngine::pause()
{
    if (!d->engine)
        return;
    d->pendingPause = false;
    d->engine->Pause();
    emit stateChanged();
}

void FeelMediaEngine::toggle()
{
    if (!d->engine)
        return;
    if (d->engine->IsPaused())
        play();
    else
        pause();
}

void FeelMediaEngine::seek(qint64 ms)
{
    if (!d->engine)
        return;
    const qint64 clamped = qMax<qint64>(0, ms);
    const bool wasPaused = d->engine->IsPaused() != FALSE;
    if (wasPaused)
        d->engine->Play();
    d->engine->SetCurrentTime(clamped / 1000.0);
    d->pendingPause = wasPaused;
    d->seekTargetMs = clamped;
    d->pendingPauseTimer.restart();
    d->lastPosMs = clamped;
    emit positionChanged();
}

void FeelMediaEngine::seekPreview(qint64 ms)
{
    if (!d->engine)
        return;
    const qint64 clamped = qMax<qint64>(0, ms);
    {
        QMutexLocker lock(&d->frameMutex);
        d->frame = QImage();
    }
    d->hasFrame = false;
    d->seekFramePending = true;
    const bool wasPaused = d->engine->IsPaused() != FALSE;
    if (wasPaused)
        d->engine->Play();
    d->engine->SetCurrentTime(clamped / 1000.0);
    d->pendingPause = wasPaused;
    d->seekTargetMs = clamped;
    d->pendingPauseTimer.restart();
    d->lastPosMs = clamped;
    emit positionChanged();
}

void FeelMediaEngine::setVolume(int percent)
{
    d->volume = qBound(0, percent, 100);
    if (d->engine)
        d->engine->SetVolume(d->volume / 100.0);
}

int FeelMediaEngine::volume() const
{
    return d->volume;
}

void FeelMediaEngine::setMuted(bool muted)
{
    d->muted = muted;
    if (d->engine)
        d->engine->SetMuted(muted ? TRUE : FALSE);
}

bool FeelMediaEngine::muted() const
{
    return d->muted;
}

void FeelMediaEngine::setRate(double rate)
{
    d->rate = rate;
    if (d->engineEx) {
        d->engineEx->SetPlaybackRate(rate);
        d->engineEx->SetDefaultPlaybackRate(rate);
    } else if (d->engine) {
        d->engine->SetPlaybackRate(rate);
    }
}

double FeelMediaEngine::rate() const
{
    return d->rate;
}

bool FeelMediaEngine::isRateSupported(double rate) const
{
    if (!d->engineEx)
        return false;
    return d->engineEx->IsPlaybackRateSupported(rate) != FALSE;
}

qint64 FeelMediaEngine::position() const
{
    if (!d->engine)
        return 0;
    const double sec = d->engine->GetCurrentTime();
    if (!std::isfinite(sec))
        return 0;
    return static_cast<qint64>(sec * 1000.0);
}

qint64 FeelMediaEngine::duration() const
{
    if (!d->engine)
        return 0;
    const double sec = d->engine->GetDuration();
    if (!std::isfinite(sec) || sec < 0)
        return 0;
    return static_cast<qint64>(sec * 1000.0);
}

bool FeelMediaEngine::playing() const
{
    return d->engine && !d->engine->IsPaused();
}

bool FeelMediaEngine::paused() const
{
    return !d->engine || d->engine->IsPaused();
}

QImage FeelMediaEngine::currentFrame() const
{
    QMutexLocker lock(&d->frameMutex);
    return d->frame;
}

QSize FeelMediaEngine::videoSize() const
{
    if (!d->video || d->width <= 0 || d->height <= 0)
        return QSize();
    return QSize(d->width, d->height);
}

void FeelMediaEngine::handleEngineEvent(unsigned long event, quint64 generation)
{
    if (!d->engine || generation != d->generation->load())
        return;
    const DWORD ev = static_cast<DWORD>(event);
    MLOG(QString("event %1 gen %2").arg(ev).arg(generation));
    if (ev == MF_MEDIA_ENGINE_EVENT_PLAYING || ev == MF_MEDIA_ENGINE_EVENT_PLAY)
        d->seenPlaying = true;
    if (ev == MF_MEDIA_ENGINE_EVENT_ENDED) {
        if (!d->seenPlaying)
            return;
        d->seenPlaying = false;
        d->engine->Pause();
        emit ended();
        emit stateChanged();
    } else if (ev == kEventFirstFrameReady || ev == MF_MEDIA_ENGINE_EVENT_FRAMESTEPCOMPLETED) {
        d->firstFrameReady = true;
        if (d->video) {
            d->ensureTarget();
            // Grab the first frame immediately so paused playback does not
            // show a black stage until the next tick.
            if (!d->seekFramePending) {
                d->readFrame();
                if (d->hasFrame)
                    emit frameChanged();
            }
        }
    } else if (ev == MF_MEDIA_ENGINE_EVENT_SEEKED) {
        d->seekFramePending = false;
        emit stateChanged();
    } else if (ev == MF_MEDIA_ENGINE_EVENT_ERROR) {
        emit errorOccurred(QStringLiteral("播放失败"));
    } else if (ev == MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA) {
        if (d->video)
            d->ensureTarget();
        const qint64 dur = duration();
        if (dur != d->lastDurMs) {
            d->lastDurMs = dur;
            emit durationChanged();
        }
    } else if (ev == MF_MEDIA_ENGINE_EVENT_SEEKED || ev == MF_MEDIA_ENGINE_EVENT_PLAYING
               || ev == MF_MEDIA_ENGINE_EVENT_PAUSE || ev == MF_MEDIA_ENGINE_EVENT_PLAY
               || ev == MF_MEDIA_ENGINE_EVENT_CANPLAY
               || ev == MF_MEDIA_ENGINE_EVENT_DURATIONCHANGE) {
        if (ev == MF_MEDIA_ENGINE_EVENT_DURATIONCHANGE) {
            const qint64 dur = duration();
            if (dur != d->lastDurMs) {
                d->lastDurMs = dur;
                emit durationChanged();
            }
        }
        emit stateChanged();
    }
}

void FeelMediaEngine::tick()
{
    if (!d->engine || d->shuttingDown)
        return;
    if (d->seekFramePending && d->pendingPauseTimer.elapsed() > 1200)
        d->seekFramePending = false;
    if (d->video) {
        d->ensureTarget();
        if (d->target) {
            const qint64 before = d->lastPosMs;
            d->readFrame();
            if (d->hasFrame)
                emit frameChanged();
            Q_UNUSED(before);
        }
    }
    const qint64 pos = position();
    if (qAbs(pos - d->lastPosMs) >= 30 || (d->lastPosMs >= 0 && pos == 0)) {
        d->lastPosMs = pos;
        emit positionChanged();
    }
    const qint64 dur = duration();
    if (dur != d->lastDurMs) {
        d->lastDurMs = dur;
        emit durationChanged();
    }
    if (d->pendingPause) {
        bool settled = false;
        if (d->engineEx)
            settled = !d->engineEx->IsSeeking()
                && qAbs(pos - d->seekTargetMs) < 350;
        if (settled || d->pendingPauseTimer.elapsed() > 600) {
            d->pendingPause = false;
            d->engine->Pause();
            emit stateChanged();
        }
    }
}
