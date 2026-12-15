#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace weather {

struct Coordinates {
    double latitude = 0.0;
    double longitude = 0.0;
};

/// Build an Apple WLoc (whereami) protobuf request carrying the given BSSIDs.
QByteArray buildWlocRequest(const QStringList &bssids);

/// Parse an Apple WLoc response (leading 10-byte envelope header is stripped).
QList<Coordinates> parseWlocResponse(const QByteArray &body);

/// Median coordinate of a non-empty list (matches whereami's statistics.median).
Coordinates medianCoordinates(const QList<Coordinates> &points);

/// Resolve a weather city code from Nominatim's address object.
QString cityCodeForAddress(const QJsonObject &address, const QString &displayName);

/// Resolve a city name (e.g. 天津 / 天津市) or raw 9-digit code to a city code.
QString cityCodeForText(const QString &text);

/// Reverse lookup: 9-digit code to short city name (empty when unknown).
QString cityNameForCode(const QString &code);

/// Segoe MDL2 glyph for a weather type (晴/多云/雨/雪...).
QString glyphForType(const QString &type);

} // namespace weather
