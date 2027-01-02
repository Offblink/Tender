#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "core/IntendHttpServer.h"

#include "core/AwayService.h"
#include "core/AwayTools.h"
#include "core/IntendNet.h"
#include "core/IntendRange.h"
#include "core/LockService.h"
#include "core/NearbyStore.h"
#include "core/QrCodec.h"
#include "core/Settings.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QThread>
#include <QUrl>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <set>
#include <thread>

namespace {

bool ensureWinsock()
{
    static std::once_flag once;
    std::call_once(once, []() {
        WSADATA data;
        WSAStartup(MAKEWORD(2, 2), &data);
    });
    return true;
}

QByteArray reasonPhrase(int status)
{
    switch (status) {
    case 200: return "OK";
    case 204: return "No Content";
    case 206: return "Partial Content";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 410: return "Gone";
    case 413: return "Payload Too Large";
    case 416: return "Range Not Satisfiable";
    case 422: return "Unprocessable Entity";
    case 429: return "Too Many Requests";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    default: return "OK";
    }
}

QJsonObject jsonError(const QString &code, const QString &message)
{
    QJsonObject out;
    out.insert(QStringLiteral("ok"), false);
    out.insert(QStringLiteral("error"), message);
    out.insert(QStringLiteral("code"), code);
    return out;
}

QByteArray mimeForName(const QString &name)
{
    const QString ext = QFileInfo(name).suffix().toLower();
    static const QHash<QString, QByteArray> table = {
        {QStringLiteral("txt"), "text/plain; charset=utf-8"},
        {QStringLiteral("md"), "text/markdown; charset=utf-8"},
        {QStringLiteral("html"), "text/html; charset=utf-8"},
        {QStringLiteral("htm"), "text/html; charset=utf-8"},
        {QStringLiteral("css"), "text/css; charset=utf-8"},
        {QStringLiteral("js"), "application/javascript; charset=utf-8"},
        {QStringLiteral("json"), "application/json; charset=utf-8"},
        {QStringLiteral("png"), "image/png"},
        {QStringLiteral("jpg"), "image/jpeg"},
        {QStringLiteral("jpeg"), "image/jpeg"},
        {QStringLiteral("gif"), "image/gif"},
        {QStringLiteral("webp"), "image/webp"},
        {QStringLiteral("bmp"), "image/bmp"},
        {QStringLiteral("svg"), "image/svg+xml"},
        {QStringLiteral("pdf"), "application/pdf"},
        {QStringLiteral("zip"), "application/zip"},
        {QStringLiteral("7z"), "application/x-7z-compressed"},
        {QStringLiteral("rar"), "application/vnd.rar"},
        {QStringLiteral("mp3"), "audio/mpeg"},
        {QStringLiteral("wav"), "audio/wav"},
        {QStringLiteral("flac"), "audio/flac"},
        {QStringLiteral("mp4"), "video/mp4"},
        {QStringLiteral("mkv"), "video/x-matroska"},
    };
    return table.value(ext, QByteArrayLiteral("application/octet-stream"));
}

QString asciiFallbackName(const QString &name)
{
    QString out;
    out.reserve(name.size());
    for (const QChar ch : name) {
        const ushort u = ch.unicode();
        if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9')
            || u == '.' || u == '-' || u == '_' || u == ' ' || u == '(' || u == ')') {
            out.append(ch);
        } else {
            out.append(QLatin1Char('_'));
        }
    }
    if (out.isEmpty())
        out = QStringLiteral("file");
    return out;
}

QByteArray contentDisposition(const QString &name)
{
    const QString fallback = asciiFallbackName(name);
    // Escape '"' and '\' in the ASCII fallback (already filtered, defensive).
    QString safeFallback = fallback;
    safeFallback.replace(QLatin1Char('"'), QLatin1Char('_'));
    const QByteArray encoded = QUrl::toPercentEncoding(name);
    return QByteArrayLiteral("attachment; filename=\"") + safeFallback.toLatin1()
           + QByteArrayLiteral("\"; filename*=UTF-8''") + encoded;
}

constexpr qint64 kStreamChunk = 64 * 1024;

// InTend runs in a WebView page served from http://localhost, so every
// request to http://<lan_ip>:47658 is cross-origin (docs/SPEC-INTEND.md §4).
// Auth is an explicit Bearer header (no cookies/credentials mode), so a
// wildcard origin is valid and keeps the token semantics unchanged.
constexpr auto kCorsAllowOrigin = "Access-Control-Allow-Origin: *\r\n";
constexpr auto kCorsAllowMethods = "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n";
constexpr auto kCorsAllowHeaders =
    "Access-Control-Allow-Headers: Authorization, Content-Type, Range, "
    "X-Session-Id, X-Intend-Filename, X-Intend-Sha256\r\n";
constexpr auto kCorsExposeHeaders =
    "Access-Control-Expose-Headers: Content-Range, Content-Length, Accept-Ranges, "
    "Content-Disposition, X-Intend-Sha256\r\n";

} // namespace

// ---------------------------------------------------------------------------

struct IntendHttpServer::Impl {
    struct Request {
        QString method;
        QString target;
        QString path;
        QString queryString;
        QHash<QString, QString> query;
        QHash<QString, QString> headers; // lower-case keys, latin1 values
        QByteArray body;
    };

    Impl(IntendHttpServer *q, Settings *settings, AwayService *away, LockService *lock,
         std::function<void()> lockNow)
        : q(q)
        , settings(settings)
        , away(away)
        , lock(lock)
        , lockNow(std::move(lockNow))
        , store(Settings::configDir())
    {
    }

    IntendHttpServer *q = nullptr;
    Settings *settings = nullptr;
    AwayService *away = nullptr;
    LockService *lock = nullptr;
    std::function<void()> lockNow;
    IntendStore store;
    IntendUploads uploads;

    std::atomic<bool> stop{false};
    std::atomic<bool> listening{false};
    std::thread thread;
    int portOverride = 0;
    std::mutex stateMutex;
    std::condition_variable stateCv;
    QString listenError;
    QString staticAssetRoot;

    // Active connection descriptors so stop() can unblock blocking reads.
    std::mutex connMutex;
    std::condition_variable connCv;
    std::set<qintptr> connFds;
    int activeConns = 0;
    std::atomic<int> activeDownloads{0};

    bool requireTokenForTests = false;
    // Firewall probe / UAC helper (one auto attempt per process).
    std::atomic<bool> firewallBusy{false};
    std::atomic<bool> firewallAutoTried{false};
    QString firewallState = QStringLiteral("unknown");
    std::thread firewallThread;

    // LAN address cache.
    QVector<IntendNet::LanAddress> lan;

    QString inboxDir() const
    {
        // Private QSettings per call: this runs on HTTP connection threads.
        const QString configured = QSettings(Settings::configFile(), QSettings::IniFormat)
                                       .value(QStringLiteral("away.receiveDir"))
                                       .toString()
                                       .trimmed();
        return configured.isEmpty() ? AwayService::defaultReceiveDir() : configured;
    }

    int port() const
    {
        if (portOverride > 0)
            return portOverride;
        return int(store.port());
    }

    void notifyChanged()
    {
        QMetaObject::invokeMethod(
            q, [this]() { emit q->changed(); }, Qt::QueuedConnection);
    }

    void refreshLan()
    {
        const QVector<IntendNet::LanAddress> fresh = IntendNet::lanAddresses();
        std::lock_guard<std::mutex> lock(stateMutex);
        lan = fresh;
    }

    void refreshFirewall(bool manual)
    {
        if (firewallBusy.exchange(true))
            return;
        if (firewallThread.joinable())
            firewallThread.join();
        firewallThread = std::thread([this, manual]() {
            bool present = IntendNet::firewallRulePresent();
            // Tests must never pop a UAC prompt.
            const bool autoAllowed = !qEnvironmentVariableIsSet("TENDER_INTEND_NO_FIREWALL");
            if (!present
                && (manual || (autoAllowed && store.enabled()
                               && !firewallAutoTried.exchange(true)))) {
                present = IntendNet::ensureFirewallRule();
            }
            {
                std::lock_guard<std::mutex> lock(stateMutex);
                firewallState = present ? QStringLiteral("granted") : QStringLiteral("missing");
            }
            firewallBusy.store(false);
            notifyChanged();
        });
    }

    // ---- socket helpers ---------------------------------------------------
    bool writeAll(QTcpSocket &sock, const QByteArray &data)
    {
        qint64 offset = 0;
        const qint64 total = data.size();
        while (offset < total) {
            if (stop.load())
                return false;
            const qint64 written = sock.write(data.constData() + offset, total - offset);
            if (written < 0)
                return false;
            offset += written;
            if (sock.bytesToWrite() > 0) {
                if (!sock.waitForBytesWritten(15000))
                    return false;
            }
        }
        if (sock.bytesToWrite() > 0 && !sock.waitForBytesWritten(15000))
            return false;
        return true;
    }

    void sendJson(QTcpSocket &sock, int status, const QJsonObject &object)
    {
        const QByteArray body = QJsonDocument(object).toJson(QJsonDocument::Compact);
        QByteArray resp = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasonPhrase(status)
                          + "\r\n";
        resp += "Content-Type: application/json; charset=utf-8\r\n";
        resp += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
        resp += kCorsAllowOrigin;
        resp += "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
        resp += body;
        writeAll(sock, resp);
    }

    void sendErrorJson(QTcpSocket &sock, int status, const QString &code, const QString &message)
    {
        sendJson(sock, status, jsonError(code, message));
    }

    void sendBytes(QTcpSocket &sock, int status, const QByteArray &contentType,
                   const QByteArray &body)
    {
        QByteArray resp = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasonPhrase(status)
                          + "\r\n";
        resp += "Content-Type: " + contentType + "\r\n";
        resp += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
        resp += kCorsAllowOrigin;
        resp += "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
        resp += body;
        writeAll(sock, resp);
    }

    void sendPreflight(QTcpSocket &sock)
    {
        QByteArray resp = "HTTP/1.1 204 No Content\r\n";
        resp += kCorsAllowOrigin;
        resp += kCorsAllowMethods;
        resp += kCorsAllowHeaders;
        resp += "Access-Control-Max-Age: 600\r\n";
        resp += "Content-Length: 0\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
        writeAll(sock, resp);
    }

    bool sendNdjsonHeaders(QTcpSocket &sock)
    {
        QByteArray head = "HTTP/1.1 200 OK\r\n";
        head += "Content-Type: application/x-ndjson; charset=utf-8\r\n";
        head += kCorsAllowOrigin;
        head += "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
        return writeAll(sock, head);
    }

    bool sendNdjsonEvent(QTcpSocket &sock, const QJsonObject &event)
    {
        const QByteArray line = QJsonDocument(event).toJson(QJsonDocument::Compact) + '\n';
        return writeAll(sock, line);
    }

    // ---- request parsing --------------------------------------------------
    bool readRequest(QTcpSocket &sock, Request *out)
    {
        auto nowMs = []() { return QDateTime::currentMSecsSinceEpoch(); };
        const qint64 headerDeadline = nowMs() + 15000;
        QByteArray buffer;
        int headerEnd = -1;
        while (true) {
            headerEnd = buffer.indexOf("\r\n\r\n");
            if (headerEnd >= 0)
                break;
            if (stop.load())
                return false;
            if (buffer.size() > 64 * 1024) {
                sendErrorJson(sock, 431, QStringLiteral("headers_too_large"),
                              QStringLiteral("headers too large"));
                return false;
            }
            if (sock.bytesAvailable() == 0) {
                if (!sock.waitForReadyRead(200)) {
                    if (sock.state() != QAbstractSocket::ConnectedState)
                        return false;
                    if (nowMs() > headerDeadline)
                        return false;
                    continue;
                }
            }
            buffer += sock.readAll();
        }
        const QByteArray head = buffer.left(headerEnd);
        QByteArray rest = buffer.mid(headerEnd + 4);
        const QList<QByteArray> lines = head.split('\n');
        if (lines.isEmpty())
            return false;
        QByteArray firstLine = lines.at(0);
        if (firstLine.endsWith('\r'))
            firstLine.chop(1);
        const QList<QByteArray> parts = firstLine.split(' ');
        if (parts.size() < 2) {
            sendErrorJson(sock, 400, QStringLiteral("bad_request"), QStringLiteral("bad request line"));
            return false;
        }
        Request req;
        req.method = QString::fromLatin1(parts.at(0)).toUpper();
        req.target = QString::fromUtf8(parts.at(1));
        const int qmark = req.target.indexOf(QLatin1Char('?'));
        req.path = qmark >= 0 ? req.target.left(qmark) : req.target;
        req.queryString = qmark >= 0 ? req.target.mid(qmark + 1) : QString();
        if (req.path.isEmpty() || !req.path.startsWith(QLatin1Char('/'))) {
            sendErrorJson(sock, 400, QStringLiteral("bad_request"), QStringLiteral("bad path"));
            return false;
        }
        for (const QString &pair : req.queryString.split(QLatin1Char('&'), Qt::SkipEmptyParts)) {
            const int eq = pair.indexOf(QLatin1Char('='));
            const QString key = QUrl::fromPercentEncoding(
                (eq >= 0 ? pair.left(eq) : pair).toLatin1());
            const QString value = eq >= 0
                                      ? QUrl::fromPercentEncoding(pair.mid(eq + 1).toLatin1())
                                      : QString();
            req.query.insert(key, value);
        }
        for (int i = 1; i < lines.size(); ++i) {
            QByteArray line = lines.at(i);
            if (line.endsWith('\r'))
                line.chop(1);
            const int colon = line.indexOf(':');
            if (colon <= 0)
                continue;
            const QString key = QString::fromLatin1(line.left(colon)).trimmed().toLower();
            const QString value = QString::fromLatin1(line.mid(colon + 1)).trimmed();
            if (req.headers.contains(key))
                req.headers[key] += QStringLiteral(", ") + value;
            else
                req.headers.insert(key, value);
        }
        qint64 contentLength = 0;
        bool hasLength = false;
        if (req.headers.contains(QStringLiteral("content-length"))) {
            bool ok = false;
            contentLength = req.headers.value(QStringLiteral("content-length")).toLongLong(&ok);
            if (!ok || contentLength < 0) {
                sendErrorJson(sock, 400, QStringLiteral("bad_request"),
                              QStringLiteral("bad content-length"));
                return false;
            }
            hasLength = true;
        }
        const bool upload = req.method == QLatin1String("POST")
                            && req.path == QLatin1String("/upload");
        const qint64 maxBody = upload ? qint64(IntendProtocol::kUploadMaxWindow)
                                      : qint64(IntendProtocol::kMaxJsonBody);
        if (hasLength && contentLength > maxBody) {
            sendErrorJson(sock, 413,
                          upload ? QStringLiteral("window_too_large")
                                 : QStringLiteral("body_too_large"),
                          QStringLiteral("body too large"));
            return false;
        }
        if (hasLength) {
            if (rest.size() > contentLength)
                rest.truncate(int(contentLength));
            const qint64 bodyDeadline = nowMs() + (upload ? 60000 : 15000);
            while (rest.size() < contentLength) {
                if (stop.load())
                    return false;
                if (sock.bytesAvailable() == 0) {
                    if (!sock.waitForReadyRead(200)) {
                        if (sock.state() != QAbstractSocket::ConnectedState)
                            return false;
                        if (nowMs() > bodyDeadline)
                            return false;
                        continue;
                    }
                }
                const qint64 need = contentLength - rest.size();
                QByteArray chunk = sock.read(qMin<qint64>(need, 1 << 20));
                if (chunk.isEmpty() && sock.state() != QAbstractSocket::ConnectedState)
                    return false;
                rest += chunk;
                if (rest.size() > contentLength)
                    rest.truncate(int(contentLength));
                if (nowMs() > bodyDeadline)
                    return false;
            }
            req.body = rest;
        }
        *out = req;
        return true;
    }

    // ---- routing ----------------------------------------------------------
    void route(QTcpSocket &sock, const Request &req)
    {
        // CORS preflight never carries Authorization (the browser sends
        // Access-Control-Request-Headers instead), so it must be answered
        // before the token check and for every path (including /m* and data
        // routes). The 204 has no body and reveals no data.
        if (req.method == QLatin1String("OPTIONS")) {
            sendPreflight(sock);
            return;
        }
        if (req.path == QLatin1String("/m") || req.path == QLatin1String("/m.js")
            || req.path == QLatin1String("/m.css")) {
            handleStatic(sock, req);
            return;
        }
        // Authorization: loopback is trusted; otherwise Bearer token or ?t=.
        bool forceToken = false;
        {
            std::lock_guard<std::mutex> lock(stateMutex);
            forceToken = requireTokenForTests;
        }
        if (forceToken || !sock.peerAddress().isLoopback()) {
            const QString expected = store.token();
            QString provided;
            const QString auth = req.headers.value(QStringLiteral("authorization"));
            if (auth.size() > 7 && auth.left(6).compare(QLatin1String("bearer"),
                                                        Qt::CaseInsensitive) == 0
                && auth.at(6) == QLatin1Char(' ')) {
                provided = auth.mid(7).trimmed();
            } else {
                provided = req.query.value(QStringLiteral("t"));
            }
            if (expected.isEmpty() || provided.isEmpty() || provided != expected) {
                store.appendAudit(QStringLiteral("pair_fail"), QStringLiteral("403"),
                                  QString(), QString(), -1, QString(),
                                  QStringLiteral("unauthorized"));
                sendErrorJson(sock, 403, QStringLiteral("unauthorized"),
                              QStringLiteral("unauthorized"));
                return;
            }
            // Update lastPhoneSeen at most every 15s to avoid a disk write per poll.
            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            const qint64 lastMs = IntendStore::parseIsoMs(store.lastPhoneSeen());
            if (lastMs == 0 || nowMs - lastMs > 15000) {
                store.recordPhoneSeen();
                notifyChanged();
            }
        }

        const QString &method = req.method;
        const QString &path = req.path;
        auto methodNotAllowed = [&]() {
            sendErrorJson(sock, 405, QStringLiteral("method_not_allowed"),
                          QStringLiteral("method not allowed"));
        };
        auto requireAway = [&]() -> bool {
            if (away)
                return true;
            sendErrorJson(sock, 500, QStringLiteral("unavailable"),
                          QStringLiteral("Away service unavailable"));
            return false;
        };

        if (path == QLatin1String("/ping")) {
            if (method != QLatin1String("GET")) {
                methodNotAllowed();
                return;
            }
            QJsonObject out = away ? away->intendPingJson()
                                   : QJsonObject{{QStringLiteral("ok"), true}};
            out.insert(QStringLiteral("ok"), true);
            out.insert(QStringLiteral("port"), port());
            out.insert(QStringLiteral("listening"), listening.load());
            sendJson(sock, 200, out);
            return;
        }
        if (path == QLatin1String("/peers")) {
            if (method != QLatin1String("GET")) {
                methodNotAllowed();
                return;
            }
            if (!requireAway())
                return;
            sendJson(sock, 200, away->intendPeersJson());
            return;
        }
        if (path == QLatin1String("/sessions")) {
            if (method != QLatin1String("GET")) {
                methodNotAllowed();
                return;
            }
            if (!requireAway())
                return;
            sendJson(sock, 200, away->intendSessionsJson());
            return;
        }
        if (path == QLatin1String("/session")) {
            if (method != QLatin1String("GET")) {
                methodNotAllowed();
                return;
            }
            if (!requireAway())
                return;
            int after = 0;
            if (req.query.contains(QStringLiteral("after"))) {
                bool ok = false;
                after = req.query.value(QStringLiteral("after")).toInt(&ok);
                if (!ok || after < 0) {
                    sendErrorJson(sock, 400, QStringLiteral("invalid_after"),
                                  QStringLiteral("after must be a non-negative integer"));
                    return;
                }
            }
            const QJsonObject result =
                away->intendSessionJson(req.query.value(QStringLiteral("id")), after);
            if (!result.value(QStringLiteral("ok")).toBool()) {
                sendJson(sock, 404, result);
                return;
            }
            sendJson(sock, 200, result);
            return;
        }
        if (path == QLatin1String("/session/favorite")
            || path == QLatin1String("/session/rename")
            || path == QLatin1String("/session/delete")) {
            if (method != QLatin1String("POST")) {
                methodNotAllowed();
                return;
            }
            if (!requireAway())
                return;
            QJsonParseError parseError{};
            const QJsonDocument doc = QJsonDocument::fromJson(req.body, &parseError);
            if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
                sendErrorJson(sock, 400, QStringLiteral("invalid_session"),
                              QStringLiteral("invalid json body"));
                return;
            }
            const QJsonObject body = doc.object();
            QJsonObject result;
            QString auditOp;
            if (path == QLatin1String("/session/favorite")) {
                auditOp = QStringLiteral("session_favorite");
                result = away->intendSetSessionFavoriteJson(body);
            } else if (path == QLatin1String("/session/rename")) {
                auditOp = QStringLiteral("session_rename");
                result = away->intendSetSessionRenameJson(body);
            } else {
                auditOp = QStringLiteral("session_delete");
                result = away->intendDeleteSessionJson(body);
            }
            const bool ok = result.value(QStringLiteral("ok")).toBool();
            store.appendAudit(auditOp, ok ? QStringLiteral("ok") : QStringLiteral("error"),
                              result.value(QStringLiteral("id")).toString(), QString(), -1,
                              QString(), result.value(QStringLiteral("error")).toString());
            if (!ok) {
                const int status = result.value(QStringLiteral("code")).toString()
                                           == QLatin1String("unknown_session")
                                       ? 404
                                       : 400;
                sendJson(sock, status, result);
                return;
            }
            sendJson(sock, 200, result);
            return;
        }
        if (path == QLatin1String("/messages")) {
            if (method != QLatin1String("POST")) {
                methodNotAllowed();
                return;
            }
            if (!requireAway())
                return;
            QJsonParseError parseError{};
            const QJsonDocument doc = QJsonDocument::fromJson(req.body, &parseError);
            if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
                sendErrorJson(sock, 400, QStringLiteral("invalid_json"),
                              QStringLiteral("invalid json body"));
                return;
            }
            const QJsonObject result = away->intendPostMessageJson(doc.object());
            store.appendAudit(QStringLiteral("messages"),
                              result.value(QStringLiteral("ok")).toBool()
                                  ? QStringLiteral("ok")
                                  : QStringLiteral("error"),
                              result.value(QStringLiteral("sessionId")).toString(), QString(),
                              -1, QString(), result.value(QStringLiteral("error")).toString());
            if (!result.value(QStringLiteral("ok")).toBool()) {
                const int status =
                    result.value(QStringLiteral("code")).toString()
                            == QLatin1String("unknown_session")
                        ? 404
                        : 400;
                sendJson(sock, status, result);
                return;
            }
            sendJson(sock, 200, result);
            return;
        }
        if (path == QLatin1String("/events")) {
            if (method != QLatin1String("GET")) {
                methodNotAllowed();
                return;
            }
            if (!requireAway())
                return;
            handleEvents(sock, req);
            return;
        }
        if (path == QLatin1String("/requests")) {
            if (method != QLatin1String("POST")) {
                methodNotAllowed();
                return;
            }
            if (!requireAway())
                return;
            handleRequests(sock, req);
            return;
        }
        if (path == QLatin1String("/upload")) {
            handleUpload(sock, req);
            return;
        }
        if (path == QLatin1String("/fs")) {
            handleFs(sock, req);
            return;
        }
        if (path == QLatin1String("/download")) {
            if (method != QLatin1String("GET")) {
                methodNotAllowed();
                return;
            }
            handleDownload(sock, req);
            return;
        }
        if (path.startsWith(QLatin1String("/files/"))) {
            if (method != QLatin1String("GET")) {
                methodNotAllowed();
                return;
            }
            handleTicketDownload(sock, req, path.mid(7));
            return;
        }
        if (path == QLatin1String("/lock/state")) {
            handleLockState(sock, req);
            return;
        }
        if (path == QLatin1String("/lock")) {
            handleLockNow(sock, req);
            return;
        }
        if (path == QLatin1String("/lock/rule/enabled")) {
            handleLockRuleEnabled(sock, req);
            return;
        }
        if (path == QLatin1String("/lock/rule/pin")) {
            handleLockRulePin(sock, req);
            return;
        }
        if (path == QLatin1String("/lock/rule/delete")) {
            handleLockRuleDelete(sock, req);
            return;
        }
        if (path == QLatin1String("/lock/face/enabled")) {
            handleLockFaceEnabled(sock, req);
            return;
        }
        if (path == QLatin1String("/lock/face/delete")) {
            handleLockFaceDelete(sock, req);
            return;
        }
        sendErrorJson(sock, 404, QStringLiteral("unknown_route"), QStringLiteral("unknown route"));
    }

    void handleStatic(QTcpSocket &sock, const Request &req)
    {
        if (req.method != QLatin1String("GET")) {
            sendErrorJson(sock, 405, QStringLiteral("method_not_allowed"),
                          QStringLiteral("method not allowed"));
            return;
        }
        QString name;
        QByteArray contentType;
        if (req.path == QLatin1String("/m")) {
            name = QStringLiteral("m.html");
            contentType = "text/html; charset=utf-8";
        } else if (req.path == QLatin1String("/m.js")) {
            name = QStringLiteral("m.js");
            contentType = "application/javascript; charset=utf-8";
        } else {
            name = QStringLiteral("m.css");
            contentType = "text/css; charset=utf-8";
        }
        QByteArray body;
        if (!staticAssetRoot.isEmpty()) {
            QFile file(QDir(staticAssetRoot).filePath(name));
            if (file.open(QIODevice::ReadOnly))
                body = file.readAll();
        } else {
            QFile file(QStringLiteral(":/intend/") + name);
            if (file.open(QIODevice::ReadOnly))
                body = file.readAll();
        }
        if (body.isEmpty()) {
            sendErrorJson(sock, 404, QStringLiteral("not_found"),
                          QStringLiteral("asset missing"));
            return;
        }
        sendBytes(sock, 200, contentType, body);
    }

    void handleEvents(QTcpSocket &sock, const Request &req)
    {
        const QString sessionId = req.query.value(QStringLiteral("sessionId"));
        if (sessionId.isEmpty()) {
            sendErrorJson(sock, 400, QStringLiteral("invalid_session"),
                          QStringLiteral("missing sessionId"));
            return;
        }
        if (!away->intendIsPhoneSession(sessionId)) {
            sendErrorJson(sock, 404, QStringLiteral("unknown_session"),
                          QStringLiteral("unknown session"));
            return;
        }
        if (!sendNdjsonHeaders(sock))
            return;
        if (!sendNdjsonEvent(sock,
                             QJsonObject{{QStringLiteral("type"), QStringLiteral("sessionId")},
                                         {QStringLiteral("content"), sessionId}}))
            return;
        int index = 0;
        const qint64 nowMs = []() { return QDateTime::currentMSecsSinceEpoch(); }();
        const qint64 deadline = nowMs + 12LL * 60 * 1000;
        auto sendDone = [&]() {
            sendNdjsonEvent(sock, QJsonObject{{QStringLiteral("type"), QStringLiteral("done")},
                                              {QStringLiteral("content"), QJsonValue()}});
        };
        while (!stop.load()) {
            const QJsonObject poll = away->intendEventsPoll(sessionId, index);
            bool sawDone = false;
            for (const QJsonValue &value : poll.value(QStringLiteral("events")).toArray()) {
                const QJsonObject event = value.toObject();
                if (event.value(QStringLiteral("type")).toString() == QLatin1String("done"))
                    sawDone = true;
                if (!sendNdjsonEvent(sock, event))
                    return;
                ++index;
            }
            if (sawDone)
                return;
            if (!poll.value(QStringLiteral("active")).toBool()
                && !poll.value(QStringLiteral("done")).toBool()) {
                // No active turn and no tape (never started or pruned after
                // the 60s grace): confirm and close immediately.
                sendDone();
                return;
            }
            if (QDateTime::currentMSecsSinceEpoch() > deadline) {
                sendNdjsonEvent(sock,
                                QJsonObject{{QStringLiteral("type"), QStringLiteral("error")},
                                            {QStringLiteral("content"), QStringLiteral("timeout")}});
                sendDone();
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
        }
    }

    void handleRequests(QTcpSocket &sock, const Request &req)
    {
        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(req.body, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            sendErrorJson(sock, 400, QStringLiteral("invalid_json"),
                          QStringLiteral("invalid json body"));
            return;
        }
        const QJsonObject body = doc.object();
        const QString peer = body.value(QStringLiteral("peer")).toString().trimmed();
        const QString text = body.value(QStringLiteral("text")).toString().trimmed();
        if (peer.isEmpty() || peer.size() > IntendProtocol::kMaxPeerChars) {
            sendErrorJson(sock, 400, QStringLiteral("invalid_peer"),
                          QStringLiteral("invalid peer"));
            return;
        }
        if (text.isEmpty() || text.size() > IntendProtocol::kMaxRequestChars) {
            sendErrorJson(sock, 400, QStringLiteral("invalid_text"),
                          QStringLiteral("invalid request text"));
            return;
        }
        const QJsonObject started = away->intendStartRequest(peer, text);
        if (!started.value(QStringLiteral("ok")).toBool()) {
            const bool busy = started.value(QStringLiteral("code")).toString()
                              == QLatin1String("busy");
            store.appendAudit(QStringLiteral("requests"), busy ? QStringLiteral("busy")
                                                               : QStringLiteral("error"),
                              peer, QString(), -1, QString(),
                              started.value(QStringLiteral("error")).toString());
            sendJson(sock, busy ? 409 : 400, started);
            return;
        }
        const QString jobId = started.value(QStringLiteral("jobId")).toString();
        if (!sendNdjsonHeaders(sock)) {
            store.appendAudit(QStringLiteral("requests"), QStringLiteral("aborted"), peer);
            return;
        }
        int statusIndex = 0;
        qint64 lastStatusMs = 0;
        const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + 12LL * 60 * 1000;
        auto sendDone = [&]() {
            sendNdjsonEvent(sock, QJsonObject{{QStringLiteral("type"), QStringLiteral("done")},
                                              {QStringLiteral("content"), QJsonValue()}});
        };
        while (!stop.load()) {
            const QJsonObject poll = away->intendRequestPoll(jobId, statusIndex);
            if (!poll.value(QStringLiteral("ok")).toBool()) {
                sendNdjsonEvent(sock,
                                QJsonObject{{QStringLiteral("type"), QStringLiteral("error")},
                                            {QStringLiteral("content"),
                                             QStringLiteral("unknown job")}});
                sendDone();
                store.appendAudit(QStringLiteral("requests"), QStringLiteral("error"), peer,
                                  QString(), -1, QString(), QStringLiteral("unknown job"));
                return;
            }
            const QJsonArray statuses = poll.value(QStringLiteral("statuses")).toArray();
            const bool done = poll.value(QStringLiteral("done")).toBool();
            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            if (!statuses.isEmpty() && (done || lastStatusMs == 0 || nowMs - lastStatusMs >= 200)) {
                if (done) {
                    for (const QJsonValue &value : statuses) {
                        if (!sendNdjsonEvent(
                                sock,
                                QJsonObject{{QStringLiteral("type"), QStringLiteral("status")},
                                            {QStringLiteral("content"), value.toString()}}))
                            return;
                    }
                    statusIndex += statuses.size();
                } else {
                    // Throttled: emit the newest status, drop intermediate ones.
                    const QString newest = statuses.last().toString();
                    if (!sendNdjsonEvent(
                            sock, QJsonObject{{QStringLiteral("type"), QStringLiteral("status")},
                                              {QStringLiteral("content"), newest}}))
                        return;
                    statusIndex += statuses.size();
                    lastStatusMs = nowMs;
                }
            }
            if (done) {
                const QJsonObject source = poll.value(QStringLiteral("result")).toObject();
                QJsonObject result;
                result.insert(QStringLiteral("ok"), source.value(QStringLiteral("ok")).toBool());
                result.insert(QStringLiteral("summary"), source.value(QStringLiteral("summary")).toString());
                result.insert(QStringLiteral("error"), source.value(QStringLiteral("error")).toString());
                result.insert(QStringLiteral("exchangeId"), source.value(QStringLiteral("exchangeId")).toString());
                sendNdjsonEvent(sock, QJsonObject{{QStringLiteral("type"), QStringLiteral("result")},
                                                  {QStringLiteral("content"), result}});
                sendDone();
                store.appendAudit(QStringLiteral("requests"),
                                  result.value(QStringLiteral("ok")).toBool()
                                      ? QStringLiteral("ok")
                                      : QStringLiteral("error"),
                                  peer, QString(), -1, QString(),
                                  result.value(QStringLiteral("error")).toString());
                return;
            }
            if (QDateTime::currentMSecsSinceEpoch() > deadline) {
                sendNdjsonEvent(sock,
                                QJsonObject{{QStringLiteral("type"), QStringLiteral("error")},
                                            {QStringLiteral("content"), QStringLiteral("timeout")}});
                sendDone();
                store.appendAudit(QStringLiteral("requests"), QStringLiteral("timeout"), peer);
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
        }
    }

    static QJsonObject uploadResultJson(const IntendUploads::Result &result)
    {
        QJsonObject out;
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("done"), result.done);
        out.insert(QStringLiteral("received"), double(result.received));
        out.insert(QStringLiteral("total"), double(result.total));
        QJsonArray missing;
        for (const auto &gap : result.missing)
            missing.append(QJsonArray{double(gap.first), double(gap.second)});
        out.insert(QStringLiteral("missing"), missing);
        return out;
    }

    void handleUpload(QTcpSocket &sock, const Request &req)
    {
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        const QString sid = req.query.value(QStringLiteral("sid"));
        if (req.method == QLatin1String("GET")) {
            if (sid.isEmpty()) {
                QJsonObject out;
                out.insert(QStringLiteral("ok"), true);
                out.insert(QStringLiteral("parts"), true);
                out.insert(QStringLiteral("min_part"), double(IntendProtocol::kUploadPartMin));
                sendJson(sock, 200, out);
                return;
            }
            uploads.setInboxDir(inboxDir());
            const IntendUploads::Result result = uploads.status(sid, nowMs);
            if (!result.ok) {
                sendJson(sock, result.httpStatus, jsonError(result.code, result.error));
                return;
            }
            sendJson(sock, 200, uploadResultJson(result));
            return;
        }
        if (req.method != QLatin1String("POST")) {
            sendErrorJson(sock, 405, QStringLiteral("method_not_allowed"),
                          QStringLiteral("method not allowed"));
            return;
        }
        bool offsetOk = false;
        bool totalOk = false;
        const qint64 offset = req.query.value(QStringLiteral("offset")).toLongLong(&offsetOk);
        const qint64 total = req.query.value(QStringLiteral("size")).toLongLong(&totalOk);
        if (sid.isEmpty() || !offsetOk || !totalOk) {
            sendErrorJson(sock, 400, QStringLiteral("invalid_window"),
                          QStringLiteral("missing sid/offset/size"));
            return;
        }
        const QString filenameHeader = req.headers.value(QStringLiteral("x-intend-filename"));
        if (filenameHeader.isEmpty()) {
            sendErrorJson(sock, 400, QStringLiteral("invalid_filename"),
                          QStringLiteral("missing X-Intend-Filename"));
            return;
        }
        uploads.setInboxDir(inboxDir());
        const IntendUploads::Result result = uploads.handleWindow(
            sid, offset, total, filenameHeader, req.body,
            req.headers.value(QStringLiteral("x-intend-sha256")),
            req.headers.value(QStringLiteral("x-session-id")), nowMs);
        if (!result.ok) {
            sendJson(sock, result.httpStatus, jsonError(result.code, result.error));
            return;
        }
        QJsonObject out = uploadResultJson(result);
        if (result.done) {
            out.insert(QStringLiteral("path"), result.path);
            out.insert(QStringLiteral("name"), result.name);
            if (result.first)
                out.insert(QStringLiteral("first"), true);
            store.appendAudit(QStringLiteral("upload"), QStringLiteral("ok"), result.landedName,
                              result.landedPath, result.landedSize);
        }
        sendJson(sock, 200, out);
    }

    /// Normalizes a Windows directory path for GET /fs. Returns an empty
    /// string when it is not an absolute drive path (e.g. "relative", "C:x").
    static QString normalizeFsDirPath(const QString &raw)
    {
        QString path = raw.trimmed();
        if (path.isEmpty())
            return {};
        path.replace(QLatin1Char('/'), QLatin1Char('\\'));
        if (path.size() < 2 || !path.at(0).isLetter() || path.at(1) != QLatin1Char(':'))
            return {};
        for (const QChar ch : path) {
            if (ch.unicode() < 0x20)
                return {};
        }
        if (path.size() == 2)
            path += QLatin1Char('\\');
        if (path.at(2) != QLatin1Char('\\'))
            return {};
        while (path.size() > 3 && path.endsWith(QLatin1Char('\\')))
            path.chop(1);
        return path;
    }

    /// GET /fs[?path=] — single-level directory listing (read-only, ACLs).
    /// Empty path lists drive roots; entries are dirs first then files,
    /// each group sorted case-insensitively, capped at 500 entries.
    void handleFs(QTcpSocket &sock, const Request &req)
    {
        if (req.method != QLatin1String("GET")) {
            sendErrorJson(sock, 405, QStringLiteral("method_not_allowed"),
                          QStringLiteral("method not allowed"));
            return;
        }
        QString raw = req.query.value(QStringLiteral("path"));
        if (raw.trimmed() == QLatin1String("@desktop")) {
            // Phone alias: the default "browse the PC" root is the Windows
            // Desktop known folder (falls back to %USERPROFILE%\Desktop).
            QString desktop =
                QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
            if (desktop.trimmed().isEmpty())
                desktop = QDir::home().filePath(QStringLiteral("Desktop"));
            if (desktop.trimmed().isEmpty()) {
                store.appendAudit(QStringLiteral("fs_list"), QStringLiteral("400"), QString(),
                                  QStringLiteral("@desktop"), -1, QString(),
                                  QStringLiteral("invalid_path"));
                sendErrorJson(sock, 400, QStringLiteral("invalid_path"),
                              QStringLiteral("invalid path"));
                return;
            }
            raw = desktop;
        }
        if (raw.trimmed().isEmpty()) {
            QJsonArray entries;
            for (const QFileInfo &drive : QDir::drives()) {
                QString p = QDir::toNativeSeparators(drive.absoluteFilePath());
                if (p.size() == 2 && p.at(1) == QLatin1Char(':'))
                    p += QLatin1Char('\\');
                entries.append(QJsonObject{{QStringLiteral("name"), p},
                                           {QStringLiteral("path"), p},
                                           {QStringLiteral("dir"), true}});
            }
            QJsonObject out;
            out.insert(QStringLiteral("ok"), true);
            out.insert(QStringLiteral("path"), QString());
            out.insert(QStringLiteral("entries"), entries);
            out.insert(QStringLiteral("truncated"), false);
            store.appendAudit(QStringLiteral("fs_list"), QStringLiteral("ok"));
            sendJson(sock, 200, out);
            return;
        }
        const QString path = normalizeFsDirPath(raw);
        if (path.isEmpty()) {
            store.appendAudit(QStringLiteral("fs_list"), QStringLiteral("400"), QString(),
                              raw.left(260), -1, QString(), QStringLiteral("invalid_path"));
            sendErrorJson(sock, 400, QStringLiteral("invalid_path"),
                          QStringLiteral("invalid path"));
            return;
        }
        const QFileInfo info(path);
        if (!info.exists() || !info.isDir()) {
            store.appendAudit(QStringLiteral("fs_list"), QStringLiteral("404"), QString(),
                              path, -1, QString(), QStringLiteral("not_found"));
            sendErrorJson(sock, 404, QStringLiteral("not_found"),
                          QStringLiteral("not found"));
            return;
        }
        QDir dir(path);
        QFileInfoList sorted = dir.entryInfoList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::NoSort);
        if (sorted.isEmpty() && !info.isReadable()) {
            store.appendAudit(QStringLiteral("fs_list"), QStringLiteral("403"), QString(),
                              path, -1, QString(), QStringLiteral("access_denied"));
            sendErrorJson(sock, 403, QStringLiteral("access_denied"),
                          QStringLiteral("access denied"));
            return;
        }
        std::sort(sorted.begin(), sorted.end(), [](const QFileInfo &a, const QFileInfo &b) {
            if (a.isDir() != b.isDir())
                return a.isDir();
            const int cmp = QString::compare(a.fileName(), b.fileName(), Qt::CaseInsensitive);
            if (cmp != 0)
                return cmp < 0;
            return QString::compare(a.fileName(), b.fileName(), Qt::CaseSensitive) < 0;
        });
        constexpr int kMaxFsEntries = 500;
        const bool truncated = sorted.size() > kMaxFsEntries;
        const int count = truncated ? kMaxFsEntries : int(sorted.size());
        QJsonArray entries;
        for (int i = 0; i < count; ++i) {
            const QFileInfo &fi = sorted.at(i);
            QJsonObject item;
            item.insert(QStringLiteral("name"), fi.fileName());
            item.insert(QStringLiteral("path"),
                        QDir::toNativeSeparators(fi.absoluteFilePath()));
            item.insert(QStringLiteral("dir"), fi.isDir());
            if (!fi.isDir()) {
                item.insert(QStringLiteral("size"), double(fi.size()));
                item.insert(QStringLiteral("mtimeMs"),
                            double(fi.lastModified().toMSecsSinceEpoch()));
            }
            entries.append(item);
        }
        QJsonObject out;
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("path"), path);
        out.insert(QStringLiteral("entries"), entries);
        out.insert(QStringLiteral("truncated"), truncated);
        store.appendAudit(QStringLiteral("fs_list"), QStringLiteral("ok"), QString(),
                          path, -1);
        sendJson(sock, 200, out);
    }

    /// Shared file-body streaming for /download and /files/{id}. Returns
    /// true when the whole requested range was written to the socket.
    bool streamFileBody(QTcpSocket &sock, QFile &file, qint64 start, qint64 length)
    {
        if (length <= 0)
            return true;
        if (!file.seek(start))
            return false;
        qint64 remaining = length;
        while (remaining > 0 && !stop.load()) {
            const QByteArray chunk = file.read(qMin<qint64>(remaining, kStreamChunk));
            if (chunk.isEmpty())
                return false;
            if (!writeAll(sock, chunk))
                return false;
            remaining -= chunk.size();
        }
        return remaining == 0;
    }

    void handleDownload(QTcpSocket &sock, const Request &req)
    {
        const QString rawPath = req.query.value(QStringLiteral("path"));
        const bool meta = req.query.value(QStringLiteral("meta")) == QLatin1String("1");
        if (rawPath.trimmed().isEmpty()) {
            store.appendAudit(QStringLiteral("download"), QStringLiteral("400"), QString(),
                              QString(), -1, QString(), QStringLiteral("invalid_path"));
            sendErrorJson(sock, 400, QStringLiteral("invalid_path"),
                          QStringLiteral("missing path"));
            return;
        }
        QString resolveError;
        const QString resolved = AwayTools::resolvePath(rawPath, &resolveError);
        if (resolved.isEmpty()) {
            store.appendAudit(QStringLiteral("download"), QStringLiteral("400"), rawPath,
                              QString(), -1, QString(), QStringLiteral("invalid_path"));
            sendErrorJson(sock, 400, QStringLiteral("invalid_path"),
                          resolveError.isEmpty() ? QStringLiteral("invalid path") : resolveError);
            return;
        }
        const QFileInfo info(resolved);
        if (!info.exists() || !info.isFile()) {
            store.appendAudit(QStringLiteral("download"), QStringLiteral("404"), info.fileName(),
                              resolved, -1, QString(), QStringLiteral("not_found"));
            sendErrorJson(sock, 404, QStringLiteral("not_found"), QStringLiteral("file not found"));
            return;
        }
        if (meta) {
            QJsonObject out;
            out.insert(QStringLiteral("ok"), true);
            out.insert(QStringLiteral("name"), info.fileName());
            out.insert(QStringLiteral("size"), double(info.size()));
            out.insert(QStringLiteral("mtimeMs"), double(info.lastModified().toMSecsSinceEpoch()));
            store.appendAudit(QStringLiteral("download"), QStringLiteral("200"), info.fileName(),
                              resolved, 0);
            sendJson(sock, 200, out);
            return;
        }
        QFile file(resolved);
        if (!file.open(QIODevice::ReadOnly)) {
            store.appendAudit(QStringLiteral("download"), QStringLiteral("403"), info.fileName(),
                              resolved, -1, QString(), QStringLiteral("access_denied"));
            sendErrorJson(sock, 403, QStringLiteral("access_denied"),
                          QStringLiteral("access denied"));
            return;
        }
        if (activeDownloads.fetch_add(1) >= IntendProtocol::kMaxDirectDownloads) {
            activeDownloads.fetch_sub(1);
            store.appendAudit(QStringLiteral("download"), QStringLiteral("429"), info.fileName(),
                              resolved, -1, QString(), QStringLiteral("rate_limited"));
            sendErrorJson(sock, 429, QStringLiteral("rate_limited"),
                          QStringLiteral("too many concurrent downloads"));
            return;
        }
        struct Guard {
            std::atomic<int> *counter;
            ~Guard() { counter->fetch_sub(1); }
        } guard{&activeDownloads};

        const qint64 size = file.size();
        const QString rangeHeader = req.headers.value(QStringLiteral("range"));
        const IntendRange::Result range = IntendRange::parseRange(rangeHeader.toLatin1(), quint64(size));
        if (range.kind == IntendRange::Result::Kind::Unsatisfiable) {
            QByteArray head = "HTTP/1.1 416 Range Not Satisfiable\r\n";
            head += "Content-Range: bytes */" + QByteArray::number(size) + "\r\n";
            head += "Content-Length: 0\r\nAccept-Ranges: bytes\r\n";
            head += kCorsAllowOrigin;
            head += kCorsExposeHeaders;
            head += "Cache-Control: no-store\r\n";
            head += "Connection: close\r\n\r\n";
            writeAll(sock, head);
            store.appendAudit(QStringLiteral("download"), QStringLiteral("416"), info.fileName(),
                              resolved, 0, rangeHeader);
            return;
        }
        const bool partial = range.kind == IntendRange::Result::Kind::Partial;
        const quint64 start = partial ? range.start : 0;
        const quint64 end = partial ? range.end
                                    : (size > 0 ? quint64(size - 1) : 0);
        const qint64 length = size <= 0 ? 0 : qint64(end - start + 1);
        QByteArray head = "HTTP/1.1 " + QByteArray::number(partial ? 206 : 200) + ' '
                          + reasonPhrase(partial ? 206 : 200) + "\r\n";
        head += "Content-Type: " + mimeForName(info.fileName()) + "\r\n";
        head += "Content-Disposition: " + contentDisposition(info.fileName()) + "\r\n";
        head += "Accept-Ranges: bytes\r\n";
        head += kCorsAllowOrigin;
        head += kCorsExposeHeaders;
        head += "Cache-Control: no-store\r\n";
        if (partial) {
            head += "Content-Range: bytes " + QByteArray::number(start) + '-'
                    + QByteArray::number(end) + '/' + QByteArray::number(size) + "\r\n";
        }
        head += "Content-Length: " + QByteArray::number(length) + "\r\nConnection: close\r\n\r\n";
        if (!writeAll(sock, head)) {
            store.appendAudit(QStringLiteral("download"), partial ? QStringLiteral("206")
                                                                  : QStringLiteral("200"),
                              info.fileName(), resolved, 0, rangeHeader,
                              QStringLiteral("aborted"));
            return;
        }
        const bool ok = streamFileBody(sock, file, qint64(start), length);
        store.appendAudit(QStringLiteral("download"), partial ? QStringLiteral("206")
                                                              : QStringLiteral("200"),
                          info.fileName(), resolved, length, rangeHeader,
                          ok ? QString() : QStringLiteral("aborted"));
    }

    void handleTicketDownload(QTcpSocket &sock, const Request &req, const QString &rawId)
    {
        const QString ticketId = QUrl::fromPercentEncoding(rawId.toLatin1());
        IntendTicket ticket;
        bool expired = false;
        if (!store.findTicket(ticketId, &ticket, &expired)) {
            store.appendAudit(QStringLiteral("ticket_download"), QStringLiteral("404"), QString(),
                              QString(), -1, QString(), QStringLiteral("unknown_ticket"));
            sendErrorJson(sock, 404, QStringLiteral("unknown_ticket"),
                          QStringLiteral("unknown ticket"));
            return;
        }
        if (expired) {
            store.appendAudit(QStringLiteral("ticket_download"), QStringLiteral("410"),
                              ticket.name, ticket.path, -1, QString(), QStringLiteral("expired"));
            sendErrorJson(sock, 410, QStringLiteral("expired"), QStringLiteral("ticket expired"));
            return;
        }
        const bool meta = req.query.value(QStringLiteral("meta")) == QLatin1String("1");
        if (meta) {
            QJsonObject out;
            out.insert(QStringLiteral("ok"), true);
            out.insert(QStringLiteral("name"), ticket.name);
            out.insert(QStringLiteral("size"), double(ticket.size));
            out.insert(QStringLiteral("sha256"),
                       ticket.sha256Ready ? QJsonValue(ticket.sha256) : QJsonValue());
            sendJson(sock, 200, out);
            return;
        }
        const QFileInfo info(ticket.path);
        if (!info.exists() || !info.isFile()) {
            store.appendAudit(QStringLiteral("ticket_download"), QStringLiteral("404"),
                              ticket.name, ticket.path, -1, QString(), QStringLiteral("not_found"));
            sendErrorJson(sock, 404, QStringLiteral("not_found"), QStringLiteral("file not found"));
            return;
        }
        QFile file(ticket.path);
        if (!file.open(QIODevice::ReadOnly)) {
            store.appendAudit(QStringLiteral("ticket_download"), QStringLiteral("403"),
                              ticket.name, ticket.path, -1, QString(),
                              QStringLiteral("access_denied"));
            sendErrorJson(sock, 403, QStringLiteral("access_denied"),
                          QStringLiteral("access denied"));
            return;
        }
        if (activeDownloads.fetch_add(1) >= IntendProtocol::kMaxDirectDownloads) {
            activeDownloads.fetch_sub(1);
            store.appendAudit(QStringLiteral("ticket_download"), QStringLiteral("429"),
                              ticket.name, ticket.path, -1, QString(),
                              QStringLiteral("rate_limited"));
            sendErrorJson(sock, 429, QStringLiteral("rate_limited"),
                          QStringLiteral("too many concurrent downloads"));
            return;
        }
        struct Guard {
            std::atomic<int> *counter;
            ~Guard() { counter->fetch_sub(1); }
        } guard{&activeDownloads};

        const qint64 size = file.size();
        const QString rangeHeader = req.headers.value(QStringLiteral("range"));
        const IntendRange::Result range = IntendRange::parseRange(rangeHeader.toLatin1(), quint64(size));
        if (range.kind == IntendRange::Result::Kind::Unsatisfiable) {
            QByteArray head = "HTTP/1.1 416 Range Not Satisfiable\r\n";
            head += "Content-Range: bytes */" + QByteArray::number(size) + "\r\n";
            head += "Content-Length: 0\r\nAccept-Ranges: bytes\r\n";
            head += kCorsAllowOrigin;
            head += kCorsExposeHeaders;
            head += "Cache-Control: no-store\r\n";
            head += "Connection: close\r\n\r\n";
            writeAll(sock, head);
            store.appendAudit(QStringLiteral("ticket_download"), QStringLiteral("416"),
                              ticket.name, ticket.path, 0, rangeHeader);
            return;
        }
        const bool partial = range.kind == IntendRange::Result::Kind::Partial;
        const quint64 start = partial ? range.start : 0;
        const quint64 end = partial ? range.end : (size > 0 ? quint64(size - 1) : 0);
        const qint64 length = size <= 0 ? 0 : qint64(end - start + 1);
        QByteArray head = "HTTP/1.1 " + QByteArray::number(partial ? 206 : 200) + ' '
                          + reasonPhrase(partial ? 206 : 200) + "\r\n";
        head += "Content-Type: " + mimeForName(ticket.name) + "\r\n";
        head += "Content-Disposition: " + contentDisposition(ticket.name) + "\r\n";
        head += "Accept-Ranges: bytes\r\n";
        head += kCorsAllowOrigin;
        head += kCorsExposeHeaders;
        head += "Cache-Control: no-store\r\n";
        if (ticket.sha256Ready)
            head += "X-Intend-Sha256: " + ticket.sha256.toLatin1() + "\r\n";
        if (partial) {
            head += "Content-Range: bytes " + QByteArray::number(start) + '-'
                    + QByteArray::number(end) + '/' + QByteArray::number(size) + "\r\n";
        }
        head += "Content-Length: " + QByteArray::number(length) + "\r\nConnection: close\r\n\r\n";
        if (!writeAll(sock, head)) {
            store.appendAudit(QStringLiteral("ticket_download"), QStringLiteral("aborted"),
                              ticket.name, ticket.path, 0, rangeHeader,
                              QStringLiteral("aborted"));
            return;
        }
        const bool ok = streamFileBody(sock, file, qint64(start), length);
        const bool reachesEnd = !partial || (size > 0 && qint64(end) >= size - 1);
        if (ok && reachesEnd) {
            const bool first = store.markTicketDownloaded(ticket.id);
            store.appendAudit(QStringLiteral("ticket_download"),
                              first ? QStringLiteral("ok")
                                    : (partial ? QStringLiteral("206") : QStringLiteral("200")),
                              ticket.name, ticket.path, length, rangeHeader);
            if (first && away) {
                away->intendRecordTicketDownload(ticket.sessionId, ticket.messageId, ticket.name,
                                                 ticket.size,
                                                 ticket.sha256Ready ? ticket.sha256
                                                                    : QString(),
                                                 ticket.path);
            }
        } else if (!ok) {
            store.appendAudit(QStringLiteral("ticket_download"), QStringLiteral("aborted"),
                              ticket.name, ticket.path, -1, rangeHeader,
                              QStringLiteral("aborted"));
        } else {
            store.appendAudit(QStringLiteral("ticket_download"), partial ? QStringLiteral("206")
                                                                         : QStringLiteral("200"),
                              ticket.name, ticket.path, length, rangeHeader);
        }
    }

    // ---- 铜雀 app lock bridge (/lock*) ------------------------------------
    // LockService is a GUI-thread object; HTTP connection threads must never
    // touch it directly. Each request runs in ONE lambda on the lock object's
    // thread via a blocking queued invocation, so rule check -> verifyPin ->
    // mutation -> actionError() is atomic relative to the GUI thread (and a
    // failed request never writes lock.json).

    struct LockCallResult {
        bool invoked = false;
        int status = 500;
        QString code;
        QString error;
        QString auditStatus;
        QJsonObject payload;
    };

    bool requireLock(QTcpSocket &sock)
    {
        if (lock)
            return true;
        sendErrorJson(sock, 500, QStringLiteral("unavailable"),
                      QStringLiteral("Lock service unavailable"));
        return false;
    }

    bool runOnLockThread(const std::function<void()> &fn)
    {
        if (!lock)
            return false;
        if (QThread::currentThread() == lock->thread()) {
            fn();
            return true;
        }
        return QMetaObject::invokeMethod(lock, [&fn]() { fn(); }, Qt::BlockingQueuedConnection);
    }

    static bool parseJsonBodyObject(const QByteArray &raw, QJsonObject *out)
    {
        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject())
            return false;
        *out = doc.object();
        return true;
    }

    // GUI thread only.
    bool lockRuleExists(const QString &id) const
    {
        for (const QVariant &value : lock->rules()) {
            if (value.toMap().value(QStringLiteral("id")).toString() == id)
                return true;
        }
        return false;
    }

    // GUI thread only.
    bool lockRuleHasOwnPin(const QString &id) const
    {
        for (const QVariant &value : lock->rules()) {
            const QVariantMap map = value.toMap();
            if (map.value(QStringLiteral("id")).toString() == id)
                return map.value(QStringLiteral("hasOwnPin")).toBool();
        }
        return false;
    }

    // GUI thread only.
    bool lockRuleHasOwnFace(const QString &id) const
    {
        for (const QVariant &value : lock->rules()) {
            const QVariantMap map = value.toMap();
            if (map.value(QStringLiteral("id")).toString() == id)
                return map.value(QStringLiteral("hasFace")).toBool();
        }
        return false;
    }

    void auditLock(const QString &op, const LockCallResult &result, const QString &name)
    {
        if (!result.invoked) {
            store.appendAudit(op, QStringLiteral("error"), name, QString(), -1, QString(),
                              QStringLiteral("unavailable"));
            return;
        }
        store.appendAudit(op, result.auditStatus, name, QString(), -1, QString(), result.error);
    }

    void sendLockResult(QTcpSocket &sock, const LockCallResult &result)
    {
        if (!result.invoked) {
            sendErrorJson(sock, 500, QStringLiteral("unavailable"),
                          QStringLiteral("Lock service unavailable"));
            return;
        }
        if (result.status == 200)
            sendJson(sock, 200, result.payload);
        else
            sendJson(sock, result.status, jsonError(result.code, result.error));
    }

    void sendLockMethodNotAllowed(QTcpSocket &sock)
    {
        sendErrorJson(sock, 405, QStringLiteral("method_not_allowed"),
                      QStringLiteral("method not allowed"));
    }

    void rejectLockRequest(QTcpSocket &sock, const QString &op, int status, const QString &code,
                           const QString &message, const QString &name)
    {
        store.appendAudit(op, QStringLiteral("error"), name, QString(), -1, QString(), code);
        sendErrorJson(sock, status, code, message);
    }

    void handleLockState(QTcpSocket &sock, const Request &req)
    {
        if (req.method != QLatin1String("GET")) {
            sendLockMethodNotAllowed(sock);
            return;
        }
        if (!requireLock(sock))
            return;
        QJsonObject out;
        const bool ok = runOnLockThread([&]() {
            QJsonArray rules;
            for (const QVariant &value : lock->rules()) {
                const QVariantMap map = value.toMap();
                QJsonObject item;
                item.insert(QStringLiteral("id"), map.value(QStringLiteral("id")).toString());
                item.insert(QStringLiteral("kind"), map.value(QStringLiteral("kind")).toString());
                item.insert(QStringLiteral("match"), map.value(QStringLiteral("match")).toString());
                item.insert(QStringLiteral("name"), map.value(QStringLiteral("name")).toString());
                item.insert(QStringLiteral("enabled"), map.value(QStringLiteral("enabled")).toBool());
                item.insert(QStringLiteral("hasOwnPin"),
                            map.value(QStringLiteral("hasOwnPin")).toBool());
                item.insert(QStringLiteral("hasFace"),
                            map.value(QStringLiteral("hasFace")).toBool());
                rules.append(item);
            }
            QJsonObject face;
            face.insert(QStringLiteral("enabled"), lock->faceEnabled());
            face.insert(QStringLiteral("mainEnrolled"), lock->faceMainEnrolled());
            face.insert(QStringLiteral("cameraAvailable"), lock->faceCameraAvailable());
            face.insert(QStringLiteral("modelReady"), lock->faceModelReady());
            out.insert(QStringLiteral("ok"), true);
            out.insert(QStringLiteral("configured"), lock->configured());
            out.insert(QStringLiteral("face"), face);
            out.insert(QStringLiteral("rules"), rules);
        });
        if (!ok) {
            sendErrorJson(sock, 500, QStringLiteral("unavailable"),
                          QStringLiteral("Lock service unavailable"));
            return;
        }
        sendJson(sock, 200, out);
    }

    void handleLockNow(QTcpSocket &sock, const Request &req)
    {
        if (req.method != QLatin1String("POST")) {
            sendLockMethodNotAllowed(sock);
            return;
        }
        if (!requireLock(sock))
            return;
        if (!lockNow) {
            sendErrorJson(sock, 500, QStringLiteral("unavailable"),
                          QStringLiteral("Lock service unavailable"));
            store.appendAudit(QStringLiteral("lock"), QStringLiteral("error"), QString(),
                              QString(), -1, QString(), QStringLiteral("unavailable"));
            return;
        }
        bool locked = false;
        LockCallResult result;
        result.invoked = runOnLockThread([&]() {
            lockNow();
            locked = lock->idleLockVisible();
        });
        result.status = 200;
        result.auditStatus = QStringLiteral("ok");
        result.payload = QJsonObject{{QStringLiteral("ok"), true},
                                     {QStringLiteral("locked"), locked}};
        auditLock(QStringLiteral("lock"), result, QString());
        sendLockResult(sock, result);
    }

    void handleLockRuleEnabled(QTcpSocket &sock, const Request &req)
    {
        if (req.method != QLatin1String("POST")) {
            sendLockMethodNotAllowed(sock);
            return;
        }
        if (!requireLock(sock))
            return;
        const QString op = QStringLiteral("lock_rule_enabled");
        QJsonObject body;
        if (!parseJsonBodyObject(req.body, &body)) {
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_json"),
                              QStringLiteral("invalid json body"), QString());
            return;
        }
        const QJsonValue idValue = body.value(QStringLiteral("id"));
        if (!idValue.isString() || idValue.toString().trimmed().isEmpty()) {
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_rule"),
                              QStringLiteral("invalid rule id"), QString());
            return;
        }
        const QString id = idValue.toString();
        const QJsonValue enabledValue = body.value(QStringLiteral("enabled"));
        if (!enabledValue.isBool()) {
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_rule"),
                              QStringLiteral("enabled must be a boolean"), id);
            return;
        }
        const bool enabled = enabledValue.toBool();
        QString pin;
        if (!enabled) {
            // Disabling requires the master PIN; enabling never checks it
            // (mirrors qml/pages/LockPage.qml). Empty PIN is rejected here:
            // LockService::verifyPin("") would consume a biometric grant.
            const QJsonValue pinValue = body.value(QStringLiteral("pin"));
            if (!pinValue.isString() || pinValue.toString().isEmpty()) {
                rejectLockRequest(sock, op, 400, QStringLiteral("invalid_pin"),
                                  QStringLiteral("missing pin"), id);
                return;
            }
            pin = pinValue.toString();
        }
        LockCallResult result;
        result.invoked = runOnLockThread([&]() {
            if (!lockRuleExists(id)) {
                result.status = 404;
                result.code = QStringLiteral("unknown_rule");
                result.error = QStringLiteral("规则不存在");
                result.auditStatus = QStringLiteral("error");
                return;
            }
            if (!enabled && !lock->verifyPin(pin)) {
                result.status = 403;
                result.code = QStringLiteral("bad_pin");
                result.error = lock->actionError();
                result.auditStatus = QStringLiteral("bad_pin");
                return;
            }
            if (!lock->setRuleEnabled(id, enabled)) {
                result.status = 404;
                result.code = QStringLiteral("unknown_rule");
                result.error = lock->actionError();
                result.auditStatus = QStringLiteral("error");
                return;
            }
            result.status = 200;
            result.auditStatus = QStringLiteral("ok");
            result.payload = QJsonObject{{QStringLiteral("ok"), true},
                                         {QStringLiteral("id"), id},
                                         {QStringLiteral("enabled"), enabled}};
        });
        auditLock(op, result, id);
        sendLockResult(sock, result);
    }

    void handleLockRulePin(QTcpSocket &sock, const Request &req)
    {
        if (req.method != QLatin1String("POST")) {
            sendLockMethodNotAllowed(sock);
            return;
        }
        if (!requireLock(sock))
            return;
        const QString op = QStringLiteral("lock_rule_pin");
        QJsonObject body;
        if (!parseJsonBodyObject(req.body, &body)) {
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_json"),
                              QStringLiteral("invalid json body"), QString());
            return;
        }
        const QJsonValue idValue = body.value(QStringLiteral("id"));
        if (!idValue.isString() || idValue.toString().trimmed().isEmpty()) {
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_rule"),
                              QStringLiteral("invalid rule id"), QString());
            return;
        }
        const QString id = idValue.toString();
        const QJsonValue pinValue = body.value(QStringLiteral("pin"));
        if (!pinValue.isString() || pinValue.toString().isEmpty()) {
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_pin"),
                              QStringLiteral("missing pin"), id);
            return;
        }
        const QString pin = pinValue.toString();
        const QJsonValue valueField = body.value(QStringLiteral("value"));
        if (!valueField.isString()) {
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_pin"),
                              QStringLiteral("value must be a string"), id);
            return;
        }
        const QString value = valueField.toString();
        LockCallResult result;
        result.invoked = runOnLockThread([&]() {
            if (!lockRuleExists(id)) {
                result.status = 404;
                result.code = QStringLiteral("unknown_rule");
                result.error = QStringLiteral("规则不存在");
                result.auditStatus = QStringLiteral("error");
                return;
            }
            if (!lock->verifyPin(pin)) {
                result.status = 403;
                result.code = QStringLiteral("bad_pin");
                result.error = lock->actionError();
                result.auditStatus = QStringLiteral("bad_pin");
                return;
            }
            if (!lock->setRulePin(id, value)) {
                result.status = 400;
                result.code = QStringLiteral("invalid_pin");
                result.error = lock->actionError();
                result.auditStatus = QStringLiteral("error");
                return;
            }
            result.status = 200;
            result.auditStatus = QStringLiteral("ok");
            result.payload = QJsonObject{{QStringLiteral("ok"), true},
                                         {QStringLiteral("id"), id},
                                         {QStringLiteral("hasOwnPin"), lockRuleHasOwnPin(id)}};
        });
        auditLock(op, result, id);
        sendLockResult(sock, result);
    }

    void handleLockRuleDelete(QTcpSocket &sock, const Request &req)
    {
        if (req.method != QLatin1String("POST")) {
            sendLockMethodNotAllowed(sock);
            return;
        }
        if (!requireLock(sock))
            return;
        const QString op = QStringLiteral("lock_rule_delete");
        QJsonObject body;
        if (!parseJsonBodyObject(req.body, &body)) {
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_json"),
                              QStringLiteral("invalid json body"), QString());
            return;
        }
        const QJsonValue idValue = body.value(QStringLiteral("id"));
        if (!idValue.isString() || idValue.toString().trimmed().isEmpty()) {
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_rule"),
                              QStringLiteral("invalid rule id"), QString());
            return;
        }
        const QString id = idValue.toString();
        const QJsonValue pinValue = body.value(QStringLiteral("pin"));
        if (!pinValue.isString() || pinValue.toString().isEmpty()) {
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_pin"),
                              QStringLiteral("missing pin"), id);
            return;
        }
        const QString pin = pinValue.toString();
        LockCallResult result;
        result.invoked = runOnLockThread([&]() {
            if (!lockRuleExists(id)) {
                result.status = 404;
                result.code = QStringLiteral("unknown_rule");
                result.error = QStringLiteral("规则不存在");
                result.auditStatus = QStringLiteral("error");
                return;
            }
            if (!lock->verifyPin(pin)) {
                result.status = 403;
                result.code = QStringLiteral("bad_pin");
                result.error = lock->actionError();
                result.auditStatus = QStringLiteral("bad_pin");
                return;
            }
            if (!lock->removeRule(id)) {
                result.status = 404;
                result.code = QStringLiteral("unknown_rule");
                result.error = lock->actionError();
                result.auditStatus = QStringLiteral("error");
                return;
            }
            result.status = 200;
            result.auditStatus = QStringLiteral("ok");
            result.payload = QJsonObject{{QStringLiteral("ok"), true},
                                         {QStringLiteral("id"), id}};
        });
        auditLock(op, result, id);
        sendLockResult(sock, result);
    }

    void handleLockFaceEnabled(QTcpSocket &sock, const Request &req)
    {
        if (req.method != QLatin1String("POST")) {
            sendLockMethodNotAllowed(sock);
            return;
        }
        if (!requireLock(sock))
            return;
        const QString op = QStringLiteral("lock_face_enabled");
        QJsonObject body;
        if (!parseJsonBodyObject(req.body, &body)) {
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_json"),
                              QStringLiteral("invalid json body"), QString());
            return;
        }
        const QJsonValue enabledValue = body.value(QStringLiteral("enabled"));
        if (!enabledValue.isBool()) {
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_face"),
                              QStringLiteral("enabled must be a boolean"), QString());
            return;
        }
        const bool enabled = enabledValue.toBool();
        // Neither direction checks the master PIN (mirrors PC LockPage); any
        // pin sent is ignored. Disabling stops an in-flight verification;
        // enabling with a template present may trigger the model download.
        LockCallResult result;
        result.invoked = runOnLockThread([&]() {
            lock->setFaceEnabled(enabled);
            result.status = 200;
            result.auditStatus = QStringLiteral("ok");
            result.payload = QJsonObject{{QStringLiteral("ok"), true},
                                         {QStringLiteral("enabled"), lock->faceEnabled()}};
        });
        auditLock(op, result, QString());
        sendLockResult(sock, result);
    }

    void handleLockFaceDelete(QTcpSocket &sock, const Request &req)
    {
        if (req.method != QLatin1String("POST")) {
            sendLockMethodNotAllowed(sock);
            return;
        }
        if (!requireLock(sock))
            return;
        const QString op = QStringLiteral("lock_face_delete");
        QJsonObject body;
        if (!parseJsonBodyObject(req.body, &body)) {
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_json"),
                              QStringLiteral("invalid json body"), QString());
            return;
        }
        const QJsonValue targetValue = body.value(QStringLiteral("target"));
        QString target;
        if (!targetValue.isUndefined() && !targetValue.isNull()) {
            if (!targetValue.isString()) {
                rejectLockRequest(sock, op, 400, QStringLiteral("invalid_face"),
                                  QStringLiteral("target must be a string"), QString());
                return;
            }
            target = targetValue.toString();
        }
        const QString auditName = target.isEmpty() ? QStringLiteral("main") : target;
        const QJsonValue pinValue = body.value(QStringLiteral("pin"));
        if (!pinValue.isString() || pinValue.toString().isEmpty()) {
            // Never call verifyPin("") — it would consume a biometric grant.
            rejectLockRequest(sock, op, 400, QStringLiteral("invalid_pin"),
                              QStringLiteral("missing pin"), auditName);
            return;
        }
        const QString pin = pinValue.toString();
        LockCallResult result;
        result.invoked = runOnLockThread([&]() {
            if (!target.isEmpty() && !lockRuleExists(target)) {
                result.status = 404;
                result.code = QStringLiteral("unknown_rule");
                result.error = QStringLiteral("规则不存在");
                result.auditStatus = QStringLiteral("error");
                return;
            }
            if (!lock->verifyPin(pin)) {
                result.status = 403;
                result.code = QStringLiteral("bad_pin");
                result.error = lock->actionError();
                result.auditStatus = QStringLiteral("bad_pin");
                return;
            }
            lock->deleteFace(target);
            result.status = 200;
            result.auditStatus = QStringLiteral("ok");
            if (target.isEmpty()) {
                result.payload = QJsonObject{{QStringLiteral("ok"), true},
                                             {QStringLiteral("target"), QLatin1String("")},
                                             {QStringLiteral("mainEnrolled"),
                                              lock->faceMainEnrolled()}};
            } else {
                result.payload = QJsonObject{{QStringLiteral("ok"), true},
                                             {QStringLiteral("target"), target},
                                             {QStringLiteral("hasFace"),
                                              lockRuleHasOwnFace(target)}};
            }
        });
        auditLock(op, result, auditName);
        sendLockResult(sock, result);
    }

    // ---- server loop ------------------------------------------------------
    void runAcceptLoop()
    {
        ensureWinsock();
        const int bindPort = port();
        SOCKET listenSock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        auto fail = [&](const QString &message) {
            if (listenSock != INVALID_SOCKET)
                ::closesocket(listenSock);
            {
                std::lock_guard<std::mutex> lock(stateMutex);
                listening.store(false);
                listenError = message;
            }
            stateCv.notify_all();
            notifyChanged();
        };
        if (listenSock == INVALID_SOCKET) {
            fail(QStringLiteral("无法创建监听套接字"));
            return;
        }
        int yes = 1;
        ::setsockopt(listenSock, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                     reinterpret_cast<const char *>(&yes), sizeof(yes));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = htons(quint16(bindPort));
        if (::bind(listenSock, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
            fail(QStringLiteral("端口 %1 被占用或无法监听").arg(bindPort));
            return;
        }
        if (::listen(listenSock, SOMAXCONN) != 0) {
            fail(QStringLiteral("端口 %1 无法监听").arg(bindPort));
            return;
        }
        {
            std::lock_guard<std::mutex> lock(stateMutex);
            listenError.clear();
            listening.store(true);
        }
        stateCv.notify_all();
        notifyChanged();
        while (!stop.load()) {
            fd_set readfds;
            FD_ZERO(&readfds);
            FD_SET(listenSock, &readfds);
            timeval tv{0, 200000};
            const int ready = ::select(0, &readfds, nullptr, nullptr, &tv);
            if (ready <= 0)
                continue;
            sockaddr_in peer{};
            int peerLen = sizeof(peer);
            SOCKET client = ::accept(listenSock, reinterpret_cast<sockaddr *>(&peer), &peerLen);
            if (client == INVALID_SOCKET)
                continue;
            {
                std::lock_guard<std::mutex> lock(connMutex);
                connFds.insert(qintptr(client));
                ++activeConns;
            }
            std::thread([this, client]() {
                handleConnection(qintptr(client));
                {
                    std::lock_guard<std::mutex> lock(connMutex);
                    connFds.erase(qintptr(client));
                    --activeConns;
                }
                connCv.notify_all();
            }).detach();
        }
        ::closesocket(listenSock);
        {
            std::lock_guard<std::mutex> lock(stateMutex);
            listening.store(false);
        }
        stateCv.notify_all();
    }

    void handleConnection(qintptr fd)
    {
        QTcpSocket sock;
        if (!sock.setSocketDescriptor(fd)) {
            ::closesocket(SOCKET(fd));
            return;
        }
        sock.setSocketOption(QAbstractSocket::LowDelayOption, 1);
        Request req;
        if (readRequest(sock, &req))
            route(sock, req);
        sock.close();
    }

    void stopServer()
    {
        if (firewallThread.joinable())
            firewallThread.join();
        if (!thread.joinable())
            return;
        stop.store(true);
        {
            std::lock_guard<std::mutex> lock(connMutex);
            for (qintptr fd : connFds)
                ::shutdown(SOCKET(fd), SD_BOTH);
        }
        thread.join();
        {
            std::unique_lock<std::mutex> lock(connMutex);
            connCv.wait_for(lock, std::chrono::seconds(10),
                            [this]() { return activeConns == 0; });
        }
        stop.store(false);
        listening.store(false);
        notifyChanged();
    }
};

// ---------------------------------------------------------------------------

IntendHttpServer::IntendHttpServer(Settings *settings, AwayService *away, LockService *lock,
                                   std::function<void()> lockNow, QObject *parent)
    : QObject(parent)
    , m_impl(new Impl(this, settings, away, lock, std::move(lockNow)))
{
    m_impl->refreshLan();
}

IntendHttpServer::~IntendHttpServer()
{
    if (m_impl)
        m_impl->stopServer();
}

bool IntendHttpServer::enabled() const
{
    return m_impl->store.enabled();
}

void IntendHttpServer::setEnabled(bool value)
{
    if (enabled() == value) {
        emit changed();
        return;
    }
    if (value)
        m_impl->store.ensureToken();
    m_impl->store.setEnabled(value);
    if (value) {
        start();
        m_impl->refreshFirewall(false);
    } else {
        stop();
    }
    emit changed();
}

bool IntendHttpServer::listening() const
{
    return m_impl->listening.load();
}

int IntendHttpServer::port() const
{
    return m_impl->port();
}

void IntendHttpServer::setPortOverride(int port)
{
    m_impl->portOverride = port;
    emit changed();
}

QString IntendHttpServer::token() const
{
    return m_impl->store.token();
}

QString IntendHttpServer::primaryUrl() const
{
    QString ip = QStringLiteral("127.0.0.1");
    {
        std::lock_guard<std::mutex> lock(m_impl->stateMutex);
        if (!m_impl->lan.isEmpty())
            ip = m_impl->lan.first().ip;
    }
    return QStringLiteral("http://%1:%2/m?t=%3").arg(ip).arg(port()).arg(token());
}

QStringList IntendHttpServer::urls() const
{
    const QString tok = token();
    const int p = port();
    QStringList out;
    {
        std::lock_guard<std::mutex> lock(m_impl->stateMutex);
        for (const IntendNet::LanAddress &addr : m_impl->lan)
            out.append(QStringLiteral("http://%1:%2/m?t=%3").arg(addr.ip).arg(p).arg(tok));
    }
    out.append(QStringLiteral("http://127.0.0.1:%1/m?t=%2").arg(p).arg(tok));
    return out;
}

QVariantList IntendHttpServer::addresses() const
{
    QVariantList out;
    std::lock_guard<std::mutex> lock(m_impl->stateMutex);
    for (const IntendNet::LanAddress &addr : m_impl->lan) {
        QVariantMap map;
        map.insert(QStringLiteral("ip"), addr.ip);
        map.insert(QStringLiteral("label"), addr.label);
        map.insert(QStringLiteral("virtual"), addr.isVirtual);
        out.push_back(map);
    }
    return out;
}

QString IntendHttpServer::qrSource() const
{
    return QStringLiteral("image://intendqr/qr?u=")
           + QString::fromLatin1(QUrl::toPercentEncoding(primaryUrl()));
}

QString IntendHttpServer::firewallState() const
{
    std::lock_guard<std::mutex> lock(m_impl->stateMutex);
    return m_impl->firewallState;
}

bool IntendHttpServer::firewallBusy() const
{
    return m_impl->firewallBusy.load();
}

QString IntendHttpServer::lastPhoneSeen() const
{
    return m_impl->store.lastPhoneSeen();
}

QString IntendHttpServer::lastPhoneName() const
{
    return m_impl->store.lastPhoneName();
}

QString IntendHttpServer::error() const
{
    std::lock_guard<std::mutex> lock(m_impl->stateMutex);
    return m_impl->listenError;
}

QString IntendHttpServer::permissionNotice() const
{
    return QStringLiteral(
        "开启后，持有配对令牌的设备可以读取本机当前用户可读的任意文件（直连只读通道），"
        "并可经信使读写删本机文件（需开启离开一下且已配置 API）。可随时关闭开关或重置令牌。");
}

void IntendHttpServer::start()
{
    if (m_impl->thread.joinable())
        return;
    m_impl->stop.store(false);
    {
        std::lock_guard<std::mutex> lock(m_impl->stateMutex);
        m_impl->listenError.clear();
    }
    const QString ensuredToken = m_impl->store.ensureToken();
    if (ensuredToken.isEmpty()) {
        {
            std::lock_guard<std::mutex> lock(m_impl->stateMutex);
            m_impl->listenError = QStringLiteral("无法写入 inten.json（配对令牌），InTend 未启动");
        }
        m_impl->notifyChanged();
        emit changed();
        return;
    }
    m_impl->uploads.setInboxDir(m_impl->inboxDir());
    m_impl->uploads.sweep(QDateTime::currentMSecsSinceEpoch());
    m_impl->store.pruneTickets();
    m_impl->refreshLan();
    m_impl->thread = std::thread([this]() { m_impl->runAcceptLoop(); });
    // Wait briefly for the bind outcome so callers can probe immediately.
    {
        std::unique_lock<std::mutex> lock(m_impl->stateMutex);
        m_impl->stateCv.wait_for(lock, std::chrono::seconds(2),
                                 [this]() { return m_impl->listening.load()
                                                   || !m_impl->listenError.isEmpty(); });
    }
    {
        bool needFirewall = false;
        {
            std::lock_guard<std::mutex> lock(m_impl->stateMutex);
            needFirewall = m_impl->firewallState == QLatin1String("unknown");
        }
        if (needFirewall)
            m_impl->refreshFirewall(false);
    }
    emit changed();
}

void IntendHttpServer::stop()
{
    m_impl->stopServer();
}

void IntendHttpServer::resetToken()
{
    m_impl->store.rotateToken();
    emit changed();
}

void IntendHttpServer::applyFirewall()
{
    m_impl->refreshFirewall(true);
}

void IntendHttpServer::refresh()
{
    m_impl->refreshLan();
    if (m_impl->firewallState == QLatin1String("unknown") && !m_impl->firewallBusy.load())
        m_impl->refreshFirewall(false);
    emit changed();
}

void IntendHttpServer::clearError()
{
    {
        std::lock_guard<std::mutex> lock(m_impl->stateMutex);
        m_impl->listenError.clear();
    }
    emit changed();
}

bool IntendHttpServer::isRunning() const
{
    return m_impl->thread.joinable() && m_impl->listening.load();
}

quint16 IntendHttpServer::activePort() const
{
    return quint16(port());
}

void IntendHttpServer::setStaticAssetRoot(const QString &dir)
{
    m_impl->staticAssetRoot = dir;
}

void IntendHttpServer::setRequireTokenForTests(bool require)
{
    std::lock_guard<std::mutex> lock(m_impl->stateMutex);
    m_impl->requireTokenForTests = require;
}

QJsonObject IntendHttpServer::probeJson() const
{
    const QString configDir = Settings::configDir();
    IntendStore store(configDir);
    NearbyStore nearby(configDir);
    QString warning;
    nearby.load(&warning);
    AwayStore awayStore(configDir);
    awayStore.load(&warning);
    bool awayEnabled = false;
    QString apiUrl;
    QString model;
    if (m_impl->settings) {
        awayEnabled = m_impl->settings->awayEnabled();
        apiUrl = m_impl->settings->awayApiUrl();
        model = m_impl->settings->awayModel();
    } else {
        const QSettings ini(Settings::configFile(), QSettings::IniFormat);
        awayEnabled = ini.value(QStringLiteral("away.enabled"), false).toBool();
        apiUrl = ini.value(QStringLiteral("away.apiUrl")).toString();
        model = ini.value(QStringLiteral("away.model")).toString();
    }
    bool listeningNow = m_impl->listening.load();
    if (!listeningNow && !m_impl->thread.joinable()) {
        // CLI probe: check whether another Tender instance is listening.
        ensureWinsock();
        SOCKET probe = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (probe != INVALID_SOCKET) {
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = htons(quint16(port()));
            if (::connect(probe, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0)
                listeningNow = true;
            ::closesocket(probe);
        }
    }
    QJsonObject out;
    out.insert(QStringLiteral("enabled"), store.enabled());
    out.insert(QStringLiteral("listening"), listeningNow);
    out.insert(QStringLiteral("port"), port());
    out.insert(QStringLiteral("hasPairedPhone"), store.hasPairedPhone());
    out.insert(QStringLiteral("lastPhoneSeen"),
               store.lastPhoneSeen().isEmpty() ? QJsonValue() : QJsonValue(store.lastPhoneSeen()));
    out.insert(QStringLiteral("apiConfigured"),
               !apiUrl.trimmed().isEmpty() && !model.trimmed().isEmpty()
                   && awayStore.hasApiKey());
    out.insert(QStringLiteral("awayEnabled"), awayEnabled);
    out.insert(QStringLiteral("trustedPeerCount"), nearby.trustedPeers().size());
    return out;
}

// ---------------------------------------------------------------------------

IntendQrProvider::IntendQrProvider(IntendHttpServer *server)
    : QQuickImageProvider(QQuickImageProvider::Image)
    , m_server(server)
{
}

QImage IntendQrProvider::requestImage(const QString &id, QSize *size,
                                      const QSize &requestedSize)
{
    Q_UNUSED(id);
    if (!m_server)
        return {};
    const QString url = m_server->primaryUrl();
    QImage image = QrCodec::render(url, 8, nullptr);
    if (image.isNull())
        return {};
    if (size)
        *size = image.size();
    if (requestedSize.isValid() && !requestedSize.isEmpty())
        image = image.scaled(requestedSize, Qt::KeepAspectRatio, Qt::FastTransformation);
    return image;
}
