#pragma once

#include <QString>
#include <QVariantList>

/// Pure, UI-free ranking for the Start screen search.
class SearchService
{
public:
    static QVariantList search(const QVariantList &apps, const QString &query);
    /// Returns 0 for prefix match, 1 for word-boundary match, 2 for substring
    /// match, 3 for group-only match, 4 for pinyin prefix (相机 -> xiangji),
    /// 5 for pinyin initials prefix (相机 -> xj), 6 for pinyin substring,
    /// 7 for group pinyin match, -1 when no match or for an empty query.
    static int score(const QString &name, const QString &group, const QString &query);
};
