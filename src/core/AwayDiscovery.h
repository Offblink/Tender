#pragma once

#include "core/AwayProtocol.h"

#include <QByteArray>
#include <QHostAddress>
#include <QJsonObject>
#include <QString>
#include <QVector>

#include <atomic>

struct AwayDiscoveredPeer {
    QString deviceId;
    QString name;
    QString host;
    quint16 tcpPort = AwayProtocol::kTcpPort;

    QJsonObject toJson() const;
};

/// LAN discovery for Away mode over UDP 47657:
///   requester -> broadcast: {"type":"away-find","v":1,"deviceId":"<B>","nonce":"<random>"}
///   helper    -> unicast:   {"type":"away-here","v":1,"deviceId":"<A>","name":"<A>","tcpPort":47656}
/// Discovery is only a hint; authentication still happens in AwaySession.
class AwayDiscovery
{
public:
    static QJsonObject makeFind(const QString &deviceId, const QString &nonce);
    static QJsonObject makeHere(const QString &deviceId, const QString &name,
                                quint16 tcpPort = AwayProtocol::kTcpPort,
                                quint64 nowMs = 0);
    static bool parseFind(const QJsonObject &object, QString *deviceId = nullptr,
                          QString *nonce = nullptr);
    static bool parseHere(const QJsonObject &object, AwayDiscoveredPeer *peer,
                          quint64 nowMs = 0);

    /// Broadcasts away-find and collects unicast away-here replies. Also probes
    /// 127.0.0.1 so local loopback tests work without a LAN.
    static QVector<AwayDiscoveredPeer> findPeers(const QString &selfDeviceId, int timeoutMs = 1500,
                                                 int attempts = 2,
                                                 const std::atomic<bool> *cancel = nullptr,
                                                 quint16 udpPort = AwayProtocol::kUdpPort,
                                                 bool includeLoopback = true);

    /// UDP responder used by an Away listener.
    class Responder
    {
    public:
        Responder();
        ~Responder();
        Responder(const Responder &) = delete;
        Responder &operator=(const Responder &) = delete;

        bool start(const QString &deviceId, const QString &name,
                   quint16 tcpPort = AwayProtocol::kTcpPort, QString *error = nullptr,
                   quint16 udpPort = AwayProtocol::kUdpPort,
                   const QHostAddress &bindAddress = QHostAddress::AnyIPv4);
        void stop();
        bool isRunning() const;
        quint16 boundPort() const;

    private:
        struct Impl;
        Impl *d = nullptr;
    };
};
