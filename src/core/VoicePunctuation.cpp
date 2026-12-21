#include "core/VoicePunctuation.h"

#include <QChar>
#include <QStringList>

namespace VoicePunctuation {

namespace {

bool isCjk(QChar c)
{
    const ushort u = c.unicode();
    return (u >= 0x4E00 && u <= 0x9FFF)
        || (u >= 0x3400 && u <= 0x4DBF)
        || (u >= 0xF900 && u <= 0xFAFF);
}

bool isLatinLetterOrDigit(QChar c)
{
    const ushort u = c.unicode();
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z')
        || (u >= '0' && u <= '9');
}

bool isAsciiPunct(QChar c)
{
    return c == ',' || c == '.' || c == '?' || c == '!' || c == ':' || c == ';';
}

bool isFullPunct(QChar c)
{
    const ushort u = c.unicode();
    return u == 0xFF0C /* ， */ || u == 0x3002 /* 。 */ || u == 0xFF1F /* ？ */
        || u == 0xFF01 /* ！ */ || u == 0xFF1A /* ： */ || u == 0xFF1B /* ； */
        || u == 0x3001 /* 、 */ || u == 0xFF0E /* ． */;
}

bool isPunctuation(QChar c)
{
    return isAsciiPunct(c) || isFullPunct(c) || c == QChar(0x2026) /* … */;
}

bool isClosingQuoteOrBracket(QChar c)
{
    const ushort u = c.unicode();
    return u == 0x201D || u == 0x2019 || u == ')' || u == ']' || u == '}'
        || u == 0xFF09 || u == 0x300B || u == 0x300D || u == 0x300F || u == 0x3011;
}

QChar normalizePunctForContext(QChar c, QChar prev, QChar next)
{
    const bool cjkContext = isCjk(prev) || isCjk(next);
    if (!cjkContext)
        return c;
    switch (c.unicode()) {
    case ',': return QChar(0xFF0C);
    case '.': return QChar(0x3002);
    case '?': return QChar(0xFF1F);
    case '!': return QChar(0xFF01);
    case ':': return QChar(0xFF1A);
    case ';': return QChar(0xFF1B);
    default: return c;
    }
}

bool isSentencePunctuation(QChar c)
{
    const ushort u = c.unicode();
    return u == 0x3002 || u == 0xFF1F || u == 0xFF01 || u == '.'
        || u == '?' || u == '!' || u == 0x2026;
}

bool isCommaLikePunctuation(QChar c)
{
    const ushort u = c.unicode();
    return u == 0xFF0C || u == ',' || u == 0x3001 || u == 0xFF1B || u == ';'
        || u == 0xFF1A || u == ':';
}

QString dedupePunctuation(const QString &text)
{
    QString out;
    out.reserve(text.size() + 2);
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (!out.isEmpty() && isPunctuation(c)) {
            const QChar prev = out.at(out.size() - 1);
            if (isPunctuation(prev)) {
                const bool same = prev == c;
                // Duplicate punctuation (，， / 。。 / ……): keep one.
                if (same && c != QChar(0x2026))
                    continue;
                // A stronger sentence mark wins over a comma/colon.
                if (isSentencePunctuation(c) && isCommaLikePunctuation(prev)) {
                    out[out.size() - 1] = c;
                    continue;
                }
                if (isCommaLikePunctuation(c) && isSentencePunctuation(prev))
                    continue;
                // Mixed comma styles: prefer the full-width form.
                if (isCommaLikePunctuation(c) && isCommaLikePunctuation(prev)) {
                    if (c.unicode() == 0xFF0C || prev.unicode() == 0xFF0C) {
                        out[out.size() - 1] = QChar(0xFF0C);
                        continue;
                    }
                }
                if ((prev == QChar(0xFF1F) && c == '?')
                    || (prev == QChar(0xFF01) && c == '!')
                    || (prev == QChar(0x3002) && c == '.')) {
                    continue;
                }
            }
        }
        out.append(c);
    }
    return out;
}

} // namespace

bool hasCjk(const QString &text)
{
    for (const QChar c : text) {
        if (isCjk(c))
            return true;
    }
    return false;
}

QString clean(const QString &raw)
{
    QString source = raw;
    source.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    source.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    // Collapse whitespace runs; newlines are kept as a single separator.
    QString collapsed;
    collapsed.reserve(source.size());
    bool inSpace = false;
    for (const QChar c : source) {
        if (c == QLatin1Char('\n')) {
            while (!collapsed.isEmpty() && collapsed.at(collapsed.size() - 1) == QLatin1Char(' '))
                collapsed.chop(1);
            if (!collapsed.isEmpty() && collapsed.at(collapsed.size() - 1) != QLatin1Char('\n'))
                collapsed.append(QLatin1Char('\n'));
            inSpace = false;
            continue;
        }
        if (c.isSpace()) {
            if (!inSpace && !collapsed.isEmpty())
                collapsed.append(QLatin1Char(' '));
            inSpace = true;
            continue;
        }
        inSpace = false;
        collapsed.append(c);
    }
    collapsed = collapsed.trimmed();
    if (collapsed.isEmpty())
        return collapsed;

    // Normalize ASCII punctuation that sits inside CJK context, then remove
    // spaces between CJK characters / around CJK punctuation.
    QString normalized;
    normalized.reserve(collapsed.size());
    for (int i = 0; i < collapsed.size(); ++i) {
        const QChar c = collapsed.at(i);
        const QChar prev = normalized.isEmpty() ? QChar() : normalized.at(normalized.size() - 1);
        const QChar next = i + 1 < collapsed.size() ? collapsed.at(i + 1) : QChar();
        normalized.append(normalizePunctForContext(c, prev, next));
    }

    QString compact;
    compact.reserve(normalized.size());
    for (int i = 0; i < normalized.size(); ++i) {
        const QChar c = normalized.at(i);
        if (c == QLatin1Char(' ')) {
            const QChar prev = compact.isEmpty() ? QChar() : compact.at(compact.size() - 1);
            QChar next;
            for (int j = i + 1; j < normalized.size(); ++j) {
                if (normalized.at(j) != QLatin1Char(' ')) {
                    next = normalized.at(j);
                    break;
                }
            }
            if (isCjk(prev) || isCjk(next) || isPunctuation(prev) || isPunctuation(next)) {
                // Keep a single space between two Latin words; drop elsewhere.
                if (isLatinLetterOrDigit(prev) && isLatinLetterOrDigit(next))
                    compact.append(QLatin1Char(' '));
                continue;
            }
            compact.append(QLatin1Char(' '));
            continue;
        }
        compact.append(c);
    }

    // Second pass after spaces were dropped: "你好 , 世界" -> "你好，世界".
    QString renormalized;
    renormalized.reserve(compact.size());
    for (int i = 0; i < compact.size(); ++i) {
        const QChar c = compact.at(i);
        const QChar prev = renormalized.isEmpty() ? QChar() : renormalized.at(renormalized.size() - 1);
        const QChar next = i + 1 < compact.size() ? compact.at(i + 1) : QChar();
        renormalized.append(normalizePunctForContext(c, prev, next));
    }
    compact = dedupePunctuation(renormalized);

    // Strip leading punctuation that carries no meaning (", ， 。").
    while (!compact.isEmpty() && !compact.at(0).isSpace() && isPunctuation(compact.at(0)))
        compact.remove(0, 1);
    compact = compact.trimmed();
    return compact;
}

QString finalize(const QString &raw, bool autoPunctuation)
{
    QString text = clean(raw);
    if (text.isEmpty())
        return text;
    if (!autoPunctuation)
        return text;

    if (text.endsWith(QLatin1Char('\n')))
        text.chop(1);
    if (text.isEmpty())
        return text;

    const bool cjk = hasCjk(text);
    if (!cjk) {
        text.replace(QChar(0xFF0C), QLatin1Char(','));
        text.replace(QChar(0x3002), QLatin1Char('.'));
        text.replace(QChar(0xFF1F), QLatin1Char('?'));
        text.replace(QChar(0xFF01), QLatin1Char('!'));
        text.replace(QChar(0xFF1A), QLatin1Char(':'));
        text.replace(QChar(0xFF1B), QLatin1Char(';'));
        text.replace(QChar(0x3001), QLatin1Char(','));
    }
    QChar last = text.at(text.size() - 1);

    if (isCommaLikePunctuation(last)) {
        text.chop(1);
        last = text.isEmpty() ? QChar() : text.at(text.size() - 1);
        if (text.isEmpty())
            return QString();
    }

    // Strip trailing closing quote/bracket before deciding final punctuation.
    QString suffix;
    while (!text.isEmpty() && isClosingQuoteOrBracket(text.at(text.size() - 1))) {
        suffix.prepend(text.at(text.size() - 1));
        text.chop(1);
    }
    if (!text.isEmpty())
        last = text.at(text.size() - 1);
    else
        last = QChar();

    if (!isSentencePunctuation(last)) {
        const bool question = cjk && !text.isEmpty()
            && (text.endsWith(QStringLiteral("吗")) || text.endsWith(QStringLiteral("呢"))
                || text.endsWith(QStringLiteral("么")));
        if (question) {
            text.append(QChar(0xFF1F));
        } else if (cjk) {
            text.append(QChar(0x3002));
        } else {
            text.append(QLatin1Char('.'));
        }
    } else if (cjk && last == QChar(0x3002) && text.size() >= 2) {
        const QChar before = text.at(text.size() - 2);
        if (before == QChar(0x5417) /* 吗 */ || before == QChar(0x5462) /* 呢 */
            || before == QChar(0x4E48) /* 么 */) {
            text[text.size() - 1] = QChar(0xFF1F);
        }
    }
    text.append(suffix);
    return text;
}

} // namespace VoicePunctuation
