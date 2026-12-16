#include "core/ScheduleService.h"

#include "core/MetroTokens.h"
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

bool parseMinutes(const QString &time, int &minutes)
{
    if (time.size() != 5 || time.at(2) != QLatin1Char(':'))
        return false;
    const QChar h0 = time.at(0);
    const QChar h1 = time.at(1);
    const QChar m0 = time.at(3);
    const QChar m1 = time.at(4);
    if (h0 < QLatin1Char('0') || h0 > QLatin1Char('9')
        || h1 < QLatin1Char('0') || h1 > QLatin1Char('9')
        || m0 < QLatin1Char('0') || m0 > QLatin1Char('9')
        || m1 < QLatin1Char('0') || m1 > QLatin1Char('9'))
        return false;
    const int hours = (h0.unicode() - '0') * 10 + (h1.unicode() - '0');
    const int mins = (m0.unicode() - '0') * 10 + (m1.unicode() - '0');
    if (hours > 23 || mins > 59)
        return false;
    minutes = hours * 60 + mins;
    return true;
}

} // namespace

ScheduleService::ScheduleService(const QString &filePath, QObject *parent)
    : QObject(parent)
    , m_filePath(filePath.isEmpty()
                     ? QDir(Settings::configDir()).filePath(QStringLiteral("schedules.json"))
                     : filePath)
{
    load();
}

bool ScheduleService::isValidDate(const QString &date)
{
    if (date.size() != 10 || date.at(4) != QLatin1Char('-') || date.at(7) != QLatin1Char('-'))
        return false;
    const QDate d = QDate::fromString(date, QStringLiteral("yyyy-MM-dd"));
    return d.isValid() && d.toString(QStringLiteral("yyyy-MM-dd")) == date;
}

bool ScheduleService::isValidTime(const QString &time)
{
    int minutes = 0;
    return parseMinutes(time, minutes);
}

const QVector<ScheduleService::StateToken> &ScheduleService::states()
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

bool ScheduleService::isValidState(const QString &state)
{
    if (state.isEmpty())
        return false;
    for (const StateToken &m : states()) {
        if (state == QLatin1String(m.name))
            return true;
    }
    return false;
}

QString ScheduleService::labelForState(const QString &state)
{
    for (const StateToken &m : states()) {
        if (state == QLatin1String(m.name))
            return QString::fromUtf8(m.label);
    }
    return {};
}

QString ScheduleService::accentForState(const QString &state)
{
    for (const StateToken &m : states()) {
        if (state == QLatin1String(m.name))
            return QString::fromLatin1(m.accent);
    }
    return QString::fromLatin1(states().first().accent);
}

QString ScheduleService::stateForAccent(const QString &accent)
{
    for (const StateToken &m : states()) {
        if (accent == QLatin1String(m.accent))
            return QString::fromLatin1(m.name);
    }
    return {};
}

QString ScheduleService::validate(const QString &date, const QString &start, const QString &end,
                                  const QString &state)
{
    if (!isValidDate(date))
        return QStringLiteral("日期格式应为 YYYY-MM-DD");
    int startMinutes = 0;
    int endMinutes = 0;
    if (!parseMinutes(start, startMinutes) || !parseMinutes(end, endMinutes))
        return QStringLiteral("时间格式应为 HH:mm");
    if (endMinutes <= startMinutes)
        return QStringLiteral("结束时间必须晚于开始时间");
    if (!isValidState(state))
        return QStringLiteral("状态无效");
    return {};
}

void ScheduleService::setError(const QString &message)
{
    m_lastError = message;
}

void ScheduleService::sortEvents(QVector<Event> &list)
{
    std::sort(list.begin(), list.end(), [](const Event &a, const Event &b) {
        if (a.date != b.date)
            return a.date < b.date;
        if (a.start != b.start)
            return a.start < b.start;
        if (a.end != b.end)
            return a.end < b.end;
        return a.id < b.id;
    });
}

QVariantList ScheduleService::events() const
{
    QVariantList out;
    out.reserve(m_events.size());
    for (const Event &e : m_events) {
        QVariantMap map;
        map.insert(QStringLiteral("id"), e.id);
        map.insert(QStringLiteral("date"), e.date);
        map.insert(QStringLiteral("start"), e.start);
        map.insert(QStringLiteral("end"), e.end);
        map.insert(QStringLiteral("title"), e.title);
        map.insert(QStringLiteral("state"), e.state);
        out.push_back(map);
    }
    return out;
}

bool ScheduleService::load()
{
    if (!QFile::exists(m_filePath))
        return true;
    QFile file(m_filePath);
    if (!file.open(QIODevice::ReadOnly))
        return true;
    const QByteArray raw = file.readAll();
    file.close();
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return true;
    const QJsonArray array = doc.object().value(QStringLiteral("events")).toArray();
    QVector<Event> loaded;
    loaded.reserve(array.size());
    for (const QJsonValue &value : array) {
        if (!value.isObject())
            continue;
        const QJsonObject obj = value.toObject();
        Event e;
        e.id = obj.value(QStringLiteral("id")).toString();
        e.date = obj.value(QStringLiteral("date")).toString();
        e.start = obj.value(QStringLiteral("start")).toString();
        e.end = obj.value(QStringLiteral("end")).toString();
        e.title = obj.value(QStringLiteral("title")).toString().trimmed();
        e.state = obj.value(QStringLiteral("state")).toString();
        if (e.state.isEmpty()) {
            // Legacy v1 entries stored an accent color name; map it to a state.
            e.state = stateForAccent(obj.value(QStringLiteral("color")).toString());
        }
        if (e.id.isEmpty() || !validate(e.date, e.start, e.end, e.state).isEmpty())
            continue;
        loaded.push_back(e);
    }
    sortEvents(loaded);
    m_events = loaded;
    return true;
}

bool ScheduleService::commit(QVector<Event> list)
{
    sortEvents(list);
    QJsonArray array;
    for (const Event &e : list) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), e.id);
        obj.insert(QStringLiteral("date"), e.date);
        obj.insert(QStringLiteral("start"), e.start);
        obj.insert(QStringLiteral("end"), e.end);
        obj.insert(QStringLiteral("title"), e.title);
        obj.insert(QStringLiteral("state"), e.state);
        array.append(obj);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 2);
    root.insert(QStringLiteral("events"), array);

    QDir().mkpath(QFileInfo(m_filePath).absolutePath());
    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setError(QStringLiteral("无法写入日程文件"));
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        setError(QStringLiteral("无法保存日程文件"));
        return false;
    }
    m_events = list;
    m_lastError.clear();
    emit eventsChanged();
    return true;
}

bool ScheduleService::addSchedule(const QString &date, const QString &start, const QString &end,
                                  const QString &title, const QString &state)
{
    const QString error = validate(date, start, end, state);
    if (!error.isEmpty()) {
        setError(error);
        return false;
    }
    Event e;
    e.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.date = date;
    e.start = start;
    e.end = end;
    e.title = title.trimmed();
    e.state = state;
    QVector<Event> next = m_events;
    next.push_back(e);
    return commit(next);
}

bool ScheduleService::updateSchedule(const QString &id, const QString &date, const QString &start,
                                     const QString &end, const QString &title, const QString &state)
{
    const QString error = validate(date, start, end, state);
    if (!error.isEmpty()) {
        setError(error);
        return false;
    }
    QVector<Event> next = m_events;
    bool found = false;
    for (Event &e : next) {
        if (e.id == id) {
            e.date = date;
            e.start = start;
            e.end = end;
            e.title = title.trimmed();
            e.state = state;
            found = true;
            break;
        }
    }
    if (!found) {
        setError(QStringLiteral("日程不存在"));
        return false;
    }
    return commit(next);
}

bool ScheduleService::removeSchedule(const QString &id)
{
    QVector<Event> next;
    next.reserve(m_events.size());
    bool found = false;
    for (const Event &e : m_events) {
        if (e.id == id) {
            found = true;
            continue;
        }
        next.push_back(e);
    }
    if (!found) {
        setError(QStringLiteral("日程不存在"));
        return false;
    }
    return commit(next);
}
