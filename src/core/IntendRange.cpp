#include "core/IntendRange.h"

#include <QByteArray>
#include <QString>

#include <limits>

namespace IntendRange {

namespace {

bool parseDecimal(const QByteArray &text, quint64 *out)
{
    if (text.isEmpty() || text.size() > 20)
        return false;
    quint64 value = 0;
    for (char c : text) {
        if (c < '0' || c > '9')
            return false;
        const quint64 digit = quint64(c - '0');
        if (value > (std::numeric_limits<quint64>::max() - digit) / 10)
            return false;
        value = value * 10 + digit;
    }
    *out = value;
    return true;
}

} // namespace

Result parseRange(const QByteArray &headerValue, quint64 size)
{
    Result result;
    const QByteArray trimmed = headerValue.trimmed();
    if (trimmed.isEmpty())
        return result;
    // Unit is case-insensitive per RFC 9110, but must be exactly "bytes".
    if (trimmed.size() < 6 || trimmed.left(5).toLower() != "bytes" || trimmed.at(5) != '=')
        return result;
    const QByteArray spec = trimmed.mid(6).trimmed();
    if (spec.isEmpty() || spec.contains(','))
        return result; // multipart ranges are ignored -> full body
    if (spec.startsWith('-'))
        return result; // suffix range bytes=-N is ignored -> full body
    const int dash = spec.indexOf('-');
    if (dash <= 0 || spec.indexOf('-', dash + 1) >= 0)
        return result;
    const QByteArray aText = spec.left(dash).trimmed();
    const QByteArray bText = spec.mid(dash + 1).trimmed();
    quint64 a = 0;
    if (!parseDecimal(aText, &a))
        return result;
    quint64 b = 0;
    if (!bText.isEmpty()) {
        if (!parseDecimal(bText, &b))
            return result;
        if (b < a)
            return result; // a > b is ignored -> full body
    }
    if (a >= size) {
        result.kind = Result::Kind::Unsatisfiable;
        return result;
    }
    // size > 0 here (a < size and a >= 0); clamp inclusive end.
    const quint64 last = size - 1;
    result.kind = Result::Kind::Partial;
    result.start = a;
    result.end = bText.isEmpty() ? last : qMin(b, last);
    return result;
}

} // namespace IntendRange
