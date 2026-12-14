// AUTO-GENERATED FILE — do not edit by hand.
// Source: Metro.css/shared/tokens.css
// Regenerate: python tools/gen_metro_qml.py
#pragma once

#include <QString>
#include <QVector>

namespace metrotokens {

struct AccentToken {
    const char *name;
    const char *color;
    const char *onAccent;
};

inline const QVector<AccentToken> &accents()
{
    static const QVector<AccentToken> list = {
        {"amber", "#FFB900", "#000000"},
        {"brown", "#825A2C", "#FFFFFF"},
        {"cobalt", "#0050EF", "#FFFFFF"},
        {"crimson", "#A20025", "#FFFFFF"},
        {"cyan", "#1BA1E2", "#000000"},
        {"emerald", "#008A00", "#FFFFFF"},
        {"green", "#60A917", "#FFFFFF"},
        {"indigo", "#6A00FF", "#FFFFFF"},
        {"lime", "#A4C400", "#000000"},
        {"magenta", "#D80073", "#FFFFFF"},
        {"mauve", "#76608A", "#FFFFFF"},
        {"olive", "#6D8764", "#FFFFFF"},
        {"orange", "#FA6800", "#FFFFFF"},
        {"pink", "#F472D0", "#FFFFFF"},
        {"purple", "#7A3B7E", "#FFFFFF"},
        {"red", "#E51400", "#FFFFFF"},
        {"sienna", "#A0522D", "#FFFFFF"},
        {"steel", "#647687", "#FFFFFF"},
        {"teal", "#00ABA9", "#000000"},
        {"violet", "#AA00FF", "#FFFFFF"},
    };
    return list;
}

inline QString colorFor(const QString &name)
{
    for (const AccentToken &a : accents()) {
        if (name == QLatin1String(a.name))
            return QString::fromLatin1(a.color);
    }
    for (const AccentToken &a : accents()) {
        if (QLatin1String("cobalt") == QLatin1String(a.name))
            return QString::fromLatin1(a.color);
    }
    return QStringLiteral("#0050EF");
}

inline QString onAccentFor(const QString &name)
{
    for (const AccentToken &a : accents()) {
        if (name == QLatin1String(a.name))
            return QString::fromLatin1(a.onAccent);
    }
    return QStringLiteral("#FFFFFF");
}

} // namespace metrotokens
