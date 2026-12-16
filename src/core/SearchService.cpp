#include "core/SearchService.h"

#include "core/Pinyin.h"
#include "core/RunMatcher.h"

#include <QStringList>
#include <QVariantMap>

#include <algorithm>

namespace {
bool isAsciiText(const QString &text)
{
    for (const QChar ch : text) {
        if (ch.unicode() >= 128)
            return false;
    }
    return true;
}

QStringList asciiTokensAndJoined(const QString &name)
{
    QStringList out;
    QString token;
    QString joined;
    for (const QChar ch : name) {
        if (ch.unicode() < 128 && ch.isLetterOrNumber()) {
            const QChar lower = ch.toLower();
            token.append(lower);
            joined.append(lower);
        } else if (!token.isEmpty()) {
            out.append(token);
            token.clear();
        }
    }
    if (!token.isEmpty())
        out.append(token);
    if (!joined.isEmpty() && !out.contains(joined))
        out.append(joined);
    return out;
}

// Fallback used only when the primary pass found no app: typo correction.
int scoreFuzzy(const QString &name, const QString &query)
{
    const QString raw = query.trimmed();
    if (raw.isEmpty() || name.isEmpty())
        return -1;

    if (!isAsciiText(raw)) {
        if (raw.size() < 2)
            return -1;
        const QString q = raw.toLower();
        const QString c = name.toLower();
        const int maxDist = qMax(1, qMax(q.size(), c.size()) / 3);
        if (qAbs(q.size() - c.size()) > maxDist)
            return -1;
        const int d = RunMatcher::damerauLevenshtein(q, c, maxDist);
        if (d <= maxDist)
            return 8 + d * 3 + qMin(qAbs(q.size() - c.size()), 3);
        return -1;
    }

    const QString q = Pinyin::normalizeQuery(raw);
    if (q.size() < 3)
        return -1;

    int best = -1;
    const auto consider = [&](const QString &candidate, int base) {
        if (candidate.size() < 2)
            return;
        const int maxDist = qMax(1, qMax(q.size(), candidate.size()) / 3);
        if (qAbs(q.size() - candidate.size()) > maxDist)
            return;
        const int d = RunMatcher::damerauLevenshtein(q, candidate, maxDist);
        if (d > maxDist)
            return;
        const int s = base + d * 3 + qMin(qAbs(q.size() - candidate.size()), 3);
        if (best < 0 || s < best)
            best = s;
    };

    const QStringList ascii = asciiTokensAndJoined(name);
    for (const QString &token : ascii)
        consider(token, 8);
    if (Pinyin::hasHan(name)) {
        for (const QString &variant : Pinyin::fullVariants(name))
            consider(variant, 20);
    }
    if (best >= 0)
        return best;

    for (const QString &candidate : ascii) {
        if (q.size() >= 3 && q.size() < candidate.size()
            && candidate.size() <= q.size() * 2 + 2) {
            int pos = 0;
            int gaps = 0;
            int last = -1;
            bool ok = true;
            for (const QChar ch : q) {
                const int found = candidate.indexOf(ch, pos);
                if (found < 0) {
                    ok = false;
                    break;
                }
                if (last >= 0)
                    gaps += found - last - 1;
                last = found;
                pos = found + 1;
            }
            if (ok) {
                const int s = 35 + gaps * 2 + (candidate.size() - q.size());
                if (best < 0 || s < best)
                    best = s;
            }
        }
    }
    return best;
}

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
    bool fuzzy = false;
    if (rows.isEmpty()) {
        fuzzy = true;
        for (int i = 0; i < apps.size(); ++i) {
            const QVariantMap map = apps.at(i).toMap();
            const QString name = map.value(QStringLiteral("name")).toString();
            const int s = scoreFuzzy(name, q);
            if (s >= 0)
                rows.push_back({map, s, name, i});
        }
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        if (a.score != b.score)
            return a.score < b.score;
        const int cmp = QString::localeAwareCompare(a.name, b.name);
        if (cmp != 0)
            return cmp < 0;
        return a.order < b.order;
    });
    if (fuzzy && rows.size() > 8)
        rows.resize(8);
    for (const Row &row : rows)
        out.push_back(row.map);
    return out;
}
