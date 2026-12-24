#include "core/OcrService.h"

#include "core/FileManagerService.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <winrt/base.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Security.Cryptography.h>
#include <winrt/Windows.Storage.Streams.h>

#include <QElapsedTimer>
#include <QFileInfo>
#include <QMetaObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtMath>

#include <algorithm>
#include <cstring>
#include <exception>
#include <vector>

namespace {

using winrt::Windows::Globalization::Language;
using winrt::Windows::Graphics::Imaging::BitmapAlphaMode;
using winrt::Windows::Graphics::Imaging::BitmapPixelFormat;
using winrt::Windows::Graphics::Imaging::SoftwareBitmap;
using winrt::Windows::Media::Ocr::OcrEngine;
using winrt::Windows::Media::Ocr::OcrResult;
using winrt::Windows::Security::Cryptography::CryptographicBuffer;

thread_local bool t_apartmentReady = false;

void ensureApartment()
{
    if (t_apartmentReady)
        return;
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } catch (const winrt::hresult_error &) {
        // 线程上已有公寓（同线程重入 / 其他模式），继续使用 WinRT。
    }
    t_apartmentReady = true;
}

QString fromHString(const winrt::hstring &value)
{
    return QString::fromUtf8(winrt::to_string(value).c_str());
}

winrt::hstring toHString(const QString &value)
{
    const QString text = value;
    return winrt::hstring(reinterpret_cast<const wchar_t *>(text.utf16()),
                          static_cast<winrt::hstring::size_type>(text.size()));
}

QString hresultMessage(const winrt::hresult_error &error)
{
    const QString message = fromHString(error.message());
    if (!message.isEmpty())
        return message;
    return QStringLiteral("HRESULT 0x%1").arg(static_cast<quint32>(error.code()), 8, 16, QLatin1Char('0'));
}

bool languageSupported(const QString &tag, Language *out)
{
    try {
        Language language(toHString(tag));
        if (!OcrEngine::IsLanguageSupported(language))
            return false;
        if (out)
            *out = language;
        return true;
    } catch (const winrt::hresult_error &) {
        return false;
    }
}

OcrEngine createEngine(const QString &preference)
{
    const QString pref = preference.trimmed();
    const bool autoMode = pref.isEmpty() || pref.compare(QStringLiteral("auto"), Qt::CaseInsensitive) == 0;

    if (autoMode) {
        if (languageSupported(QStringLiteral("zh-Hans-CN"), nullptr)) {
            try {
                if (auto engine = OcrEngine::TryCreateFromLanguage(
                        Language(toHString(QStringLiteral("zh-Hans-CN"))))) {
                    return engine;
                }
            } catch (const winrt::hresult_error &) {
            }
        }
        if (auto engine = OcrEngine::TryCreateFromUserProfileLanguages())
            return engine;
        if (languageSupported(QStringLiteral("en-US"), nullptr)) {
            try {
                if (auto engine = OcrEngine::TryCreateFromLanguage(
                        Language(toHString(QStringLiteral("en-US"))))) {
                    return engine;
                }
            } catch (const winrt::hresult_error &) {
            }
        }
        return nullptr;
    }

    if (languageSupported(pref, nullptr)) {
        try {
            if (auto engine = OcrEngine::TryCreateFromLanguage(
                    Language(toHString(pref)))) {
                return engine;
            }
        } catch (const winrt::hresult_error &) {
        }
    }
    if (auto engine = OcrEngine::TryCreateFromUserProfileLanguages())
        return engine;
    if (pref.compare(QStringLiteral("en-US"), Qt::CaseInsensitive) != 0
        && languageSupported(QStringLiteral("en-US"), nullptr)) {
        try {
            if (auto engine = OcrEngine::TryCreateFromLanguage(
                    Language(toHString(QStringLiteral("en-US"))))) {
                return engine;
            }
        } catch (const winrt::hresult_error &) {
        }
    }
    return nullptr;
}

QString languageTagOf(const OcrEngine &engine)
{
    try {
        const Language language = engine.RecognizerLanguage();
        if (language)
            return fromHString(language.LanguageTag());
    } catch (const winrt::hresult_error &) {
    }
    return {};
}

QImage prepareImage(const QImage &source, double *scaleOut)
{
    double scale = 1.0;
    const int maxDim = OcrService::maxImageDimension();
    const int w = source.width();
    const int h = source.height();
    const int longSide = std::max(w, h);

    if (longSide > maxDim && maxDim > 0) {
        scale = static_cast<double>(maxDim) / static_cast<double>(longSide);
    } else if (longSide <= 1200) {
        scale = 2.0;
        if (maxDim > 0 && static_cast<double>(longSide) * scale > maxDim)
            scale = static_cast<double>(maxDim) / static_cast<double>(longSide);
    }

    QImage img = source.convertToFormat(QImage::Format_ARGB32);
    if (!qFuzzyCompare(scale, 1.0)) {
        const int targetW = std::max(1, qRound(w * scale));
        const int targetH = std::max(1, qRound(h * scale));
        QImage scaled = img.scaled(targetW, targetH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        if (!scaled.isNull()) {
            img = scaled.convertToFormat(QImage::Format_ARGB32);
            scale = static_cast<double>(targetW) / static_cast<double>(std::max(1, w));
        }
    }
    if (scaleOut)
        *scaleOut = scale;
    return img;
}

QVariantMap errorResult(const QString &error, qint64 ms = 0, const QString &language = QString())
{
    QVariantMap map;
    map.insert(QStringLiteral("ok"), false);
    map.insert(QStringLiteral("error"), error);
    map.insert(QStringLiteral("language"), language);
    map.insert(QStringLiteral("text"), QString());
    map.insert(QStringLiteral("ms"), ms);
    map.insert(QStringLiteral("lines"), QVariantList());
    return map;
}

} // namespace

OcrService::OcrService(QObject *parent)
    : QObject(parent)
{
}

OcrService::~OcrService()
{
    cancel();
    std::thread old;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        old = std::move(m_thread);
    }
    if (old.joinable())
        old.join();
}

void OcrService::recognize(const QImage &image, const QString &languagePreference)
{
    const quint64 gen = m_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
    m_busy.store(true, std::memory_order_release);

    if (image.isNull()) {
        QMetaObject::invokeMethod(
            this,
            [this, gen]() {
                if (gen != m_generation.load(std::memory_order_acquire))
                    return;
                m_busy.store(false, std::memory_order_release);
                emit finished(errorResult(QStringLiteral("图像为空")));
            },
            Qt::QueuedConnection);
        return;
    }

    std::thread old;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_pendingImage = image;
        m_pendingLanguage = languagePreference;
        old = std::move(m_thread);
    }
    if (old.joinable())
        old.join();

    std::thread worker;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_thread = std::thread([this, gen]() {
            QImage img;
            QString lang;
            {
                std::lock_guard<std::mutex> inner(m_mutex);
                img = m_pendingImage;
                lang = m_pendingLanguage;
            }
            QVariantMap result;
            if (gen == m_generation.load(std::memory_order_acquire)) {
                result = recognizeSync(img, lang);
            } else {
                result = errorResult(QStringLiteral("已取消"));
            }
            m_busy.store(false, std::memory_order_release);
            QMetaObject::invokeMethod(
                this,
                [this, gen, result]() {
                    if (gen != m_generation.load(std::memory_order_acquire))
                        return;
                    emit finished(result);
                },
                Qt::QueuedConnection);
        });
    }
}

void OcrService::cancel()
{
    m_generation.fetch_add(1, std::memory_order_acq_rel);
    m_busy.store(false, std::memory_order_release);
}

bool OcrService::busy() const
{
    return m_busy.load(std::memory_order_acquire);
}

QVariantMap OcrService::recognizeSync(const QImage &image, const QString &languagePreference)
{
    QElapsedTimer timer;
    timer.start();

    if (image.isNull())
        return errorResult(QStringLiteral("图像为空"), timer.elapsed());

    try {
        ensureApartment();

        OcrEngine engine = createEngine(languagePreference);
        if (!engine) {
            return errorResult(QStringLiteral("未安装可用的 OCR 语言包"), timer.elapsed());
        }
        const QString languageTag = languageTagOf(engine);

        double scale = 1.0;
        const QImage prepared = prepareImage(image, &scale);
        if (prepared.isNull())
            return errorResult(QStringLiteral("图像预处理失败"), timer.elapsed(), languageTag);

        const int w = prepared.width();
        const int h = prepared.height();
        const int rowBytes = w * 4;
        std::vector<uint8_t> buffer(static_cast<size_t>(rowBytes) * static_cast<size_t>(h));
        if (prepared.bytesPerLine() == rowBytes) {
            std::memcpy(buffer.data(), prepared.constBits(), buffer.size());
        } else {
            for (int y = 0; y < h; ++y) {
                std::memcpy(buffer.data() + static_cast<size_t>(y) * rowBytes,
                            prepared.constScanLine(y), static_cast<size_t>(rowBytes));
            }
        }

        SoftwareBitmap bitmap(BitmapPixelFormat::Bgra8, w, h, BitmapAlphaMode::Premultiplied);
        bitmap.CopyFromBuffer(CryptographicBuffer::CreateFromByteArray(
            winrt::array_view<uint8_t>(buffer.data(), buffer.data() + buffer.size())));

        const OcrResult ocrResult = engine.RecognizeAsync(bitmap).get();

        QVariantList linesList;
        QVector<QString> lineTexts;
        QStringList textParts;

        const auto lines = ocrResult.Lines();
        for (const auto &line : lines) {
            const QString text = fromHString(line.Text());
            lineTexts.append(text);
            if (!text.trimmed().isEmpty())
                textParts.append(text);

            double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
            bool hasWords = false;
            const auto words = line.Words();
            for (const auto &word : words) {
                const auto rect = word.BoundingRect();
                const double left = rect.X;
                const double top = rect.Y;
                const double right = left + rect.Width;
                const double bottom = top + rect.Height;
                if (!hasWords) {
                    minX = left;
                    minY = top;
                    maxX = right;
                    maxY = bottom;
                    hasWords = true;
                } else {
                    minX = std::min(minX, left);
                    minY = std::min(minY, top);
                    maxX = std::max(maxX, right);
                    maxY = std::max(maxY, bottom);
                }
            }
            if (!hasWords)
                continue;

            const double inv = scale > 0.0 ? 1.0 / scale : 1.0;
            const int x = qRound(minX * inv);
            const int y = qRound(minY * inv);
            const int rw = qRound((maxX - minX) * inv);
            const int rh = qRound((maxY - minY) * inv);

            QVariantMap lineMap;
            lineMap.insert(QStringLiteral("text"), text);
            lineMap.insert(QStringLiteral("x"), x);
            lineMap.insert(QStringLiteral("y"), y);
            lineMap.insert(QStringLiteral("w"), rw);
            lineMap.insert(QStringLiteral("h"), rh);
            linesList.append(lineMap);
        }

        QVariantMap map;
        map.insert(QStringLiteral("ok"), true);
        map.insert(QStringLiteral("error"), QString());
        map.insert(QStringLiteral("language"), languageTag);
        map.insert(QStringLiteral("text"), joinLines(lineTexts));
        map.insert(QStringLiteral("ms"), timer.elapsed());
        map.insert(QStringLiteral("lines"), linesList);
        return map;
    } catch (const winrt::hresult_error &error) {
        return errorResult(hresultMessage(error), timer.elapsed());
    } catch (const std::exception &error) {
        return errorResult(QString::fromUtf8(error.what()), timer.elapsed());
    } catch (...) {
        return errorResult(QStringLiteral("OCR 识别失败"), timer.elapsed());
    }
}

QVariantMap OcrService::recognizeFile(const QString &imagePath, const QString &languagePreference)
{
    if (!QFileInfo::exists(imagePath))
        return errorResult(QStringLiteral("图片文件不存在：%1").arg(imagePath));

    QImage image;
    if (!image.load(imagePath)) {
        // Qt's imageformats plugin set has no WebP/HEIC/TIFF decoders on this
        // box; WIC (via the shell thumbnail factory) can decode them.
        image = FileManagerService::shellThumbnail(imagePath, 1920);
    }
    if (image.isNull())
        return errorResult(QStringLiteral("无法读取图片文件"), 0);

    return recognizeSync(image, languagePreference);
}

QStringList OcrService::availableLanguages()
{
    QStringList result;
    try {
        ensureApartment();
        const auto languages = OcrEngine::AvailableRecognizerLanguages();
        for (const auto &language : languages) {
            const QString tag = fromHString(language.LanguageTag());
            if (!tag.isEmpty() && !result.contains(tag))
                result.append(tag);
        }
    } catch (const winrt::hresult_error &) {
    } catch (...) {
    }
    return result;
}

int OcrService::maxImageDimension()
{
    try {
        ensureApartment();
        const int value = static_cast<int>(OcrEngine::MaxImageDimension());
        if (value > 0)
            return value;
    } catch (...) {
    }
    return 2600;
}

QString OcrService::joinLines(const QVector<QString> &lines)
{
    QStringList parts;
    parts.reserve(lines.size());
    for (const QString &line : lines) {
        if (line.trimmed().isEmpty())
            continue;
        parts.append(line);
    }
    return parts.join(QLatin1Char('\n'));
}
