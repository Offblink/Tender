#pragma once

#include <QString>

/// Minimal CommonMark-ish Markdown → HTML for QML `Text { textFormat: Text.RichText }`.
///
/// Supports: ATX headings, paragraphs (single newline as <br>), bold/italic/
/// strikethrough, inline code, fenced code blocks, blockquotes, ordered and
/// unordered lists (task checkboxes), horizontal rules, pipe tables, links
/// (http/https/mailto only — other schemes render as plain text), autolinks
/// and images (rendered as a link to the image address).
/// All raw HTML in the input is escaped; code spans/blocks are never parsed
/// for inline markdown.
namespace MarkdownRenderer {

struct Style {
    /// Foreground colour for inline code (CSS hex, e.g. "#D0BCFF").
    QString codeColor;
    /// Background colour for fenced code blocks (CSS hex).
    QString codeBackground;
    /// Text colour for blockquotes (CSS hex).
    QString quoteColor;
    /// Colour for links (CSS hex).
    QString linkColor;
    /// Base font size in px (used to derive heading/code sizes).
    int baseFontSize = 14;
};

QString toHtml(const QString &markdown, const Style &style = Style());

/// Compact single-line plain-text preview for list rows / cards: Markdown
/// syntax is flattened away (headings/emphasis markers stripped, list items
/// prefixed, code fences inlined, table rows joined with " | ", newlines
/// become spaces). Plain text so QML `Text` can elide it reliably.
QString toPreviewText(const QString &markdown);

} // namespace MarkdownRenderer
