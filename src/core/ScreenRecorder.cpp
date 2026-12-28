#include "core/ScreenRecorder.h"

#include "core/CaptureLog.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfobjects.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>
#include <ksmedia.h>

#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <wrl/client.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

constexpr int kAudioSampleRate = 48000;
constexpr int kAudioBlockFrames = 960;            // 20 ms @ 48 kHz
constexpr LONGLONG kAudioBlockDuration = 960LL * 10000000LL / 48000LL; // 200000 (100 ns units)
constexpr int kMaxWidth = 3840;
constexpr int kMaxHeight = 2160;
constexpr size_t kAudioQueueCapSamples = 48000u * 2u * 2u; // 2 s stereo interleaved int16

QString hrHex(HRESULT hr)
{
    return QStringLiteral("0x%1").arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
}

QString winrtMessage(const winrt::hresult_error &e)
{
    return QString::fromWCharArray(e.message().c_str());
}

int evenClamp(int v)
{
    if (v < 16)
        return 16;
    return v & ~1;
}

void capTo4K(int &w, int &h)
{
    if (w <= kMaxWidth && h <= kMaxHeight)
        return;
    const double scale = std::min(static_cast<double>(kMaxWidth) / static_cast<double>(w),
                                  static_cast<double>(kMaxHeight) / static_cast<double>(h));
    w = std::max(16, static_cast<int>(std::floor(w * scale))) & ~1;
    h = std::max(16, static_cast<int>(std::floor(h * scale))) & ~1;
}

inline int16_t clampInt16(int v)
{
    if (v < -32768)
        return -32768;
    if (v > 32767)
        return 32767;
    return static_cast<int16_t>(v);
}

// CLSID_MMDeviceEnumerator is declared in mmdeviceapi.h but its definition is
// not exported by the import libraries on every SDK/toolset combination.
const CLSID kMMDeviceEnumeratorClsid = {
    0xbcde0395, 0xe52f, 0x467c, {0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e}
};

inline int16_t floatToInt16(float v)
{
    long s = std::lroundf(v * 32768.0f);
    if (s < -32768)
        return -32768;
    if (s > 32767)
        return 32767;
    return static_cast<int16_t>(s);
}

// BT.601 limited range (16..235 / 16..240) integer formulas from the capture spec.
inline uint8_t bgraY(int r, int g, int b)
{
    int y = 16 + ((66 * r + 129 * g + 25 * b + 128) >> 8);
    return static_cast<uint8_t>(std::clamp(y, 16, 235));
}

inline uint8_t bgraU(int r, int g, int b)
{
    int u = 128 + ((-38 * r - 74 * g + 112 * b + 128) >> 8);
    return static_cast<uint8_t>(std::clamp(u, 0, 255));
}

inline uint8_t bgraV(int r, int g, int b)
{
    int v = 128 + ((112 * r - 94 * g - 18 * b + 128) >> 8);
    return static_cast<uint8_t>(std::clamp(v, 0, 255));
}

void convertBgraToNv12(const uint8_t *src, int srcPitch, int outW, int outH,
                       const int *xMap, const int *yMap, uint8_t *dst)
{
    uint8_t *yPlane = dst;
    uint8_t *uvPlane = dst + static_cast<size_t>(outW) * static_cast<size_t>(outH);

    for (int y = 0; y < outH; y += 2) {
        const int sy0 = yMap[y];
        const int sy1 = yMap[y + 1];
        const uint8_t *row0 = src + static_cast<size_t>(sy0) * static_cast<size_t>(srcPitch);
        const uint8_t *row1 = src + static_cast<size_t>(sy1) * static_cast<size_t>(srcPitch);
        uint8_t *yrow0 = yPlane + static_cast<size_t>(y) * static_cast<size_t>(outW);
        uint8_t *yrow1 = yrow0 + outW;
        uint8_t *uvrow = uvPlane + static_cast<size_t>(y / 2) * static_cast<size_t>(outW);
        for (int x = 0; x < outW; x += 2) {
            const int sx0 = xMap[x];
            const int sx1 = xMap[x + 1];
            const uint8_t *p00 = row0 + static_cast<size_t>(sx0) * 4u;
            const uint8_t *p01 = row0 + static_cast<size_t>(sx1) * 4u;
            const uint8_t *p10 = row1 + static_cast<size_t>(sx0) * 4u;
            const uint8_t *p11 = row1 + static_cast<size_t>(sx1) * 4u;
            yrow0[x] = bgraY(p00[2], p00[1], p00[0]);
            yrow0[x + 1] = bgraY(p01[2], p01[1], p01[0]);
            yrow1[x] = bgraY(p10[2], p10[1], p10[0]);
            yrow1[x + 1] = bgraY(p11[2], p11[1], p11[0]);
            uvrow[x] = bgraU(p00[2], p00[1], p00[0]);
            uvrow[x + 1] = bgraV(p00[2], p00[1], p00[0]);
        }
    }
}

struct FrameSlot {
    std::mutex mutex;
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame frame{ nullptr };
};

void closeFrameQuiet(winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame &frame)
{
    if (!frame)
        return;
    try {
        frame.Close();
    } catch (...) {
    }
    frame = nullptr;
}

struct AudioTrack {
    bool loopback = false;
    bool available = false;
    bool direct = false;          // device delivers 48 kHz stereo int16 directly
    int channels = 2;
    int rate = 48000;
    int bits = 16;
    int blockAlign = 4;
    bool isFloat = false;
    HRESULT lastOpenHr = S_OK;

    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;

    std::vector<int16_t> pcm;     // interleaved stereo 48 kHz int16
    size_t readPos = 0;           // in int16 elements

    std::vector<float> resampleBuf; // interleaved stereo float at native rate
    double resamplePos = 0.0;

    std::chrono::steady_clock::time_point nextRetry{};

    size_t availableFrames() const
    {
        return (pcm.size() - readPos) / 2u;
    }

    const int16_t *front() const
    {
        return pcm.data() + readPos;
    }

    void trimToCap()
    {
        const size_t avail = pcm.size() - readPos;
        if (avail > kAudioQueueCapSamples) {
            readPos += avail - kAudioQueueCapSamples;
            if (readPos * 2u > pcm.size()) {
                pcm.clear();
                readPos = 0;
            }
        }
    }

    void compactIfNeeded()
    {
        if (readPos >= 8192u) {
            pcm.erase(pcm.begin(), pcm.begin() + static_cast<std::ptrdiff_t>(readPos));
            readPos = 0;
        }
    }

    void consumeFrames(size_t frames)
    {
        if (frames == 0)
            return;
        readPos += frames * 2u;
        if (readPos >= pcm.size()) {
            pcm.clear();
            readPos = 0;
        } else if (readPos >= 8192u) {
            pcm.erase(pcm.begin(), pcm.begin() + static_cast<std::ptrdiff_t>(readPos));
            readPos = 0;
        }
    }

    void clearQueue()
    {
        pcm.clear();
        readPos = 0;
        resampleBuf.clear();
        resamplePos = 0.0;
    }
};

void appendPcmRaw(AudioTrack &t, const int16_t *data, size_t frames)
{
    if (frames == 0 || !data)
        return;
    t.compactIfNeeded();
    t.pcm.insert(t.pcm.end(), data, data + frames * 2u);
    t.trimToCap();
}

void appendSilence(AudioTrack &t, size_t frames)
{
    if (frames == 0)
        return;
    t.compactIfNeeded();
    t.pcm.insert(t.pcm.end(), frames * 2u, static_cast<int16_t>(0));
    t.trimToCap();
}

void appendNativePacket(AudioTrack &t, const BYTE *data, UINT32 frames)
{
    if (!data || frames == 0)
        return;
    if (t.direct) {
        appendPcmRaw(t, reinterpret_cast<const int16_t *>(data), frames);
        return;
    }

    const int ch = std::max(1, t.channels);
    const int bytesPerSample = std::max(1, t.bits / 8);
    const int stride = std::max(t.blockAlign, ch * bytesPerSample);

    auto readChannel = [&](const BYTE *frame, int c) -> float {
        if (c >= ch)
            return 0.0f;
        const BYTE *p = frame + static_cast<size_t>(c) * static_cast<size_t>(bytesPerSample);
        if (t.isFloat) {
            if (t.bits != 32)
                return 0.0f;
            float v = 0.0f;
            std::memcpy(&v, p, sizeof(v));
            if (!std::isfinite(v))
                v = 0.0f;
            return v;
        }
        if (t.bits == 16) {
            int16_t v = 0;
            std::memcpy(&v, p, sizeof(v));
            return static_cast<float>(v) / 32768.0f;
        }
        if (t.bits == 32) {
            int32_t v = 0;
            std::memcpy(&v, p, sizeof(v));
            return static_cast<float>(v) / 2147483648.0f;
        }
        if (t.bits == 24) {
            int32_t v = static_cast<int32_t>(p[0]) | (static_cast<int32_t>(p[1]) << 8) |
                        (static_cast<int32_t>(p[2]) << 16);
            if (v & 0x800000)
                v |= ~0xFFFFFF;
            return static_cast<float>(v) / 8388608.0f;
        }
        return 0.0f;
    };

    t.resampleBuf.reserve(t.resampleBuf.size() + static_cast<size_t>(frames) * 2u);
    for (UINT32 i = 0; i < frames; ++i) {
        const BYTE *frame = data + static_cast<size_t>(i) * static_cast<size_t>(stride);
        const float l = readChannel(frame, 0);
        const float r = ch >= 2 ? readChannel(frame, 1) : l;
        t.resampleBuf.push_back(l);
        t.resampleBuf.push_back(r);
    }

    const double srcRate = t.rate > 0 ? static_cast<double>(t.rate) : 48000.0;
    const double step = srcRate / 48000.0;
    size_t totalIn = t.resampleBuf.size() / 2u;
    std::vector<int16_t> out;
    if (step > 0.0 && totalIn >= 2) {
        const float *buf = t.resampleBuf.data();
        while (t.resamplePos + 1.0 < static_cast<double>(totalIn)) {
            const size_t i0 = static_cast<size_t>(t.resamplePos);
            const float frac = static_cast<float>(t.resamplePos - static_cast<double>(i0));
            const float l = buf[2 * i0] * (1.0f - frac) + buf[2 * (i0 + 1)] * frac;
            const float r = buf[2 * i0 + 1] * (1.0f - frac) + buf[2 * (i0 + 1) + 1] * frac;
            out.push_back(floatToInt16(l));
            out.push_back(floatToInt16(r));
            t.resamplePos += step;
        }
        if (!out.empty()) {
            size_t drop = static_cast<size_t>(t.resamplePos);
            if (drop >= totalIn)
                drop = totalIn - 1;
            if (drop > 0) {
                t.resampleBuf.erase(t.resampleBuf.begin(),
                                    t.resampleBuf.begin() + static_cast<std::ptrdiff_t>(drop * 2u));
                t.resamplePos -= static_cast<double>(drop);
            }
        }
        // Safety cap for the resampler input buffer (~2 s).
        totalIn = t.resampleBuf.size() / 2u;
        const size_t maxFrames = static_cast<size_t>(t.rate > 0 ? t.rate : 48000) * 2u;
        if (totalIn > maxFrames + 1) {
            size_t excess = totalIn - maxFrames;
            if (static_cast<double>(excess) > t.resamplePos)
                excess = static_cast<size_t>(t.resamplePos);
            if (excess > 0) {
                t.resampleBuf.erase(t.resampleBuf.begin(),
                                    t.resampleBuf.begin() + static_cast<std::ptrdiff_t>(excess * 2u));
                t.resamplePos -= static_cast<double>(excess);
            }
        }
    }
    if (!out.empty())
        appendPcmRaw(t, out.data(), out.size() / 2u);
}

void closeAudioTrack(AudioTrack &t)
{
    if (t.client) {
        try {
            t.client->Stop();
        } catch (...) {
        }
    }
    t.capture.Reset();
    t.client.Reset();
    t.available = false;
    t.clearQueue();
}

bool defaultEndpointExists(bool loopback)
{
    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(kMMDeviceEnumeratorClsid, nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(enumerator.GetAddressOf()));
    if (FAILED(hr) || !enumerator)
        return false;
    ComPtr<IMMDevice> device;
    hr = enumerator->GetDefaultAudioEndpoint(loopback ? eRender : eCapture, eConsole, device.GetAddressOf());
    return SUCCEEDED(hr) && device != nullptr;
}

bool openAudioTrack(AudioTrack &t, bool loopback)
{
    closeAudioTrack(t);
    t.lastOpenHr = S_OK;
    t.loopback = loopback;
    t.direct = false;
    t.channels = 2;
    t.rate = 48000;
    t.bits = 16;
    t.blockAlign = 4;
    t.isFloat = false;

    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(kMMDeviceEnumeratorClsid, nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(enumerator.GetAddressOf()));
    if (FAILED(hr) || !enumerator) {
        t.lastOpenHr = FAILED(hr) ? hr : E_FAIL;
        return false;
    }
    ComPtr<IMMDevice> device;
    hr = enumerator->GetDefaultAudioEndpoint(loopback ? eRender : eCapture, eConsole, device.GetAddressOf());
    if (FAILED(hr) || !device) {
        t.lastOpenHr = FAILED(hr) ? hr : E_FAIL;
        return false;
    }
    ComPtr<IAudioClient> client;
    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                          reinterpret_cast<void **>(client.GetAddressOf()));
    if (FAILED(hr) || !client) {
        t.lastOpenHr = FAILED(hr) ? hr : E_FAIL;
        return false;
    }

    WAVEFORMATEX pcm{};
    pcm.wFormatTag = WAVE_FORMAT_PCM;
    pcm.nChannels = 2;
    pcm.nSamplesPerSec = kAudioSampleRate;
    pcm.wBitsPerSample = 16;
    pcm.nBlockAlign = 4;
    pcm.nAvgBytesPerSec = kAudioSampleRate * 4;
    pcm.cbSize = 0;

    DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    if (loopback)
        flags |= AUDCLNT_STREAMFLAGS_LOOPBACK;
    const REFERENCE_TIME bufferDuration = 2000000; // 200 ms

    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, bufferDuration, 0, &pcm, nullptr);
    if (SUCCEEDED(hr)) {
        t.direct = true;
    } else {
        // Fall back to the device mix format and convert / resample manually.
        client.Reset();
        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                              reinterpret_cast<void **>(client.GetAddressOf()));
        if (FAILED(hr) || !client) {
            t.lastOpenHr = FAILED(hr) ? hr : E_FAIL;
            return false;
        }
        WAVEFORMATEX *mix = nullptr;
        hr = client->GetMixFormat(&mix);
        if (FAILED(hr) || !mix) {
            t.lastOpenHr = FAILED(hr) ? hr : E_FAIL;
            return false;
        }
        const DWORD mixFlags = loopback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0;
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, mixFlags, bufferDuration, 0, mix, nullptr);
        if (FAILED(hr)) {
            CoTaskMemFree(mix);
            t.lastOpenHr = hr;
            return false;
        }
        t.rate = static_cast<int>(mix->nSamplesPerSec);
        t.channels = static_cast<int>(mix->nChannels);
        t.bits = static_cast<int>(mix->wBitsPerSample);
        t.blockAlign = static_cast<int>(mix->nBlockAlign);
        t.isFloat = (mix->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
        if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mix->cbSize >= 22) {
            const auto *ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(mix);
            t.isFloat = IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) != 0;
        }
        t.direct = (t.rate == 48000 && t.channels == 2 && t.bits == 16 && !t.isFloat && t.blockAlign == 4);
        CoTaskMemFree(mix);
    }

    ComPtr<IAudioCaptureClient> capture;
    hr = client->GetService(IID_PPV_ARGS(capture.GetAddressOf()));
    if (FAILED(hr) || !capture) {
        t.lastOpenHr = FAILED(hr) ? hr : E_FAIL;
        return false;
    }
    hr = client->Start();
    if (FAILED(hr)) {
        t.lastOpenHr = hr;
        return false;
    }

    t.client = client;
    t.capture = capture;
    t.available = true;
    t.lastOpenHr = S_OK;
    t.clearQueue();
    return true;
}

} // namespace

struct ScreenRecorder::Impl {
    ScreenRecorder *q = nullptr;
    QTimer *timer = nullptr;

    RecordingRequest req;
    QString tempPath;
    int fps = 30;

    // ---- cross-thread state ----
    std::atomic<bool> activeAtomic{ false };
    std::atomic<bool> stopRequested{ false };
    std::atomic<bool> discardRequested{ false };
    std::atomic<bool> pauseRequested{ false };
    std::atomic<bool> micEnabledAtomic{ false };
    std::atomic<bool> sysEnabledAtomic{ false };
    std::atomic<bool> micAvailAtomic{ false };
    std::atomic<bool> sysAvailAtomic{ false };
    std::atomic<bool> workerDone{ false };
    std::atomic<bool> workerOk{ false };
    std::atomic<qint64> elapsedMsAtomic{ 0 };
    std::atomic<qint64> framesAtomic{ 0 };
    std::atomic<qint64> audioSamplesAtomic{ 0 };
    std::atomic<qint64> fileSizeAtomic{ 0 };
    std::atomic<int> outWAtomic{ 0 };
    std::atomic<int> outHAtomic{ 0 };
    std::atomic<int> fpsAtomic{ 30 };

    mutable std::mutex errorMutex;
    QString errorText;

    std::mutex initMutex;
    std::condition_variable initCv;
    bool initDone = false;
    bool initOk = false;

    std::thread worker;

    // ---- worker-thread-only state ----
    bool winrtReady = false;
    bool mfStarted = false;
    bool fatal_ = false;
    int writeFailCount = 0;

    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice winrtDevice{ nullptr };
    winrt::Windows::Graphics::Capture::GraphicsCaptureItem item{ nullptr };
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession session{ nullptr };
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool pool{ nullptr };
    winrt::event_token frameToken{};
    bool frameTokenAttached = false;
    std::shared_ptr<FrameSlot> slot;
    int poolW = 0;
    int poolH = 0;

    ComPtr<ID3D11Device> d3dDevice;
    ComPtr<ID3D11DeviceContext> d3dContext;
    ComPtr<ID3D11Texture2D> staging;
    int stagingW = 0;
    int stagingH = 0;

    bool monitorMode = false;
    int monitorRefW = 0;
    int monitorRefH = 0;
    int cropLeft = 0;
    int cropTop = 0;
    int cropWantedW = 0;
    int cropWantedH = 0;

    int outW = 0;
    int outH = 0;
    std::vector<uint8_t> nv12;
    std::vector<int> xMap;
    std::vector<int> yMap;

    ComPtr<IMFSinkWriter> writer;
    DWORD videoStream = 0;
    DWORD audioStream = 0;

    AudioTrack sysTrack;
    AudioTrack micTrack;

    // ---------------------------------------------------------------- helpers

    void setError(const QString &text)
    {
        std::lock_guard<std::mutex> lk(errorMutex);
        errorText = text;
    }

    QString lastError() const
    {
        std::lock_guard<std::mutex> lk(errorMutex);
        return errorText;
    }

    void finishInit(bool ok)
    {
        {
            std::lock_guard<std::mutex> lk(initMutex);
            initOk = ok;
            initDone = true;
        }
        initCv.notify_all();
    }

    void joinWorker()
    {
        if (worker.joinable())
            worker.join();
    }

    void removeWriteFile()
    {
        // With useTemp only the .part.mp4 file belongs to this session; a pre-existing
        // outputPath (if any) must not be touched when initialization or encoding fails.
        const QString &writePath = req.useTemp ? tempPath : req.outputPath;
        if (!writePath.isEmpty())
            QFile::remove(writePath);
    }

    bool renameTempToFinal()
    {
        QFile::remove(req.outputPath);
        if (QFile::rename(tempPath, req.outputPath))
            return true;
        if (QFile::copy(tempPath, req.outputPath)) {
            QFile::remove(tempPath);
            return true;
        }
        setError(QStringLiteral("无法保存录制文件"));
        return false;
    }

    // ------------------------------------------------------------- capture

    void stopCapture()
    {
        if (pool) {
            if (frameTokenAttached) {
                try {
                    pool.FrameArrived(frameToken);
                } catch (...) {
                }
                frameTokenAttached = false;
            }
        }
        if (session) {
            try {
                session.Close();
            } catch (...) {
            }
            session = nullptr;
        }
        if (pool) {
            try {
                pool.Close();
            } catch (...) {
            }
            pool = nullptr;
        }
        if (slot) {
            std::lock_guard<std::mutex> lk(slot->mutex);
            closeFrameQuiet(slot->frame);
            slot.reset();
        }
        poolW = 0;
        poolH = 0;
    }

    bool startCaptureSession(int width, int height)
    {
        stopCapture();
        try {
            const winrt::Windows::Graphics::SizeInt32 size{ std::max(1, width), std::max(1, height) };
            pool = winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool::CreateFreeThreaded(
                winrtDevice,
                winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
                2, size);

            auto slotRef = std::make_shared<FrameSlot>();
            slot = slotRef;
            frameToken = pool.FrameArrived(
                [slotRef](const winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool &sender,
                          const winrt::Windows::Foundation::IInspectable &) {
                    try {
                        auto frame = sender.TryGetNextFrame();
                        if (!frame)
                            return;
                        std::lock_guard<std::mutex> lk(slotRef->mutex);
                        closeFrameQuiet(slotRef->frame);
                        slotRef->frame = frame;
                    } catch (...) {
                    }
                });
            frameTokenAttached = true;

            session = pool.CreateCaptureSession(item);
            try {
                session.IsCursorCaptureEnabled(true);
            } catch (...) {
            }
            try {
                session.IsBorderRequired(false);
            } catch (...) {
            }
            session.StartCapture();
            poolW = std::max(1, width);
            poolH = std::max(1, height);
            return true;
        } catch (const winrt::hresult_error &e) {
            setError(QStringLiteral("启动屏幕捕获失败：%1 (%2)").arg(winrtMessage(e), hrHex(e.code())));
            stopCapture();
            return false;
        } catch (...) {
            setError(QStringLiteral("启动屏幕捕获失败"));
            stopCapture();
            return false;
        }
    }

    bool createCaptureItem()
    {
        HWND hwnd = req.hwnd ? reinterpret_cast<HWND>(static_cast<uintptr_t>(req.hwnd)) : nullptr;
        monitorMode = (hwnd == nullptr);
        try {
            auto interop = winrt::get_activation_factory<
                winrt::Windows::Graphics::Capture::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
            HRESULT hr = E_FAIL;
            if (monitorMode) {
                RECT r{};
                r.left = req.rect.x();
                r.top = req.rect.y();
                r.right = req.rect.x() + req.rect.width();
                r.bottom = req.rect.y() + req.rect.height();
                HMONITOR mon = MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
                if (!mon) {
                    setError(QStringLiteral("找不到录制选区所在的显示器"));
                    return false;
                }
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                if (!GetMonitorInfoW(mon, &mi)) {
                    setError(QStringLiteral("读取显示器信息失败"));
                    return false;
                }
                const int ml = mi.rcMonitor.left;
                const int mt = mi.rcMonitor.top;
                const int mr = mi.rcMonitor.right;
                const int mb = mi.rcMonitor.bottom;
                monitorRefW = mr - ml;
                monitorRefH = mb - mt;
                const int x0 = std::clamp<int>(static_cast<int>(r.left), ml, mr);
                const int y0 = std::clamp<int>(static_cast<int>(r.top), mt, mb);
                const int x1 = std::clamp<int>(static_cast<int>(r.right), ml, mr);
                const int y1 = std::clamp<int>(static_cast<int>(r.bottom), mt, mb);
                if (x1 - x0 < 16 || y1 - y0 < 16) {
                    setError(QStringLiteral("录制选区无效或过小（至少 16×16）"));
                    return false;
                }
                cropLeft = x0 - ml;
                cropTop = y0 - mt;
                cropWantedW = x1 - x0;
                cropWantedH = y1 - y0;
                hr = interop->CreateForMonitor(
                    mon, winrt::guid_of<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>(),
                    winrt::put_abi(item));
            } else {
                hr = interop->CreateForWindow(
                    hwnd, winrt::guid_of<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>(),
                    winrt::put_abi(item));
            }
            if (FAILED(hr) || !item) {
                setError(QStringLiteral("创建屏幕捕获项失败：%1").arg(hrHex(hr)));
                return false;
            }
        } catch (const winrt::hresult_error &e) {
            setError(QStringLiteral("创建屏幕捕获项失败：%1 (%2)").arg(winrtMessage(e), hrHex(e.code())));
            return false;
        } catch (...) {
            setError(QStringLiteral("创建屏幕捕获项失败"));
            return false;
        }
        return true;
    }

    bool resolveOutputSize()
    {
        int baseW = 0;
        int baseH = 0;
        if (monitorMode) {
            baseW = cropWantedW;
            baseH = cropWantedH;
            int itemW = 0;
            int itemH = 0;
            try {
                const auto sz = item.Size();
                itemW = sz.Width;
                itemH = sz.Height;
            } catch (...) {
            }
            poolW = itemW > 0 ? itemW : monitorRefW;
            poolH = itemH > 0 ? itemH : monitorRefH;
            outW = evenClamp(baseW);
            outH = evenClamp(baseH);
        } else {
            int w = 0;
            int h = 0;
            try {
                const auto sz = item.Size();
                w = sz.Width;
                h = sz.Height;
            } catch (...) {
            }
            if (w <= 0 || h <= 0) {
                RECT wr{};
                if (GetWindowRect(reinterpret_cast<HWND>(static_cast<uintptr_t>(req.hwnd)), &wr)) {
                    w = wr.right - wr.left;
                    h = wr.bottom - wr.top;
                }
            }
            if (w <= 0 || h <= 0) {
                setError(QStringLiteral("无法获取窗口尺寸"));
                return false;
            }
            poolW = std::max(1, w);
            poolH = std::max(1, h);
            outW = evenClamp(w);
            outH = evenClamp(h);
        }
        capTo4K(outW, outH);
        if (outW < 16 || outH < 16) {
            setError(QStringLiteral("录制分辨率过小（至少 16×16）"));
            return false;
        }
        outWAtomic.store(outW);
        outHAtomic.store(outH);
        return true;
    }

    bool createD3DDevice()
    {
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0,
                                       D3D11_SDK_VERSION, d3dDevice.GetAddressOf(), nullptr,
                                       d3dContext.GetAddressOf());
        if (FAILED(hr)) {
            setError(QStringLiteral("创建 D3D11 硬件设备失败：%1").arg(hrHex(hr)));
            return false;
        }
        ComPtr<IDXGIDevice> dxgiDevice;
        hr = d3dDevice.As(&dxgiDevice);
        if (FAILED(hr)) {
            setError(QStringLiteral("获取 DXGI 设备失败：%1").arg(hrHex(hr)));
            return false;
        }
        ::IInspectable *rawInspectable = nullptr;
        hr = ::CreateDirect3D11DeviceFromDXGIDevice(dxgiDevice.Get(), &rawInspectable);
        if (FAILED(hr) || !rawInspectable) {
            setError(QStringLiteral("创建 WinRT Direct3D 设备失败：%1").arg(hrHex(hr)));
            return false;
        }
        winrt::Windows::Foundation::IInspectable inspectable{ rawInspectable, winrt::take_ownership_from_abi };
        winrtDevice = inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
        if (!winrtDevice) {
            setError(QStringLiteral("创建 WinRT Direct3D 设备失败"));
            return false;
        }
        return true;
    }

    bool ensureStaging(int w, int h)
    {
        if (staging && stagingW == w && stagingH == h)
            return true;
        staging.Reset();
        stagingW = 0;
        stagingH = 0;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(w);
        desc.Height = static_cast<UINT>(h);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        HRESULT hr = d3dDevice->CreateTexture2D(&desc, nullptr, staging.GetAddressOf());
        if (FAILED(hr)) {
            setError(QStringLiteral("创建 D3D11 暂存纹理失败：%1").arg(hrHex(hr)));
            return false;
        }
        stagingW = w;
        stagingH = h;
        return true;
    }

    void updateVideoFrame()
    {
        if (!slot)
            return;
        winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame frame{ nullptr };
        {
            std::lock_guard<std::mutex> lk(slot->mutex);
            frame = slot->frame;
            slot->frame = nullptr;
        }
        if (!frame)
            return;

        try {
            const auto cs = frame.ContentSize();
            if (req.hwnd != 0 && cs.Width > 0 && cs.Height > 0 &&
                (cs.Width != poolW || cs.Height != poolH)) {
                // Window resized: recreate the frame pool at the new size; output size stays fixed
                // and convertBgraToNv12 rescales into it.
                closeFrameQuiet(frame);
                if (!startCaptureSession(cs.Width, cs.Height)) {
                    fatal_ = true;
                    return;
                }
                return;
            }

            auto surface = frame.Surface();
            auto access = surface.as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
            if (!access) {
                closeFrameQuiet(frame);
                setError(QStringLiteral("无法访问捕获表面（DXGI 接口不可用）"));
                fatal_ = true;
                return;
            }
            ID3D11Texture2D *rawTex = nullptr;
            HRESULT hr = access->GetInterface(IID_PPV_ARGS(&rawTex));
            if (FAILED(hr) || !rawTex) {
                closeFrameQuiet(frame);
                setError(QStringLiteral("获取捕获帧 D3D11 纹理失败：%1").arg(hrHex(hr)));
                fatal_ = true;
                return;
            }
            winrt::com_ptr<ID3D11Texture2D> tex;
            tex.attach(rawTex);

            D3D11_TEXTURE2D_DESC td{};
            tex->GetDesc(&td);
            if (td.Width == 0 || td.Height == 0) {
                closeFrameQuiet(frame);
                return;
            }
            if (td.Format != DXGI_FORMAT_B8G8R8A8_UNORM) {
                closeFrameQuiet(frame);
                setError(QStringLiteral("不支持的捕获帧像素格式：%1").arg(static_cast<quint32>(td.Format)));
                fatal_ = true;
                return;
            }
            if (!ensureStaging(static_cast<int>(td.Width), static_cast<int>(td.Height))) {
                closeFrameQuiet(frame);
                fatal_ = true;
                return;
            }

            d3dContext->CopyResource(staging.Get(), tex.get());

            D3D11_MAPPED_SUBRESOURCE mapped{};
            hr = d3dContext->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
            if (FAILED(hr) || !mapped.pData) {
                closeFrameQuiet(frame);
                setError(QStringLiteral("映射 D3D11 暂存纹理失败：%1").arg(hrHex(hr)));
                fatal_ = true;
                return;
            }

            const int srcW = static_cast<int>(td.Width);
            const int srcH = static_cast<int>(td.Height);
            int cX = 0;
            int cY = 0;
            int cW = srcW;
            int cH = srcH;
            if (monitorMode && monitorRefW > 0 && monitorRefH > 0) {
                cX = static_cast<int>(static_cast<int64_t>(cropLeft) * srcW / monitorRefW);
                cY = static_cast<int>(static_cast<int64_t>(cropTop) * srcH / monitorRefH);
                cW = static_cast<int>(static_cast<int64_t>(cropWantedW) * srcW / monitorRefW);
                cH = static_cast<int>(static_cast<int64_t>(cropWantedH) * srcH / monitorRefH);
            }
            cX = std::clamp(cX, 0, srcW - 1);
            cY = std::clamp(cY, 0, srcH - 1);
            cW = std::clamp(cW, 1, srcW - cX);
            cH = std::clamp(cH, 1, srcH - cY);

            for (int x = 0; x < outW; ++x) {
                const int sx = cX + static_cast<int>(static_cast<int64_t>(x) * cW / outW);
                xMap[static_cast<size_t>(x)] = std::clamp(sx, 0, srcW - 1);
            }
            for (int y = 0; y < outH; ++y) {
                const int sy = cY + static_cast<int>(static_cast<int64_t>(y) * cH / outH);
                yMap[static_cast<size_t>(y)] = std::clamp(sy, 0, srcH - 1);
            }

            convertBgraToNv12(static_cast<const uint8_t *>(mapped.pData), static_cast<int>(mapped.RowPitch),
                              outW, outH, xMap.data(), yMap.data(), nv12.data());

            d3dContext->Unmap(staging.Get(), 0);
            closeFrameQuiet(frame);
        } catch (const winrt::hresult_error &e) {
            closeFrameQuiet(frame);
            setError(QStringLiteral("读取捕获帧失败：%1 (%2)").arg(winrtMessage(e), hrHex(e.code())));
            fatal_ = true;
        } catch (...) {
            closeFrameQuiet(frame);
            setError(QStringLiteral("读取捕获帧失败"));
            fatal_ = true;
        }
    }

    // ------------------------------------------------------------ media foundation

    bool initMediaFoundation()
    {
        HRESULT hr = MFStartup(MF_VERSION);
        if (FAILED(hr)) {
            setError(QStringLiteral("Media Foundation 初始化失败（MFStartup）：%1").arg(hrHex(hr)));
            return false;
        }
        mfStarted = true;

        ComPtr<IMFAttributes> attrs;
        hr = MFCreateAttributes(attrs.GetAddressOf(), 3);
        if (FAILED(hr) || !attrs) {
            setError(QStringLiteral("创建 SinkWriter 属性失败：%1").arg(hrHex(hr)));
            return false;
        }
        // Fragmented MP4: the initialization segment (ftyp + moov) is written
        // when recording starts and every fragment (moof + mdat) is flushed as
        // it is encoded. A regular MP4 only gets its moov at Finalize, so if
        // Tender is force-killed / crashes mid-recording the .part.mp4 has no
        // moov and cannot be played or recovered. With fMP4 a killed recording
        // is already a valid, playable file (renamed to .mp4 on next start).
        hr = attrs->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_FMPEG4);
        if (FAILED(hr)) {
            setError(QStringLiteral("设置 MP4 容器属性失败：%1").arg(hrHex(hr)));
            return false;
        }
        hr = attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
        if (FAILED(hr)) {
            setError(QStringLiteral("设置硬件转码属性失败：%1").arg(hrHex(hr)));
            return false;
        }
        // Keep SinkWriter throttling enabled so WriteSample applies backpressure
        // and encoded samples are flushed to disk while recording, instead of
        // buffering the whole MP4 in memory until Finalize (0-byte .part.mp4).
        hr = attrs->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, FALSE);
        if (FAILED(hr)) {
            setError(QStringLiteral("设置节流属性失败：%1").arg(hrHex(hr)));
            return false;
        }

        const std::wstring url = QDir::toNativeSeparators(tempPath).toStdWString();
        hr = MFCreateSinkWriterFromURL(url.c_str(), nullptr, attrs.Get(), writer.GetAddressOf());
        if (FAILED(hr) || !writer) {
            setError(QStringLiteral("创建 MP4 编码器失败（MFCreateSinkWriterFromURL）：%1").arg(hrHex(hr)));
            return false;
        }

        // ---- video: H.264 output, NV12 input ----
        const long long pixels = static_cast<long long>(outW) * static_cast<long long>(outH);
        const double factor = fps >= 60 ? 4.0 : 3.0;
        const long long bitrate = std::clamp(static_cast<long long>(pixels * factor), 5000000LL, 12000000LL);

        ComPtr<IMFMediaType> outVid;
        hr = MFCreateMediaType(outVid.GetAddressOf());
        if (FAILED(hr)) {
            setError(QStringLiteral("创建视频输出媒体类型失败：%1").arg(hrHex(hr)));
            return false;
        }
        outVid->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outVid->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        outVid->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(bitrate));
        outVid->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(outVid.Get(), MF_MT_FRAME_SIZE, static_cast<UINT32>(outW), static_cast<UINT32>(outH));
        MFSetAttributeRatio(outVid.Get(), MF_MT_FRAME_RATE, static_cast<UINT32>(fps), 1);
        MFSetAttributeRatio(outVid.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

        hr = writer->AddStream(outVid.Get(), &videoStream);
        if (FAILED(hr)) {
            setError(QStringLiteral("添加 H.264 视频流失败（%1×%2 @%3fps，码率 %4 bps）：%5")
                         .arg(outW).arg(outH).arg(fps).arg(bitrate).arg(hrHex(hr)));
            return false;
        }

        ComPtr<IMFMediaType> inVid;
        hr = MFCreateMediaType(inVid.GetAddressOf());
        if (FAILED(hr)) {
            setError(QStringLiteral("创建视频输入媒体类型失败：%1").arg(hrHex(hr)));
            return false;
        }
        inVid->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        inVid->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        inVid->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        inVid->SetUINT32(MF_MT_DEFAULT_STRIDE, static_cast<UINT32>(outW));
        MFSetAttributeSize(inVid.Get(), MF_MT_FRAME_SIZE, static_cast<UINT32>(outW), static_cast<UINT32>(outH));
        MFSetAttributeRatio(inVid.Get(), MF_MT_FRAME_RATE, static_cast<UINT32>(fps), 1);
        MFSetAttributeRatio(inVid.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

        hr = writer->SetInputMediaType(videoStream, inVid.Get(), nullptr);
        if (FAILED(hr)) {
            setError(QStringLiteral("设置视频输入格式（NV12）失败：%1").arg(hrHex(hr)));
            return false;
        }

        // ---- audio: AAC output, PCM 48 kHz stereo 16-bit input ----
        ComPtr<IMFMediaType> outAud;
        hr = MFCreateMediaType(outAud.GetAddressOf());
        if (FAILED(hr)) {
            setError(QStringLiteral("创建音频输出媒体类型失败：%1").arg(hrHex(hr)));
            return false;
        }
        outAud->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        outAud->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
        outAud->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        outAud->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioSampleRate);
        outAud->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        outAud->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 16000);
        outAud->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0);
        outAud->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29);

        hr = writer->AddStream(outAud.Get(), &audioStream);
        if (FAILED(hr)) {
            setError(QStringLiteral("添加 AAC 音频流失败：%1").arg(hrHex(hr)));
            return false;
        }

        ComPtr<IMFMediaType> inAud;
        hr = MFCreateMediaType(inAud.GetAddressOf());
        if (FAILED(hr)) {
            setError(QStringLiteral("创建音频输入媒体类型失败：%1").arg(hrHex(hr)));
            return false;
        }
        inAud->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        inAud->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        inAud->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        inAud->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioSampleRate);
        inAud->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        inAud->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        inAud->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kAudioSampleRate * 4);

        hr = writer->SetInputMediaType(audioStream, inAud.Get(), nullptr);
        if (FAILED(hr)) {
            setError(QStringLiteral("设置音频输入格式（PCM）失败：%1").arg(hrHex(hr)));
            return false;
        }

        hr = writer->BeginWriting();
        if (FAILED(hr)) {
            setError(QStringLiteral("启动编码器失败（BeginWriting）：%1").arg(hrHex(hr)));
            return false;
        }
        return true;
    }

    // ------------------------------------------------------------------ audio

    void initAudio()
    {
        const bool renderPresent = defaultEndpointExists(true);
        const bool capturePresent = defaultEndpointExists(false);
        sysAvailAtomic.store(renderPresent);
        micAvailAtomic.store(capturePresent);

        if (sysEnabledAtomic.load()) {
            if (renderPresent && openAudioTrack(sysTrack, true)) {
                sysAvailAtomic.store(true);
            } else {
                sysAvailAtomic.store(false);
                sysEnabledAtomic.store(false);
            }
        } else {
            sysTrack.nextRetry = std::chrono::steady_clock::now();
        }

        if (micEnabledAtomic.load()) {
            if (capturePresent && openAudioTrack(micTrack, false)) {
                micAvailAtomic.store(true);
            } else {
                micAvailAtomic.store(false);
                micEnabledAtomic.store(false);
            }
        } else {
            micTrack.nextRetry = std::chrono::steady_clock::now();
        }
    }

    void handleAudioError(AudioTrack &t, HRESULT hr)
    {
        closeAudioTrack(t);
        t.nextRetry = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        if (t.loopback)
            sysAvailAtomic.store(false);
        else
            micAvailAtomic.store(false);
        if (!t.loopback && hr == E_ACCESSDENIED)
            micEnabledAtomic.store(false);
    }

    void maybeOpenTracks()
    {
        const auto now = std::chrono::steady_clock::now();
        if (sysEnabledAtomic.load() && !sysTrack.available && now >= sysTrack.nextRetry) {
            if (openAudioTrack(sysTrack, true)) {
                sysAvailAtomic.store(true);
                sysTrack.nextRetry = std::chrono::steady_clock::time_point{};
            } else {
                sysAvailAtomic.store(false);
                sysTrack.nextRetry = now + std::chrono::seconds(2);
            }
        }
        if (micEnabledAtomic.load() && !micTrack.available && now >= micTrack.nextRetry) {
            if (openAudioTrack(micTrack, false)) {
                micAvailAtomic.store(true);
                micTrack.nextRetry = std::chrono::steady_clock::time_point{};
            } else {
                micAvailAtomic.store(false);
                micTrack.nextRetry = now + std::chrono::seconds(2);
                if (micTrack.lastOpenHr == E_ACCESSDENIED) {
                    micEnabledAtomic.store(false);
                    micTrack.nextRetry = now + std::chrono::hours(24);
                }
            }
        }
    }

    void pollTrack(AudioTrack &t, bool keep)
    {
        if (!t.available || !t.capture)
            return;
        for (int guard = 0; guard < 4096; ++guard) {
            UINT32 next = 0;
            HRESULT hr = t.capture->GetNextPacketSize(&next);
            if (FAILED(hr)) {
                handleAudioError(t, hr);
                return;
            }
            if (next == 0)
                break;
            BYTE *data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            hr = t.capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (hr == AUDCLNT_S_BUFFER_EMPTY)
                break;
            if (FAILED(hr)) {
                handleAudioError(t, hr);
                return;
            }
            if (frames > 0 && keep) {
                if (flags & AUDCLNT_BUFFERFLAGS_SILENT)
                    appendSilence(t, frames);
                else if (data)
                    appendNativePacket(t, data, frames);
            }
            hr = t.capture->ReleaseBuffer(frames);
            if (FAILED(hr)) {
                handleAudioError(t, hr);
                return;
            }
            if (frames == 0)
                break;
        }
    }

    void pollAudioAll(bool keep)
    {
        maybeOpenTracks();
        const bool sysUse = keep && sysEnabledAtomic.load() && sysTrack.available;
        const bool micUse = keep && micEnabledAtomic.load() && micTrack.available;
        pollTrack(sysTrack, sysUse);
        pollTrack(micTrack, micUse);
        if (!sysUse)
            sysTrack.clearQueue();
        if (!micUse)
            micTrack.clearQueue();
    }

    // ------------------------------------------------------------- sample I/O

    bool writeRawSample(DWORD streamIndex, const uint8_t *data, size_t bytes, LONGLONG ts, LONGLONG duration)
    {
        if (!writer) {
            setError(QStringLiteral("编码器未初始化"));
            fatal_ = true;
            return false;
        }
        if (bytes == 0 || !data) {
            setError(QStringLiteral("空的媒体样本"));
            fatal_ = true;
            return false;
        }

        ComPtr<IMFMediaBuffer> buffer;
        HRESULT hr = MFCreateMemoryBuffer(static_cast<DWORD>(bytes), buffer.GetAddressOf());
        if (FAILED(hr) || !buffer) {
            setError(QStringLiteral("创建媒体缓冲区失败：%1").arg(hrHex(hr)));
            fatal_ = true;
            return false;
        }
        BYTE *dst = nullptr;
        hr = buffer->Lock(&dst, nullptr, nullptr);
        if (FAILED(hr) || !dst) {
            setError(QStringLiteral("锁定媒体缓冲区失败：%1").arg(hrHex(hr)));
            fatal_ = true;
            return false;
        }
        std::memcpy(dst, data, bytes);
        buffer->Unlock();
        hr = buffer->SetCurrentLength(static_cast<DWORD>(bytes));
        if (FAILED(hr)) {
            setError(QStringLiteral("设置媒体缓冲区长度失败：%1").arg(hrHex(hr)));
            fatal_ = true;
            return false;
        }

        ComPtr<IMFSample> sample;
        hr = MFCreateSample(sample.GetAddressOf());
        if (FAILED(hr) || !sample) {
            setError(QStringLiteral("创建媒体样本失败：%1").arg(hrHex(hr)));
            fatal_ = true;
            return false;
        }
        hr = sample->AddBuffer(buffer.Get());
        if (FAILED(hr)) {
            setError(QStringLiteral("添加媒体缓冲区失败：%1").arg(hrHex(hr)));
            fatal_ = true;
            return false;
        }
        hr = sample->SetSampleTime(ts);
        if (FAILED(hr)) {
            setError(QStringLiteral("设置样本时间戳失败：%1").arg(hrHex(hr)));
            fatal_ = true;
            return false;
        }
        hr = sample->SetSampleDuration(duration);
        if (FAILED(hr)) {
            setError(QStringLiteral("设置样本时长失败：%1").arg(hrHex(hr)));
            fatal_ = true;
            return false;
        }

        hr = writer->WriteSample(streamIndex, sample.Get());
        if (FAILED(hr)) {
            ++writeFailCount;
            if (writeFailCount >= 5) {
                setError(QStringLiteral("%1样本写入失败（连续 %2 次）：%3")
                             .arg(streamIndex == videoStream ? QStringLiteral("视频") : QStringLiteral("音频"))
                             .arg(writeFailCount)
                             .arg(hrHex(hr)));
                fatal_ = true;
                return false;
            }
            return true; // transient: skip this sample and keep going
        }
        writeFailCount = 0;
        return true;
    }

    bool writeVideoSample(LONGLONG ts, LONGLONG duration)
    {
        updateVideoFrame();
        if (fatal_)
            return false;
        if (nv12.empty()) {
            setError(QStringLiteral("视频输出缓冲未初始化"));
            fatal_ = true;
            return false;
        }
        if (!writeRawSample(videoStream, nv12.data(), nv12.size(), ts, duration))
            return false;
        framesAtomic.fetch_add(1);
        return true;
    }

    bool writeAudioSample(LONGLONG audioFrames)
    {
        int16_t mix[kAudioBlockFrames * 2];
        const bool useSys = sysEnabledAtomic.load() && sysTrack.available;
        const bool useMic = micEnabledAtomic.load() && micTrack.available;
        const size_t nSys = useSys ? std::min<size_t>(kAudioBlockFrames, sysTrack.availableFrames()) : 0;
        const size_t nMic = useMic ? std::min<size_t>(kAudioBlockFrames, micTrack.availableFrames()) : 0;
        const int16_t *pSys = nSys > 0 ? sysTrack.front() : nullptr;
        const int16_t *pMic = nMic > 0 ? micTrack.front() : nullptr;

        for (int i = 0; i < kAudioBlockFrames; ++i) {
            int l = 0;
            int r = 0;
            if (pSys && static_cast<size_t>(i) < nSys) {
                l += pSys[2 * i];
                r += pSys[2 * i + 1];
            }
            if (pMic && static_cast<size_t>(i) < nMic) {
                l += pMic[2 * i];
                r += pMic[2 * i + 1];
            }
            mix[2 * i] = clampInt16(l);
            mix[2 * i + 1] = clampInt16(r);
        }
        if (nSys > 0)
            sysTrack.consumeFrames(nSys);
        if (nMic > 0)
            micTrack.consumeFrames(nMic);

        const LONGLONG ts = audioFrames * 10000000LL / kAudioSampleRate;
        if (!writeRawSample(audioStream, reinterpret_cast<const uint8_t *>(mix), sizeof(mix), ts,
                            kAudioBlockDuration))
            return false;
        audioSamplesAtomic.store(audioFrames + kAudioBlockFrames);
        return true;
    }

    // -------------------------------------------------------------- pipeline

    bool initPipeline()
    {
        fps = req.fps;
        fpsAtomic.store(fps);
        try {
            if (!winrt::Windows::Graphics::Capture::GraphicsCaptureSession::IsSupported()) {
                setError(QStringLiteral("当前系统不支持 Windows Graphics Capture 录屏"));
                return false;
            }
        } catch (...) {
            // Older builds may not expose IsSupported; item creation below reports real failures.
        }

        if (!createCaptureItem())
            return false;
        if (!resolveOutputSize())
            return false;

        nv12.assign(static_cast<size_t>(outW) * static_cast<size_t>(outH) * 3u / 2u, 0);
        std::fill(nv12.begin(), nv12.begin() + static_cast<size_t>(outW) * static_cast<size_t>(outH),
                  static_cast<uint8_t>(16));
        std::fill(nv12.begin() + static_cast<size_t>(outW) * static_cast<size_t>(outH), nv12.end(),
                  static_cast<uint8_t>(128));
        xMap.resize(static_cast<size_t>(outW));
        yMap.resize(static_cast<size_t>(outH));

        if (!createD3DDevice())
            return false;
        if (!startCaptureSession(poolW, poolH))
            return false;
        if (!initMediaFoundation())
            return false;
        initAudio();

        // Wait briefly for the first WGC frame so the recording does not start with black frames.
        {
            using clock = std::chrono::steady_clock;
            const auto deadline = clock::now() + std::chrono::milliseconds(400);
            while (clock::now() < deadline && !stopRequested.load()) {
                bool hasFrame = false;
                if (slot) {
                    std::lock_guard<std::mutex> lk(slot->mutex);
                    hasFrame = static_cast<bool>(slot->frame);
                }
                if (hasFrame)
                    break;
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        }
        return true;
    }

    void cleanupAll()
    {
        stopCapture();
        item = nullptr;
        closeAudioTrack(sysTrack);
        closeAudioTrack(micTrack);
        writer.Reset();
        videoStream = 0;
        audioStream = 0;
        staging.Reset();
        stagingW = 0;
        stagingH = 0;
        d3dContext.Reset();
        d3dDevice.Reset();
        winrtDevice = nullptr;
        if (mfStarted) {
            MFShutdown();
            mfStarted = false;
        }
        nv12.clear();
        xMap.clear();
        yMap.clear();
        writeFailCount = 0;
    }

    bool runLoop()
    {
        using clock = std::chrono::steady_clock;
        auto last = clock::now();
        int64_t effNs = 0;
        LONGLONG nextVideoTs = 0;
        const LONGLONG videoStep = 10000000LL / fps;
        LONGLONG audioFrames = 0;
        LONGLONG audioNextEnd = (audioFrames + kAudioBlockFrames) * 10000000LL / kAudioSampleRate;
        fatal_ = false;
        writeFailCount = 0;
        elapsedMsAtomic.store(0);

        while (true) {
            const auto now = clock::now();
            int64_t dt = std::chrono::duration_cast<std::chrono::nanoseconds>(now - last).count();
            last = now;
            if (dt < 0)
                dt = 0;
            const bool paused = pauseRequested.load();
            if (!paused)
                effNs += dt;
            const LONGLONG eff100 = effNs / 100;
            elapsedMsAtomic.store(effNs / 1000000LL);

            pollAudioAll(!paused);

            if (!paused) {
                while (nextVideoTs <= eff100) {
                    if (!writeVideoSample(nextVideoTs, videoStep))
                        break;
                    nextVideoTs += videoStep;
                }
                if (fatal_)
                    break;
                while (audioNextEnd <= eff100) {
                    if (!writeAudioSample(audioFrames))
                        break;
                    audioFrames += kAudioBlockFrames;
                    audioNextEnd = (audioFrames + kAudioBlockFrames) * 10000000LL / kAudioSampleRate;
                }
                if (fatal_)
                    break;
            }

            if (stopRequested.load())
                break;
            if (req.hwnd != 0 && !::IsWindow(reinterpret_cast<HWND>(static_cast<uintptr_t>(req.hwnd)))) {
                // Target window was destroyed: stop and keep what was recorded.
                CaptureLog::write(QStringLiteral("录屏目标窗口已关闭（hwnd=%1），自动结束并保存")
                                      .arg(req.hwnd));
                stopRequested.store(true);
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }

        if (fatal_)
            return false;
        if (discardRequested.load())
            return false; // discard: skip Finalize, caller deletes the partial file

        const bool pausedNow = pauseRequested.load();
        const LONGLONG eff100 = effNs / 100;
        elapsedMsAtomic.store(effNs / 1000000LL);

        if (!pausedNow)
            pollAudioAll(true);

        while (nextVideoTs <= eff100) {
            if (!writeVideoSample(nextVideoTs, videoStep))
                break;
            nextVideoTs += videoStep;
        }
        if (fatal_)
            return false;

        // nextVideoTs is now the end time of the last video frame.
        const LONGLONG videoEnd = nextVideoTs;
        while (audioNextEnd <= videoEnd) {
            if (!writeAudioSample(audioFrames))
                break;
            audioFrames += kAudioBlockFrames;
            audioNextEnd = (audioFrames + kAudioBlockFrames) * 10000000LL / kAudioSampleRate;
        }
        if (fatal_)
            return false;

        if (!writer) {
            setError(QStringLiteral("编码器未初始化"));
            return false;
        }
        HRESULT hr = writer->Finalize();
        if (FAILED(hr)) {
            setError(QStringLiteral("完成 MP4 封装失败（Finalize）：%1").arg(hrHex(hr)));
            return false;
        }
        writer.Reset(); // release the file handle before renaming

        if (req.useTemp) {
            if (!renameTempToFinal())
                return false;
        }
        return true;
    }

    void workerMain()
    {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            winrtReady = true;
        } catch (const winrt::hresult_error &e) {
            setError(QStringLiteral("WinRT 初始化失败：%1").arg(hrHex(e.code())));
        } catch (...) {
            setError(QStringLiteral("WinRT 初始化失败"));
        }
        if (!winrtReady) {
            finishInit(false);
            workerDone.store(true, std::memory_order_release);
            return;
        }

        bool initOkLocal = false;
        try {
            initOkLocal = initPipeline();
        } catch (const winrt::hresult_error &e) {
            setError(QStringLiteral("录屏初始化失败：%1 (%2)").arg(winrtMessage(e), hrHex(e.code())));
        } catch (...) {
            setError(QStringLiteral("录屏初始化失败"));
        }
        if (!initOkLocal) {
            cleanupAll();
            removeWriteFile();
            try {
                winrt::uninit_apartment();
            } catch (...) {
            }
            finishInit(false);
            workerDone.store(true, std::memory_order_release);
            return;
        }
        finishInit(true);
        CaptureLog::write(QStringLiteral("ScreenRecorder 线程开始：path=%1 out=%2x%3 fps=%4 useTemp=%5")
                              .arg(req.outputPath)
                              .arg(outW).arg(outH).arg(fps)
                              .arg(req.useTemp ? 1 : 0));

        bool finalOk = false;
        try {
            finalOk = runLoop();
        } catch (const winrt::hresult_error &e) {
            setError(QStringLiteral("录屏过程中出错：%1 (%2)").arg(winrtMessage(e), hrHex(e.code())));
        } catch (...) {
            setError(QStringLiteral("录屏过程中出错"));
        }
        cleanupAll();
        if (!finalOk) {
            CaptureLog::write(QStringLiteral("录制线程失败：%1 | discard=%2 stop=%3")
                                  .arg(lastError())
                                  .arg(discardRequested.load() ? 1 : 0)
                                  .arg(stopRequested.load() ? 1 : 0));
            removeWriteFile();
        } else {
            const QFileInfo fi(req.outputPath);
            fileSizeAtomic.store(fi.exists() ? fi.size() : 0);
            CaptureLog::write(QStringLiteral("ScreenRecorder 线程完成：path=%1 duration=%2ms frames=%3 size=%4")
                                  .arg(req.outputPath,
                                       QString::number(elapsedMsAtomic.load()),
                                       QString::number(framesAtomic.load()),
                                       QString::number(fileSizeAtomic.load())));
        }
        try {
            winrt::uninit_apartment();
        } catch (...) {
        }
        workerOk.store(finalOk, std::memory_order_release);
        workerDone.store(true, std::memory_order_release);
    }

    // ------------------------------------------------------------------ API

    bool begin(const RecordingRequest &request, QString *errorOut)
    {
        if (activeAtomic.load()) {
            const QString msg = QStringLiteral("正在录制中");
            setError(msg);
            if (errorOut)
                *errorOut = msg;
            return false;
        }
        joinWorker();

        QString err;
        if (request.outputPath.trimmed().isEmpty())
            err = QStringLiteral("录制输出路径为空");
        if (err.isEmpty() && request.hwnd == 0 &&
            (request.rect.width() < 16 || request.rect.height() < 16)) {
            err = QStringLiteral("录制选区过小（至少 16×16）");
        }
        if (err.isEmpty() && request.hwnd != 0 &&
            !::IsWindow(reinterpret_cast<HWND>(static_cast<uintptr_t>(request.hwnd)))) {
            err = QStringLiteral("目标窗口无效或已关闭");
        }
        if (err.isEmpty()) {
            if (!QDir().mkpath(QFileInfo(request.outputPath).absolutePath()))
                err = QStringLiteral("无法创建录制输出目录");
        }
        if (!err.isEmpty()) {
            setError(err);
            if (errorOut)
                *errorOut = err;
            return false;
        }

        req = request;
        req.fps = request.fps <= 0 ? 30 : std::clamp(request.fps, 1, 120);
        fps = req.fps;
        tempPath = req.useTemp ? req.outputPath + QStringLiteral(".part.mp4") : req.outputPath;
        if (req.useTemp && tempPath != req.outputPath) {
            if (!QDir().mkpath(QFileInfo(tempPath).absolutePath())) {
                const QString msg = QStringLiteral("无法创建录制临时目录");
                setError(msg);
                if (errorOut)
                    *errorOut = msg;
                return false;
            }
        }
        QFile::remove(tempPath);

        stopRequested.store(false);
        discardRequested.store(false);
        pauseRequested.store(false);
        workerDone.store(false);
        workerOk.store(false);
        elapsedMsAtomic.store(0);
        framesAtomic.store(0);
        audioSamplesAtomic.store(0);
        fileSizeAtomic.store(0);
        outWAtomic.store(0);
        outHAtomic.store(0);
        fpsAtomic.store(req.fps);
        micEnabledAtomic.store(req.mic);
        sysEnabledAtomic.store(req.systemAudio);
        micAvailAtomic.store(false);
        sysAvailAtomic.store(false);
        {
            std::lock_guard<std::mutex> lk(errorMutex);
            errorText.clear();
        }
        {
            std::lock_guard<std::mutex> lk(initMutex);
            initDone = false;
            initOk = false;
        }

        try {
            worker = std::thread([this] { workerMain(); });
        } catch (...) {
            const QString msg = QStringLiteral("无法启动录屏线程");
            setError(msg);
            if (errorOut)
                *errorOut = msg;
            return false;
        }

        bool ok = false;
        {
            std::unique_lock<std::mutex> lk(initMutex);
            initCv.wait(lk, [this] { return initDone; });
            ok = initOk;
        }
        if (!ok) {
            joinWorker();
            activeAtomic.store(false);
            const QString msg = lastError().isEmpty() ? QStringLiteral("录屏初始化失败") : lastError();
            if (errorOut)
                *errorOut = msg;
            return false;
        }

        activeAtomic.store(true);
        if (timer)
            timer->start();
        if (errorOut)
            errorOut->clear();
        return true;
    }

    void onTick()
    {
        if (!activeAtomic.load())
            return;
        if (workerDone.load(std::memory_order_acquire)) {
            joinWorker();
            if (timer)
                timer->stop();
            activeAtomic.store(false);
            const bool ok = workerOk.load(std::memory_order_acquire);
            const QString path = ok ? req.outputPath : QString();
            if (!ok)
                emit q->failed(lastError().isEmpty() ? QStringLiteral("录屏失败") : lastError());
            emit q->finished(ok, path);
            return;
        }
        emit q->elapsed(elapsedMsAtomic.load());
    }

    void stop()
    {
        if (!activeAtomic.load())
            return;
        stopRequested.store(true);
        joinWorker();
        if (timer)
            timer->stop();
        activeAtomic.store(false);
        emit q->elapsed(elapsedMsAtomic.load());
        const bool ok = workerOk.load(std::memory_order_acquire);
        if (ok) {
            emit q->finished(true, req.outputPath);
        } else {
            const QString err = lastError().isEmpty() ? QStringLiteral("录屏失败") : lastError();
            emit q->failed(err);
            emit q->finished(false, QString());
        }
    }

    void discard()
    {
        if (!activeAtomic.load())
            return;
        discardRequested.store(true);
        stopRequested.store(true);
        joinWorker();
        if (timer)
            timer->stop();
        activeAtomic.store(false);
        const QString &writePath = req.useTemp ? tempPath : req.outputPath;
        if (!writePath.isEmpty())
            QFile::remove(writePath);
        emit q->finished(false, QString());
    }

    QVariantMap stats() const
    {
        QVariantMap map;
        map.insert(QStringLiteral("durationMs"), elapsedMsAtomic.load());
        map.insert(QStringLiteral("frames"), framesAtomic.load());
        map.insert(QStringLiteral("audioSamples"), audioSamplesAtomic.load());
        qint64 fs = fileSizeAtomic.load();
        if (activeAtomic.load() && !workerDone.load()) {
            const QString &p = req.useTemp ? tempPath : req.outputPath;
            QFileInfo fi(p);
            fs = fi.exists() ? fi.size() : 0;
        }
        map.insert(QStringLiteral("fileSize"), fs);
        map.insert(QStringLiteral("width"), outWAtomic.load());
        map.insert(QStringLiteral("height"), outHAtomic.load());
        map.insert(QStringLiteral("fps"), fpsAtomic.load());
        map.insert(QStringLiteral("videoCodec"), QStringLiteral("H.264"));
        map.insert(QStringLiteral("audioCodec"), QStringLiteral("AAC"));
        map.insert(QStringLiteral("encoder"), QStringLiteral("Media Foundation (H.264/AAC)"));
        return map;
    }
};

ScreenRecorder::ScreenRecorder(QObject *parent)
    : QObject(parent), d(std::make_unique<Impl>())
{
    d->q = this;
    d->timer = new QTimer(this);
    d->timer->setInterval(100);
    connect(d->timer, &QTimer::timeout, this, [this] { d->onTick(); });
}

ScreenRecorder::~ScreenRecorder()
{
    if (d && d->activeAtomic.load())
        discard();
    else if (d)
        d->joinWorker();
    if (d && d->timer)
        d->timer->stop();
}

bool ScreenRecorder::begin(const RecordingRequest &request, QString *errorOut)
{
    return d->begin(request, errorOut);
}

void ScreenRecorder::pause()
{
    if (d->activeAtomic.load())
        d->pauseRequested.store(true);
}

void ScreenRecorder::resume()
{
    d->pauseRequested.store(false);
}

void ScreenRecorder::setMicEnabled(bool enabled)
{
    d->micEnabledAtomic.store(enabled);
}

void ScreenRecorder::setSystemAudioEnabled(bool enabled)
{
    d->sysEnabledAtomic.store(enabled);
}

void ScreenRecorder::stop()
{
    d->stop();
}

void ScreenRecorder::discard()
{
    d->discard();
}

bool ScreenRecorder::recording() const
{
    return d->activeAtomic.load();
}

bool ScreenRecorder::paused() const
{
    return d->activeAtomic.load() && d->pauseRequested.load();
}

qint64 ScreenRecorder::elapsedMs() const
{
    return d->elapsedMsAtomic.load();
}

bool ScreenRecorder::micAvailable() const
{
    return d->micAvailAtomic.load();
}

bool ScreenRecorder::systemAudioAvailable() const
{
    return d->sysAvailAtomic.load();
}

QString ScreenRecorder::outputPath() const
{
    return d->req.outputPath;
}

QString ScreenRecorder::lastError() const
{
    return d->lastError();
}

QVariantMap ScreenRecorder::stats() const
{
    return d->stats();
}
