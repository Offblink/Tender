#include "core/VoiceService.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <objbase.h>
#include <wrl/client.h>

#include <sherpa-onnx/c-api/c-api.h>

#include "core/ModelDownloader.h"
#include "core/Settings.h"
#include "core/VoicePunctuation.h"

#include <QCoreApplication>
#include <QCursor>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPropertyAnimation>
#include <QQuickWindow>
#include <QScreen>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

constexpr ULONG_PTR kInjectedTag = 0x57494E38; // "WIN8" — shared with HotkeyHook
static const CLSID kMMDeviceEnumeratorClsid = {
    0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};

constexpr int kSampleRate = 16000;
constexpr int kVadWindow = 512;

struct AudioFormat {
    int rate = kSampleRate;
    int channels = 1;
    int bits = 16;
    bool isFloat = false;
    int blockAlign = 2;
};

void appendDownmixed16k(const BYTE *data, UINT32 frames, const AudioFormat &fmt,
                        std::vector<float> &dst)
{
    if (!data || frames == 0)
        return;
    std::vector<float> mono;
    mono.reserve(frames);
    const int bytesPerSample = fmt.bits / 8;
    const int frameSize = fmt.blockAlign > 0 ? fmt.blockAlign : fmt.channels * bytesPerSample;
    for (UINT32 i = 0; i < frames; ++i) {
        const BYTE *frame = data + static_cast<size_t>(i) * frameSize;
        float sum = 0.0f;
        for (int ch = 0; ch < fmt.channels; ++ch) {
            const BYTE *p = frame + ch * bytesPerSample;
            float v = 0.0f;
            if (fmt.isFloat && fmt.bits == 32) {
                float f = 0.0f;
                std::memcpy(&f, p, sizeof(f));
                v = f;
            } else if (fmt.bits == 16) {
                int16_t s = 0;
                std::memcpy(&s, p, sizeof(s));
                v = static_cast<float>(s) / 32768.0f;
            } else if (fmt.bits == 32) {
                int32_t s = 0;
                std::memcpy(&s, p, sizeof(s));
                v = static_cast<float>(s) / 2147483648.0f;
            } else if (fmt.bits == 24) {
                int32_t s = static_cast<int32_t>(p[0]) | (static_cast<int32_t>(p[1]) << 8)
                    | (static_cast<int32_t>(static_cast<int8_t>(p[2])) << 16);
                v = static_cast<float>(s) / 8388608.0f;
            }
            sum += v;
        }
        mono.push_back(fmt.channels > 0 ? sum / static_cast<float>(fmt.channels) : 0.0f);
    }

    if (fmt.rate == kSampleRate) {
        dst.insert(dst.end(), mono.begin(), mono.end());
        return;
    }
    const double ratio = static_cast<double>(fmt.rate) / static_cast<double>(kSampleRate);
    const double outCount = static_cast<double>(mono.size()) / ratio;
    const int n = static_cast<int>(std::floor(outCount));
    if (n <= 0)
        return;
    dst.reserve(dst.size() + n);
    for (int i = 0; i < n; ++i) {
        const double srcPos = static_cast<double>(i) * ratio;
        const int idx = static_cast<int>(srcPos);
        const double frac = srcPos - idx;
        const float a = mono[std::min(idx, static_cast<int>(mono.size()) - 1)];
        const float b = mono[std::min(idx + 1, static_cast<int>(mono.size()) - 1)];
        dst.push_back(static_cast<float>(a + (b - a) * frac));
    }
}

struct AudioReader {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    AudioFormat format;
    bool prepared = false;
    bool running = false;

    /// Initializes the WASAPI client/capture service without starting the
    /// stream, so the microphone indicator stays off until dictation begins.
    bool prepare(QString *errorOut)
    {
        if (prepared && client && capture)
            return true;
        close();
        HRESULT hr = CoCreateInstance(kMMDeviceEnumeratorClsid, nullptr, CLSCTX_ALL,
                                      IID_PPV_ARGS(enumerator.GetAddressOf()));
        if (FAILED(hr) || !enumerator) {
            *errorOut = QStringLiteral("无法枚举音频设备（0x%1）")
                .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
            return false;
        }
        hr = enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, device.GetAddressOf());
        if (FAILED(hr) || !device) {
            *errorOut = QStringLiteral("没有可用的麦克风（0x%1）")
                .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
            return false;
        }
        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                              reinterpret_cast<void **>(client.GetAddressOf()));
        if (FAILED(hr) || !client) {
            *errorOut = QStringLiteral("无法打开麦克风（0x%1）")
                .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
            return false;
        }

        WAVEFORMATEX pcm{};
        pcm.wFormatTag = WAVE_FORMAT_PCM;
        pcm.nChannels = 1;
        pcm.nSamplesPerSec = kSampleRate;
        pcm.wBitsPerSample = 16;
        pcm.nBlockAlign = 2;
        pcm.nAvgBytesPerSec = kSampleRate * 2;
        const DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        const REFERENCE_TIME bufferDuration = 20000000; // 2 s: survives one ASR decode pause

        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, bufferDuration, 0, &pcm, nullptr);
        if (SUCCEEDED(hr)) {
            format = AudioFormat{kSampleRate, 1, 16, false, 2};
        } else {
            client.Reset();
            hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                  reinterpret_cast<void **>(client.GetAddressOf()));
            if (FAILED(hr) || !client) {
                *errorOut = QStringLiteral("无法打开麦克风（0x%1）")
                    .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
                return false;
            }
            WAVEFORMATEX *mix = nullptr;
            hr = client->GetMixFormat(&mix);
            if (FAILED(hr) || !mix) {
                *errorOut = QStringLiteral("无法读取麦克风格式（0x%1）")
                    .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
                return false;
            }
            hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, bufferDuration, 0, mix, nullptr);
            if (FAILED(hr)) {
                CoTaskMemFree(mix);
                *errorOut = QStringLiteral("麦克风初始化失败（0x%1）")
                    .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
                return false;
            }
            format.rate = static_cast<int>(mix->nSamplesPerSec);
            format.channels = static_cast<int>(mix->nChannels);
            format.bits = static_cast<int>(mix->wBitsPerSample);
            format.blockAlign = static_cast<int>(mix->nBlockAlign);
            format.isFloat = (mix->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
            if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mix->cbSize >= 22) {
                const auto *ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(mix);
                format.isFloat = IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) != 0;
            }
            CoTaskMemFree(mix);
        }

        hr = client->GetService(IID_PPV_ARGS(capture.GetAddressOf()));
        if (FAILED(hr) || !capture) {
            *errorOut = QStringLiteral("无法获取麦克风捕获服务（0x%1）")
                .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
            return false;
        }
        prepared = true;
        running = false;
        return true;
    }

    bool start(QString *errorOut)
    {
        if (!prepared || !client || !capture) {
            if (!prepare(errorOut))
                return false;
        }
        if (running)
            return true;
        client->Reset();
        const HRESULT hr = client->Start();
        if (FAILED(hr)) {
            *errorOut = QStringLiteral("无法开始麦克风采集（0x%1）")
                .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
            close();
            return false;
        }
        running = true;
        return true;
    }

    void stop()
    {
        if (client && running)
            client->Stop();
        running = false;
    }

    void close()
    {
        if (client && running)
            client->Stop();
        running = false;
        prepared = false;
        capture.Reset();
        client.Reset();
        device.Reset();
        enumerator.Reset();
    }

    bool read(std::vector<float> &dst, QString *errorOut)
    {
        if (!capture)
            return true;
        UINT32 packet = 0;
        for (;;) {
            HRESULT hr = capture->GetNextPacketSize(&packet);
            if (FAILED(hr)) {
                *errorOut = QStringLiteral("读取麦克风失败（0x%1）")
                    .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
                return false;
            }
            if (packet == 0)
                break;
            BYTE *data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            hr = capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (FAILED(hr)) {
                *errorOut = QStringLiteral("读取麦克风数据失败（0x%1）")
                    .arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
                return false;
            }
            if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT) && data && frames > 0)
                appendDownmixed16k(data, frames, format, dst);
            else if (flags & AUDCLNT_BUFFERFLAGS_SILENT)
                dst.insert(dst.end(), frames, 0.0f);
            capture->ReleaseBuffer(frames);
        }
        return true;
    }
};

QString siblingPath(const QString &dir, const QStringList &candidates)
{
    for (const QString &rel : candidates) {
        const QString path = QDir(dir).filePath(rel);
        if (QFileInfo::exists(path))
            return path;
    }
    return QString();
}

struct ModelPaths {
    QString dir;
    QString senseModel;
    QString tokens;
    QString vadModel;
    QString punctModel;
};

ModelPaths locateModels(const QString &dir)
{
    ModelPaths p;
    p.dir = dir;
    p.senseModel = siblingPath(dir, {QStringLiteral("sensevoice/model.int8.onnx"),
                                    QStringLiteral("sensevoice/model.onnx")});
    p.tokens = siblingPath(dir, {QStringLiteral("sensevoice/tokens.txt")});
    p.vadModel = siblingPath(dir, {QStringLiteral("vad/silero_vad.onnx"),
                                   QStringLiteral("silero_vad.onnx")});
    p.punctModel = siblingPath(dir, {QStringLiteral("punct/model.int8.onnx"),
                                     QStringLiteral("punct/model.onnx")});
    return p;
}

QByteArray encodePath(const QString &path)
{
    return QFile::encodeName(QDir::toNativeSeparators(path));
}

struct SherpaModels {
    const SherpaOnnxOfflineRecognizer *recognizer = nullptr;
    const SherpaOnnxVoiceActivityDetector *vad = nullptr;
    const SherpaOnnxOfflinePunctuation *punct = nullptr;
    QString dir;
    bool hasPunct = false;

    ~SherpaModels() { destroy(); }

    void destroy()
    {
        if (recognizer)
            SherpaOnnxDestroyOfflineRecognizer(recognizer);
        if (vad)
            SherpaOnnxDestroyVoiceActivityDetector(vad);
        if (punct)
            SherpaOnnxDestroyOfflinePunctuation(punct);
        recognizer = nullptr;
        vad = nullptr;
        punct = nullptr;
        dir.clear();
        hasPunct = false;
    }

    bool load(const QString &modelDir, QString *errorOut)
    {
        const ModelPaths paths = locateModels(modelDir);
        if (paths.senseModel.isEmpty() || paths.tokens.isEmpty()) {
            *errorOut = QStringLiteral("缺少 SenseVoice 模型（%1/sensevoice/model.int8.onnx）")
                            .arg(QDir::toNativeSeparators(modelDir));
            return false;
        }
        if (paths.vadModel.isEmpty()) {
            *errorOut = QStringLiteral("缺少 Silero VAD 模型（%1/vad/silero_vad.onnx）")
                            .arg(QDir::toNativeSeparators(modelDir));
            return false;
        }
        if (recognizer && dir == modelDir)
            return true;
        destroy();

        const QByteArray senseU8 = encodePath(paths.senseModel);
        const QByteArray tokensU8 = encodePath(paths.tokens);
        const QByteArray vadU8 = encodePath(paths.vadModel);
        const int threads = qBound(2, QThread::idealThreadCount() / 2, 8);

        SherpaOnnxOfflineRecognizerConfig rcfg{};
        rcfg.feat_config.sample_rate = kSampleRate;
        rcfg.feat_config.feature_dim = 80;
        rcfg.model_config.sense_voice.model = senseU8.constData();
        rcfg.model_config.sense_voice.language = "auto";
        rcfg.model_config.sense_voice.use_itn = 1;
        rcfg.model_config.tokens = tokensU8.constData();
        rcfg.model_config.num_threads = threads;
        rcfg.model_config.provider = "cpu";
        rcfg.model_config.debug = 0;
        rcfg.decoding_method = "greedy_search";
        recognizer = SherpaOnnxCreateOfflineRecognizer(&rcfg);
        if (!recognizer) {
            *errorOut = QStringLiteral("SenseVoice 模型加载失败：%1")
                            .arg(QDir::toNativeSeparators(paths.senseModel));
            return false;
        }

        SherpaOnnxVadModelConfig vcfg{};
        vcfg.silero_vad.model = vadU8.constData();
        vcfg.silero_vad.threshold = 0.25f;
        vcfg.silero_vad.min_silence_duration = 0.55f;
        vcfg.silero_vad.min_speech_duration = 0.25f;
        vcfg.silero_vad.window_size = kVadWindow;
        vcfg.silero_vad.max_speech_duration = 12.0f;
        vcfg.sample_rate = kSampleRate;
        vcfg.num_threads = 1;
        vcfg.provider = "cpu";
        vcfg.debug = 0;
        vad = SherpaOnnxCreateVoiceActivityDetector(&vcfg, 30.0f);
        if (!vad) {
            destroy();
            *errorOut = QStringLiteral("Silero VAD 模型加载失败：%1")
                            .arg(QDir::toNativeSeparators(paths.vadModel));
            return false;
        }

        if (!paths.punctModel.isEmpty()) {
            const QByteArray punctU8 = encodePath(paths.punctModel);
            SherpaOnnxOfflinePunctuationConfig pcfg{};
            pcfg.model.ct_transformer = punctU8.constData();
            pcfg.model.num_threads = 2;
            pcfg.model.provider = "cpu";
            pcfg.model.debug = 0;
            punct = SherpaOnnxCreateOfflinePunctuation(&pcfg);
            hasPunct = punct != nullptr;
        }
        dir = modelDir;
        return true;
    }

    QString recognizeRaw(const std::vector<float> &samples, QString *errorOut) const
    {
        if (!recognizer) {
            *errorOut = QStringLiteral("识别器尚未加载");
            return QString();
        }
        const SherpaOnnxOfflineStream *stream = SherpaOnnxCreateOfflineStream(recognizer);
        if (!stream) {
            *errorOut = QStringLiteral("无法创建识别流");
            return QString();
        }
        SherpaOnnxAcceptWaveformOffline(stream, kSampleRate, samples.data(),
                                        static_cast<int32_t>(samples.size()));
        SherpaOnnxDecodeOfflineStream(recognizer, stream);
        const SherpaOnnxOfflineRecognizerResult *result = SherpaOnnxGetOfflineStreamResult(stream);
        QString text;
        if (result && result->text)
            text = QString::fromUtf8(result->text);
        if (result)
            SherpaOnnxDestroyOfflineRecognizerResult(result);
        SherpaOnnxDestroyOfflineStream(stream);
        return text.trimmed();
    }

    QString punctuate(const QString &raw, bool autoPunctuation) const
    {
        if (raw.trimmed().isEmpty())
            return QString();
        QString text = raw;
        const bool needsModel = autoPunctuation && hasPunct && punct
            && VoicePunctuation::hasCjk(text)
            && !text.contains(QChar(0x3002)) && !text.contains(QChar(0xFF01))
            && !text.contains(QChar(0xFF1F)) && !text.contains(QLatin1Char('?'))
            && !text.contains(QLatin1Char('!'));
        if (needsModel) {
            const QByteArray input = text.toUtf8();
            const char *out = SherpaOfflinePunctuationAddPunct(punct, input.constData());
            if (out) {
                const QString punctuated = QString::fromUtf8(out).trimmed();
                if (!punctuated.isEmpty())
                    text = punctuated;
                SherpaOfflinePunctuationFreeText(out);
            }
        }
        return VoicePunctuation::finalize(text, autoPunctuation);
    }
};

bool readWav16k(const QString &path, std::vector<float> *out, QString *errorOut)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *errorOut = QStringLiteral("无法打开 WAV 文件：%1").arg(QDir::toNativeSeparators(path));
        return false;
    }
    const QByteArray bytes = file.readAll();
    if (bytes.size() < 44 || bytes.mid(0, 4) != "RIFF" || bytes.mid(8, 4) != "WAVE") {
        *errorOut = QStringLiteral("不是有效的 WAV 文件：%1").arg(QDir::toNativeSeparators(path));
        return false;
    }
    int offset = 12;
    AudioFormat fmt;
    bool haveFormat = false;
    const char *dataPtr = nullptr;
    int dataSize = 0;
    while (offset + 8 <= bytes.size()) {
        const QByteArray id = bytes.mid(offset, 4);
        int size = 0;
        std::memcpy(&size, bytes.constData() + offset + 4, 4);
        const int body = offset + 8;
        if (size < 0 || body + size > bytes.size())
            break;
        if (id == "fmt " && size >= 16) {
            quint16 tag = 0, channels = 0, blockAlign = 0, bits = 0;
            quint32 rate = 0;
            std::memcpy(&tag, bytes.constData() + body, 2);
            std::memcpy(&channels, bytes.constData() + body + 2, 2);
            std::memcpy(&rate, bytes.constData() + body + 4, 4);
            std::memcpy(&blockAlign, bytes.constData() + body + 12, 2);
            std::memcpy(&bits, bytes.constData() + body + 14, 2);
            fmt.rate = static_cast<int>(rate);
            fmt.channels = static_cast<int>(channels);
            fmt.bits = static_cast<int>(bits);
            fmt.blockAlign = static_cast<int>(blockAlign);
            fmt.isFloat = (tag == 3);
            if (tag == 0xFFFE && size >= 40) {
                const char *sub = bytes.constData() + body + 24;
                static const GUID floatGuid = {0x00000003, 0x0000, 0x0010,
                    {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
                fmt.isFloat = std::memcmp(sub, &floatGuid, 16) == 0;
            }
            haveFormat = true;
        } else if (id == "data") {
            dataPtr = bytes.constData() + body;
            dataSize = size;
        }
        offset = body + size + (size & 1);
    }
    if (!haveFormat || !dataPtr || dataSize <= 0 || fmt.channels <= 0 || fmt.rate <= 0) {
        *errorOut = QStringLiteral("WAV 缺少有效音频数据：%1").arg(QDir::toNativeSeparators(path));
        return false;
    }
    const int frameSize = fmt.blockAlign > 0 ? fmt.blockAlign : fmt.channels * (fmt.bits / 8);
    const UINT32 frames = frameSize > 0 ? static_cast<UINT32>(dataSize / frameSize) : 0;
    appendDownmixed16k(reinterpret_cast<const BYTE *>(dataPtr), frames, fmt, *out);
    return true;
}

void drainVadSegments(const SherpaOnnxVoiceActivityDetector *vad,
                      const std::function<void(const std::vector<float> &)> &onSegment)
{
    while (vad && !SherpaOnnxVoiceActivityDetectorEmpty(vad)) {
        const SherpaOnnxSpeechSegment *seg = SherpaOnnxVoiceActivityDetectorFront(vad);
        if (!seg)
            break;
        std::vector<float> samples;
        if (seg->samples && seg->n > 0)
            samples.assign(seg->samples, seg->samples + seg->n);
        SherpaOnnxDestroySpeechSegment(seg);
        SherpaOnnxVoiceActivityDetectorPop(vad);
        if (!samples.empty())
            onSegment(samples);
    }
}

bool processElevated(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid)
        return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return true; // protected / elevated process we cannot open
    HANDLE token = nullptr;
    bool elevated = false;
    if (OpenProcessToken(process, TOKEN_QUERY, &token)) {
        TOKEN_ELEVATION elevation{};
        DWORD returned = 0;
        if (GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &returned))
            elevated = elevation.TokenIsElevated != 0;
        CloseHandle(token);
    }
    CloseHandle(process);
    return elevated;
}

bool selfElevated()
{
    HANDLE token = nullptr;
    bool elevated = false;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        TOKEN_ELEVATION elevation{};
        DWORD returned = 0;
        if (GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &returned))
            elevated = elevation.TokenIsElevated != 0;
        CloseHandle(token);
    }
    return elevated;
}

int commonPrefixLen(const QString &a, const QString &b)
{
    const int n = qMin(a.size(), b.size());
    int i = 0;
    while (i < n && a.at(i) == b.at(i))
        ++i;
    return i;
}

QString streamPlainText(const QString &raw)
{
    static const QString punctuation = QStringLiteral("，。？！、；：,.?!;:…");
    QString out;
    out.reserve(raw.size());
    bool pendingSpace = false;
    for (const QChar c : raw) {
        if (punctuation.contains(c))
            continue;
        if (c.isSpace()) {
            pendingSpace = !out.isEmpty();
            continue;
        }
        if (pendingSpace && !out.isEmpty()) {
            out.append(QLatin1Char(' '));
            pendingSpace = false;
        }
        out.append(c);
    }
    return out.trimmed();
}

} // namespace

struct VoiceServiceImpl {
    VoiceService *q = nullptr;
    Settings *settings = nullptr;

    std::thread thread;
    std::mutex mutex;
    std::condition_variable cv;
    quint64 pendingStart = 0;
    QString pendingWav;
    bool preloadRequested = false;
    bool quit = false;
    std::atomic<quint64> stopSession{0};
    std::atomic<quint64> cancelSession{0};
    std::atomic<bool> autoPunctuation{true};

    SherpaModels models;
    AudioReader audio;
    std::atomic<bool> workerRunning{false};
    std::atomic<bool> warmed{false};

    explicit VoiceServiceImpl(VoiceService *service) : q(service) {}

    ~VoiceServiceImpl()
    {
        stop();
    }

    void ensureThread()
    {
        if (thread.joinable())
            return;
        workerRunning.store(true);
        thread = std::thread([this]() { workerLoop(); });
    }

    void stop()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            quit = true;
            workerRunning.store(false);
        }
        cv.notify_all();
        if (thread.joinable())
            thread.join();
    }

    void begin(quint64 session, const QString &wavPath = QString())
    {
        ensureThread();
        {
            std::lock_guard<std::mutex> lock(mutex);
            pendingStart = session;
            pendingWav = wavPath;
            preloadRequested = false;
        }
        cv.notify_all();
    }

    void requestPrewarm()
    {
        if (warmed.load() || !workerRunning.load() && thread.joinable())
            return;
        ensureThread();
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!pendingStart)
                preloadRequested = true;
        }
        cv.notify_all();
    }

    void postState(quint64 session, const QString &state, const QString &status)
    {
        QMetaObject::invokeMethod(
            q,
            [q = q, session, state, status]() {
                if (session != q->m_session || q->m_state == QStringLiteral("idle"))
                    return;
                q->setState(state, status);
            },
            Qt::QueuedConnection);
    }

    void postStatus(quint64 session, const QString &status)
    {
        QMetaObject::invokeMethod(
            q,
            [q = q, session, status]() {
                if (session != q->m_session)
                    return;
                q->setStatus(status);
            },
            Qt::QueuedConnection);
    }

    void postSpeaking(quint64 session, bool speaking)
    {
        QMetaObject::invokeMethod(
            q,
            [q = q, session, speaking]() {
                if (session != q->m_session)
                    return;
                q->setSpeaking(speaking);
            },
            Qt::QueuedConnection);
    }

    void postResult(quint64 session, const QString &raw, const QString &finalText,
                    int eraseBackspaces = 0)
    {
        QMetaObject::invokeMethod(
            q,
            [q = q, session, raw, finalText, eraseBackspaces]() {
                q->applyResult(session, raw, finalText, eraseBackspaces);
            },
            Qt::QueuedConnection);
    }

    void postError(quint64 session, const QString &message)
    {
        QMetaObject::invokeMethod(
            q,
            [q = q, session, message]() { q->applyError(session, message); },
            Qt::QueuedConnection);
    }

    void postFinished(quint64 session)
    {
        QMetaObject::invokeMethod(
            q,
            [q = q, session]() { q->applyFinished(session); },
            Qt::QueuedConnection);
    }

    void workerLoop()
    {
        const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        for (;;) {
            quint64 session = 0;
            QString wavPath;
            bool doPrewarm = false;
            {
                std::unique_lock<std::mutex> lock(mutex);
                cv.wait(lock, [this]() {
                    return quit || pendingStart != 0 || preloadRequested;
                });
                if (quit)
                    break;
                if (pendingStart == 0 && preloadRequested) {
                    preloadRequested = false;
                    doPrewarm = true;
                } else {
                    session = pendingStart;
                    pendingStart = 0;
                    wavPath = pendingWav;
                    pendingWav.clear();
                    preloadRequested = false;
                }
            }
            if (doPrewarm) {
                const QString modelDir = VoiceService::resolveModelDir();
                QElapsedTimer timer;
                timer.start();
                QString error;
                if (models.dir != modelDir || !models.recognizer || !models.vad) {
                    if (!models.load(modelDir, &error)) {
                        qDebug().noquote() << "[voice]" << QDateTime::currentDateTime().toString(
                            QStringLiteral("HH:mm:ss.zzz")) << "prewarm model failed:" << error;
                        continue;
                    }
                }
                const qint64 modelMs = timer.elapsed();
                timer.restart();
                const bool audioOk = audio.prepare(&error);
                if (audioOk)
                    warmed.store(true);
                qDebug().noquote() << "[voice]"
                                   << QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"))
                                   << "prewarm modelMs=" << modelMs
                                   << "audioMs=" << timer.elapsed()
                                   << "audioOk=" << audioOk
                                   << (audioOk ? QString() : error);
                continue;
            }
            if (cancelSession.load() == session)
                continue;

            const QString modelDir = VoiceService::resolveModelDir();
            if (models.dir != modelDir || !models.recognizer || !models.vad) {
                postState(session, QStringLiteral("loading"), QStringLiteral("正在准备语音…"));
                QString error;
                if (!models.load(modelDir, &error)) {
                    postError(session, error);
                    continue;
                }
            }
            if (cancelSession.load() == session)
                continue;
            runSession(session, wavPath);
            if (!workerRunning.load())
                break;
        }
        audio.close();
        models.destroy();
        if (SUCCEEDED(comHr))
            CoUninitialize();
    }

    void runSession(quint64 session, const QString &wavPath)
    {
        if (cancelSession.load() == session)
            return;
        bool hadSpeech = false;
        auto emitFinalText = [&](const QString &raw, const QString &finalText,
                                 const QString &committed) {
            if (finalText.isEmpty())
                return;
            int erase = 0;
            QString toInject = finalText;
            if (!committed.isEmpty()) {
                const int lcp = commonPrefixLen(finalText, committed);
                if (lcp < committed.size()) {
                    // Partial commits diverged from the accurate final text:
                    // erase the divergent tail, then type it again.
                    erase = committed.size() - lcp;
                }
                toInject = finalText.mid(lcp);
            }
            if (!toInject.isEmpty() || erase > 0)
                postResult(session, raw, toInject, erase);
        };
        auto handleSegment = [&](const std::vector<float> &samples, const QString &committed) {
            if (cancelSession.load() == session)
                return;
            hadSpeech = true;
            QString decodeError;
            const QString raw = models.recognizeRaw(samples, &decodeError);
            if (raw.isEmpty())
                return;
            const QString finalText = models.punctuate(raw, autoPunctuation.load());
            emitFinalText(raw, finalText, committed);
        };

        std::vector<float> pending;
        std::vector<float> preroll;
        std::vector<float> live;
        pending.reserve(4096);
        preroll.reserve(8192);
        live.reserve(static_cast<size_t>(kSampleRate * 12));
        QString liveCommitted;
        size_t lastDecodeSamples = 0;
        bool capturing = false;
        bool lastSpeaking = false;

        auto resetUtterance = [&]() {
            capturing = false;
            live.clear();
            liveCommitted.clear();
            lastDecodeSamples = 0;
            preroll.clear();
        };

        // During continuous speech, re-decode the in-progress utterance every
        // ~0.7 s and commit a growing raw prefix (withholding the last 3 chars)
        // so text appears while speaking. Punctuation is applied when the VAD
        // segment finalizes; if the final text diverges, the tail is erased
        // with Backspace and retyped with punctuation.
        auto commitStablePartial = [&]() {
            if (cancelSession.load() == session || live.size() < static_cast<size_t>(kSampleRate)
                || live.size() - lastDecodeSamples < static_cast<size_t>(kSampleRate * 7 / 10)) {
                return;
            }
            lastDecodeSamples = live.size();
            QString decodeError;
            const QString rawPartial = models.recognizeRaw(live, &decodeError);
            if (rawPartial.isEmpty())
                return;
            const QString plain = streamPlainText(rawPartial);
            if (plain.isEmpty())
                return;
            constexpr int kTailKeep = 3;
            if (!liveCommitted.isEmpty() && !plain.startsWith(liveCommitted))
                return;
            const QString stable = plain.left(qMax(0, plain.size() - kTailKeep));
            if (stable.size() > liveCommitted.size()) {
                QString delta = stable.mid(liveCommitted.size());
                while (delta.endsWith(QLatin1Char(' ')) || delta.endsWith(QLatin1Char('\n')))
                    delta.chop(1);
                if (!delta.isEmpty()) {
                    hadSpeech = true;
                    liveCommitted += delta;
                    qDebug().noquote() << "[voice]"
                                       << QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"))
                                       << "partial delta=" << delta;
                    postResult(session, QString(), delta);
                }
            }
        };

        auto feedWindow = [&](const float *window) {
            SherpaOnnxVoiceActivityDetectorAcceptWaveform(models.vad, window, kVadWindow);
            preroll.insert(preroll.end(), window, window + kVadWindow);
            if (preroll.size() > 8000)
                preroll.erase(preroll.begin(), preroll.begin() + (preroll.size() - 8000));
            const bool detected = SherpaOnnxVoiceActivityDetectorDetected(models.vad) != 0;
            if (detected) {
                if (!capturing) {
                    capturing = true;
                    live.clear();
                    liveCommitted.clear();
                    lastDecodeSamples = 0;
                    const size_t pre = qMin<size_t>(preroll.size(), 4800);
                    live.insert(live.end(), preroll.end() - pre, preroll.end());
                }
                live.insert(live.end(), window, window + kVadWindow);
                if (live.size() > static_cast<size_t>(kSampleRate * 12))
                    live.erase(live.begin(), live.begin() + (live.size() - kSampleRate * 12));
                commitStablePartial();
            }
            if (detected != lastSpeaking) {
                lastSpeaking = detected;
                postSpeaking(session, detected);
            }
            drainVadSegments(models.vad, [&](const std::vector<float> &seg) {
                handleSegment(seg, liveCommitted);
                resetUtterance();
            });
        };

        auto flushTail = [&]() {
            SherpaOnnxVoiceActivityDetectorFlush(models.vad);
            bool handled = false;
            drainVadSegments(models.vad, [&](const std::vector<float> &seg) {
                handled = true;
                handleSegment(seg, liveCommitted);
                resetUtterance();
            });
            if (!handled && !live.empty()) {
                QString decodeError;
                const QString raw = models.recognizeRaw(live, &decodeError);
                if (!raw.isEmpty()) {
                    hadSpeech = true;
                    const QString finalText = models.punctuate(raw, autoPunctuation.load());
                    emitFinalText(raw, finalText, liveCommitted);
                }
                resetUtterance();
            }
        };

        if (!wavPath.isEmpty()) {
            std::vector<float> samples;
            QString wavError;
            if (!readWav16k(wavPath, &samples, &wavError)) {
                postError(session, wavError);
                return;
            }
            SherpaOnnxVoiceActivityDetectorReset(models.vad);
            postState(session, QStringLiteral("listening"), QStringLiteral("正在识别测试音频…"));
            for (size_t offset = 0; offset + kVadWindow <= samples.size(); offset += kVadWindow) {
                if (cancelSession.load() == session)
                    return;
                feedWindow(samples.data() + offset);
            }
            if (cancelSession.load() == session)
                return;
            flushTail();
            postSpeaking(session, false);
            if (!hadSpeech)
                postStatus(session, QStringLiteral("未识别到语音"));
            postFinished(session);
            return;
        }

        QString error;
        postStatus(session, QStringLiteral("正在打开麦克风…"));
        QElapsedTimer audioTimer;
        audioTimer.start();
        if (!audio.start(&error)) {
            postError(session, error);
            return;
        }
        qDebug().noquote() << "[voice]"
                           << QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"))
                           << "audioStartMs=" << audioTimer.elapsed()
                           << "prepared=" << true;
        SherpaOnnxVoiceActivityDetectorReset(models.vad);
        postState(session, QStringLiteral("listening"),
                  QStringLiteral("正在聆听，边说边上屏"));

        bool stopped = false;
        bool cancelled = false;
        QString readError;

        while (true) {
            if (quit)
                break;
            if (cancelSession.load() == session) {
                cancelled = true;
                break;
            }

            audio.read(pending, &readError);
            if (!readError.isEmpty()) {
                break;
            }

            while (pending.size() >= static_cast<size_t>(kVadWindow)) {
                float window[kVadWindow];
                std::memcpy(window, pending.data(), sizeof(window));
                pending.erase(pending.begin(), pending.begin() + kVadWindow);
                feedWindow(window);
                if (cancelSession.load() == session) {
                    cancelled = true;
                    break;
                }
            }
            if (cancelled)
                break;

            if (stopSession.load() == session) {
                stopped = true;
                flushTail();
                break;
            }

            Sleep(5);
        }

        audio.stop();
        if (!readError.isEmpty())
            audio.close();
        postSpeaking(session, false);
        if (cancelled)
            return;
        if (!readError.isEmpty()) {
            postError(session, readError);
            return;
        }
        if (stopped) {
            if (!hadSpeech)
                postStatus(session, QStringLiteral("未识别到语音"));
            postFinished(session);
        }
    }
};

VoiceService::VoiceService(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , d(std::make_unique<VoiceServiceImpl>(this))
{
    d->settings = settings;
    if (m_settings) {
        d->autoPunctuation.store(m_settings->voiceAutoPunctuation());
        connect(m_settings, &Settings::voiceChanged, this, [this]() {
            d->autoPunctuation.store(m_settings->voiceAutoPunctuation());
            emit settingsChanged();
        });
    }
    const QString voiceEnvDir = qEnvironmentVariable("TENDER_VOICE_DIR");
    const QString voiceDownloadDir = voiceEnvDir.isEmpty()
        ? ModelCatalog::voiceDir()
        : QDir::cleanPath(voiceEnvDir);
    m_modelDownloader =
        new ModelDownloader(voiceDownloadDir, ModelCatalog::voiceItems(), this);
    connect(m_modelDownloader, &ModelDownloader::stateChanged, this, [this]() {
        if (m_modelDownloader->active() || m_modelDownloader->state() == QStringLiteral("done")
            || m_modelDownloader->state() == QStringLiteral("error")) {
            if (m_state == QStringLiteral("downloading") && m_modelDownloader->active())
                setStatus(m_modelDownloader->statusText());
            refreshModelStatus();
        }
    });
    connect(m_modelDownloader, &ModelDownloader::progressChanged, this, [this]() {
        if (m_modelDownloader->active()) {
            if (m_state == QStringLiteral("downloading"))
                setStatus(m_modelDownloader->statusText());
            emit modelStatusChanged();
        }
    });
    connect(m_modelDownloader, &ModelDownloader::finished, this, [this](bool ok) {
        const QString downloaderError = m_modelDownloader->errorText();
        refreshModelStatus();
        const bool pending = m_pendingStart;
        m_pendingStart = false;
        if (ok) {
            if (m_state == QStringLiteral("downloading"))
                setState(QStringLiteral("idle"));
            if (winHijackEnabled() && !pending)
                d->requestPrewarm();
            if (pending)
                start();
        } else if (m_state == QStringLiteral("downloading")) {
            if (m_modelDownloader->state() == QStringLiteral("error")) {
                setState(QStringLiteral("error"),
                         QStringLiteral("语音模型下载失败：%1").arg(downloaderError));
            } else {
                setState(QStringLiteral("idle"));
            }
        }
    });
    refreshModelStatus();
    // Warm the local models and the WASAPI client in the background shortly
    // after startup; the mic stream itself stays stopped until Win+H. Skip
    // automation/probe launches (--allow-multiple/--no-hook/--gallery) so
    // scratch tests do not pay for a 300 MB model load unless forced.
    const QStringList args = QCoreApplication::arguments();
    const bool probeRun = args.contains(QStringLiteral("--allow-multiple"))
        || args.contains(QStringLiteral("--no-hook")) || args.contains(QStringLiteral("--gallery"));
    const bool forceWarm = qEnvironmentVariableIsSet("TENDER_VOICE_PREWARM");
    if (!probeRun || forceWarm) {
        QTimer::singleShot(800, this, [this]() {
            if (modelReady() && winHijackEnabled())
                d->requestPrewarm();
        });
    }
}

VoiceService::~VoiceService()
{
    d->stop();
}

QString VoiceService::resolveModelDir()
{
    const QString env = qEnvironmentVariable("TENDER_VOICE_DIR");
    if (!env.isEmpty())
        return QDir::cleanPath(env);

    QStringList candidates;
    if (QCoreApplication::instance()) {
        const QString appDir = QCoreApplication::applicationDirPath();
        candidates << QDir(appDir).filePath(QStringLiteral("models/voice"));
        candidates << QDir(appDir).filePath(QStringLiteral("voice"));
    }
    candidates << QDir(Settings::configDir()).filePath(QStringLiteral("models/voice"));
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    if (!localAppData.isEmpty())
        candidates << QDir(localAppData).filePath(QStringLiteral("Tender/models/voice"));
    for (const QString &candidate : candidates) {
        const ModelPaths paths = locateModels(candidate);
        if (!paths.senseModel.isEmpty() && !paths.tokens.isEmpty() && !paths.vadModel.isEmpty())
            return QDir::cleanPath(candidate);
    }
    return QDir::cleanPath(ModelCatalog::voiceDir());
}

bool VoiceService::modelDownloading() const
{
    return m_modelDownloader && m_modelDownloader->active();
}

int VoiceService::modelProgress() const
{
    return m_modelDownloader ? m_modelDownloader->progress() : 0;
}

void VoiceService::refreshModelStatus()
{
    m_modelDir = resolveModelDir();
    QString error;
    const bool ready = modelFilesPresent(m_modelDir, &error);
    const bool changed = (ready != m_modelReady) || (m_modelStatusText.isEmpty());
    m_modelReady = ready;
    if (m_modelReady) {
        const ModelPaths paths = locateModels(m_modelDir);
        if (paths.punctModel.isEmpty())
            m_modelStatusText = QStringLiteral("本地语音模型已就绪（未配置标点模型，使用规则补标点）");
        else
            m_modelStatusText = QStringLiteral("本地语音模型已就绪（SenseVoice + 自动标点）");
    } else if (m_modelDownloader && m_modelDownloader->active()) {
        m_modelStatusText = m_modelDownloader->statusText();
    } else if (m_modelDownloader
               && m_modelDownloader->state() == QStringLiteral("error")) {
        m_modelStatusText = QStringLiteral("语音模型下载失败：%1")
                                .arg(m_modelDownloader->errorText());
    } else {
        m_modelStatusText = QStringLiteral("语音模型未下载（约 300 MB），首次使用时自动下载");
    }
    Q_UNUSED(changed);
    emit modelStatusChanged();
}

void VoiceService::downloadModels()
{
    if (m_modelReady)
        return;
    if (!m_modelDownloader)
        return;
    if (!m_modelDownloader->active())
        m_modelDownloader->start();
    refreshModelStatus();
}

void VoiceService::cancelModelDownload()
{
    m_pendingStart = false;
    if (m_modelDownloader && m_modelDownloader->active())
        m_modelDownloader->cancel();
    if (m_state == QStringLiteral("downloading"))
        setState(QStringLiteral("idle"));
    refreshModelStatus();
}

bool VoiceService::modelFilesPresent(const QString &dir, QString *errorOut)
{
    const ModelPaths paths = locateModels(dir);
    if (paths.senseModel.isEmpty() || paths.tokens.isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("缺少 SenseVoice 模型文件");
        return false;
    }
    if (paths.vadModel.isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("缺少 Silero VAD 模型文件");
        return false;
    }
    return true;
}

QVariantMap VoiceService::transcribeWavForProbe(const QString &wavPath, bool autoPunctuation,
                                                QString *errorOut)
{
    QVariantMap root;
    root.insert(QStringLiteral("wav"), wavPath);
    const QString dir = resolveModelDir();
    root.insert(QStringLiteral("modelDir"), dir);

    SherpaModels models;
    QElapsedTimer loadTimer;
    loadTimer.start();
    QString error;
    if (!models.load(dir, &error)) {
        if (errorOut)
            *errorOut = error;
        root.insert(QStringLiteral("error"), error);
        return root;
    }
    root.insert(QStringLiteral("modelLoadMs"), loadTimer.elapsed());

    std::vector<float> samples;
    if (!readWav16k(wavPath, &samples, &error)) {
        if (errorOut)
            *errorOut = error;
        root.insert(QStringLiteral("error"), error);
        return root;
    }
    root.insert(QStringLiteral("inputSamples"), static_cast<int>(samples.size()));
    root.insert(QStringLiteral("inputSeconds"), static_cast<double>(samples.size()) / kSampleRate);

    QElapsedTimer runTimer;
    runTimer.start();
    SherpaOnnxVoiceActivityDetectorReset(models.vad);
    QVariantList segments;
    QStringList allFinal;
    QStringList allRaw;
    auto processSegment = [&](const std::vector<float> &segment) {
        QString decodeError;
        const QString raw = models.recognizeRaw(segment, &decodeError);
        const QString finalText = models.punctuate(raw, autoPunctuation);
        QVariantMap seg;
        seg.insert(QStringLiteral("samples"), static_cast<int>(segment.size()));
        seg.insert(QStringLiteral("seconds"),
                   static_cast<double>(segment.size()) / kSampleRate);
        seg.insert(QStringLiteral("raw"), raw);
        seg.insert(QStringLiteral("text"), finalText);
        segments.append(seg);
        if (!raw.isEmpty())
            allRaw.append(raw);
        if (!finalText.isEmpty())
            allFinal.append(finalText);
    };

    for (size_t offset = 0; offset + kVadWindow <= samples.size(); offset += kVadWindow) {
        SherpaOnnxVoiceActivityDetectorAcceptWaveform(models.vad, samples.data() + offset,
                                                      kVadWindow);
        drainVadSegments(models.vad, processSegment);
    }
    SherpaOnnxVoiceActivityDetectorFlush(models.vad);
    drainVadSegments(models.vad, processSegment);
    if (segments.isEmpty()) {
        // No VAD segment (very short / quiet input): decode the whole WAV.
        processSegment(samples);
    }
    root.insert(QStringLiteral("segments"), segments);
    root.insert(QStringLiteral("raw"), allRaw.join(QStringLiteral("\n")));
    root.insert(QStringLiteral("text"), allFinal.join(QStringLiteral("\n")));
    root.insert(QStringLiteral("elapsedMs"), runTimer.elapsed());
    root.insert(QStringLiteral("hasPunctModel"), models.hasPunct);
    return root;
}

bool VoiceService::injectTextProbe(const QString &text, QString *errorOut)
{
    const QString error = unicodeInject(text, errorOut);
    if (errorOut && !error.isEmpty())
        *errorOut = error;
    return error.isEmpty();
}

QString VoiceService::unicodeInject(const QString &text, QString *errorOut)
{
    if (text.isEmpty())
        return QString();
    HWND foreground = GetForegroundWindow();
    if (!foreground) {
        const QString error = QStringLiteral("没有前台窗口，无法输入文字");
        if (errorOut)
            *errorOut = error;
        return error;
    }
    if (processElevated(foreground) && !selfElevated()) {
        const QString error = QStringLiteral("目标窗口以管理员身份运行，Tender 无权限向其输入文字");
        if (errorOut)
            *errorOut = error;
        return error;
    }

    constexpr int kCharsPerBatch = 16;
    int count = 0;
    for (int start = 0; start < text.size(); start += kCharsPerBatch) {
        const int end = std::min(start + kCharsPerBatch, static_cast<int>(text.size()));
        std::vector<INPUT> inputs;
        inputs.reserve(static_cast<size_t>(end - start) * 2);
        for (int i = start; i < end; ++i) {
            const QChar c = text.at(i);
            if (c == QLatin1Char('\n')) {
                INPUT down{};
                down.type = INPUT_KEYBOARD;
                down.ki.wVk = VK_RETURN;
                down.ki.dwExtraInfo = kInjectedTag;
                INPUT up = down;
                up.ki.dwFlags = KEYEVENTF_KEYUP;
                inputs.push_back(down);
                inputs.push_back(up);
                continue;
            }
            if (c == QLatin1Char('\t')) {
                INPUT down{};
                down.type = INPUT_KEYBOARD;
                down.ki.wVk = VK_TAB;
                down.ki.dwExtraInfo = kInjectedTag;
                INPUT up = down;
                up.ki.dwFlags = KEYEVENTF_KEYUP;
                inputs.push_back(down);
                inputs.push_back(up);
                continue;
            }
            INPUT down{};
            down.type = INPUT_KEYBOARD;
            down.ki.wVk = 0;
            down.ki.wScan = c.unicode();
            down.ki.dwFlags = KEYEVENTF_UNICODE;
            down.ki.dwExtraInfo = kInjectedTag;
            INPUT up = down;
            up.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
            inputs.push_back(down);
            inputs.push_back(up);
        }
        if (!inputs.empty()) {
            const UINT sent = SendInput(static_cast<UINT>(inputs.size()), inputs.data(),
                                        sizeof(INPUT));
            if (sent != inputs.size()) {
                const DWORD lastError = GetLastError();
                const QString error = QStringLiteral("SendInput 失败（%1，已发送 %2/%3）")
                    .arg(lastError)
                    .arg(sent)
                    .arg(inputs.size());
                if (errorOut)
                    *errorOut = error;
                return error;
            }
        }
        if (end < text.size())
            Sleep(3);
        count += end - start;
    }
    Q_UNUSED(count);
    return QString();
}

QString VoiceService::backspaceInject(int count, QString *errorOut)
{
    if (count <= 0)
        return QString();
    HWND foreground = GetForegroundWindow();
    if (!foreground) {
        const QString error = QStringLiteral("没有前台窗口，无法修正文字");
        if (errorOut)
            *errorOut = error;
        return error;
    }
    if (processElevated(foreground) && !selfElevated()) {
        const QString error = QStringLiteral("目标窗口以管理员身份运行，Tender 无权限修正文字");
        if (errorOut)
            *errorOut = error;
        return error;
    }
    int done = 0;
    while (done < count) {
        const int batch = qMin(16, count - done);
        std::vector<INPUT> inputs;
        inputs.reserve(static_cast<size_t>(batch) * 2);
        for (int i = 0; i < batch; ++i) {
            INPUT down{};
            down.type = INPUT_KEYBOARD;
            down.ki.wVk = VK_BACK;
            down.ki.dwExtraInfo = kInjectedTag;
            INPUT up = down;
            up.ki.dwFlags = KEYEVENTF_KEYUP;
            inputs.push_back(down);
            inputs.push_back(up);
        }
        const UINT sent = SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
        if (sent != inputs.size()) {
            const DWORD lastError = GetLastError();
            const QString error = QStringLiteral("Backspace 注入失败（%1，已发送 %2/%3）")
                .arg(lastError)
                .arg(sent)
                .arg(inputs.size());
            if (errorOut)
                *errorOut = error;
            return error;
        }
        done += batch;
        if (done < count)
            Sleep(3);
    }
    return QString();
}

bool VoiceService::winHijackEnabled() const
{
    return m_settings ? m_settings->voiceWinH() : true;
}

void VoiceService::setWinHijackEnabled(bool value)
{
    if (!m_settings || m_settings->voiceWinH() == value)
        return;
    m_settings->setVoiceWinH(value);
    emit settingsChanged();
}

bool VoiceService::autoPunctuationEnabled() const
{
    return m_settings ? m_settings->voiceAutoPunctuation() : true;
}

void VoiceService::setAutoPunctuationEnabled(bool value)
{
    if (!m_settings || m_settings->voiceAutoPunctuation() == value)
        return;
    m_settings->setVoiceAutoPunctuation(value);
    d->autoPunctuation.store(value);
    emit settingsChanged();
}

bool VoiceService::active() const
{
    return m_state != QStringLiteral("idle");
}

void VoiceService::setHudWindow(QQuickWindow *window)
{
    m_hudWindow = window;
    updateHud();
}

void VoiceService::toggle()
{
    if (m_state == QStringLiteral("listening")) {
        stop();
        return;
    }
    if (m_state == QStringLiteral("downloading")) {
        cancelModelDownload();
        return;
    }
    if (m_state == QStringLiteral("loading") || m_state == QStringLiteral("finishing")) {
        cancel();
        return;
    }
    start();
}

void VoiceService::start()
{
    if (m_state == QStringLiteral("listening") || m_state == QStringLiteral("loading")
        || m_state == QStringLiteral("finishing") || m_state == QStringLiteral("downloading")) {
        return;
    }
    m_modelDir = resolveModelDir();
    QString error;
    if (!modelFilesPresent(m_modelDir, &error)) {
        m_pendingStart = true;
        setState(QStringLiteral("downloading"), QStringLiteral("首次使用，正在下载语音模型…"));
        if (m_modelDownloader && !m_modelDownloader->active())
            m_modelDownloader->start();
        refreshModelStatus();
        return;
    }
    const quint64 session = ++m_session;
    m_sessionInjected = false;
    m_lastInjected.clear();
    m_displayText.clear();
    emit textChanged();
    setSpeaking(false);
    d->autoPunctuation.store(autoPunctuationEnabled());
    setState(QStringLiteral("loading"), QStringLiteral("正在准备语音…"));
    d->begin(session);
}

void VoiceService::startWithWavForProbe(const QString &wavPath)
{
    if (m_state == QStringLiteral("listening") || m_state == QStringLiteral("loading")
        || m_state == QStringLiteral("finishing")) {
        return;
    }
    QString error;
    if (!modelFilesPresent(m_modelDir, &error)) {
        applyError(++m_session, error);
        return;
    }
    const quint64 session = ++m_session;
    m_sessionInjected = false;
    m_lastInjected.clear();
    m_displayText.clear();
    emit textChanged();
    setSpeaking(false);
    d->autoPunctuation.store(autoPunctuationEnabled());
    setState(QStringLiteral("loading"), QStringLiteral("正在加载语音模型…"));
    d->begin(session, wavPath);
}

void VoiceService::stop()
{
    if (m_state == QStringLiteral("listening")) {
        d->stopSession.store(m_session);
        setState(QStringLiteral("finishing"), QStringLiteral("正在整理文字…"));
    } else if (m_state == QStringLiteral("loading")) {
        cancel();
    } else if (m_state == QStringLiteral("error") || m_state == QStringLiteral("done")) {
        setState(QStringLiteral("idle"));
    }
}

void VoiceService::cancel()
{
    if (m_state == QStringLiteral("idle"))
        return;
    if (m_state == QStringLiteral("downloading")) {
        cancelModelDownload();
        return;
    }
    d->cancelSession.store(m_session);
    d->stopSession.store(m_session);
    ++m_session;
    setSpeaking(false);
    setState(QStringLiteral("idle"));
}

void VoiceService::applyResult(quint64 session, const QString &rawText, const QString &finalText,
                               int eraseBackspaces)
{
    Q_UNUSED(rawText);
    if (session != m_session)
        return;
    if (m_state != QStringLiteral("listening") && m_state != QStringLiteral("finishing"))
        return;
    if (eraseBackspaces > 0) {
        QString eraseError;
        const QString failed = backspaceInject(eraseBackspaces, &eraseError);
        if (!failed.isEmpty()) {
            setStatus(QStringLiteral("修正文字失败：%1").arg(failed));
            return;
        }
        if (m_displayText.size() >= eraseBackspaces)
            m_displayText.chop(eraseBackspaces);
        m_lastInjected.clear();
    }
    if (finalText.isEmpty())
        return;

    if (!m_displayText.isEmpty())
        m_displayText.append(QLatin1Char('\n'));
    m_displayText.append(finalText);
    if (m_displayText.size() > 600)
        m_displayText = m_displayText.right(600);
    emit textChanged();

    injectCommitted(finalText);
}

void VoiceService::injectCommitted(const QString &text)
{
    if (text.isEmpty())
        return;
    QString payload = text;
    if (m_sessionInjected && !m_lastInjected.isEmpty()) {
        const QChar prev = m_lastInjected.at(m_lastInjected.size() - 1);
        const QChar next = payload.at(0);
        const bool prevAsciiSentenceEnd = prev == QLatin1Char('.') || prev == QLatin1Char('?')
            || prev == QLatin1Char('!');
        const ushort n = next.unicode();
        const bool nextAsciiWord = (n >= 'a' && n <= 'z') || (n >= 'A' && n <= 'Z')
            || (n >= '0' && n <= '9');
        if (prevAsciiSentenceEnd && nextAsciiWord)
            payload.prepend(QLatin1Char(' '));
    }
    QString error;
    const QString injectError = unicodeInject(payload, &error);
    if (!injectError.isEmpty()) {
        setStatus(QStringLiteral("识别成功，但写入失败：%1").arg(injectError));
        return;
    }
    m_sessionInjected = true;
    m_lastInjected = payload;
}

void VoiceService::applyError(quint64 session, const QString &message)
{
    if (session != m_session)
        return;
    setSpeaking(false);
    setState(QStringLiteral("error"), message);
    const quint64 current = session;
    QTimer::singleShot(5000, this, [this, current]() {
        if (current == m_session && m_state == QStringLiteral("error"))
            setState(QStringLiteral("idle"));
    });
}

void VoiceService::applyFinished(quint64 session)
{
    if (session != m_session)
        return;
    if (m_state == QStringLiteral("loading") || m_state == QStringLiteral("listening")
        || m_state == QStringLiteral("finishing")) {
        const QString finalState = m_displayText.isEmpty() ? QStringLiteral("未识别到语音")
                                                           : QStringLiteral("已完成");
        setState(QStringLiteral("done"), finalState);
        const quint64 current = session;
        QTimer::singleShot(900, this, [this, current]() {
            if (current == m_session && m_state == QStringLiteral("done"))
                setState(QStringLiteral("idle"));
        });
    }
}

void VoiceService::setState(const QString &state, const QString &status)
{
    const bool changed = m_state != state || (!status.isNull() && m_statusText != status);
    m_state = state;
    if (!status.isNull())
        m_statusText = status;
    else if (state == QStringLiteral("idle"))
        m_statusText.clear();
    if (changed || state == QStringLiteral("idle")) {
        qDebug().noquote() << "[voice]"
                           << QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"))
                           << "state=" << state << "status=" << m_statusText;
        emit stateChanged();
        emit statusChanged();
    }
    updateHud();
}

void VoiceService::setStatus(const QString &status)
{
    if (m_statusText == status)
        return;
    m_statusText = status;
    emit statusChanged();
}

void VoiceService::setSpeaking(bool speaking)
{
    if (m_speaking == speaking)
        return;
    m_speaking = speaking;
    emit speakingChanged();
}

void VoiceService::updateHud()
{
    if (!m_hudWindow)
        return;
    if (!m_hudAnim) {
        m_hudAnim = new QPropertyAnimation(m_hudWindow, "opacity", this);
        connect(m_hudAnim, &QAbstractAnimation::finished, this, [this]() {
            if (m_hudWindow && !active())
                m_hudWindow->hide();
        });
    }
    auto fadeTo = [this](double target, int durationMs) {
        if (!m_hudWindow || !m_hudAnim)
            return;
        m_hudAnim->stop();
        m_hudAnim->setDuration(durationMs);
        m_hudAnim->setStartValue(m_hudWindow->opacity());
        m_hudAnim->setEndValue(target);
        m_hudAnim->setEasingCurve(target > 0.5 ? QEasingCurve::OutCubic
                                               : QEasingCurve::InCubic);
        m_hudAnim->start();
    };
    if (!active()) {
        if (!m_hudWindow->isVisible())
            return;
        fadeTo(0.0, 150);
        return;
    }
    if (!m_hudWindow->isVisible()) {
        QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
        if (!screen)
            screen = QGuiApplication::primaryScreen();
        if (screen) {
            const QRect avail = screen->availableGeometry();
            const int w = m_hudWindow->width() > 0 ? m_hudWindow->width() : 420;
            const int h = m_hudWindow->height() > 0 ? m_hudWindow->height() : 64;
            m_hudWindow->setPosition(avail.x() + (avail.width() - w) / 2,
                                     avail.y() + avail.height() - h - 72);
        }
        m_hudAnim->stop();
        m_hudWindow->setOpacity(0.0);
        m_hudWindow->show();
        fadeTo(1.0, 160);
    } else if (m_hudWindow->opacity() < 0.999) {
        fadeTo(1.0, 120);
    }
}
