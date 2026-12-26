#include "core/PickerIpcService.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLocalServer>
#include <QLocalSocket>

namespace {

constexpr int kMaxRequestBytes = 65536;
constexpr int kMaxTitle = 200;
constexpr int kMaxFilter = 500;
constexpr int kMaxPath = 1024;
constexpr int kMaxName = 260;
constexpr int kMaxExt = 32;
constexpr int kMaxRequester = 128;

QString normalizeMode(const QString &raw)
{
    const QString m = raw.trimmed().toLower();
    if (m == QLatin1String("open") || m == QLatin1String("openfile"))
        return QStringLiteral("open");
    if (m == QLatin1String("save") || m == QLatin1String("savefile"))
        return QStringLiteral("save");
    if (m == QLatin1String("folder") || m == QLatin1String("pickfolder"))
        return QStringLiteral("folder");
    return {};
}

} // namespace

PickerIpcService::PickerIpcService(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<PickerIpcRequest>("PickerIpcRequest");
}

PickerIpcService::~PickerIpcService()
{
    close();
}

bool PickerIpcService::listen(const QString &name, QString *error)
{
    close();
    if (name.trimmed().isEmpty()) {
        if (error)
            *error = QStringLiteral("empty IPC name");
        return false;
    }
    m_name = name.trimmed();
    m_server = new QLocalServer(this);
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(m_name);
    if (!m_server->listen(m_name)) {
        if (error)
            *error = m_server->errorString();
        m_server->deleteLater();
        m_server = nullptr;
        return false;
    }
    connect(m_server, &QLocalServer::newConnection, this, &PickerIpcService::onNewConnection);
    return true;
}

void PickerIpcService::close()
{
    if (m_active) {
        QLocalSocket *s = m_active;
        m_active = nullptr;
        m_activeId.clear();
        m_buffers.remove(s);
        s->abort();
        s->deleteLater();
    }
    for (QLocalSocket *s : m_buffers.keys()) {
        if (s) {
            s->abort();
            s->deleteLater();
        }
    }
    m_buffers.clear();
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
}

void PickerIpcService::onNewConnection()
{
    if (!m_server)
        return;
    while (QLocalSocket *socket = m_server->nextPendingConnection()) {
        m_buffers.insert(socket, QByteArray());
        connect(socket, &QLocalSocket::readyRead, this,
                [this, socket]() { onReadyRead(socket); });
        connect(socket, &QLocalSocket::disconnected, this,
                [this, socket]() { onDisconnected(socket); });
    }
}

void PickerIpcService::onReadyRead(QLocalSocket *socket)
{
    if (!socket || !m_buffers.contains(socket))
        return;
    QByteArray &buf = m_buffers[socket];
    buf += socket->readAll();
    if (buf.size() > kMaxRequestBytes) {
        sendAndClose(socket, makeResponse(QString(), QStringLiteral("error"), {},
                                          QStringLiteral("request too large")));
        return;
    }
    const int nl = buf.indexOf('\n');
    if (nl < 0)
        return;
    const QByteArray line = buf.left(nl);
    buf.clear();

    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(line, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        sendAndClose(socket, makeResponse(QString(), QStringLiteral("error"), {},
                                          QStringLiteral("invalid JSON")));
        return;
    }
    const QJsonObject obj = doc.object();
    const QString id = obj.value(QStringLiteral("id")).toString();
    if (m_active) {
        sendAndClose(socket, makeResponse(id, QStringLiteral("busy"), {},
                                          QStringLiteral("picker busy")));
        return;
    }
    PickerIpcRequest req;
    QString error;
    if (!parseRequest(obj, &req, &error)) {
        sendAndClose(socket, makeResponse(id, QStringLiteral("error"), {}, error));
        return;
    }
    m_active = socket;
    m_activeId = req.id;
    emit pickRequested(req);
}

void PickerIpcService::onDisconnected(QLocalSocket *socket)
{
    if (!socket)
        return;
    const bool wasActive = (m_active == socket);
    if (wasActive) {
        m_active = nullptr;
        m_activeId.clear();
    }
    m_buffers.remove(socket);
    socket->deleteLater();
    if (wasActive)
        emit clientDisconnected();
}

void PickerIpcService::sendAndClose(QLocalSocket *socket, const QJsonObject &response)
{
    if (!socket)
        return;
    if (m_active == socket) {
        m_active = nullptr;
        m_activeId.clear();
    }
    m_buffers.remove(socket);
    const QByteArray payload = QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n';
    if (socket->state() == QLocalSocket::ConnectedState) {
        socket->write(payload);
        socket->flush();
        socket->waitForBytesWritten(200);
        socket->disconnectFromServer();
    }
    socket->deleteLater();
}

void PickerIpcService::finish(const QString &result, const QStringList &paths,
                              const QString &error)
{
    if (!m_active)
        return;
    QLocalSocket *socket = m_active;
    const QString id = m_activeId;
    sendAndClose(socket, makeResponse(id, result, paths, error));
}

bool PickerIpcService::parseRequest(const QJsonObject &obj, PickerIpcRequest *out,
                                    QString *error)
{
    auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    if (!out)
        return fail(QStringLiteral("internal error"));
    const int version = obj.value(QStringLiteral("v")).toInt(-1);
    if (version != 1)
        return fail(QStringLiteral("unsupported protocol version"));
    const QString id = obj.value(QStringLiteral("id")).toString().trimmed();
    if (id.isEmpty() || id.size() > 128)
        return fail(QStringLiteral("missing or invalid id"));
    const QString mode = normalizeMode(obj.value(QStringLiteral("mode")).toString());
    if (mode.isEmpty())
        return fail(QStringLiteral("unsupported mode"));
    bool multi = false;
    const QJsonValue multiVal = obj.value(QStringLiteral("multi"));
    if (!multiVal.isUndefined() && !multiVal.isNull()) {
        if (!multiVal.isBool())
            return fail(QStringLiteral("invalid field type"));
        multi = multiVal.toBool();
    }
    if (multi && mode != QLatin1String("open"))
        return fail(QStringLiteral("multi-select is only supported in open mode"));

    auto bounded = [](const QJsonObject &o, const QString &key, int maxLen,
                      QString *target) -> bool {
        const QJsonValue v = o.value(key);
        if (v.isUndefined() || v.isNull()) {
            target->clear();
            return true;
        }
        if (!v.isString())
            return false;
        const QString s = v.toString();
        if (s.size() > maxLen)
            return false;
        *target = s;
        return true;
    };

    PickerIpcRequest req;
    req.id = id;
    req.mode = mode;
    if (!bounded(obj, QStringLiteral("title"), kMaxTitle, &req.title)
        || !bounded(obj, QStringLiteral("filter"), kMaxFilter, &req.filter)
        || !bounded(obj, QStringLiteral("startDir"), kMaxPath, &req.startDir)
        || !bounded(obj, QStringLiteral("suggestedName"), kMaxName, &req.suggestedName)
        || !bounded(obj, QStringLiteral("defaultExt"), kMaxExt, &req.defaultExt)
        || !bounded(obj, QStringLiteral("requester"), kMaxRequester, &req.requester))
        return fail(QStringLiteral("invalid or overly long string field"));

    const QJsonValue hwndVal = obj.value(QStringLiteral("ownerHwnd"));
    if (hwndVal.isString()) {
        bool ok = false;
        const qulonglong v = hwndVal.toString().toULongLong(&ok);
        req.ownerHwnd = ok ? quintptr(v) : 0;
    } else if (hwndVal.isDouble()) {
        req.ownerHwnd = quintptr(hwndVal.toDouble(0));
    }

    const QJsonValue rectVal = obj.value(QStringLiteral("ownerRect"));
    if (rectVal.isArray()) {
        const QJsonArray a = rectVal.toArray();
        if (a.size() == 4) {
            const int x = a.at(0).toInt();
            const int y = a.at(1).toInt();
            const int w = a.at(2).toInt();
            const int h = a.at(3).toInt();
            if (w > 0 && h > 0)
                req.ownerRect = QRect(x, y, w, h);
        }
    }
    req.multi = multi;
    *out = req;
    if (error)
        error->clear();
    return true;
}

QJsonObject PickerIpcService::makeResponse(const QString &id, const QString &result,
                                           const QStringList &paths, const QString &error)
{
    QJsonObject out;
    out.insert(QStringLiteral("v"), 1);
    out.insert(QStringLiteral("id"), id);
    out.insert(QStringLiteral("result"), result);
    QJsonArray arr;
    for (const QString &path : paths)
        arr.append(QDir::toNativeSeparators(path));
    out.insert(QStringLiteral("paths"), arr);
    out.insert(QStringLiteral("error"), error);
    return out;
}
