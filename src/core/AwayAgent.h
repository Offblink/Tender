#pragma once

#include "core/AwayProtocol.h"
#include "core/AwaySession.h"
#include "core/AwayTools.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include <functional>

/// Result of one OpenAI-compatible chat completion call.
struct AwayLlmResponse {
    bool ok = false;
    QString errorCode;
    QString errorMessage;
    QString content;
    QString reasoning; // message.reasoning_content / message.reasoning, if any
    QJsonArray toolCalls; // normalized OpenAI tool_calls
    int httpStatus = 0;
    qint64 elapsedMs = 0;
    bool retryable = false;
};

/// Injecting a transport keeps the tool loop testable without a real model.
using AwayLlmTransport = std::function<AwayLlmResponse(const QJsonObject &requestBody)>;

struct AwayAgentConfig {
    QString configDir;
    QString apiUrl;
    QString model;
    QString apiKey; // DPAPI-decrypted, never logged/written
    qint64 timeoutMs = AwayProtocol::kLlmTimeoutMs;
    qint64 summaryTimeoutMs = AwayProtocol::kSummaryTimeoutMs;
    int maxRetries = 1;
    qint64 retryBackoffMs = 500;
    bool backupBeforeWrite = true;
    AwayLlmTransport transport;
};

/// Result of one requester (B) user turn: the minimal agent decides whether to
/// call ask_peer (at most once) and then explains the result to the user.
struct AwayRequesterResult {
    bool ok = false;
    QString error;
    QString errorCode;
    bool askedPeer = false;
    QString requestText;
    QString reply;
    AwayRequestOutcome outcome;
};

/// Tender "Away" minimal Agent (see docs/SPEC-AWAY.md §5).
///
/// Executor: fixed system prompt + AwayTools function calls in an
/// OpenAI-compatible tool loop with no round/call cap (bounded only by the
/// single-exchange wall-clock budget, 10 min). Requester: fixed system prompt
/// + a single ask_peer call per user turn followed by a tool-less explanation.
/// Summary: one
/// lightweight no-tool call (<=120 chars, 20s, no retry) with deterministic
/// AwayProtocol::fallbackSummary fallback.
class AwayAgent
{
public:
    static AwayAgentConfig loadConfig(const QString &configDir = QString());
    static bool isConfigured(const AwayAgentConfig &config, QString *error = nullptr);

    static QString executorSystemPrompt();
    static QString requesterSystemPrompt();
    static QJsonArray executorToolDefinitions();
    static QJsonArray requesterToolDefinitions();

    static AwayHandlerReply handleRequest(const QString &requestText, const QJsonArray &ops,
                                          const AwayToolContext &context,
                                          const AwayAgentConfig &config,
                                          AwaySession *session = nullptr);

    /// Courier chat turn: `history` is the whole session up to and including
    /// the incoming human message to answer (local perspective: sender "me"
    /// maps to assistant, "peer" to user). New sessions simply pass one item.
    static AwayHandlerReply handleChat(const QVector<AwayProtocol::AwayChatMessage> &history,
                                       const AwayToolContext &context,
                                       const AwayAgentConfig &config);

    static QString summarize(const AwayProtocol::AwayExchange &exchange,
                             const AwayAgentConfig &config, bool *usedLlm = nullptr);

    static AwayLlmResponse callLlm(const AwayAgentConfig &config, const QJsonObject &body);

    using AskPeerCallback =
        std::function<AwayRequestOutcome(const QString &peer, const QString &text)>;
    static AwayRequesterResult runRequesterTurn(const QString &userText, const QString &peer,
                                                const AwayAgentConfig &config,
                                                const AskPeerCallback &askPeer);
};
