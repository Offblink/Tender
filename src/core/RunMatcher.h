#pragma once

#include <QString>
#include <QVariantList>

/// Pure fuzzy matching for the Win+R command candidates.
class RunMatcher
{
public:
    static QString normalizeName(const QString &value);
    static int damerauLevenshtein(const QString &a, const QString &b, int maxDistance = -1);
    static int scoreName(const QString &candidateName, const QString &query);
    static QVariantList match(const QVariantList &candidates, const QString &query, int limit = 8);
};
