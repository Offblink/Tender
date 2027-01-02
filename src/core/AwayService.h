#pragma once

#include "core/AwayAgent.h"
#include "core/AwayProtocol.h"
#include "core/AwayStore.h"
#include "core/NearbyStore.h"
#include "core/Settings.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

/// GUI-thread facade for Tender "Away" mode plus headless CLI entry points
/// (--away-listen / --away-request / --away-probe). Worker threads own all
/// blocking TCP/UDP/session work; QML only sees queued property updates.
class AwayService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY stateChanged)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY stateChanged)
    Q_PROPERTY(QString apiUrl READ apiUrl WRITE setApiUrl NOTIFY configChanged)
    Q_PROPERTY(QString model READ model WRITE setModel NOTIFY configChanged)
    Q_PROPERTY(bool apiConfigured READ apiConfigured NOTIFY configChanged)
    Q_PROPERTY(bool apiKeySaved READ apiKeySaved NOTIFY configChanged)
    Q_PROPERTY(QString testStatus READ testStatus NOTIFY configChanged)
    Q_PROPERTY(bool testing READ testing NOTIFY configChanged)
    Q_PROPERTY(bool backupBeforeWrite READ backupBeforeWrite WRITE setBackupBeforeWrite NOTIFY configChanged)
    Q_PROPERTY(bool hotspotFallback READ hotspotFallback WRITE setHotspotFallback NOTIFY configChanged)
    Q_PROPERTY(bool hotspotActive READ hotspotActive NOTIFY stateChanged)
    Q_PROPERTY(QString hotspotSsid READ hotspotSsid NOTIFY stateChanged)
    Q_PROPERTY(QString receiveDir READ receiveDir WRITE setReceiveDir NOTIFY configChanged)
    Q_PROPERTY(QString lastPeerId READ lastPeerId WRITE setLastPeerId NOTIFY configChanged)
    Q_PROPERTY(QVariantList trustedPeers READ trustedPeers NOTIFY peersChanged)
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY sessionsChanged)
    /// In-progress local streaming reply: sessionId/messageId/text/reasoning/actions/at.
    Q_PROPERTY(QVariantMap liveReply READ liveReply NOTIFY liveReplyChanged)
    /// In-progress remote streaming reply (courier on the peer streaming
    /// `chatDelta` frames): sessionId/messageId/peerDeviceId/peerName/text/
    /// reasoning/actions/at. Empty map when idle.
    Q_PROPERTY(QVariantMap remoteLiveReply READ remoteLiveReply NOTIFY remoteLiveReplyChanged)
    Q_PROPERTY(QVariantList exchanges READ exchanges NOTIFY exchangesChanged)
    /// External navigation request: { sessionId, peerDeviceId, serial }.
    /// AwayPage consumes and clears it to jump straight into a conversation.
    Q_PROPERTY(QVariantMap openRequest READ openRequest NOTIFY openRequestChanged)
    Q_PROPERTY(QString lastSummary READ lastSummary NOTIFY exchangesChanged)
    Q_PROPERTY(int unread READ unread NOTIFY exchangesChanged)
    Q_PROPERTY(QString activePeer READ activePeer NOTIFY stateChanged)
    Q_PROPERTY(bool listening READ listening NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)

public:
    explicit AwayService(Settings *settings = nullptr, QObject *parent = nullptr);
    ~AwayService() override;

    void setLockChecker(std::function<bool()> checker) { m_lockChecker = std::move(checker); }
    /// Test seam: injects a fake LLM transport for courier/requester turns.
    void setTestLlmTransport(AwayLlmTransport transport) { m_testTransport = std::move(transport); }
    bool isLocked() const { return m_lockChecker && m_lockChecker(); }
    /// Returns true when the nearby-transfer module currently owns/uses the
    /// mobile hotspot, so Away must not start its own hotspot fallback.
    void setNearbyHotspotBusyChecker(std::function<bool()> checker)
    {
        m_nearbyBusyChecker = std::move(checker);
    }

    bool enabled() const;
    void setEnabled(bool value);
    QString state() const { return m_state; }
    QString statusText() const { return m_status; }
    QString error() const { return m_error; }
    QString notice() const { return m_notice; }
    QString apiUrl() const;
    void setApiUrl(const QString &value);
    QString model() const;
    void setModel(const QString &value);
    bool apiConfigured() const;
    bool apiKeySaved() const;
    QString testStatus() const { return m_testStatus; }
    bool testing() const { return m_testing.load(); }
    bool backupBeforeWrite() const;
    void setBackupBeforeWrite(bool value);
    bool hotspotFallback() const;
    void setHotspotFallback(bool value);
    bool hotspotActive() const { return m_hotspotActive; }
    QString hotspotSsid() const { return m_hotspotSsid; }
    QString receiveDir() const;
    void setReceiveDir(const QString &value);
    QString lastPeerId() const;
    void setLastPeerId(const QString &value);
    QVariantList trustedPeers() const;
    QVariantList sessions() const;
    QVariantMap liveReply() const { return m_liveReply; }
    QVariantMap remoteLiveReply() const { return m_remoteLiveReply; }
    QVariantList exchanges() const;
    QVariantMap openRequest() const { return m_openRequest; }
    QString lastSummary() const;
    int unread() const { return m_unread; }
    QString activePeer() const { return m_activePeer; }
    bool listening() const { return m_listening; }
    bool busy() const { return m_requestBusy.load(); }

    Q_INVOKABLE bool saveApiKey(const QString &key);
    Q_INVOKABLE void clearApiKey();
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE void clearHistoryForPeer(const QString &peerDeviceId);
    Q_INVOKABLE void markExchangeRead(const QString &exchangeId);
    /// Messenger send. `sessionId` empty starts a new session (returns its
    /// new id); an existing id appends to that session. Delivery is async.
    Q_INVOKABLE QString sendMessage(const QString &peerDeviceId, const QString &sessionId,
                                    const QString &text);
    Q_INVOKABLE void markSessionRead(const QString &sessionId);
    /// Session list actions (PC cards + phone HTTP bridge share these rules:
    /// never touch updatedAt, title trimmed and capped at 64 chars).
    Q_INVOKABLE bool setSessionFavorite(const QString &sessionId, bool favorite);
    Q_INVOKABLE bool renameSession(const QString &sessionId, const QString &title);
    Q_INVOKABLE bool deleteSession(const QString &sessionId);
    /// Ask AwayPage (currently loaded or loaded later) to open this session's
    /// chat detail view. Emits openRequestChanged; AwayPage clears it.
    Q_INVOKABLE void requestOpenSession(const QString &sessionId, const QString &peerDeviceId);
    Q_INVOKABLE void clearOpenRequest();
    Q_INVOKABLE void clearSessionsForPeer(const QString &peerDeviceId);
    Q_INVOKABLE void retryMessage(const QString &sessionId, const QString &messageId);
    /// Records an outgoing file message in the session and asks the nearby
    /// transfer service (via fileSendRequested) to deliver the files to the
    /// trusted peer. Returns the session id, or empty on failure.
    Q_INVOKABLE QString beginFileSend(const QString &peerDeviceId, const QString &sessionId,
                                      const QStringList &paths);
    Q_INVOKABLE void retryFileSend(const QString &sessionId, const QString &messageId);
    Q_INVOKABLE void sendRequest(const QString &peerIdOrName, const QString &text);
    Q_INVOKABLE void clearError();
    Q_INVOKABLE void clearNotice();
    Q_INVOKABLE void testConnection();
    Q_INVOKABLE void markRead();
    Q_INVOKABLE void stopAndCancel();
    Q_INVOKABLE void refresh();
    /// Markdown → Qt rich-text HTML for chat bubbles (theme colours are CSS hex).
    Q_INVOKABLE QString renderMarkdown(const QString &markdown, const QString &codeColor,
                                       const QString &codeBackground, const QString &quoteColor,
                                       const QString &linkColor) const;
    /// Single-line plain-text preview for chat list rows / start card.
    Q_INVOKABLE QString renderMarkdownPreview(const QString &markdown) const;
    void shutdown();

    // ---- InTend phone bridge (HTTP 47658, docs/SPEC-INTEND.md) ----
    // Thread-safe: called from IntendHttpServer connection threads. They
    // never touch QML properties directly; GUI updates go through queued
    // invokes (see emitChatUpdated / peerMessageReceived).
    QJsonObject intendPingJson();
    QJsonObject intendPeersJson();
    QJsonObject intendSessionsJson();
    /// `after` is the message count cursor (0 = all). Unknown/non-phone
    /// session yields {ok:false, code:"unknown_session"}.
    QJsonObject intendSessionJson(const QString &sessionId, int after);
    /// Body: {sessionId?, text, msgId?, phoneName?}. Reply:
    /// {ok:true, sessionId, messageId, courier} or {ok:false, code, error}.
    QJsonObject intendPostMessageJson(const QJsonObject &body);
    bool intendIsPhoneSession(const QString &sessionId);
    /// Tape poll for GET /events: {ok, known, events:[since...], active, done}.
    QJsonObject intendEventsPoll(const QString &sessionId, int since);
    /// POST /requests entry. {ok:true, jobId} or {ok:false, code:"busy"}.
    QJsonObject intendStartRequest(const QString &peer, const QString &text);
    /// Poll a relay request started by intendStartRequest.
    QJsonObject intendRequestPoll(const QString &jobId, int sinceStatus);
    /// POST /session/favorite: {id, favorite} -> {ok, id, favorite}.
    QJsonObject intendSetSessionFavoriteJson(const QJsonObject &body);
    /// POST /session/rename: {id, title} -> {ok, id, title} (trimmed, max 64; empty clears).
    QJsonObject intendSetSessionRenameJson(const QJsonObject &body);
    /// POST /session/delete: {id} -> {ok, id}; deletes the session and its messages.
    QJsonObject intendDeleteSessionJson(const QJsonObject &body);
    /// Records a completed ticket download into its source message transfers (once).
    void intendRecordTicketDownload(const QString &sessionId, const QString &messageId,
                                    const QString &name, qint64 size, const QString &sha256,
                                    const QString &path);

    /// Called by ShellController when a nearby send session finishes: updates
    /// the pending outgoing file message for `peerDeviceId` with the results.
    void finishFileSend(const QString &peerDeviceId, const QVariantList &results,
                        const QString &errorText = QString());
    /// Marks the pending outgoing file message failed (e.g. nearby disabled).
    void failFileSend(const QString &peerDeviceId, const QString &errorText);
    /// Called when a nearby receive session finishes: records the incoming
    /// files as a message in the peer's latest session (or a new session).
    void recordIncomingFiles(const QString &peerDeviceId, const QString &peerName,
                             const QVariantList &results);

    static QString defaultReceiveDir();
    static QJsonObject probeJson(Settings &settings);
    /// Restores a leftover nearby-hotspot-backup.json snapshot (crash recovery).
    static bool recoverHotspotBackup(NearbyStore &store, QString *error = nullptr);

    struct CliResult {
        bool ok = false;
        QString error;
        QJsonObject json;
    };
    static CliResult runListenCli(const QString &directory, int seconds,
                                  const QString &fakeLlmPath, const QString &outFile,
                                  quint16 port = AwayProtocol::kTcpPort,
                                  bool hotspotFallback = false);
    static CliResult runRequestCli(const QString &target, const QString &text,
                                   const QString &host, int seconds,
                                   const QString &fakeLlmPath, const QString &outFile,
                                   const QStringList &sendFiles = QStringList(),
                                   quint16 port = AwayProtocol::kTcpPort,
                                   bool preferHotspot = false);

signals:
    void stateChanged();
    void configChanged();
    void peersChanged();
    void sessionsChanged();
    void liveReplyChanged();
    void remoteLiveReplyChanged();
    void exchangesChanged();
    void openRequestChanged();
    /// A brand-new chat message from the trusted peer was stored (GUI thread).
    void peerMessageReceived(const QString &sessionId, const QString &messageId,
                             const QString &peerDeviceId, const QString &peerName,
                             const QString &text, const QString &via);
    /// Asks ShellController to hand the files to NearbyTransferService.
    void fileSendRequested(const QString &sessionId, const QString &messageId,
                           const QString &peerDeviceId, const QString &peerName,
                           const QStringList &files);

private:
    struct CourierTask {
        QString sessionId;
        QString messageId;
        QString peerDeviceId;
        QString peerName;
        QString text;
    };

    struct PendingFileSend {
        QString sessionId;
        QString messageId;
        QString peerDeviceId;
    };

    void persistEnabled(bool value);
    void startListening();
    void stopListening();
    void listenWorker();
    void startChatWorker();
    void stopChatWorker();
    void chatWorker();
    void notifyChatWorker();
    void enqueueCourier(const CourierTask &task);
    void runCourierTask(const CourierTask &task);
    /// Shared by the Away listener and the HTTP phone bridge: enqueues the
    /// courier when `away.enabled` + API are configured and `via=="human"`.
    /// When `httpChannel`, starts the /events tape before enqueuing.
    bool acceptIncomingHumanChat(const QString &sessionId, const QString &messageId,
                                 const QString &peerDeviceId, const QString &peerName,
                                 const QString &text, const QString &via, bool httpChannel);
    void intendTapeBegin(const QString &sessionId);
    void intendTapeAppend(const QString &sessionId, const QJsonObject &event);
    void intendTapeDone(const QString &sessionId);
    void intendRequestPushStatus(const QString &status);
    void enqueueSend(const QString &sessionId, const QString &messageId);
    bool deliverOutgoingMessage(const QString &sessionId, const QString &messageId);
    void emitChatUpdated();
    void requestWorker(QString peer, QString text, bool intendMode = false);
    void postState(const QString &state, const QString &status, const QString &error = QString());
    void reloadStores();

    Settings *m_settings = nullptr;
    AwayLlmTransport m_testTransport;
    std::function<bool()> m_lockChecker;
    std::function<bool()> m_nearbyBusyChecker;
    NearbyStore m_nearbyStore;
    AwayStore m_store;
    std::thread m_listenThread;
    std::thread m_requestThread;
    std::thread m_testThread;
    std::thread m_chatThread;
    std::mutex m_chatMutex;
    std::condition_variable m_chatCv;
    std::deque<CourierTask> m_courierQueue;
    std::deque<std::pair<QString, QString>> m_sendQueue;
    bool m_chatWake = false;
    std::atomic<bool> m_chatStop{false};
    std::atomic<bool> m_listenStop{false};
    std::atomic<bool> m_listenActive{false};
    std::atomic<bool> m_requestBusy{false};
    std::atomic<bool> m_requestCancel{false};
    std::atomic<bool> m_testing{false};
    QString m_state = QStringLiteral("idle");
    QString m_status;
    QString m_error;
    QString m_notice;
    QString m_testStatus;
    QString m_activePeer;
    QVariantMap m_liveReply;
    QVariantMap m_remoteLiveReply;
    bool m_hotspotActive = false;
    QString m_hotspotSsid;
    QVariantMap m_openRequest;
    int m_openRequestSerial = 0;
    QVector<PendingFileSend> m_pendingFileSends;
    int m_unread = 0;
    QSet<QString> m_unreadExchangeIds;
    bool m_listening = false;

    // InTend /events tape: recent turn events per phone session, kept 60s
    // after `done` for reconnect replay.
    struct IntendTapeState {
        QVector<QJsonObject> events;
        bool active = false;
        bool done = false;
        qint64 doneAtMs = 0;
    };
    std::mutex m_intendTapeMutex;
    QHash<QString, IntendTapeState> m_intendTapes;

    // InTend /requests relay job (one request at a time, like sendRequest).
    struct IntendRequestJob {
        QString id;
        QStringList statuses;
        bool done = false;
        QJsonObject result;
    };
    std::mutex m_intendReqMutex;
    IntendRequestJob m_intendReqJob;
};
