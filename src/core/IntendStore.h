#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVector>

/// Persistence for the InTend phone bridge:
/// - <configDir>/inten.json (token, enable switch, lastPhoneSeen; unknown
///   fields preserved; corrupt file moved to inten.json.bak-<ts>)
/// - <configDir>/inten-tickets.json (Agent send_files tickets, 24h TTL)
/// - <configDir>/inten-audit.jsonl (append-only, never token/file/message text)
///
/// Every operation reloads under an internal mutex (HTTP worker threads and
/// the GUI thread share the same files).
struct IntendTicket {
    QString id;
    QString sessionId;
    QString messageId;
    QString name;
    QString path;
    QString sha256; // empty until the background hash finishes
    bool sha256Ready = false;
    qint64 size = 0;
    QString createdAt;
    QString expiresAt;
    QString downloadedAt;
    QString status; // "pending" | "downloaded"

    bool isExpired(qint64 nowMs) const;
    QJsonObject toJson() const;
    static IntendTicket fromJson(const QJsonObject &object);
};

class IntendStore
{
public:
    explicit IntendStore(const QString &configDir = QString());

    QString configDir() const { return m_dir; }
    QString configPath() const;
    QString ticketsPath() const;
    QString auditPath() const;

    // ---- inten.json ----
    bool enabled() const;
    bool setEnabled(bool enabled);
    QString token() const;
    /// Returns the stored token, generating and persisting one when missing.
    QString ensureToken();
    /// Generates a new token (old one immediately stops matching) and audits
    /// op=token_reset. Returns false when persistence failed.
    bool rotateToken(QString *newToken = nullptr);
    QString lastPhoneSeen() const;
    QString lastPhoneName() const;
    /// Updates lastPhoneSeen (and lastPhoneName when `phoneName` is non-empty).
    bool recordPhoneSeen(const QString &phoneName = QString());
    /// SPEC §1.3: paired phone = inten.enabled && lastPhoneSeen non-empty.
    bool hasPairedPhone() const;
    quint16 port() const;

    // ---- tickets ----
    QVector<IntendTicket> tickets() const;
    IntendTicket createTicket(const QString &sessionId, const QString &messageId,
                              const QString &path, QString *error = nullptr);
    bool setTicketSha256(const QString &id, const QString &sha256);
    bool findTicket(const QString &id, IntendTicket *out, bool *expired = nullptr) const;
    /// Marks downloadedAt once; returns true the first time.
    bool markTicketDownloaded(const QString &id);
    /// Drops tickets expired more than `kExpiredGraceMs` ago; returns removed count.
    int pruneTickets();

    // ---- audit (inten-audit.jsonl) ----
    bool appendAudit(const QJsonObject &entry);
    bool appendAudit(const QString &op, const QString &status, const QString &name = QString(),
                     const QString &path = QString(), qint64 bytes = -1,
                     const QString &range = QString(), const QString &error = QString());

    static QString isoNow();
    static qint64 parseIsoMs(const QString &iso);

private:
    QString m_dir;
    QJsonObject loadConfigObject(bool *corruptRebuilt = nullptr) const;
    bool saveConfigObject(QJsonObject object) const;
    QJsonObject loadTicketsRoot() const;
    bool saveTicketsRoot(const QJsonObject &root) const;

    QString m_configPath;
    QString m_ticketsPath;
    QString m_auditPath;
};
