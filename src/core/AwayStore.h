#pragma once

#include "core/AwayProtocol.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QVector>

using AwayExchange = AwayProtocol::AwayExchange;
using AwayChatMessage = AwayProtocol::AwayChatMessage;
using AwayChatSession = AwayProtocol::AwayChatSession;

/// Persistence around <configDir>/away.json (exchanges + DPAPI-protected API
/// key) and the append-only <configDir>/away-audit.jsonl log.
///
/// - Unknown top-level and per-exchange JSON fields are preserved.
/// - Writes use a same-directory temporary file + atomic replace.
/// - A corrupt away.json is moved aside to away.json.bak-<timestamp> and
///   rebuilt empty.
/// - Exchanges are capped at AwayProtocol::kHistoryLimit (oldest evicted).
/// - API keys only exist as a DPAPI user-scope blob with description
///   "TenderAwayApiKey"; plaintext never touches away.json or audit files.
class AwayStore
{
public:
    explicit AwayStore(const QString &configDir = QString());

    QString configDir() const { return m_dir; }
    QString storePath() const;
    QString auditPath() const;
    QString backupDir() const;

    bool load(QString *warning = nullptr);
    bool save(QString *error = nullptr);

    // ---- API key (DPAPI) ----
    bool hasApiKey() const;
    bool setApiKey(const QString &key, QString *error = nullptr);
    void clearApiKey();
    QString apiKey(QString *error = nullptr) const;

    // ---- Exchange records ----
    const QVector<AwayExchange> &exchanges() const { return m_exchanges; }
    int exchangeCount() const { return m_exchanges.size(); }
    const AwayExchange *findExchange(const QString &id) const;
    bool upsertExchange(const AwayExchange &exchange);
    bool removeExchange(const QString &id);
    void clearExchanges();
    void enforceHistoryLimit(int limit = AwayProtocol::kHistoryLimit);

    /// Closes an exchange in place. When `summary` is empty, the deterministic
    /// fallback template is used. Caller saves when persistence is wanted.
    bool closeExchange(const QString &id, const QString &status,
                       const QString &summary = QString(),
                       const QString &closedAt = QString());
    /// Startup recovery: every `open` exchange becomes `interrupted` and gets
    /// a closedAt + fallback summary. Returns the number of exchanges changed.
    int markOpenExchangesInterrupted(const QString &closedAt = QString());

    // ---- Chat sessions (messenger) ----
    const QVector<AwayChatSession> &sessions() const { return m_sessions; }
    int sessionCount() const { return m_sessions.size(); }
    const AwayChatSession *findSession(const QString &id) const;
    AwayChatSession *findSessionMutable(const QString &id);
    bool upsertSession(const AwayChatSession &session);
    bool removeSession(const QString &id);
    int removeSessionsForPeer(const QString &peerDeviceId);
    void clearSessions();
    void enforceSessionLimit(int limit = 200);
    static QJsonObject chatSessionToJson(const AwayChatSession &session);
    static AwayChatSession chatSessionFromJson(const QJsonObject &object);
    static QJsonObject chatMessageToJson(const AwayChatMessage &message);
    static AwayChatMessage chatMessageFromJson(const QJsonObject &object);

    // ---- Audit log (JSON Lines) ----
    bool appendAudit(const QJsonObject &entry, QString *error = nullptr);
    bool appendAudit(const QString &peer, const QString &exchangeId, const QString &op,
                     const QString &path, bool ok, qint64 bytes = 0,
                     const QString &errorText = QString(), QString *error = nullptr);

    /// Safe status JSON for --away-probe (never contains the API key).
    QJsonObject probeJson() const;

    static QJsonObject exchangeToJson(const AwayExchange &exchange);
    static AwayExchange exchangeFromJson(const QJsonObject &object);

private:
    QString m_dir;
    QJsonObject m_rawRoot;
    QByteArray m_apiKeyProtected;
    QVector<AwayExchange> m_exchanges;
    QVector<AwayChatSession> m_sessions;
};
