#pragma once

#include <QByteArray>
#include <QHash>
#include <QMutex>
#include <QPair>
#include <QString>
#include <QVector>

/// Windowed phone -> PC uploads (SPEC-INTEND §6), landing only in the inbox
/// (`awayReceiveDir`). A union of byte spans per upload session keeps retried
/// windows from counting twice; the part and its sidecar are kept under
/// `<inbox>/.intend-parts/` so a phone that reloads or a PC that restarts can
/// resume; the final name is chosen only once every byte is covered.
class IntendUploads
{
public:
    struct Result {
        int httpStatus = 200; // 200 | 400 | 404 | 409 | 413 | 422 | 500
        bool ok = true;
        QString code;
        QString error;
        bool done = false;
        bool first = false;
        bool known = true;
        qint64 received = 0;
        qint64 total = 0;
        QVector<QPair<qint64, qint64>> missing; // half-open [lo, hi)
        QString path; // final destination once landed
        QString name; // final (conflict-renamed) file name once landed
        // Landing details for the HTTP layer (audit + session line).
        QString landedName;
        QString landedPath;
        QString landedSessionId;
        qint64 landedSize = 0;
    };

    explicit IntendUploads(const QString &inboxDir = QString());

    void setInboxDir(const QString &dir);
    QString inboxDir() const;

    /// Drops in-memory sessions idle beyond 30 min and deletes parts older than 7 days.
    void sweep(qint64 nowMs);

    Result status(const QString &sid, qint64 nowMs);
    Result handleWindow(const QString &sid, qint64 offset, qint64 total,
                        const QString &filenameHeader, const QByteArray &body,
                        const QString &sha256Header, const QString &sessionIdHeader,
                        qint64 nowMs);

private:
    struct Spans {
        QVector<QPair<qint64, qint64>> parts; // sorted, disjoint, half-open

        void add(qint64 start, qint64 end);
        qint64 bytes() const;
        bool covers(qint64 start, qint64 end) const;
        QVector<QPair<qint64, qint64>> gaps(qint64 start, qint64 end) const;
    };

    struct Session {
        QString sid;
        QString name;
        qint64 total = 0;
        Spans spans;
        QString sessionId;
        QString sha256;
        qint64 createdAtMs = 0;
        qint64 lastTouchMs = 0;
    };

    QString partsDir() const;
    QString partPath(const QString &sid) const;
    QString sidecarPath(const QString &sid) const;
    void writeSidecar(const Session &session) const;
    bool loadSidecar(const QString &sid, Session *out) const;
    void removePartFiles(const QString &sid) const;
    Result fillStatus(Result result, const Session &session) const;
    Result errorResult(int status, const QString &code, const QString &message) const;
    void sweepDisk(qint64 nowMs);
    void sweepLocked(qint64 nowMs);

    mutable QMutex m_mutex;
    QString m_inboxDir;
    QHash<QString, Session> m_sessions;
    qint64 m_lastDiskSweepMs = 0;
};
