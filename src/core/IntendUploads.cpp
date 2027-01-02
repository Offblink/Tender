#include "core/IntendUploads.h"

#include "core/IntendProtocol.h"
#include "core/NearbyProtocol.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>

#include <algorithm>

namespace {

bool isHex64(const QString &value)
{
    static const QRegularExpression re(QStringLiteral("^[0-9a-fA-F]{64}$"));
    return re.match(value).hasMatch();
}

QString decodeFileNameHeader(const QString &header)
{
    const QByteArray raw = header.toLatin1();
    return QUrl::fromPercentEncoding(raw);
}

QString sanitizeUploadName(const QString &decoded)
{
    QString base = decoded;
    const int slash = qMax(base.lastIndexOf(QLatin1Char('/')), base.lastIndexOf(QLatin1Char('\\')));
    if (slash >= 0)
        base = base.mid(slash + 1);
    return NearbyProtocol::sanitizeFileName(base);
}

} // namespace

void IntendUploads::Spans::add(qint64 start, qint64 end)
{
    if (end <= start)
        return;
    qint64 lo = start;
    qint64 hi = end;
    QVector<QPair<qint64, qint64>> kept;
    kept.reserve(parts.size() + 1);
    for (const auto &span : parts) {
        if (span.second < lo || span.first > hi) {
            kept.push_back(span);
            continue;
        }
        lo = qMin(lo, span.first);
        hi = qMax(hi, span.second);
    }
    kept.push_back({lo, hi});
    std::sort(kept.begin(), kept.end());
    parts = kept;
}

qint64 IntendUploads::Spans::bytes() const
{
    qint64 total = 0;
    for (const auto &span : parts)
        total += span.second - span.first;
    return total;
}

bool IntendUploads::Spans::covers(qint64 start, qint64 end) const
{
    qint64 at = start;
    for (const auto &span : parts) {
        if (span.second <= at)
            continue;
        if (span.first > at)
            return false;
        at = span.second;
        if (at >= end)
            return true;
    }
    return at >= end;
}

QVector<QPair<qint64, qint64>> IntendUploads::Spans::gaps(qint64 start, qint64 end) const
{
    QVector<QPair<qint64, qint64>> out;
    qint64 at = start;
    for (const auto &span : parts) {
        if (span.second <= at)
            continue;
        if (span.first >= end)
            break;
        if (span.first > at)
            out.push_back({at, qMin(span.first, end)});
        at = qMax(at, span.second);
        if (at >= end)
            break;
    }
    if (at < end)
        out.push_back({at, end});
    return out;
}

IntendUploads::IntendUploads(const QString &inboxDir)
    : m_inboxDir(inboxDir)
{
}

void IntendUploads::setInboxDir(const QString &dir)
{
    QMutexLocker lock(&m_mutex);
    m_inboxDir = dir;
}

QString IntendUploads::inboxDir() const
{
    QMutexLocker lock(&m_mutex);
    return m_inboxDir;
}

QString IntendUploads::partsDir() const
{
    return QDir(m_inboxDir).filePath(QString::fromLatin1(IntendProtocol::kPartsDirName));
}

QString IntendUploads::partPath(const QString &sid) const
{
    return QDir(partsDir()).filePath(sid + QStringLiteral(".part"));
}

QString IntendUploads::sidecarPath(const QString &sid) const
{
    return QDir(partsDir()).filePath(sid + QStringLiteral(".json"));
}

IntendUploads::Result IntendUploads::errorResult(int status, const QString &code,
                                                 const QString &message) const
{
    Result result;
    result.httpStatus = status;
    result.ok = false;
    result.code = code;
    result.error = message;
    return result;
}

IntendUploads::Result IntendUploads::fillStatus(Result result, const Session &session) const
{
    result.ok = true;
    result.known = true;
    result.total = session.total;
    result.received = session.spans.bytes();
    result.missing = session.spans.gaps(0, session.total);
    result.done = false;
    return result;
}

void IntendUploads::writeSidecar(const Session &session) const
{
    QDir().mkpath(partsDir());
    QJsonObject root;
    root.insert(QStringLiteral("v"), 1);
    root.insert(QStringLiteral("sid"), session.sid);
    root.insert(QStringLiteral("name"), session.name);
    root.insert(QStringLiteral("total"), double(session.total));
    root.insert(QStringLiteral("sha256"), session.sha256.isEmpty() ? QJsonValue() : QJsonValue(session.sha256));
    root.insert(QStringLiteral("sessionId"),
                session.sessionId.isEmpty() ? QJsonValue() : QJsonValue(session.sessionId));
    root.insert(QStringLiteral("createdAt"),
                QDateTime::fromMSecsSinceEpoch(session.createdAtMs, QTimeZone::UTC).toString(Qt::ISODate));
    QJsonArray ranges;
    for (const auto &span : session.spans.parts)
        ranges.append(QJsonArray{double(span.first), double(span.second)});
    root.insert(QStringLiteral("ranges"), ranges);
    QSaveFile file(sidecarPath(session.sid));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return;
    }
    file.commit();
}

bool IntendUploads::loadSidecar(const QString &sid, Session *out) const
{
    QFile file(sidecarPath(sid));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray bytes = file.readAll();
    file.close();
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("sid")).toString() != sid)
        return false;
    Session session;
    session.sid = sid;
    session.name = root.value(QStringLiteral("name")).toString();
    session.total = qint64(root.value(QStringLiteral("total")).toDouble(0));
    if (session.name.isEmpty() || session.total <= 0)
        return false;
    session.sha256 = root.value(QStringLiteral("sha256")).toString();
    session.sessionId = root.value(QStringLiteral("sessionId")).toString();
    const QDateTime created = QDateTime::fromString(root.value(QStringLiteral("createdAt")).toString(),
                                                    Qt::ISODate);
    session.createdAtMs = created.isValid() ? created.toMSecsSinceEpoch()
                                             : QFileInfo(sidecarPath(sid)).lastModified().toMSecsSinceEpoch();
    // Clamp recorded ranges to the bytes actually on disk: a truncated part
    // (or a lost file) must never claim bytes that are not there.
    const qint64 partSize = QFileInfo(partPath(sid)).exists() ? QFileInfo(partPath(sid)).size() : 0;
    for (const QJsonValue &value : root.value(QStringLiteral("ranges")).toArray()) {
        const QJsonArray pair = value.toArray();
        if (pair.size() != 2)
            continue;
        qint64 first = qint64(pair.at(0).toDouble(0));
        qint64 last = qint64(pair.at(1).toDouble(0));
        if (first < 0)
            first = 0;
        if (last > session.total)
            last = session.total;
        if (first >= last)
            continue;
        if (partSize <= 0)
            continue;
        if (first >= partSize)
            continue;
        if (last > partSize)
            last = partSize;
        session.spans.add(first, last);
    }
    if (out)
        *out = session;
    return true;
}

void IntendUploads::removePartFiles(const QString &sid) const
{
    QFile::remove(partPath(sid));
    QFile::remove(sidecarPath(sid));
}

void IntendUploads::sweepDisk(qint64 nowMs)
{
    const QDir dir(partsDir());
    if (!dir.exists())
        return;
    const qint64 cutoff = nowMs - IntendProtocol::kPartTtlMs;
    const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    QSet<QString> sidecarSids;
    for (const QFileInfo &info : entries) {
        const QString suffix = info.suffix().toLower();
        if (suffix == QLatin1String("json")) {
            const QString sid = info.completeBaseName();
            sidecarSids.insert(sid);
            Session loaded;
            qint64 createdMs = info.lastModified().toMSecsSinceEpoch();
            if (loadSidecar(sid, &loaded))
                createdMs = loaded.createdAtMs;
            if (nowMs - createdMs >= IntendProtocol::kPartTtlMs && createdMs < cutoff) {
                QFile::remove(partPath(sid));
                QFile::remove(info.absoluteFilePath());
                sidecarSids.remove(sid);
            }
        }
    }
    for (const QFileInfo &info : entries) {
        if (info.suffix().toLower() != QLatin1String("part"))
            continue;
        const QString sid = info.completeBaseName();
        if (sidecarSids.contains(sid))
            continue;
        if (info.lastModified().toMSecsSinceEpoch() < cutoff)
            QFile::remove(info.absoluteFilePath());
    }
}

void IntendUploads::sweepLocked(qint64 nowMs)
{
    const qint64 memoryCutoff = nowMs - IntendProtocol::kUploadSessionTtlMs;
    for (auto it = m_sessions.begin(); it != m_sessions.end();) {
        if (it.value().lastTouchMs < memoryCutoff)
            it = m_sessions.erase(it);
        else
            ++it;
    }
    if (m_lastDiskSweepMs == 0 || nowMs - m_lastDiskSweepMs >= 60 * 1000) {
        m_lastDiskSweepMs = nowMs;
        sweepDisk(nowMs);
    }
}

void IntendUploads::sweep(qint64 nowMs)
{
    QMutexLocker lock(&m_mutex);
    sweepLocked(nowMs);
}

IntendUploads::Result IntendUploads::status(const QString &sid, qint64 nowMs)
{
    if (!IntendProtocol::isValidSid(sid))
        return errorResult(400, QStringLiteral("invalid_sid"), QStringLiteral("invalid sid"));
    QMutexLocker lock(&m_mutex);
    sweepLocked(nowMs);
    auto it = m_sessions.find(sid);
    Session session;
    if (it != m_sessions.end()) {
        session = it.value();
        session.lastTouchMs = nowMs;
        it.value() = session;
    } else {
        if (!loadSidecar(sid, &session) || !QFileInfo::exists(partPath(sid)))
            return errorResult(404, QStringLiteral("unknown_sid"), QStringLiteral("unknown upload session"));
        session.lastTouchMs = nowMs;
        m_sessions.insert(sid, session);
    }
    Result result;
    result.ok = true;
    result.known = true;
    result.done = false;
    result.total = session.total;
    result.received = session.spans.bytes();
    result.missing = session.spans.gaps(0, session.total);
    return result;
}

IntendUploads::Result IntendUploads::handleWindow(const QString &sid, qint64 offset, qint64 total,
                                                  const QString &filenameHeader,
                                                  const QByteArray &body,
                                                  const QString &sha256Header,
                                                  const QString &sessionIdHeader, qint64 nowMs)
{
    if (!IntendProtocol::isValidSid(sid))
        return errorResult(400, QStringLiteral("invalid_sid"), QStringLiteral("invalid sid"));
    const QString name = sanitizeUploadName(decodeFileNameHeader(filenameHeader));
    if (name.isEmpty())
        return errorResult(400, QStringLiteral("invalid_filename"), QStringLiteral("invalid filename"));
    const qint64 length = qint64(body.size());
    if (total <= 0 || offset < 0 || offset >= total || length <= 0 || offset + length > total)
        return errorResult(400, QStringLiteral("invalid_window"), QStringLiteral("invalid window"));
    if (quint64(length) > IntendProtocol::kUploadMaxWindow)
        return errorResult(413, QStringLiteral("window_too_large"), QStringLiteral("window too large"));
    const QString declaredSha = sha256Header.trimmed().toLower();
    if (!declaredSha.isEmpty() && !isHex64(declaredSha))
        return errorResult(400, QStringLiteral("invalid_sha256"), QStringLiteral("invalid sha256 header"));
    QString sessionId = sessionIdHeader.trimmed();
    if (sessionId.size() > 64)
        sessionId.clear();

    QMutexLocker lock(&m_mutex);
    sweepLocked(nowMs);
    Session session;
    auto it = m_sessions.find(sid);
    if (it != m_sessions.end()) {
        session = it.value();
        if (session.name != name || session.total != total)
            return errorResult(409, QStringLiteral("sid_mismatch"),
                               QStringLiteral("sid already used for a different upload"));
    } else {
        Session restored;
        if (loadSidecar(sid, &restored)) {
            if (restored.name != name || restored.total != total)
                return errorResult(409, QStringLiteral("sid_mismatch"),
                                   QStringLiteral("sid already used for a different upload"));
            session = restored;
            if (!QFileInfo::exists(partPath(sid)))
                session.spans.parts.clear();
        } else {
            removePartFiles(sid); // stray part from an unrelated upload
            session.sid = sid;
            session.name = name;
            session.total = total;
            session.createdAtMs = nowMs;
        }
        m_sessions.insert(sid, session);
        it = m_sessions.find(sid);
    }
    if (!declaredSha.isEmpty() && !session.sha256.isEmpty() && declaredSha != session.sha256) {
        // A later window declared a different digest for the same upload.
        return errorResult(400, QStringLiteral("sha256_mismatch_declared"),
                           QStringLiteral("sha256 differs from earlier windows"));
    }
    if (!declaredSha.isEmpty() && session.sha256.isEmpty()) {
        session.sha256 = declaredSha;
        it.value().sha256 = declaredSha;
    }
    if (!sessionId.isEmpty() && session.sessionId.isEmpty()) {
        session.sessionId = sessionId;
        it.value().sessionId = sessionId;
    }
    session.lastTouchMs = nowMs;
    it.value().lastTouchMs = nowMs;

    QDir().mkpath(partsDir());
    const QString partFile = partPath(sid);
    {
        QFile file(partFile);
        if (!file.open(QIODevice::ReadWrite)) {
            return errorResult(500, QStringLiteral("io_error"),
                               QStringLiteral("cannot open upload part"));
        }
        if (!file.seek(offset) || file.write(body) != length) {
            return errorResult(500, QStringLiteral("io_error"),
                               QStringLiteral("cannot write upload window"));
        }
        file.flush();
        file.close();
    }
    session.spans.add(offset, offset + length);
    it.value().spans = session.spans;
    writeSidecar(session);

    const qint64 partSize = QFileInfo(partFile).size();
    const bool complete = partSize == total && session.spans.covers(0, total);
    if (!complete) {
        Result result = fillStatus(Result(), session);
        result.done = false;
        return result;
    }
    if (!session.sha256.isEmpty()) {
        QFile file(partFile);
        if (!file.open(QIODevice::ReadOnly))
            return errorResult(500, QStringLiteral("io_error"), QStringLiteral("cannot read upload part"));
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!hash.addData(&file)) {
            file.close();
            return errorResult(500, QStringLiteral("io_error"), QStringLiteral("cannot hash upload part"));
        }
        file.close();
        const QString actual = QString::fromLatin1(hash.result().toHex());
        if (actual != session.sha256) {
            removePartFiles(sid);
            m_sessions.remove(sid);
            return errorResult(422, QStringLiteral("sha256_mismatch"),
                               QStringLiteral("sha256 mismatch"));
        }
    }
    // Land only now: choose the final (never overwriting) name in the inbox
    // and atomically move the part into place.
    QDir().mkpath(m_inboxDir);
    const QString finalName = NearbyProtocol::keepBothName(m_inboxDir, session.name);
    const QString destPath = QDir(m_inboxDir).filePath(finalName);
    if (!QFile::rename(partFile, destPath)) {
        // Handles still open (or a transient lock): keep the part for the next
        // attempt and report no missing bytes.
        Result result;
        result.ok = true;
        result.known = true;
        result.done = false;
        result.total = session.total;
        result.received = session.total;
        result.missing.clear();
        return result;
    }
    QFile::remove(sidecarPath(sid));
    m_sessions.remove(sid);
    Result result;
    result.ok = true;
    result.known = true;
    result.done = true;
    result.first = true;
    result.total = session.total;
    result.received = session.total;
    result.path = destPath;
    result.name = finalName;
    result.landedName = finalName;
    result.landedPath = destPath;
    result.landedSessionId = session.sessionId;
    result.landedSize = session.total;
    return result;
}
