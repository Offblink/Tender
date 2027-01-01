#include "core/MarkdownRenderer.h"

#include <QStringList>

namespace MarkdownRenderer {
namespace {

QString escapeHtml(const QString &text)
{
    QString out;
    out.reserve(text.size() + text.size() / 8);
    for (const QChar c : text) {
        if (c == QLatin1Char('&'))
            out += QStringLiteral("&amp;");
        else if (c == QLatin1Char('<'))
            out += QStringLiteral("&lt;");
        else if (c == QLatin1Char('>'))
            out += QStringLiteral("&gt;");
        else if (c == QLatin1Char('"'))
            out += QStringLiteral("&quot;");
        else
            out += c;
    }
    return out;
}

bool isSafeUrl(const QString &raw)
{
    const QString url = raw.trimmed();
    if (url.isEmpty())
        return false;
    const QString lower = url.toLower();
    if (lower.startsWith(QStringLiteral("http://")) || lower.startsWith(QStringLiteral("https://"))
        || lower.startsWith(QStringLiteral("mailto:")))
        return true;
    return false;
}

QString linkStyleAttr(const Style &style)
{
    if (style.linkColor.isEmpty())
        return QString();
    return QStringLiteral(" style=\"color:") + escapeHtml(style.linkColor) + QStringLiteral("\"");
}

QString inlineCodeHtml(const QString &content, const Style &style)
{
    QString html = QStringLiteral("<span style=\"font-family:'Cascadia Mono';font-size:");
    html += QString::number(qMax(11, style.baseFontSize - 2));
    html += QStringLiteral("px");
    if (!style.codeColor.isEmpty())
        html += QStringLiteral(";color:") + escapeHtml(style.codeColor);
    html += QStringLiteral("\">") + escapeHtml(content) + QStringLiteral("</span>");
    return html;
}

QString renderInline(const QString &text, const Style &style, int depth);

/// Finds the closing run of backticks with the same length starting at `from`;
/// returns the index of the first backtick or -1.
int findBacktickClose(const QString &text, int from, int run)
{
    const int n = text.size();
    int j = from;
    while (j < n) {
        if (text.at(j) == QLatin1Char('`')) {
            int r = 1;
            while (j + r < n && text.at(j + r) == QLatin1Char('`'))
                ++r;
            if (r == run)
                return j;
            j += r;
        } else {
            ++j;
        }
    }
    return -1;
}

/// Parses `[label](dest)` starting at the '['. On success fills label/dest and
/// returns the index just past the closing ')'; otherwise returns -1.
int parseLinkAt(const QString &text, int openBracket, QString *label, QString *dest)
{
    const int n = text.size();
    int j = openBracket + 1;
    int bracketDepth = 1;
    while (j < n && bracketDepth > 0) {
        if (text.at(j) == QLatin1Char('\\') && j + 1 < n) {
            j += 2;
            continue;
        }
        if (text.at(j) == QLatin1Char('['))
            ++bracketDepth;
        else if (text.at(j) == QLatin1Char(']'))
            --bracketDepth;
        ++j;
    }
    if (bracketDepth != 0 || j >= n || text.at(j) != QLatin1Char('('))
        return -1;
    const QString labelText = text.mid(openBracket + 1, j - 1 - (openBracket + 1));
    int k = j + 1;
    int parenDepth = 1;
    while (k < n && parenDepth > 0) {
        if (text.at(k) == QLatin1Char('\\') && k + 1 < n) {
            k += 2;
            continue;
        }
        if (text.at(k) == QLatin1Char('('))
            ++parenDepth;
        else if (text.at(k) == QLatin1Char(')'))
            --parenDepth;
        ++k;
    }
    if (parenDepth != 0)
        return -1;
    QString destText = text.mid(j + 1, k - 1 - (j + 1)).trimmed();
    QString url;
    if (destText.startsWith(QLatin1Char('<'))) {
        const int gt = destText.indexOf(QLatin1Char('>'));
        url = gt > 1 ? destText.mid(1, gt - 1) : destText;
    } else {
        int spaceAt = -1;
        for (int q = 0; q < destText.size(); ++q) {
            if (destText.at(q).isSpace()) {
                spaceAt = q;
                break;
            }
        }
        url = spaceAt >= 0 ? destText.left(spaceAt) : destText;
    }
    if (label)
        *label = labelText;
    if (dest)
        *dest = url;
    return k;
}

QString renderInline(const QString &text, const Style &style, int depth)
{
    if (depth > 6)
        return escapeHtml(text);
    QString out;
    const int n = text.size();
    int i = 0;
    const QString escapable = QStringLiteral("\\`*_{}[]()#+-.!|>~<");

    auto isWordChar = [](QChar c) { return c.isLetterOrNumber(); };

    auto tryEmphasis = [&](const QString &marker, const QString &openTag,
                           const QString &closeTag) -> bool {
        const int mlen = marker.size();
        if (!text.mid(i, mlen).startsWith(marker))
            return false;
        if (marker.startsWith(QLatin1Char('_')) && i > 0 && isWordChar(text.at(i - 1)))
            return false;
        int close = text.indexOf(marker, i + mlen);
        while (close >= 0) {
            if (marker.endsWith(QLatin1Char('_')) && close + mlen < n
                && isWordChar(text.at(close + mlen))) {
                close = text.indexOf(marker, close + 1);
                continue;
            }
            break;
        }
        if (close <= i + mlen)
            return false;
        const QString inner = text.mid(i + mlen, close - (i + mlen));
        if (inner.trimmed().isEmpty())
            return false;
        out += openTag + renderInline(inner, style, depth + 1) + closeTag;
        i = close + mlen;
        return true;
    };

    while (i < n) {
        const QChar c = text.at(i);
        if (c == QLatin1Char('\\') && i + 1 < n && escapable.contains(text.at(i + 1))) {
            out += escapeHtml(QString(text.at(i + 1)));
            i += 2;
            continue;
        }
        if (c == QLatin1Char('\n')) {
            out += QStringLiteral("<br>");
            ++i;
            continue;
        }
        if (c == QLatin1Char('`')) {
            int run = 1;
            while (i + run < n && text.at(i + run) == QLatin1Char('`'))
                ++run;
            const int close = findBacktickClose(text, i + run, run);
            if (close >= 0) {
                QString content = text.mid(i + run, close - (i + run));
                if (content.size() >= 2 && content.startsWith(QLatin1Char(' '))
                    && content.endsWith(QLatin1Char(' ')) && !content.trimmed().isEmpty())
                    content = content.mid(1, content.size() - 2);
                out += inlineCodeHtml(content, style);
                i = close + run;
                continue;
            }
            out += escapeHtml(text.mid(i, run));
            i += run;
            continue;
        }
        if (c == QLatin1Char('!') && i + 1 < n && text.at(i + 1) == QLatin1Char('[')) {
            QString alt;
            QString url;
            const int end = parseLinkAt(text, i + 1, &alt, &url);
            if (end > 0) {
                const QString label = alt.trimmed().isEmpty() ? url : alt;
                if (isSafeUrl(url))
                    out += QStringLiteral("<a href=\"") + escapeHtml(url)
                        + QStringLiteral("\"") + linkStyleAttr(style) + QStringLiteral(">")
                        + renderInline(QStringLiteral("[图片] ") + label, style, depth + 1)
                        + QStringLiteral("</a>");
                else
                    out += renderInline(QStringLiteral("[图片] ") + label, style, depth + 1);
                i = end;
                continue;
            }
            out += QStringLiteral("!"); ++i;
            continue;
        }
        if (c == QLatin1Char('[')) {
            QString label;
            QString url;
            const int end = parseLinkAt(text, i, &label, &url);
            if (end > 0) {
                const QString labelHtml = renderInline(label, style, depth + 1);
                if (isSafeUrl(url))
                    out += QStringLiteral("<a href=\"") + escapeHtml(url)
                        + QStringLiteral("\"") + linkStyleAttr(style) + QStringLiteral(">")
                        + labelHtml + QStringLiteral("</a>");
                else
                    out += labelHtml;
                i = end;
                continue;
            }
            out += QStringLiteral("["); ++i;
            continue;
        }
        if (c == QLatin1Char('<')) {
            const int close = text.indexOf(QLatin1Char('>'), i + 1);
            if (close > i + 1) {
                const QString candidate = text.mid(i + 1, close - i - 1).trimmed();
                if (isSafeUrl(candidate) && !candidate.contains(QLatin1Char(' '))) {
                    out += QStringLiteral("<a href=\"") + escapeHtml(candidate)
                        + QStringLiteral("\"") + linkStyleAttr(style) + QStringLiteral(">")
                        + escapeHtml(candidate) + QStringLiteral("</a>");
                    i = close + 1;
                    continue;
                }
            }
            out += QStringLiteral("&lt;"); ++i;
            continue;
        }
        if (c == QLatin1Char('~') && i + 1 < n && text.at(i + 1) == QLatin1Char('~')) {
            const int close = text.indexOf(QStringLiteral("~~"), i + 2);
            if (close > i + 2) {
                out += QStringLiteral("<s>")
                    + renderInline(text.mid(i + 2, close - i - 2), style, depth + 1)
                    + QStringLiteral("</s>");
                i = close + 2;
                continue;
            }
            out += QStringLiteral("~~");
            i += 2;
            continue;
        }
        if (text.mid(i, 3) == QStringLiteral("***")
            || text.mid(i, 3) == QStringLiteral("___")) {
            if (tryEmphasis(text.mid(i, 3), QStringLiteral("<b><i>"), QStringLiteral("</i></b>")))
                continue;
        }
        if (text.mid(i, 2) == QStringLiteral("**")
            || text.mid(i, 2) == QStringLiteral("__")) {
            if (tryEmphasis(text.mid(i, 2), QStringLiteral("<b>"), QStringLiteral("</b>")))
                continue;
        }
        if (c == QLatin1Char('*') || c == QLatin1Char('_')) {
            if (tryEmphasis(QString(c), QStringLiteral("<i>"), QStringLiteral("</i>")))
                continue;
            out += escapeHtml(QString(c));
            ++i;
            continue;
        }
        const int start = i;
        const QString stops = QStringLiteral("\\`\n[!<~*_");
        while (i < n && !stops.contains(text.at(i)))
            ++i;
        if (i == start) {
            out += escapeHtml(QString(text.at(i)));
            ++i;
        } else {
            out += escapeHtml(text.mid(start, i - start));
        }
    }
    return out;
}

bool isFenceStart(const QString &line, QChar *fenceChar, int *fenceLen)
{
    int i = 0;
    while (i < line.size() && i < 4 && line.at(i) == QLatin1Char(' '))
        ++i;
    if (i >= 4)
        return false;
    const QString rest = line.mid(i);
    if (rest.size() < 3)
        return false;
    const QChar c = rest.at(0);
    if (c != QLatin1Char('`') && c != QLatin1Char('~'))
        return false;
    int count = 0;
    while (count < rest.size() && rest.at(count) == c)
        ++count;
    if (count < 3)
        return false;
    if (c == QLatin1Char('`') && rest.mid(count).contains(QLatin1Char('`')))
        return false;
    if (fenceChar)
        *fenceChar = c;
    if (fenceLen)
        *fenceLen = count;
    return true;
}

bool isFenceEnd(const QString &line, QChar fenceChar, int minLen)
{
    const QString t = line.trimmed();
    if (t.size() < minLen)
        return false;
    int count = 0;
    while (count < t.size() && t.at(count) == fenceChar)
        ++count;
    if (count < minLen)
        return false;
    return t.mid(count).trimmed().isEmpty();
}

bool isHr(const QString &trimmed)
{
    if (trimmed.size() < 3)
        return false;
    QChar marker;
    int count = 0;
    for (const QChar c : trimmed) {
        if (c == QLatin1Char(' '))
            continue;
        if (c != QLatin1Char('-') && c != QLatin1Char('*') && c != QLatin1Char('_'))
            return false;
        if (count == 0)
            marker = c;
        else if (c != marker)
            return false;
        ++count;
    }
    return count >= 3;
}

struct ListMarker {
    bool matched = false;
    bool ordered = false;
    int indent = 0;
    int number = 0;
    QString content;
};

ListMarker parseListMarker(const QString &line)
{
    ListMarker out;
    int indent = 0;
    while (indent < line.size()
           && (line.at(indent) == QLatin1Char(' ') || line.at(indent) == QLatin1Char('\t')))
        ++indent;
    if (indent >= 4)
        return out;
    const QString rest = line.mid(indent);
    if (rest.size() >= 2
        && (rest.at(0) == QLatin1Char('-') || rest.at(0) == QLatin1Char('*')
            || rest.at(0) == QLatin1Char('+'))
        && (rest.at(1) == QLatin1Char(' ') || rest.at(1) == QLatin1Char('\t'))) {
        out.matched = true;
        out.ordered = false;
        out.indent = indent;
        out.content = rest.mid(2).trimmed();
        return out;
    }
    int j = 0;
    while (j < rest.size() && rest.at(j).isDigit())
        ++j;
    if (j > 0 && j < rest.size()
        && (rest.at(j) == QLatin1Char('.') || rest.at(j) == QLatin1Char(')'))
        && j + 1 < rest.size()
        && (rest.at(j + 1) == QLatin1Char(' ') || rest.at(j + 1) == QLatin1Char('\t'))) {
        bool ok = false;
        const int number = rest.left(j).toInt(&ok);
        if (ok) {
            out.matched = true;
            out.ordered = true;
            out.indent = indent;
            out.number = number;
            out.content = rest.mid(j + 2).trimmed();
            return out;
        }
    }
    return out;
}

QStringList splitTableRow(const QString &line)
{
    QString t = line.trimmed();
    if (t.startsWith(QLatin1Char('|')))
        t.remove(0, 1);
    if (t.endsWith(QLatin1Char('|')) && !t.endsWith(QStringLiteral("\\|")))
        t.chop(1);
    QStringList cells;
    QString cur;
    for (int i = 0; i < t.size(); ++i) {
        const QChar c = t.at(i);
        if (c == QLatin1Char('\\') && i + 1 < t.size() && t.at(i + 1) == QLatin1Char('|')) {
            cur += QLatin1Char('|');
            ++i;
        } else if (c == QLatin1Char('|')) {
            cells.push_back(cur.trimmed());
            cur.clear();
        } else {
            cur += c;
        }
    }
    cells.push_back(cur.trimmed());
    return cells;
}

bool isTableSeparatorLine(const QString &line)
{
    const QString t = line.trimmed();
    if (t.isEmpty() || !t.contains(QLatin1Char('|')) || !t.contains(QLatin1Char('-')))
        return false;
    const QStringList cells = splitTableRow(t);
    if (cells.isEmpty())
        return false;
    for (const QString &raw : cells) {
        const QString c = raw.trimmed();
        if (c.isEmpty())
            return false;
        int a = 0;
        int b = c.size();
        if (c.startsWith(QLatin1Char(':')))
            ++a;
        if (b > a && c.endsWith(QLatin1Char(':')))
            --b;
        if (b <= a)
            return false;
        for (int k = a; k < b; ++k) {
            if (c.at(k) != QLatin1Char('-'))
                return false;
        }
    }
    return true;
}

QString cellAlign(const QString &separatorCell)
{
    const QString c = separatorCell.trimmed();
    const bool left = c.startsWith(QLatin1Char(':'));
    const bool right = c.endsWith(QLatin1Char(':'));
    if (left && right)
        return QStringLiteral(" align=\"center\"");
    if (right)
        return QStringLiteral(" align=\"right\"");
    return QString();
}

QString headingHtml(int level, const QString &content, const Style &style, const QString &closing)
{
    static const int offsets[] = {8, 5, 3, 1, 0, 0};
    const int lvl = qBound(1, level, 6);
    const int size = style.baseFontSize + offsets[lvl - 1];
    QString html = QStringLiteral("<h") + QString::number(lvl) + QStringLiteral(" style=\"font-size:")
        + QString::number(size) + QStringLiteral("px;margin-top:6px;margin-bottom:4px\">");
    QString text = content;
    if (!closing.isEmpty() && text.endsWith(closing))
        text.chop(closing.size());
    html += renderInline(text.trimmed(), style, 0);
    html += QStringLiteral("</h") + QString::number(lvl) + QStringLiteral(">");
    return html;
}

} // namespace

QString toHtml(const QString &markdown, const Style &style)
{
    QString text = markdown;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    if (text.trimmed().isEmpty())
        return QString();

    const QStringList lines = text.split(QLatin1Char('\n'));
    const int n = lines.size();

    auto isBlank = [&](int idx) { return lines.at(idx).trimmed().isEmpty(); };

    auto startsBlock = [&](int idx) -> bool {
        if (idx >= n)
            return true;
        if (isBlank(idx))
            return true;
        const QString t = lines.at(idx).trimmed();
        if (isFenceStart(lines.at(idx), nullptr, nullptr))
            return true;
        if (isHr(t))
            return true;
        if (t.startsWith(QLatin1Char('>')))
            return true;
        int h = 0;
        while (h < 6 && h < t.size() && t.at(h) == QLatin1Char('#'))
            ++h;
        if (h > 0 && (h == t.size() || t.at(h) == QLatin1Char(' ') || t.at(h) == QLatin1Char('\t')))
            return true;
        if (parseListMarker(lines.at(idx)).matched)
            return true;
        if (lines.at(idx).contains(QLatin1Char('|')) && idx + 1 < n
            && isTableSeparatorLine(lines.at(idx + 1)))
            return true;
        return false;
    };

    QString html;
    int i = 0;
    while (i < n) {
        if (isBlank(i)) {
            ++i;
            continue;
        }
        const QString line = lines.at(i);
        const QString trimmed = line.trimmed();

        // Fenced code block
        QChar fenceChar;
        int fenceLen = 0;
        if (isFenceStart(line, &fenceChar, &fenceLen)) {
            ++i;
            QStringList code;
            while (i < n && !isFenceEnd(lines.at(i), fenceChar, fenceLen)) {
                code.push_back(lines.at(i));
                ++i;
            }
            if (i < n)
                ++i;
            QString preStyle = QStringLiteral(
                "font-family:'Cascadia Mono';font-size:")
                + QString::number(qMax(11, style.baseFontSize - 2))
                + QStringLiteral("px;margin:0");
            if (!style.codeBackground.isEmpty())
                preStyle += QStringLiteral(";background-color:") + escapeHtml(style.codeBackground);
            html += QStringLiteral("<pre style=\"") + preStyle + QStringLiteral("\">")
                + escapeHtml(code.join(QLatin1Char('\n'))) + QStringLiteral("</pre>");
            continue;
        }

        // ATX heading
        int level = 0;
        while (level < 6 && level < trimmed.size() && trimmed.at(level) == QLatin1Char('#'))
            ++level;
        if (level > 0
            && (level == trimmed.size() || trimmed.at(level) == QLatin1Char(' ')
                || trimmed.at(level) == QLatin1Char('\t'))) {
            QString content = trimmed.mid(level).trimmed();
            QString closing;
            int hashCount = 0;
            while (hashCount < content.size() && content.at(content.size() - 1 - hashCount) == QLatin1Char('#'))
                ++hashCount;
            if (hashCount > 0 && (hashCount == content.size()
                                  || content.at(content.size() - 1 - hashCount) == QLatin1Char(' ')))
                closing = content.right(hashCount);
            html += headingHtml(level, content, style, closing);
            ++i;
            continue;
        }

        // Horizontal rule
        if (isHr(trimmed)) {
            html += QStringLiteral("<hr>");
            ++i;
            continue;
        }

        // Pipe table
        if (line.contains(QLatin1Char('|')) && i + 1 < n
            && isTableSeparatorLine(lines.at(i + 1))) {
            const QStringList headerCells = splitTableRow(lines.at(i));
            const QStringList sepCells = splitTableRow(lines.at(i + 1));
            QStringList aligns;
            for (int c = 0; c < headerCells.size(); ++c)
                aligns.push_back(c < sepCells.size() ? cellAlign(sepCells.at(c)) : QString());
            html += QStringLiteral("<table border=\"1\" cellspacing=\"0\" cellpadding=\"4\">");
            html += QStringLiteral("<tr>");
            for (int c = 0; c < headerCells.size(); ++c) {
                html += QStringLiteral("<th") + (c < aligns.size() ? aligns.at(c) : QString())
                    + QStringLiteral(">") + renderInline(headerCells.at(c), style, 0)
                    + QStringLiteral("</th>");
            }
            html += QStringLiteral("</tr>");
            i += 2;
            while (i < n && !isBlank(i) && lines.at(i).trimmed().contains(QLatin1Char('|'))
                   && !isFenceStart(lines.at(i), nullptr, nullptr)
                   && !lines.at(i).trimmed().startsWith(QLatin1Char('>'))) {
                const QStringList cells = splitTableRow(lines.at(i));
                html += QStringLiteral("<tr>");
                const int cols = qMax(headerCells.size(), cells.size());
                for (int c = 0; c < cols; ++c) {
                    const QString cell = c < cells.size() ? cells.at(c) : QString();
                    html += QStringLiteral("<td") + (c < aligns.size() ? aligns.at(c) : QString())
                        + QStringLiteral(">") + renderInline(cell, style, 0)
                        + QStringLiteral("</td>");
                }
                html += QStringLiteral("</tr>");
                ++i;
            }
            html += QStringLiteral("</table>");
            continue;
        }

        // Blockquote
        if (trimmed.startsWith(QLatin1Char('>'))) {
            QStringList quoteLines;
            while (i < n && lines.at(i).trimmed().startsWith(QLatin1Char('>'))) {
                QString q = lines.at(i).trimmed().mid(1);
                if (q.startsWith(QLatin1Char(' ')))
                    q.remove(0, 1);
                quoteLines.push_back(q);
                ++i;
            }
            QString attr = QStringLiteral(" style=\"");
            if (!style.quoteColor.isEmpty())
                attr += QStringLiteral("color:") + escapeHtml(style.quoteColor) + QStringLiteral(";");
            attr += QStringLiteral("margin-left:12px\"");
            html += QStringLiteral("<blockquote") + attr + QStringLiteral(">")
                + renderInline(quoteLines.join(QLatin1Char('\n')), style, 0)
                + QStringLiteral("</blockquote>");
            continue;
        }

        // Lists
        const ListMarker firstMarker = parseListMarker(line);
        if (firstMarker.matched) {
            const bool ordered = firstMarker.ordered;
            const int baseIndent = firstMarker.indent;
            const int startNumber = firstMarker.number;
            QStringList items;
            QString current;
            bool haveItem = false;
            while (i < n) {
                if (isBlank(i)) {
                    int j = i + 1;
                    while (j < n && isBlank(j))
                        ++j;
                    if (j < n) {
                        const ListMarker nextMarker = parseListMarker(lines.at(j));
                        if (nextMarker.matched && nextMarker.ordered == ordered
                            && nextMarker.indent <= baseIndent + 1) {
                            i = j;
                            continue;
                        }
                    }
                    break;
                }
                const ListMarker itemMarker = parseListMarker(lines.at(i));
                if (itemMarker.matched && itemMarker.ordered == ordered
                    && itemMarker.indent <= baseIndent + 1) {
                    if (haveItem)
                        items.push_back(current.trimmed());
                    current = itemMarker.content;
                    haveItem = true;
                    ++i;
                    continue;
                }
                int ind = 0;
                while (ind < lines.at(i).size()
                       && (lines.at(i).at(ind) == QLatin1Char(' ')
                           || lines.at(i).at(ind) == QLatin1Char('\t')))
                    ++ind;
                if (haveItem && ind > baseIndent) {
                    current += QStringLiteral("\n") + lines.at(i).trimmed();
                    ++i;
                    continue;
                }
                break;
            }
            if (haveItem)
                items.push_back(current.trimmed());
            const QString tag = ordered ? QStringLiteral("ol") : QStringLiteral("ul");
            html += QStringLiteral("<") + tag;
            if (ordered && startNumber != 1)
                html += QStringLiteral(" start=\"") + QString::number(startNumber) + QStringLiteral("\"");
            html += QStringLiteral(">");
            for (QString item : items) {
                if (item.startsWith(QStringLiteral("[ ] ")))
                    item = QStringLiteral("☐ ") + item.mid(4);
                else if (item.startsWith(QStringLiteral("[x] "))
                         || item.startsWith(QStringLiteral("[X] ")))
                    item = QStringLiteral("☑ ") + item.mid(4);
                html += QStringLiteral("<li>") + renderInline(item, style, 0)
                    + QStringLiteral("</li>");
            }
            html += QStringLiteral("</") + tag + QStringLiteral(">");
            continue;
        }

        // Paragraph: gather lines until a blank line or a new block starts.
        QStringList para;
        while (i < n && !isBlank(i)) {
            if (!para.isEmpty() && startsBlock(i))
                break;
            para.push_back(lines.at(i).trimmed());
            ++i;
        }
        if (!para.isEmpty()) {
            html += QStringLiteral("<p style=\"margin-top:0;margin-bottom:6px\">")
                + renderInline(para.join(QLatin1Char('\n')), style, 0) + QStringLiteral("</p>");
        } else {
            ++i;
        }
    }
    return html;
}

namespace {

QString plainFromInlineHtml(const QString &html)
{
    QString plain;
    plain.reserve(html.size());
    for (int i = 0; i < html.size(); ++i) {
        const QChar c = html.at(i);
        if (c == QLatin1Char('<')) {
            const int close = html.indexOf(QLatin1Char('>'), i + 1);
            if (close > 0) {
                i = close;
                continue;
            }
        }
        plain += c;
    }
    plain.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    plain.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    plain.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    plain.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return plain;
}

QString plainInline(const QString &text)
{
    return plainFromInlineHtml(renderInline(text, Style(), 0));
}

} // namespace

QString toPreviewText(const QString &markdown)
{
    QString text = markdown;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    if (text.trimmed().isEmpty())
        return QString();
    if (text.size() > 1200)
        text.truncate(1200);

    const QStringList lines = text.split(QLatin1Char('\n'));
    const int n = lines.size();
    QStringList chunks;
    auto pushChunk = [&](const QString &chunk) {
        if (!chunk.trimmed().isEmpty())
            chunks.push_back(chunk);
    };

    int i = 0;
    while (i < n) {
        const QString line = lines.at(i);
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) {
            ++i;
            continue;
        }

        QChar fenceChar;
        int fenceLen = 0;
        if (isFenceStart(line, &fenceChar, &fenceLen)) {
            ++i;
            QStringList code;
            while (i < n && !isFenceEnd(lines.at(i), fenceChar, fenceLen)) {
                code.push_back(lines.at(i));
                ++i;
            }
            if (i < n)
                ++i;
            pushChunk(code.join(QLatin1Char(' ')).trimmed());
            continue;
        }

        int level = 0;
        while (level < 6 && level < trimmed.size() && trimmed.at(level) == QLatin1Char('#'))
            ++level;
        if (level > 0
            && (level == trimmed.size() || trimmed.at(level) == QLatin1Char(' ')
                || trimmed.at(level) == QLatin1Char('\t'))) {
            QString content = trimmed.mid(level).trimmed();
            int hashCount = 0;
            while (hashCount < content.size()
                   && content.at(content.size() - 1 - hashCount) == QLatin1Char('#'))
                ++hashCount;
            if (hashCount > 0 && (hashCount == content.size()
                                  || content.at(content.size() - 1 - hashCount) == QLatin1Char(' ')))
                content.chop(hashCount);
            pushChunk(plainInline(content.trimmed()));
            ++i;
            continue;
        }

        if (isHr(trimmed) || isTableSeparatorLine(trimmed)) {
            ++i;
            continue;
        }

        if (line.contains(QLatin1Char('|'))
            && (trimmed.startsWith(QLatin1Char('|')) || trimmed.endsWith(QLatin1Char('|'))
                || (i + 1 < n && isTableSeparatorLine(lines.at(i + 1)))
                || (i > 0 && isTableSeparatorLine(lines.at(i - 1))))) {
            const QStringList cells = splitTableRow(line);
            QStringList rendered;
            for (const QString &cell : cells)
                rendered.push_back(plainInline(cell));
            pushChunk(rendered.join(QStringLiteral(" | ")));
            ++i;
            continue;
        }

        if (trimmed.startsWith(QLatin1Char('>'))) {
            QString q = trimmed.mid(1);
            if (q.startsWith(QLatin1Char(' ')))
                q.remove(0, 1);
            pushChunk(plainInline(q));
            ++i;
            continue;
        }

        const ListMarker marker = parseListMarker(line);
        if (marker.matched) {
            QString content = marker.content;
            QString prefix;
            if (marker.ordered) {
                prefix = QString::number(marker.number) + QStringLiteral(". ");
            } else if (content.startsWith(QStringLiteral("[ ] "))) {
                prefix = QStringLiteral("☐ ");
                content = content.mid(4);
            } else if (content.startsWith(QStringLiteral("[x] "))
                       || content.startsWith(QStringLiteral("[X] "))) {
                prefix = QStringLiteral("☑ ");
                content = content.mid(4);
            } else {
                prefix = QStringLiteral("• ");
            }
            pushChunk(prefix + plainInline(content));
            ++i;
            continue;
        }

        pushChunk(plainInline(trimmed));
        ++i;
    }
    return chunks.join(QLatin1Char(' '));
}

} // namespace MarkdownRenderer
