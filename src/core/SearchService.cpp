#include "core/SearchService.h"

#include "core/Pinyin.h"

#include <QStringList>
#include <QVariantMap>

#include <algorithm>

namespace {
int scoreName(const QString &name, const QString &query)
{
    const QString n = name.toLower();
    const QString q = query.toLower();
    if (q.isEmpty() || n.isEmpty())
        return -1;
    if (n.startsWith(q))
        return 0;
    int idx = n.indexOf(q);
    while (idx >= 0) {
        if (idx == 0 || !n.at(idx - 1).isLetterOrNumber())
            return 1;
        idx = n.indexOf(q, idx + 1);
    }
    return n.contains(q) ? 2 : -1;
}

// Latin-only query against Hanzi names: full pinyin 4, initials 5, pinyin substring 6.
int scorePinyin(const QString &text, const QString &query)
{
    if (!Pinyin::hasHan(text))
        return -1;
    const QString q = Pinyin::normalizeQuery(query);
    if (q.isEmpty())
        return -1;
    const QStringList full = Pinyin::fullVariants(text);
    if (full.isEmpty())
        return -1;
    for (const QString &variant : full) {
        if (variant.startsWith(q))
            return 4;
    }
    const QStringList initials = Pinyin::initialVariants(text);
    for (const QString &variant : initials) {
        if (variant.startsWith(q))
            return 5;
    }
    for (const QString &variant : full) {
        if (variant.contains(q))
            return 6;
    }
    return -1;
}
} // namespace

int SearchService::score(const QString &name, const QString &group, const QString &query)
{
    const QString q = query.trimmed();
    if (q.isEmpty())
        return -1;
    const int s = scoreName(name, q);
    if (s >= 0)
        return s;
    if (group.toLower().contains(q.toLower()))
        return 3;
    const int p = scorePinyin(name, q);
    if (p >= 0)
        return p;
    if (scorePinyin(group, q) >= 0)
        return 7;
    return -1;
}

QVariantList SearchService::search(const QVariantList &apps, const QString &query)
{
    const QString q = query.trimmed();
    QVariantList out;
    if (q.isEmpty())
        return out;

    struct Row {
        QVariantMap map;
        int score;
        QString name;
        int order;
    };
    QVector<Row> rows;
    rows.reserve(apps.size());
    for (int i = 0; i < apps.size(); ++i) {
        const QVariantMap map = apps.at(i).toMap();
        const QString name = map.value(QStringLiteral("name")).toString();
        const QString group = map.value(QStringLiteral("group")).toString();
        const int s = score(name, group, q);
        if (s >= 0)
            rows.push_back({map, s, name, i});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        if (a.score != b.score)
            return a.score < b.score;
        const int cmp = QString::localeAwareCompare(a.name, b.name);
        if (cmp != 0)
            return cmp < 0;
        return a.order < b.order;
    });
    for (const Row &row : rows)
        out.push_back(row.map);
    return out;
}
