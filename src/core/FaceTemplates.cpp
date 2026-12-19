#include "core/FaceTemplates.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dpapi.h>

#include <QDataStream>
#include <QIODevice>

#include <cmath>
#include <cstring>

namespace {

const char kMagic[4] = {'T', 'E', 'N', 'F'};
const quint32 kVersion = 1;
const char kEntropy[] = "Tender.FaceTemplate.v1";

} // namespace

namespace FaceTemplates {

QVector<float> normalize(const QVector<float> &input)
{
    if (input.size() != kDimension)
        return {};
    double sum = 0.0;
    for (float v : input) {
        if (!std::isfinite(v))
            return {};
        sum += static_cast<double>(v) * static_cast<double>(v);
    }
    if (sum < 1e-12)
        return {};
    const float inv = static_cast<float>(1.0 / std::sqrt(sum));
    QVector<float> out;
    out.resize(kDimension);
    for (int i = 0; i < kDimension; ++i)
        out[i] = input[i] * inv;
    return out;
}

float cosine(const QVector<float> &a, const QVector<float> &b)
{
    if (a.size() != kDimension || b.size() != kDimension)
        return -1.0f;
    double dot = 0.0;
    double na = 0.0;
    double nb = 0.0;
    for (int i = 0; i < kDimension; ++i) {
        if (!std::isfinite(a[i]) || !std::isfinite(b[i]))
            return -1.0f;
        dot += static_cast<double>(a[i]) * static_cast<double>(b[i]);
        na += static_cast<double>(a[i]) * static_cast<double>(a[i]);
        nb += static_cast<double>(b[i]) * static_cast<double>(b[i]);
    }
    if (na < 1e-12 || nb < 1e-12)
        return -1.0f;
    return static_cast<float>(dot / std::sqrt(na * nb));
}

float bestSimilarity(const FaceTemplateSet &set, const QVector<float> &embedding)
{
    float best = -1.0f;
    for (const QVector<float> &t : set.templates) {
        const float s = cosine(t, embedding);
        if (s > best)
            best = s;
    }
    return best;
}

bool isMatch(const FaceTemplateSet &set, const QVector<float> &embedding, float *similarity)
{
    const float best = bestSimilarity(set, embedding);
    if (similarity)
        *similarity = best;
    return best >= kMatchThreshold;
}

QVector<QVector<float>> normalizeTemplates(const QVector<QVector<float>> &raw)
{
    QVector<QVector<float>> out;
    for (const QVector<float> &v : raw) {
        const QVector<float> n = normalize(v);
        if (n.size() == kDimension && out.size() < kMaxTemplates)
            out.append(n);
    }
    return out;
}

QByteArray serialize(const FaceTemplateSet &set)
{
    QByteArray out;
    QDataStream stream(&out, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
    stream.writeRawData(kMagic, 4);
    stream << kVersion;
    stream << static_cast<quint32>(set.templates.size());
    for (const QVector<float> &t : set.templates) {
        if (t.size() != kDimension)
            continue;
        stream << static_cast<quint32>(kDimension);
        for (float v : t)
            stream << v;
    }
    return stream.status() == QDataStream::Ok ? out : QByteArray();
}

FaceTemplateSet deserialize(const QByteArray &bytes)
{
    FaceTemplateSet set;
    if (bytes.size() < 12 || std::memcmp(bytes.constData(), kMagic, 4) != 0)
        return set;
    QDataStream stream(bytes);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
    char magic[4];
    if (stream.readRawData(magic, 4) != 4)
        return {};
    quint32 version = 0;
    quint32 count = 0;
    stream >> version >> count;
    if (version != kVersion || count == 0 || count > static_cast<quint32>(kMaxTemplates))
        return {};
    for (quint32 t = 0; t < count; ++t) {
        quint32 dim = 0;
        stream >> dim;
        if (dim != static_cast<quint32>(kDimension))
            return {};
        QVector<float> vec(kDimension);
        for (int i = 0; i < kDimension; ++i) {
            stream >> vec[i];
        }
        if (stream.status() != QDataStream::Ok)
            return {};
        const QVector<float> n = normalize(vec);
        if (n.size() != kDimension)
            return {};
        set.templates.append(n);
    }
    if (!stream.atEnd())
        return {};
    return set;
}

QByteArray protect(const QByteArray &plain)
{
    if (plain.isEmpty())
        return {};
    DATA_BLOB in{};
    in.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(plain.constData()));
    in.cbData = static_cast<DWORD>(plain.size());
    DATA_BLOB entropy{};
    entropy.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(kEntropy));
    entropy.cbData = static_cast<DWORD>(sizeof(kEntropy) - 1);
    DATA_BLOB encrypted{};
    const BOOL ok = CryptProtectData(&in, L"Tender face template", &entropy, nullptr, nullptr,
                                     CRYPTPROTECT_UI_FORBIDDEN, &encrypted);
    if (!ok)
        return {};
    QByteArray out(reinterpret_cast<const char *>(encrypted.pbData),
                   static_cast<qsizetype>(encrypted.cbData));
    LocalFree(encrypted.pbData);
    return out;
}

QByteArray unprotect(const QByteArray &cipher)
{
    if (cipher.isEmpty())
        return {};
    DATA_BLOB in{};
    in.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(cipher.constData()));
    in.cbData = static_cast<DWORD>(cipher.size());
    DATA_BLOB entropy{};
    entropy.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(kEntropy));
    entropy.cbData = static_cast<DWORD>(sizeof(kEntropy) - 1);
    DATA_BLOB decrypted{};
    const BOOL ok = CryptUnprotectData(&in, nullptr, &entropy, nullptr, nullptr,
                                       CRYPTPROTECT_UI_FORBIDDEN, &decrypted);
    if (!ok)
        return {};
    QByteArray out(reinterpret_cast<const char *>(decrypted.pbData),
                   static_cast<qsizetype>(decrypted.cbData));
    LocalFree(decrypted.pbData);
    return out;
}

QString toBase64(const QByteArray &bytes)
{
    return QString::fromLatin1(bytes.toBase64());
}

QByteArray fromBase64(const QString &text)
{
    return QByteArray::fromBase64(text.toLatin1());
}

QString encryptToBase64(const FaceTemplateSet &set)
{
    if (!set.isValid())
        return {};
    const QByteArray plain = serialize(set);
    if (plain.isEmpty())
        return {};
    const QByteArray cipher = protect(plain);
    if (cipher.isEmpty())
        return {};
    return toBase64(cipher);
}

FaceTemplateSet decryptFromBase64(const QString &text)
{
    if (text.isEmpty())
        return {};
    const QByteArray cipher = fromBase64(text);
    if (cipher.isEmpty())
        return {};
    const QByteArray plain = unprotect(cipher);
    if (plain.isEmpty())
        return {};
    return deserialize(plain);
}

} // namespace FaceTemplates
