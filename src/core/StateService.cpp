#include "core/StateService.h"

#include "core/Settings.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>

#include <algorithm>

namespace {

struct LegacyEntry {
    StateService::Entry entry;
    QString start;
    QString end;
};

} // namespace

StateService::StateService(const QString &filePath, QObject *parent)
    : QObject(parent)
{
    if (filePath.isEmpty()) {
        const QString dir = Settings::configDir();
        m_filePath = QDir(dir).filePath(QStringLiteral("states.json"));
        m_legacyPath = QDir(dir).filePath(QStringLiteral("schedules.json"));
    } else {
        m_filePath = filePath;
        m_legacyPath = QDir(QFileInfo(filePath).absolutePath())
                           .filePath(QStringLiteral("schedules.json"));
    }
    load();
}

bool StateService::isValidDate(const QString &date)
{
    if (date.size() != 10 || date.at(4) != QLatin1Char('-') || date.at(7) != QLatin1Char('-'))
        return false;
    const QDate d = QDate::fromString(date, QStringLiteral("yyyy-MM-dd"));
    return d.isValid() && d.toString(QStringLiteral("yyyy-MM-dd")) == date;
}

const QVector<StateService::StateToken> &StateService::states()
{
    static const QVector<StateToken> list = {
        {"happy", "开心", "amber"},
        {"excited", "兴奋", "orange"},
        {"hopeful", "期待", "violet"},
        {"romantic", "浪漫", "magenta"},
        {"grateful", "感恩", "pink"},
        {"calm", "平静", "cyan"},
        {"relaxed", "放松", "green"},
        {"focused", "专注", "cobalt"},
        {"tired", "疲惫", "mauve"},
        {"sad", "难过", "steel"},
        {"anxious", "焦虑", "crimson"},
        {"angry", "生气", "red"},
    };
    return list;
}

bool StateService::isValidState(const QString &state)
{
    if (state.isEmpty())
        return false;
    for (const StateToken &m : states()) {
        if (state == QLatin1String(m.name))
            return true;
    }
    return false;
}

QString StateService::labelForState(const QString &state)
{
    for (const StateToken &m : states()) {
        if (state == QLatin1String(m.name))
            return QString::fromUtf8(m.label);
    }
    return {};
}

QString StateService::accentForState(const QString &state)
{
    for (const StateToken &m : states()) {
        if (state == QLatin1String(m.name))
            return QString::fromLatin1(m.accent);
    }
    return QString::fromLatin1(states().first().accent);
}

QString StateService::stateForAccent(const QString &accent)
{
    for (const StateToken &m : states()) {
        if (accent == QLatin1String(m.accent))
            return QString::fromLatin1(m.name);
    }
    return {};
}

QString StateService::validate(const QString &date, const QString &state)
{
    if (!isValidDate(date))
        return QStringLiteral("日期格式应为 YYYY-MM-DD");
    if (!isValidState(state))
        return QStringLiteral("状态无效");
    return {};
}

void StateService::setError(const QString &message)
{
    m_lastError = message;
}

void StateService::sortEntries(QVector<Entry> &list)
{
    std::sort(list.begin(), list.end(), [](const Entry &a, const Entry &b) {
        if (a.date != b.date)
            return a.date < b.date;
        if (a.order != b.order)
            return a.order < b.order;
        return a.id < b.id;
    });
}

void StateService::normalizeOrders(QVector<Entry> &list)
{
    sortEntries(list);
    int current = -1;
    QString date;
    for (Entry &e : list) {
        if (e.date != date) {
            date = e.date;
            current = 0;
        }
        e.order = current++;
    }
}

int StateService::nextOrder(const QVector<Entry> &list, const QString &date,
                            const QString &excludeId) const
{
    int maxOrder = -1;
    for (const Entry &e : list) {
        if (e.date == date && (excludeId.isEmpty() || e.id != excludeId))
            maxOrder = qMax(maxOrder, e.order);
    }
    return maxOrder + 1;
}

QVariantList StateService::entries() const
{
    QVariantList out;
    out.reserve(m_entries.size());
    for (const Entry &e : m_entries) {
        QVariantMap map;
        map.insert(QStringLiteral("id"), e.id);
        map.insert(QStringLiteral("date"), e.date);
        map.insert(QStringLiteral("title"), e.title);
        map.insert(QStringLiteral("state"), e.state);
        map.insert(QStringLiteral("order"), e.order);
        out.push_back(map);
    }
    return out;
}

bool StateService::load()
{
    if (QFile::exists(m_filePath))
        return loadCurrent();
    if (QFile::exists(m_legacyPath))
        return migrateLegacy(m_legacyPath);
    return true;
}

bool StateService::loadCurrent()
{
    QFile file(m_filePath);
    if (!file.open(QIODevice::ReadOnly))
        return true;
    const QByteArray raw = file.readAll();
    file.close();
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return true;
    const QJsonArray array = doc.object().value(QStringLiteral("states")).toArray();
    QVector<Entry> loaded;
    loaded.reserve(array.size());
    int index = 0;
    for (const QJsonValue &value : array) {
        ++index;
        if (!value.isObject())
            continue;
        const QJsonObject obj = value.toObject();
        Entry e;
        e.id = obj.value(QStringLiteral("id")).toString();
        e.date = obj.value(QStringLiteral("date")).toString();
        e.title = obj.value(QStringLiteral("title")).toString().trimmed();
        e.state = obj.value(QStringLiteral("state")).toString();
        if (e.state.isEmpty())
            e.state = stateForAccent(obj.value(QStringLiteral("color")).toString());
        const QJsonValue orderValue = obj.value(QStringLiteral("order"));
        e.order = orderValue.isDouble() ? orderValue.toInt() : index;
        if (e.id.isEmpty() || !validate(e.date, e.state).isEmpty())
            continue;
        loaded.push_back(e);
    }
    normalizeOrders(loaded);
    m_entries = loaded;
    return true;
}

bool StateService::migrateLegacy(const QString &legacyPath)
{
    QFile file(legacyPath);
    if (!file.open(QIODevice::ReadOnly))
        return true;
    const QByteArray raw = file.readAll();
    file.close();
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return true;
    const QJsonArray array = doc.object().value(QStringLiteral("events")).toArray();
    QVector<LegacyEntry> legacy;
    legacy.reserve(array.size());
    for (const QJsonValue &value : array) {
        if (!value.isObject())
            continue;
        const QJsonObject obj = value.toObject();
        LegacyEntry item;
        item.entry.id = obj.value(QStringLiteral("id")).toString();
        item.entry.date = obj.value(QStringLiteral("date")).toString();
        item.entry.title = obj.value(QStringLiteral("title")).toString().trimmed();
        item.entry.state = obj.value(QStringLiteral("state")).toString();
        if (item.entry.state.isEmpty())
            item.entry.state = stateForAccent(obj.value(QStringLiteral("color")).toString());
        item.start = obj.value(QStringLiteral("start")).toString();
        item.end = obj.value(QStringLiteral("end")).toString();
        if (item.entry.id.isEmpty() || !validate(item.entry.date, item.entry.state).isEmpty())
            continue;
        legacy.push_back(item);
    }
    std::sort(legacy.begin(), legacy.end(), [](const LegacyEntry &a, const LegacyEntry &b) {
        if (a.entry.date != b.entry.date)
            return a.entry.date < b.entry.date;
        if (a.start != b.start)
            return a.start < b.start;
        if (a.end != b.end)
            return a.end < b.end;
        return a.entry.id < b.entry.id;
    });
    QVector<Entry> migrated;
    migrated.reserve(legacy.size());
    QString date;
    int order = 0;
    for (const LegacyEntry &item : legacy) {
        Entry e = item.entry;
        if (e.date != date) {
            date = e.date;
            order = 0;
        }
        e.order = order++;
        migrated.push_back(e);
    }
    m_entries = migrated;
    // Persist the migrated store next to the legacy file (leaving the old file untouched).
    writeEntries(m_entries);
    return true;
}

bool StateService::writeEntries(const QVector<Entry> &list)
{
    QJsonArray array;
    for (const Entry &e : list) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), e.id);
        obj.insert(QStringLiteral("date"), e.date);
        obj.insert(QStringLiteral("title"), e.title);
        obj.insert(QStringLiteral("state"), e.state);
        obj.insert(QStringLiteral("order"), e.order);
        array.append(obj);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 3);
    root.insert(QStringLiteral("states"), array);

    QDir().mkpath(QFileInfo(m_filePath).absolutePath());
    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setError(QStringLiteral("无法写入状态文件"));
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        setError(QStringLiteral("无法保存状态文件"));
        return false;
    }
    return true;
}

bool StateService::commit(QVector<Entry> list)
{
    normalizeOrders(list);
    if (!writeEntries(list))
        return false;
    m_entries = list;
    m_lastError.clear();
    emit entriesChanged();
    return true;
}

bool StateService::addState(const QString &date, const QString &title, const QString &state)
{
    const QString error = validate(date, state);
    if (!error.isEmpty()) {
        setError(error);
        return false;
    }
    Entry e;
    e.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.date = date;
    e.title = title.trimmed();
    e.state = state;
    e.order = nextOrder(m_entries, date);
    QVector<Entry> next = m_entries;
    next.push_back(e);
    return commit(next);
}

bool StateService::updateState(const QString &id, const QString &date, const QString &title,
                               const QString &state)
{
    const QString error = validate(date, state);
    if (!error.isEmpty()) {
        setError(error);
        return false;
    }
    QVector<Entry> next = m_entries;
    bool found = false;
    for (Entry &e : next) {
        if (e.id == id) {
            if (e.date != date)
                e.order = nextOrder(m_entries, date, id);
            e.date = date;
            e.title = title.trimmed();
            e.state = state;
            found = true;
            break;
        }
    }
    if (!found) {
        setError(QStringLiteral("状态不存在"));
        return false;
    }
    return commit(next);
}

bool StateService::removeState(const QString &id)
{
    QVector<Entry> next;
    next.reserve(m_entries.size());
    bool found = false;
    for (const Entry &e : m_entries) {
        if (e.id == id) {
            found = true;
            continue;
        }
        next.push_back(e);
    }
    if (!found) {
        setError(QStringLiteral("状态不存在"));
        return false;
    }
    return commit(next);
}

bool StateService::moveState(const QString &id, int delta)
{
    if (delta != -1 && delta != 1) {
        setError(QStringLiteral("无效的移动方向"));
        return false;
    }
    QVector<Entry> next = m_entries;
    sortEntries(next);
    int index = -1;
    for (int i = 0; i < next.size(); ++i) {
        if (next.at(i).id == id) {
            index = i;
            break;
        }
    }
    if (index < 0) {
        setError(QStringLiteral("状态不存在"));
        return false;
    }
    const int target = index + delta;
    if (target < 0 || target >= next.size() || next.at(target).date != next.at(index).date) {
        setError(QStringLiteral("已经到达边界"));
        return false;
    }
    std::swap(next[index].order, next[target].order);
    return commit(next);
}

bool StateService::pinState(const QString &id)
{
    QVector<Entry> next = m_entries;
    sortEntries(next);
    int index = -1;
    int minOrder = 0;
    bool first = true;
    for (int i = 0; i < next.size(); ++i) {
        if (next.at(i).id == id)
            index = i;
    }
    if (index < 0) {
        setError(QStringLiteral("状态不存在"));
        return false;
    }
    const QString date = next.at(index).date;
    for (const Entry &e : next) {
        if (e.date != date)
            continue;
        if (first || e.order < minOrder) {
            minOrder = e.order;
            first = false;
        }
    }
    if (next.at(index).order <= minOrder) {
        setError(QStringLiteral("已经在顶部"));
        return false;
    }
    next[index].order = minOrder - 1;
    return commit(next);
}
