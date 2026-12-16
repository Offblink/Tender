#include "core/RunMatcher.h"

#include <QFileInfo>
#include <QMap>
#include <QStringList>
#include <QVariantMap>

#include <algorithm>
#include <vector>

QString RunMatcher::normalizeName(const QString &value)
{
    QString s = value.trimmed().toLower();
    if (s.startsWith(QLatin1Char('"')) && s.endsWith(QLatin1Char('"')) && s.size() >= 2)
        s = s.mid(1, s.size() - 2);
    static const QStringList exts = {
        QStringLiteral(".exe"), QStringLiteral(".com"),
        QStringLiteral(".bat"), QStringLiteral(".cmd")
    };
    for (const QString &ext : exts) {
        if (s.endsWith(ext)) {
            s.chop(ext.size());
            break;
        }
    }
    return s;
}

int RunMatcher::damerauLevenshtein(const QString &a, const QString &b, int maxDistance)
{
    const int n = a.size();
    const int m = b.size();
    if (maxDistance >= 0 && qAbs(n - m) > maxDistance)
        return maxDistance + 1;
    if (n == 0)
        return m;
    if (m == 0)
        return n;

    std::vector<int> prev2(m + 1, 0);
    std::vector<int> prev(m + 1, 0);
    std::vector<int> cur(m + 1, 0);
    for (int j = 0; j <= m; ++j)
        prev[j] = j;

    for (int i = 1; i <= n; ++i) {
        cur[0] = i;
        for (int j = 1; j <= m; ++j) {
            const int cost = a.at(i - 1) == b.at(j - 1) ? 0 : 1;
            int value = qMin(qMin(prev[j] + 1, cur[j - 1] + 1), prev[j - 1] + cost);
            if (i > 1 && j > 1
                && a.at(i - 1) == b.at(j - 2)
                && a.at(i - 2) == b.at(j - 1)) {
                value = qMin(value, prev2[j - 2] + 1);
            }
            cur[j] = value;
        }
        prev2 = prev;
        prev = cur;
    }
    return prev[m];
}

int RunMatcher::scoreName(const QString &candidateName, const QString &query)
{
    const QString q = normalizeName(query);
    const QString c = normalizeName(candidateName);
    if (q.isEmpty() || c.isEmpty())
        return -1;
    if (c == q)
        return 0;
    if (c.startsWith(q))
        return 10 + (c.size() - q.size());
    const int sub = c.indexOf(q);
    if (sub >= 0)
        return 20 + sub * 2 + (c.size() - q.size());

    if (q.size() >= 3) {
        const int maxDist = qMax(1, qMax(q.size(), c.size()) / 3);
        const int dist = damerauLevenshtein(q, c, maxDist);
        if (dist <= maxDist)
            return 30 + dist * 8 + qAbs(c.size() - q.size());
    }

    if (q.size() >= 3 && q.size() < c.size() && c.size() <= q.size() * 2 + 2) {
        int pos = 0;
        int gaps = 0;
        int last = -1;
        bool ok = true;
        for (const QChar ch : q) {
            const int found = c.indexOf(ch, pos);
            if (found < 0) {
                ok = false;
                break;
            }
            if (last >= 0)
                gaps += found - last - 1;
            last = found;
            pos = found + 1;
        }
        if (ok)
            return 60 + gaps + (c.size() - q.size());
    }
    return -1;
}

QVariantList RunMatcher::match(const QVariantList &candidates, const QString &query, int limit)
{
    const QString rawQuery = query.trimmed();
    QVariantList out;
    if (rawQuery.isEmpty()) {
        for (const QVariant &v : candidates) {
            const QVariantMap map = v.toMap();
            if (map.value(QStringLiteral("kind")).toString() == QStringLiteral("history")) {
                out.append(map);
                if (out.size() >= limit)
                    break;
            }
        }
        return out;
    }

    struct Scored {
        int score;
        int kindPriority;
        int nameLength;
        int index;
    };
    std::vector<Scored> scored;
    for (int i = 0; i < candidates.size(); ++i) {
        const QVariantMap map = candidates.at(i).toMap();
        const QString key = map.value(QStringLiteral("matchKey"),
                                      map.value(QStringLiteral("name"))).toString();
        const int score = scoreName(key, rawQuery);
        if (score < 0)
            continue;
        const bool history = map.value(QStringLiteral("kind")).toString() == QStringLiteral("history");
        scored.push_back({score, history ? 1 : 0, static_cast<int>(key.size()), i});
    }
    std::sort(scored.begin(), scored.end(), [](const Scored &a, const Scored &b) {
        if (a.score != b.score)
            return a.score < b.score;
        if (a.kindPriority != b.kindPriority)
            return a.kindPriority < b.kindPriority;
        if (a.nameLength != b.nameLength)
            return a.nameLength < b.nameLength;
        return a.index < b.index;
    });
    for (const Scored &s : scored) {
        out.append(candidates.at(s.index));
        if (out.size() >= limit)
            break;
    }
    return out;
}
