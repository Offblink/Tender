#include "core/Pinyin.h"

#include "core/PinyinData.inc"

namespace {
constexpr int kMaxVariants = 32;

bool isHanCode(quint32 code)
{
    return (code >= 0x3400u && code <= 0x9FFFu) || code == 0x3007u;
}

QStringList expand(const QString &text, bool initials)
{
    if (!Pinyin::hasHan(text))
        return {};
    QStringList combos{QString()};
    for (const QChar ch : text) {
        const quint32 code = ch.unicode();
        if (isHanCode(code)) {
            const QStringList readings = Pinyin::readings(ch);
            if (readings.isEmpty())
                return {};
            QStringList next;
            next.reserve(combos.size() * readings.size());
            for (const QString &base : combos) {
                for (const QString &reading : readings) {
                    const QString value = base + (initials ? reading.left(1) : reading);
                    if (!next.contains(value))
                        next.append(value);
                    if (next.size() >= kMaxVariants)
                        break;
                }
                if (next.size() >= kMaxVariants)
                    break;
            }
            combos = next;
        } else if (code < 128u) {
            if (ch.isLetterOrNumber()) {
                const QChar lower = ch.toLower();
                for (QString &base : combos)
                    base.append(lower);
            }
        } else {
            // Unknown non-ASCII character: refuse to build misleading variants.
            return {};
        }
    }
    return combos;
}
} // namespace

bool Pinyin::hasHan(const QString &text)
{
    for (const QChar ch : text) {
        if (isHanCode(ch.unicode()))
            return true;
    }
    return false;
}

QStringList Pinyin::readings(QChar ch)
{
    const quint32 code = ch.unicode();
    quint32 lo = 0;
    quint32 hi = kPinyinIndexCount;
    while (lo < hi) {
        const quint32 mid = lo + (hi - lo) / 2;
        if (kPinyinIndex[mid].code < code)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo >= kPinyinIndexCount || kPinyinIndex[lo].code != code)
        return {};
    const quint32 packed = kPinyinIndex[lo].offsetLength;
    const quint32 offset = packed >> 6;
    const quint32 length = packed & 0x3Fu;
    return QString::fromLatin1(kPinyinBlob + offset, int(length)).split(QLatin1Char(','));
}

QStringList Pinyin::fullVariants(const QString &text)
{
    return expand(text, false);
}

QStringList Pinyin::initialVariants(const QString &text)
{
    return expand(text, true);
}

QString Pinyin::normalizeQuery(const QString &query)
{
    QString out;
    for (const QChar ch : query) {
        if (ch.unicode() >= 128u)
            return {};
        if (ch.isLetterOrNumber())
            out.append(ch.toLower());
    }
    return out;
}
