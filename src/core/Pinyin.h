#pragma once

#include <QChar>
#include <QString>
#include <QStringList>

/// Offline Hanzi -> tone-less ASCII pinyin for Start screen search.
namespace Pinyin {

/// True when the text contains at least one covered Han character.
bool hasHan(const QString &text);

/// Readings for one Han character (lower-case ASCII, "v" for "ü"); empty when unknown.
QStringList readings(QChar ch);

/// Concatenated-syllable variants (e.g. 相机 -> "xiangji"); ascii letters/digits kept.
QStringList fullVariants(const QString &text);

/// Initial-letter variants (e.g. 相机 -> "xj"); ascii letters/digits kept.
QStringList initialVariants(const QString &text);

/// Lower-case ASCII alnum only; returns empty when the query contains non-ASCII.
QString normalizeQuery(const QString &query);

} // namespace Pinyin
