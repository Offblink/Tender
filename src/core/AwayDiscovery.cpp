#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

#include "core/AwayDiscovery.h"

#include "core/NearbyCrypto.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkInterface>
#include <QSet>
#include <QUdpSocket>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace {

bool parseUdpObject(const QByteArray &bytes, QJsonObject *out)
{
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    if (out)
        *out = doc.object();
    return true;
}

} // namespace

QJsonObject AwayDiscoveredPeer::toJson() const
{
    QJsonObject object;
    object.insert(QStringLiteral("deviceId"), deviceId);
    object.insert(QStringLiteral("name"), name);
    object.insert(QStringLiteral("host"), host);
    object.insert(QStringLiteral("tcpPort"), int(tcpPort));
    return object;
}

QJsonObject AwayDiscovery::makeFind(const QString &deviceId, const QString &nonce)
{
    QJsonObject object;
    object.insert(QStringLiteral("type"), QStringLiteral("away-find"));
    object.insert(QStringLiteral("v"), AwayProtocol::kVersion);
    object.insert(QStringLiteral("deviceId"), deviceId);
    const QString value = nonce.isEmpty()
                              ? QString::fromLatin1(NearbyCrypto::randomBytes(8).toHex())
                              : nonce;
    object.insert(QStringLiteral("nonce"), value);
    return object;
}

QJsonObject AwayDiscovery::makeHere(const QString &deviceId, const QString &name,
                                    quint16 tcpPort, quint64 nowMs)
{
    Q_UNUSED(nowMs);
    QJsonObject object;
    object.insert(QStringLiteral("type"), QStringLiteral("away-here"));
    object.insert(QStringLiteral("v"), AwayProtocol::kVersion);
    object.insert(QStringLiteral("deviceId"), deviceId);
    object.insert(QStringLiteral("name"), name);
    object.insert(QStringLiteral("tcpPort"), int(tcpPort));
    return object;
}

bool AwayDiscovery::parseFind(const QJsonObject &object, QString *deviceId, QString *nonce)
{
    if (object.value(QStringLiteral("type")).toString() != QStringLiteral("away-find"))
        return false;
    if (object.value(QStringLiteral("v")).toInt(-1) != AwayProtocol::kVersion)
        return false;
    const QJsonValue idValue = object.value(QStringLiteral("deviceId"));
    if (!idValue.isString() || idValue.toString().trimmed().isEmpty())
        return false;
    const QJsonValue nonceValue = object.value(QStringLiteral("nonce"));
    if (!nonceValue.isString())
        return false;
    if (deviceId)
        *deviceId = idValue.toString();
    if (nonce)
        *nonce = nonceValue.toString();
    return true;
}

bool AwayDiscovery::parseHere(const QJsonObject &object, AwayDiscoveredPeer *peer,
                              quint64 nowMs)
{
    Q_UNUSED(nowMs);
    if (object.value(QStringLiteral("type")).toString() != QStringLiteral("away-here"))
        return false;
    if (object.value(QStringLiteral("v")).toInt(-1) != AwayProtocol::kVersion)
        return false;
    const QString id = object.value(QStringLiteral("deviceId")).toString();
    if (id.trimmed().isEmpty())
        return false;
    const QJsonValue portValue = object.value(QStringLiteral("tcpPort"));
    int port = int(AwayProtocol::kTcpPort);
    if (portValue.isDouble()) {
        const double raw = portValue.toDouble();
        if (raw < 1.0 || raw > 65535.0)
            return false;
        port = int(raw);
    } else if (!portValue.isUndefined()) {
        return false;
    }
    if (peer) {
        peer->deviceId = id;
        peer->name = object.value(QStringLiteral("name")).toString();
        peer->tcpPort = quint16(port);
    }
    return true;
}

QVector<AwayDiscoveredPeer> AwayDiscovery::findPeers(const QString &selfDeviceId,
                                                     int timeoutMs, int attempts,
                                                     const std::atomic<bool> *cancel,
                                                     quint16 udpPort,
                                                     bool includeLoopback)
{
    QVector<AwayDiscoveredPeer> peers;
    QUdpSocket socket;
    if (!socket.bind(QHostAddress::AnyIPv4, 0))
        return peers;
#if defined(_WIN32)
    {
        const qintptr fd = socket.socketDescriptor();
        if (fd != -1) {
            BOOL enabled = TRUE;
            ::setsockopt(SOCKET(fd), SOL_SOCKET, SO_BROADCAST,
                         reinterpret_cast<const char *>(&enabled), sizeof(enabled));
        }
    }
#endif
    // Broadcast to 255.255.255.255 plus each interface's subnet broadcast and
    // loopback for local tests.

    QVector<QHostAddress> targets;
    auto addTarget = [&targets](const QHostAddress &address) {
        for (const QHostAddress &existing : targets) {
            if (existing == address)
                return;
        }
        targets.push_back(address);
    };
    addTarget(QHostAddress(QHostAddress::Broadcast));
    if (includeLoopback)
        addTarget(QHostAddress(QHostAddress::LocalHost));
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!(flags & QNetworkInterface::IsUp) || (flags & QNetworkInterface::IsLoopBack))
            continue;
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            const quint32 ip = entry.ip().toIPv4Address();
            const quint32 mask = entry.netmask().toIPv4Address();
            if (mask == 0)
                continue;
            const quint32 broadcast = ip | ~mask;
            addTarget(QHostAddress(broadcast));
        }
    }

    const int safeAttempts = qMax(1, attempts);
    const qint64 perAttempt = qMax(50, timeoutMs / safeAttempts);
    const QByteArray payload =
        QJsonDocument(makeFind(selfDeviceId, QString::fromLatin1(NearbyCrypto::randomBytes(8).toHex())))
            .toJson(QJsonDocument::Compact);
    QSet<QString> seen;

    for (int attempt = 0; attempt < safeAttempts; ++attempt) {
        if (cancel && cancel->load())
            break;
        for (const QHostAddress &target : targets)
            socket.writeDatagram(payload, target, udpPort);

        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < perAttempt) {
            if (cancel && cancel->load())
                break;
            const qint64 remaining = perAttempt - timer.elapsed();
            if (remaining <= 0)
                break;
            if (!socket.waitForReadyRead(int(std::min<qint64>(remaining, 100)))) {
                if (socket.state() != QAbstractSocket::BoundState)
                    break;
                continue;
            }
            while (socket.hasPendingDatagrams()) {
                QByteArray buffer;
                buffer.resize(int(socket.pendingDatagramSize()));
                QHostAddress sender;
                quint16 senderPort = 0;
                const qint64 read = socket.readDatagram(buffer.data(), buffer.size(), &sender,
                                                        &senderPort);
                if (read < 0)
                    continue;
                buffer.truncate(int(read));
                QJsonObject object;
                if (!parseUdpObject(buffer, &object))
                    continue;
                AwayDiscoveredPeer peer;
                if (!parseHere(object, &peer))
                    continue;
                if (peer.deviceId == selfDeviceId)
                    continue;
                peer.host = sender.toString();
                const QString key = peer.deviceId + QLatin1Char('|') + peer.host + QLatin1Char('|')
                                    + QString::number(peer.tcpPort);
                if (seen.contains(key))
                    continue;
                seen.insert(key);
                peers.push_back(peer);
            }
        }
    }
    return peers;
}

struct AwayDiscovery::Responder::Impl {
    std::thread thread;
    std::atomic<bool> running{false};
    std::atomic<bool> stopFlag{false};
    quint16 boundPort = 0;
    std::mutex mutex;
    std::condition_variable cv;
    bool ready = false;
    bool bindOk = false;
    QString error;
    QString deviceId;
    QString name;
    quint16 tcpPort = AwayProtocol::kTcpPort;
    quint16 udpPort = AwayProtocol::kUdpPort;
    QHostAddress bindAddress = QHostAddress::AnyIPv4;

    void loop()
    {
        QUdpSocket socket;
        const bool bound = socket.bind(bindAddress, udpPort);
        {
            std::lock_guard<std::mutex> lock(mutex);
            bindOk = bound;
            boundPort = bound ? socket.localPort() : 0;
            ready = true;
            if (!bound)
                error = QStringLiteral("UDP 发现端口绑定失败（%1）").arg(socket.errorString());
        }
        cv.notify_all();
        if (!bound) {
            running.store(false);
            return;
        }
        while (!stopFlag.load()) {
            if (!socket.waitForReadyRead(200)) {
                if (stopFlag.load())
                    break;
                continue;
            }
            while (socket.hasPendingDatagrams()) {
                QByteArray buffer;
                buffer.resize(int(socket.pendingDatagramSize()));
                QHostAddress sender;
                quint16 senderPort = 0;
                const qint64 read = socket.readDatagram(buffer.data(), buffer.size(), &sender,
                                                        &senderPort);
                if (read < 0)
                    continue;
                buffer.truncate(int(read));
                QJsonObject object;
                if (!parseUdpObject(buffer, &object))
                    continue;
                if (!AwayDiscovery::parseFind(object))
                    continue;
                const QByteArray reply = QJsonDocument(
                                             AwayDiscovery::makeHere(deviceId, name, tcpPort))
                                             .toJson(QJsonDocument::Compact);
                socket.writeDatagram(reply, sender, senderPort);
            }
        }
        socket.close();
        running.store(false);
    }
};

AwayDiscovery::Responder::Responder()
    : d(new Impl)
{
}

AwayDiscovery::Responder::~Responder()
{
    stop();
    delete d;
    d = nullptr;
}

bool AwayDiscovery::Responder::start(const QString &deviceId, const QString &name,
                                     quint16 tcpPort, QString *error, quint16 udpPort,
                                     const QHostAddress &bindAddress)
{
    if (error)
        error->clear();
    if (!d)
        d = new Impl;
    if (d->thread.joinable()) {
        stop();
        delete d;
        d = new Impl;
    }
    d->deviceId = deviceId;
    d->name = name;
    d->tcpPort = tcpPort;
    d->udpPort = udpPort;
    d->bindAddress = bindAddress;
    d->stopFlag.store(false);
    d->ready = false;
    d->bindOk = false;
    d->boundPort = 0;
    d->error.clear();
    d->running.store(true);
    d->thread = std::thread([impl = d]() { impl->loop(); });
    {
        std::unique_lock<std::mutex> lock(d->mutex);
        if (!d->cv.wait_for(lock, std::chrono::seconds(3), [this]() { return d->ready; })) {
            if (error)
                *error = QStringLiteral("UDP 发现线程启动超时");
            d->stopFlag.store(true);
            d->thread.detach();
            d->running.store(false);
            return false;
        }
    }
    if (!d->bindOk) {
        if (error)
            *error = d->error;
        if (d->thread.joinable())
            d->thread.join();
        d->running.store(false);
        return false;
    }
    return true;
}

void AwayDiscovery::Responder::stop()
{
    if (!d)
        return;
    d->stopFlag.store(true);
    if (d->thread.joinable())
        d->thread.join();
    d->running.store(false);
}

bool AwayDiscovery::Responder::isRunning() const
{
    return d && d->running.load();
}

quint16 AwayDiscovery::Responder::boundPort() const
{
    return d ? d->boundPort : 0;
}
