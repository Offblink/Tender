#pragma once

#include <QString>

namespace VoicePunctuation {

/// True when the text contains at least one CJK ideograph.
bool hasCjk(const QString &text);

/// Cleans ASR output: collapses spaces between CJK characters, normalizes
/// punctuation next to CJK text to full-width, drops duplicate/leading
/// punctuation. Does not append a sentence-ending mark.
QString clean(const QString &raw);

/// Applies clean() and ensures the segment ends with punctuation.
/// Chinese segments end with 。 / ？; English segments end with . / ?
QString finalize(const QString &raw, bool autoPunctuation = true);

} // namespace VoicePunctuation
