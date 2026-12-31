#include "core/RoutineService.h"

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

QString dayChar(int day)
{
    static const char *chars[] = {"", "一", "二", "三", "四", "五", "六", "日"};
    if (day < 1 || day > 7)
        return {};
    return QString::fromUtf8(chars[day]);
}

} // namespace

RoutineService::RoutineService(const QString &filePath, QObject *parent)
    : QObject(parent)
    , m_filePath(filePath.isEmpty()
                     ? QDir(Settings::configDir()).filePath(QStringLiteral("routines.json"))
                     : filePath)
{
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        tick(QDateTime::currentDateTime());
    });
    load();
    const QDateTime now = QDateTime::currentDateTime();
    m_lastTick = now;
    // Restore the persisted "last seen" watermark so a shutdown/sleep gap is
    // caught up on the first tick after launch. Ignore timestamps in the future
    // (clock rollback) and clamp the lookback window to a week.
    if (m_restoredLastSeen.isValid() && m_restoredLastSeen <= now) {
        const QDateTime earliest = now.addSecs(-kMaxLookbackSeconds);
        m_lastTick = m_restoredLastSeen < earliest ? earliest : m_restoredLastSeen;
    }
    m_restoredLastSeen = QDateTime();
    m_lastSeenWritten = m_lastTick;
}

void RoutineService::start()
{
    if (!m_timer.isActive())
        m_timer.start();
}

void RoutineService::stop()
{
    m_timer.stop();
    if (!m_lastTick.isValid())
        return;
    if (writeRoutines(m_routines))
        m_lastSeenWritten = m_lastTick;
}

bool RoutineService::isValidTime(const QString &time)
{
    int minutes = 0;
    return parseMinutes(time, minutes);
}

bool RoutineService::isValidRepeat(const QString &repeat)
{
    return repeat == QStringLiteral("once") || repeat == QStringLiteral("daily")
        || repeat == QStringLiteral("weekdays") || repeat == QStringLiteral("weekends")
        || repeat == QStringLiteral("custom") || repeat == QStringLiteral("memo");
}

QString RoutineService::repeatLabel(const QString &repeat, const QVector<int> &days)
{
    if (repeat == QStringLiteral("memo"))
        return QStringLiteral("随手");
    if (repeat == QStringLiteral("once"))
        return QStringLiteral("单次");
    if (repeat == QStringLiteral("daily"))
        return QStringLiteral("每天");
    if (repeat == QStringLiteral("weekdays"))
        return QStringLiteral("工作日");
    if (repeat == QStringLiteral("weekends"))
        return QStringLiteral("周末");
    QString suffix;
    for (int day : days)
        suffix += dayChar(day);
    return suffix.isEmpty() ? QStringLiteral("自定义") : QStringLiteral("周") + suffix;
}

QString RoutineService::resolveOnceDate(const QString &time, const QDateTime &now)
{
    int minutes = 0;
    if (!parseMinutes(time, minutes))
        return {};
    const QTime t(minutes / 60, minutes % 60);
    const QDateTime candidate(now.date(), t);
    return (candidate > now ? now.date() : now.date().addDays(1))
        .toString(QStringLiteral("yyyy-MM-dd"));
}

QVector<int> RoutineService::parseDays(const QVariantList &days)
{
    QVector<int> out;
    for (const QVariant &v : days) {
        const int day = v.toInt();
        if (day >= 1 && day <= 7 && !out.contains(day))
            out.push_back(day);
    }
    std::sort(out.begin(), out.end());
    return out;
}

QString RoutineService::validate(const QString &title, const QString &time, const QString &repeat,
                                 QString &date, QVector<int> &days, const QDateTime &now,
                                 bool completed, bool allowPast)
{
    if (title.trimmed().isEmpty())
        return QStringLiteral("请填写标题");
    if (!isValidRepeat(repeat))
        return QStringLiteral("类型无效");
    if (repeat == QStringLiteral("memo")) {
        date.clear();
        days.clear();
        return {};
    }
    if (!isValidTime(time))
        return QStringLiteral("时间格式应为 HH:mm");
    if (repeat == QStringLiteral("once")) {
        days.clear();
        if (date.isEmpty()) {
            date = resolveOnceDate(time, now);
        } else {
            if (date.size() != 10 || date.at(4) != QLatin1Char('-') || date.at(7) != QLatin1Char('-'))
                return QStringLiteral("日期格式应为 YYYY-MM-DD");
            const QDate d = QDate::fromString(date, QStringLiteral("yyyy-MM-dd"));
            if (!d.isValid() || d.toString(QStringLiteral("yyyy-MM-dd")) != date)
                return QStringLiteral("日期格式应为 YYYY-MM-DD");
        }
        int minutes = 0;
        parseMinutes(time, minutes);
        const QDateTime candidate(QDate::fromString(date, QStringLiteral("yyyy-MM-dd")),
                                  QTime(minutes / 60, minutes % 60));
        if (!completed && !allowPast && candidate <= now)
            return QStringLiteral("时间已过");
        return {};
    }
    date.clear();
    if (repeat == QStringLiteral("custom")) {
        if (days.isEmpty())
            return QStringLiteral("请选择至少一天");
    } else {
        days.clear();
    }
    return {};
}

void RoutineService::sortRoutines(QVector<Routine> &list)
{
    std::stable_sort(list.begin(), list.end(), [](const Routine &a, const Routine &b) {
        const bool am = a.repeat == QStringLiteral("memo");
        const bool bm = b.repeat == QStringLiteral("memo");
        if (am != bm)
            return !am; // timed reminders first, casual memos after
        if (am && bm)
            return false; // keep insertion order among memos
        if (a.time != b.time)
            return a.time < b.time;
        if (a.repeat == QStringLiteral("once") && b.repeat == QStringLiteral("once")
            && a.date != b.date) {
            return a.date < b.date;
        }
        return a.id < b.id;
    });
}

void RoutineService::setError(const QString &message)
{
    m_lastError = message;
}

QVariantList RoutineService::routines() const
{
    QVariantList out;
    const QString today = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
    for (const Routine &r : m_routines) {
        QVariantMap map;
        map.insert(QStringLiteral("id"), r.id);
        map.insert(QStringLiteral("title"), r.title);
        map.insert(QStringLiteral("time"), r.time);
        map.insert(QStringLiteral("repeat"), r.repeat);
        map.insert(QStringLiteral("date"), r.date);
        QVariantList dayList;
        for (int d : r.days)
            dayList.push_back(d);
        map.insert(QStringLiteral("days"), dayList);
        map.insert(QStringLiteral("repeatLabel"), repeatLabel(r.repeat, r.days));
        map.insert(QStringLiteral("completed"), r.completed);
        map.insert(QStringLiteral("completedAt"), r.completedAt);
        map.insert(QStringLiteral("lastDoneDate"), r.lastDoneDate);
        map.insert(QStringLiteral("lastTriggeredAt"), r.lastTriggeredAt);
        map.insert(QStringLiteral("snoozedUntil"), r.snoozedUntil);
        map.insert(QStringLiteral("skipNext"), r.skipNext);
        map.insert(QStringLiteral("missedAt"), r.missedAt);
        map.insert(QStringLiteral("doneToday"),
                   (r.repeat == QStringLiteral("once") || r.repeat == QStringLiteral("memo"))
                       ? r.completed
                       : (r.lastDoneDate == today));
        out.push_back(map);
    }
    return out;
}

QVariantList RoutineService::activeReminders() const
{
    QVariantList out;
    const QString today = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
    for (const Routine &r : m_routines) {
        const bool missed = !r.missedAt.isEmpty();
        if (r.repeat == QStringLiteral("memo") || (!missed && !m_activeIds.contains(r.id)))
            continue;
        const QString label = repeatLabel(r.repeat, r.days);
        QString body;
        if (missed) {
            const QDateTime missedTime = QDateTime::fromString(r.missedAt, Qt::ISODate);
            body = QStringLiteral("错过 · ")
                + (missedTime.isValid() ? missedTime.toString(QStringLiteral("MM-dd HH:mm"))
                                        : r.missedAt);
        } else {
            body = label + QStringLiteral(" · ") + r.time;
            if (r.repeat == QStringLiteral("once") && !r.date.isEmpty())
                body = label + QStringLiteral(" · ") + r.date + QStringLiteral(" ") + r.time;
        }
        QVariantMap map;
        map.insert(QStringLiteral("id"), r.id);
        map.insert(QStringLiteral("title"), r.title.isEmpty() ? QStringLiteral("提醒") : r.title);
        map.insert(QStringLiteral("time"), r.time);
        map.insert(QStringLiteral("repeat"), r.repeat);
        map.insert(QStringLiteral("repeatLabel"), label);
        map.insert(QStringLiteral("body"), body);
        map.insert(QStringLiteral("snoozedUntil"), r.snoozedUntil);
        map.insert(QStringLiteral("missed"), missed);
        map.insert(QStringLiteral("missedAt"), r.missedAt);
        map.insert(QStringLiteral("doneToday"),
                   r.repeat == QStringLiteral("once") ? r.completed : (r.lastDoneDate == today));
        out.push_back(map);
    }
    return out;
}

bool RoutineService::load()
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
    const QJsonArray array = doc.object().value(QStringLiteral("routines")).toArray();
    m_restoredLastSeen = QDateTime::fromString(
        doc.object().value(QStringLiteral("lastSeenAt")).toString(), Qt::ISODate);
    QVector<Routine> loaded;
    loaded.reserve(array.size());
    for (const QJsonValue &value : array) {
        if (!value.isObject())
            continue;
        const QJsonObject obj = value.toObject();
        Routine r;
        r.id = obj.value(QStringLiteral("id")).toString();
        r.title = obj.value(QStringLiteral("title")).toString().trimmed();
        r.time = obj.value(QStringLiteral("time")).toString();
        r.repeat = obj.value(QStringLiteral("repeat")).toString();
        r.date = obj.value(QStringLiteral("date")).toString();
        const QJsonArray dayArray = obj.value(QStringLiteral("days")).toArray();
        for (const QJsonValue &d : dayArray) {
            const int day = d.toInt();
            if (day >= 1 && day <= 7 && !r.days.contains(day))
                r.days.push_back(day);
        }
        std::sort(r.days.begin(), r.days.end());
        r.completed = obj.value(QStringLiteral("completed")).toBool();
        r.completedAt = obj.value(QStringLiteral("completedAt")).toString();
        r.lastDoneDate = obj.value(QStringLiteral("lastDoneDate")).toString();
        r.lastTriggeredAt = obj.value(QStringLiteral("lastTriggeredAt")).toString();
        r.snoozedUntil = obj.value(QStringLiteral("snoozedUntil")).toString();
        r.skipNext = obj.value(QStringLiteral("skipNext")).toBool();
        r.missedAt = obj.value(QStringLiteral("missedAt")).toString();
        if (!r.missedAt.isEmpty() && !QDateTime::fromString(r.missedAt, Qt::ISODate).isValid())
            r.missedAt.clear();
        if (r.repeat == QStringLiteral("once") || r.repeat == QStringLiteral("memo"))
            r.skipNext = false;
        if (r.id.isEmpty() || !isValidRepeat(r.repeat))
            continue;
        if (r.repeat != QStringLiteral("memo") && !isValidTime(r.time))
            continue;
        if (r.repeat == QStringLiteral("memo")) {
            r.time.clear();
            r.date.clear();
            r.days.clear();
            r.snoozedUntil.clear();
            r.missedAt.clear();
        }
        loaded.push_back(r);
    }
    sortRoutines(loaded);
    m_routines = loaded;
    // Clear active reminders that no longer point at a routine.
    QStringList cleaned;
    for (const Routine &r : m_routines) {
        if (m_activeIds.contains(r.id))
            cleaned.append(r.id);
    }
    m_activeIds = cleaned;
    return true;
}

bool RoutineService::writeRoutines(const QVector<Routine> &list)
{
    QJsonArray array;
    for (const Routine &r : list) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), r.id);
        obj.insert(QStringLiteral("title"), r.title);
        obj.insert(QStringLiteral("time"), r.time);
        obj.insert(QStringLiteral("repeat"), r.repeat);
        obj.insert(QStringLiteral("date"), r.date);
        QJsonArray days;
        for (int d : r.days)
            days.append(d);
        obj.insert(QStringLiteral("days"), days);
        obj.insert(QStringLiteral("completed"), r.completed);
        obj.insert(QStringLiteral("completedAt"), r.completedAt);
        obj.insert(QStringLiteral("lastDoneDate"), r.lastDoneDate);
        obj.insert(QStringLiteral("lastTriggeredAt"), r.lastTriggeredAt);
        obj.insert(QStringLiteral("snoozedUntil"), r.snoozedUntil);
        obj.insert(QStringLiteral("skipNext"), r.skipNext);
        obj.insert(QStringLiteral("missedAt"), r.missedAt);
        array.append(obj);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    if (m_lastTick.isValid())
        root.insert(QStringLiteral("lastSeenAt"), m_lastTick.toString(Qt::ISODate));
    root.insert(QStringLiteral("routines"), array);

    QDir().mkpath(QFileInfo(m_filePath).absolutePath());
    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setError(QStringLiteral("无法写入提醒文件"));
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        setError(QStringLiteral("无法保存提醒文件"));
        return false;
    }
    return true;
}

bool RoutineService::commit(QVector<Routine> list)
{
    sortRoutines(list);
    if (!writeRoutines(list))
        return false;
    m_routines = list;
    m_lastError.clear();
    emit routinesChanged();
    return true;
}

bool RoutineService::addRoutine(const QString &title, const QString &time, const QString &repeat,
                                const QString &date, const QVariantList &days, bool skipNext)
{
    QString resolvedDate = date.trimmed();
    QVector<int> parsedDays = parseDays(days);
    const QDateTime now = QDateTime::currentDateTime();
    const QString error = validate(title, time, repeat, resolvedDate, parsedDays, now, false,
                                   false);
    if (!error.isEmpty()) {
        setError(error);
        return false;
    }
    Routine r;
    r.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    r.title = title.trimmed();
    r.time = time;
    r.repeat = repeat;
    r.date = resolvedDate;
    r.days = parsedDays;
    r.skipNext = (repeat == QStringLiteral("once") || repeat == QStringLiteral("memo"))
        ? false : skipNext;
    QVector<Routine> next = m_routines;
    next.push_back(r);
    return commit(next);
}

bool RoutineService::updateRoutine(const QString &id, const QString &title, const QString &time,
                                   const QString &repeat, const QString &date,
                                   const QVariantList &days, bool skipNext)
{
    QVector<Routine> next = m_routines;
    int index = -1;
    for (int i = 0; i < next.size(); ++i) {
        if (next.at(i).id == id) {
            index = i;
            break;
        }
    }
    if (index < 0) {
        setError(QStringLiteral("提醒不存在"));
        return false;
    }
    Routine &r = next[index];
    QString resolvedDate = date.trimmed();
    QVector<int> parsedDays = parseDays(days);
    const QDateTime now = QDateTime::currentDateTime();
    const bool scheduleChanged = r.time != time || r.repeat != repeat || r.date != resolvedDate
        || r.days != parsedDays;
    // A missed once reminder keeps its past schedule when renamed; any actual
    // reschedule still has to point at a future time.
    const bool allowPast = !r.missedAt.isEmpty() && !scheduleChanged;
    const QString error = validate(title, time, repeat, resolvedDate, parsedDays, now,
                                   r.completed, allowPast);
    if (!error.isEmpty()) {
        setError(error);
        return false;
    }
    const bool wasMemo = r.repeat == QStringLiteral("memo");
    const bool isMemo = repeat == QStringLiteral("memo");
    r.title = title.trimmed();
    r.time = time;
    r.repeat = repeat;
    r.date = resolvedDate;
    r.days = parsedDays;
    r.skipNext = (repeat == QStringLiteral("once") || isMemo) ? false : skipNext;
    if (wasMemo != isMemo) {
        r.completed = false;
        r.completedAt.clear();
        r.lastDoneDate.clear();
    }
    if (scheduleChanged) {
        r.snoozedUntil.clear();
        r.lastTriggeredAt.clear();
        r.missedAt.clear();
    }
    return commit(next);
}

bool RoutineService::removeRoutine(const QString &id)
{
    QVector<Routine> next;
    next.reserve(m_routines.size());
    bool found = false;
    for (const Routine &r : m_routines) {
        if (r.id == id) {
            found = true;
            clearActive(id);
            continue;
        }
        next.push_back(r);
    }
    if (!found) {
        setError(QStringLiteral("提醒不存在"));
        return false;
    }
    const bool ok = commit(next);
    if (ok)
        emit remindersChanged();
    return ok;
}

void RoutineService::clearActive(const QString &id)
{
    m_activeIds.removeAll(id);
}

bool RoutineService::setRoutineDone(const QString &id, bool done)
{
    QVector<Routine> next = m_routines;
    int index = -1;
    for (int i = 0; i < next.size(); ++i) {
        if (next.at(i).id == id) {
            index = i;
            break;
        }
    }
    if (index < 0) {
        setError(QStringLiteral("提醒不存在"));
        return false;
    }
    Routine &r = next[index];
    const QString today = (m_lastTick.isValid() ? m_lastTick.date() : QDate::currentDate())
                              .toString(QStringLiteral("yyyy-MM-dd"));
    if (r.repeat == QStringLiteral("once") || r.repeat == QStringLiteral("memo")) {
        r.completed = done;
        r.completedAt = done ? QDateTime::currentDateTime().toString(Qt::ISODate) : QString();
    } else {
        r.lastDoneDate = done ? today : QString();
    }
    if (done) {
        r.snoozedUntil.clear();
        r.missedAt.clear();
    }
    const bool ok = commit(next);
    if (ok) {
        if (done)
            clearActive(id);
        emit remindersChanged();
    }
    return ok;
}

bool RoutineService::completeReminder(const QString &id)
{
    return setRoutineDone(id, true);
}

bool RoutineService::snoozeReminder(const QString &id, int minutes)
{
    const int clamped = qBound(1, minutes, 120);
    QVector<Routine> next = m_routines;
    int index = -1;
    for (int i = 0; i < next.size(); ++i) {
        if (next.at(i).id == id) {
            index = i;
            break;
        }
    }
    if (index < 0) {
        setError(QStringLiteral("提醒不存在"));
        return false;
    }
    Routine &r = next[index];
    r.snoozedUntil = QDateTime::currentDateTime().addSecs(clamped * 60).toString(Qt::ISODate);
    r.missedAt.clear();
    const bool ok = commit(next);
    if (ok) {
        clearActive(id);
        emit remindersChanged();
    }
    return ok;
}

bool RoutineService::skipNextReminder(const QString &id)
{
    QVector<Routine> next = m_routines;
    int index = -1;
    for (int i = 0; i < next.size(); ++i) {
        if (next.at(i).id == id) {
            index = i;
            break;
        }
    }
    if (index < 0) {
        setError(QStringLiteral("提醒不存在"));
        return false;
    }
    Routine &r = next[index];
    if (r.repeat == QStringLiteral("once") || r.repeat == QStringLiteral("memo")) {
        setError(QStringLiteral("该提醒不支持下次别叫我"));
        return false;
    }
    r.skipNext = true;
    r.missedAt.clear();
    const bool ok = commit(next);
    if (ok) {
        clearActive(id);
        emit remindersChanged();
    }
    return ok;
}

bool RoutineService::dismissMissed(const QString &id)
{
    QVector<Routine> next = m_routines;
    int index = -1;
    for (int i = 0; i < next.size(); ++i) {
        if (next.at(i).id == id) {
            index = i;
            break;
        }
    }
    if (index < 0) {
        setError(QStringLiteral("提醒不存在"));
        return false;
    }
    Routine &r = next[index];
    if (r.missedAt.isEmpty()) {
        setError(QStringLiteral("没有错过的提醒"));
        return false;
    }
    r.missedAt.clear();
    const QDateTime now = m_lastTick.isValid() ? m_lastTick : QDateTime::currentDateTime();
    r.lastTriggeredAt = now.toString(Qt::ISODate);
    const bool ok = commit(next);
    if (ok) {
        clearActive(id);
        emit remindersChanged();
    }
    return ok;
}

bool RoutineService::matchesDay(const Routine &r, const QDate &date)
{
    const int dow = date.dayOfWeek(); // 1 = Monday .. 7 = Sunday
    if (r.repeat == QStringLiteral("daily"))
        return true;
    if (r.repeat == QStringLiteral("weekdays"))
        return dow >= 1 && dow <= 5;
    if (r.repeat == QStringLiteral("weekends"))
        return dow >= 6;
    if (r.repeat == QStringLiteral("custom"))
        return r.days.contains(dow);
    return false;
}

QDateTime RoutineService::occurrenceOn(const Routine &r, const QDate &date)
{
    if (r.repeat == QStringLiteral("memo") || !isValidTime(r.time))
        return {};
    if (r.repeat == QStringLiteral("once")) {
        if (r.date.isEmpty() || date.toString(QStringLiteral("yyyy-MM-dd")) != r.date)
            return {};
        if (r.completed)
            return {};
    } else {
        if (!matchesDay(r, date))
            return {};
    }
    int minutes = 0;
    parseMinutes(r.time, minutes);
    return QDateTime(date, QTime(minutes / 60, minutes % 60));
}

bool RoutineService::alreadyTriggered(const Routine &r, const QDateTime &candidate)
{
    if (r.lastTriggeredAt.isEmpty())
        return false;
    const QDateTime last = QDateTime::fromString(r.lastTriggeredAt, Qt::ISODate);
    if (!last.isValid())
        return false;
    return last.date() == candidate.date() && last.time().hour() == candidate.time().hour()
        && last.time().minute() == candidate.time().minute();
}

QVector<QDateTime> RoutineService::occurrencesInWindow(const Routine &r, const QDateTime &from,
                                                      const QDateTime &now)
{
    QVector<QDateTime> out;
    if (r.repeat == QStringLiteral("memo") || !isValidTime(r.time))
        return out;
    if (r.repeat == QStringLiteral("once") && r.completed)
        return out;
    QDate day = from.date();
    const QDate endDay = now.date();
    int guard = 0;
    while (day <= endDay && guard++ < 14) {
        const QDateTime c = occurrenceOn(r, day);
        if (c.isValid() && c > from && c <= now && !alreadyTriggered(r, c))
            out.push_back(c);
        day = day.addDays(1);
    }
    return out;
}

void RoutineService::fire(Routine &r, const QDateTime &now)
{
    if (!m_activeIds.contains(r.id))
        m_activeIds.append(r.id);
    r.missedAt.clear();
    r.lastTriggeredAt = now.toString(Qt::ISODate);
}

void RoutineService::tick(const QDateTime &now)
{
    if (!now.isValid())
        return;
    if (!m_lastTick.isValid()) {
        m_lastTick = now;
        return;
    }
    const qint64 gapSeconds = m_lastTick.secsTo(now);
    // Any gap past the 60s firing window needs catch-up; gaps past 10 minutes
    // mean Tender was shut down or suspended, so missed occurrences are marked
    // as "missed" (surfaced in the notification center) instead of firing.
    const bool catchUp = gapSeconds > kShortCatchupSeconds;
    const bool offlineGap = gapSeconds > kOfflineGapSeconds;
    const QDateTime catchFrom = gapSeconds > kMaxLookbackSeconds
        ? now.addSecs(-kMaxLookbackSeconds)
        : m_lastTick;
    QVector<Routine> next = m_routines;
    bool dataChanged = false;
    bool activeChanged = false;
    bool fired = false;
    const QString today = now.date().toString(QStringLiteral("yyyy-MM-dd"));

    for (Routine &r : next) {
        if (r.repeat == QStringLiteral("memo"))
            continue;
        // Completion semantics: once routines stop after completion; recurring
        // routines skip the occurrence already done today.
        if (r.repeat == QStringLiteral("once") && r.completed)
            continue;
        if (r.repeat != QStringLiteral("once") && r.lastDoneDate == today)
            continue;

        if (!r.snoozedUntil.isEmpty()) {
            const QDateTime snoozed = QDateTime::fromString(r.snoozedUntil, Qt::ISODate);
            if (!snoozed.isValid()) {
                r.snoozedUntil.clear();
                dataChanged = true;
            } else if (now >= snoozed) {
                r.snoozedUntil.clear();
                dataChanged = true;
                if (r.skipNext && r.repeat != QStringLiteral("once")) {
                    r.skipNext = false;
                    r.missedAt.clear();
                    r.lastTriggeredAt = now.toString(Qt::ISODate);
                } else if (offlineGap) {
                    r.missedAt = snoozed.toString(Qt::ISODate);
                    r.lastTriggeredAt = now.toString(Qt::ISODate);
                    activeChanged = true;
                } else {
                    fire(r, now);
                    activeChanged = true;
                    fired = true;
                }
            }
            continue;
        }

        bool due = false;
        // Normal tick window: fire when the scheduled minute is within the last 60 seconds.
        const QDateTime candidate = occurrenceOn(r, now.date());
        if (candidate.isValid() && candidate <= now && candidate.secsTo(now) < 60
            && !alreadyTriggered(r, candidate)) {
            due = true;
        }
        // Wake/resume catch-up: occurrences that fell inside the tick gap.
        bool missed = false;
        QDateTime missedOccurrence;
        if (!due && catchUp) {
            QVector<QDateTime> occurrences = occurrencesInWindow(r, catchFrom, now);
            if (r.skipNext && r.repeat != QStringLiteral("once") && !occurrences.isEmpty()) {
                // "下次别叫我": consume the skip on the earliest missed occurrence.
                occurrences.removeFirst();
                r.skipNext = false;
                r.missedAt.clear();
                r.lastTriggeredAt = now.toString(Qt::ISODate);
                dataChanged = true;
            }
            if (!occurrences.isEmpty()) {
                if (offlineGap) {
                    missed = true;
                    missedOccurrence = occurrences.last();
                } else {
                    due = true;
                }
            }
        }
        if (missed) {
            r.missedAt = missedOccurrence.toString(Qt::ISODate);
            r.lastTriggeredAt = now.toString(Qt::ISODate);
            dataChanged = true;
            activeChanged = true;
        } else if (due) {
            if (r.skipNext && r.repeat != QStringLiteral("once")) {
                // "下次别叫我": consume the skip on this occurrence, stay silent,
                // and let the following occurrence resume normally.
                r.skipNext = false;
                r.missedAt.clear();
                r.lastTriggeredAt = now.toString(Qt::ISODate);
                dataChanged = true;
            } else {
                fire(r, now);
                dataChanged = true;
                activeChanged = true;
                fired = true;
            }
        }
    }

    const QDateTime previousTick = m_lastTick;
    m_lastTick = now;
    if (dataChanged) {
        if (!writeRoutines(next)) {
            // Keep the old watermark so the next tick retries the catch-up.
            m_lastTick = previousTick;
            return;
        }
        m_routines = next;
        m_lastError.clear();
        m_lastSeenWritten = now;
        emit routinesChanged();
    } else {
        // Heartbeat at minute granularity so a crash/power loss still leaves a
        // usable watermark for the next launch.
        const bool minuteChanged = !m_lastSeenWritten.isValid()
            || m_lastSeenWritten.date() != now.date()
            || m_lastSeenWritten.time().hour() != now.time().hour()
            || m_lastSeenWritten.time().minute() != now.time().minute();
        if (minuteChanged && writeRoutines(m_routines)) {
            m_lastError.clear();
            m_lastSeenWritten = now;
        }
    }
    if (activeChanged)
        emit remindersChanged();
    if (fired)
        emit reminderTriggered();
}
