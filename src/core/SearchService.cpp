#include "core/SearchService.h"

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
