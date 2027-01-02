#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include "core/IntendNet.h"
#include "core/IntendProtocol.h"

#include <QElapsedTimer>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QProcess>
#include <QUdpSocket>

#include <algorithm>

namespace IntendNet {

namespace {

bool looksVirtual(const QString &name, const QString &description, const QString &ip)
{
    const QString hay = (name + QLatin1Char(' ') + description).toLower();
    for (const char *needle : {"vmware", "virtualbox", "vbox", "vethernet", "hyper-v", "wsl",
                               "docker", "radmin", "zerotier", "tailscale", "tap-", "tun",
                               "wintun", "openvpn", "wireguard", "npcap", "loopback", "bluetooth",
                               "pseudo", "wan miniport", "teredo", "isatap"}) {
        if (hay.contains(QString::fromLatin1(needle)))
            return true;
    }
    // Radmin VPN default range 26.0.0.0/8.
    if (ip.startsWith(QStringLiteral("26.")))
        return true;
    return false;
}

} // namespace

QString primaryLanIp()
{
    QUdpSocket socket;
    // A UDP connect only sets the peer address and resolves the outgoing
    // route; nothing is transmitted and no handshake occurs.
    socket.connectToHost(QHostAddress(QStringLiteral("8.8.8.8")), 80);
    if (socket.state() != QAbstractSocket::ConnectedState
        && socket.state() != QAbstractSocket::ConnectingState) {
        // Some Qt builds report UnconnectedState until the first datagram;
        // fall through to the local address anyway.
    }
    const QHostAddress local = socket.localAddress();
    const QString ip = local.toString();
    const QHostAddress probe(ip);
    if (probe.isNull() || probe.isLoopback() || ip.startsWith(QStringLiteral("169.254."))
        || probe.protocol() != QAbstractSocket::IPv4Protocol)
        return {};
    return ip;
}

QVector<LanAddress> lanAddresses()
{
    const QString primary = primaryLanIp();
    QVector<LanAddress> out;
    const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface &iface : interfaces) {
        const auto flags = iface.flags();
        if (!(flags & QNetworkInterface::IsUp))
            continue;
        if (flags & QNetworkInterface::IsLoopBack)
            continue;
        const QString ifaceName = iface.name();
        const QString human = iface.humanReadableName();
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            const QHostAddress addr = entry.ip();
            if (addr.protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            const QString ip = addr.toString();
            if (ip.startsWith(QStringLiteral("127.")) || ip.startsWith(QStringLiteral("169.254."))
                || ip == QLatin1String("0.0.0.0"))
                continue;
            LanAddress item;
            item.ip = ip;
            item.label = human.isEmpty() ? ifaceName : human;
            item.isVirtual = looksVirtual(ifaceName, human, ip);
            out.push_back(item);
        }
    }
    if (!primary.isEmpty()
        && std::none_of(out.begin(), out.end(),
                        [&](const LanAddress &a) { return a.ip == primary; })) {
        LanAddress item;
        item.ip = primary;
        item.label = QStringLiteral("局域网");
        item.isVirtual = false;
        out.push_back(item);
    }
    std::stable_sort(out.begin(), out.end(), [&](const LanAddress &a, const LanAddress &b) {
        const bool aPrimary = !primary.isEmpty() && a.ip == primary;
        const bool bPrimary = !primary.isEmpty() && b.ip == primary;
        if (aPrimary != bPrimary)
            return aPrimary;
        if (a.isVirtual != b.isVirtual)
            return !a.isVirtual;
        return a.ip < b.ip;
    });
    return out;
}

bool firewallRulePresent()
{
    QProcess process;
    process.start(QStringLiteral("netsh"),
                  QStringList{QStringLiteral("advfirewall"), QStringLiteral("firewall"),
                              QStringLiteral("show"), QStringLiteral("rule"),
                              QStringLiteral("name=")
                                  + QString::fromLatin1(IntendProtocol::kFirewallRuleName)});
    if (!process.waitForFinished(2500))
        return false;
    int exitCode = 1;
    if (process.state() == QProcess::NotRunning)
        exitCode = process.exitCode();
    else
        exitCode = 1;
    return exitCode == 0
           && QString::fromLocal8Bit(process.readAllStandardOutput())
                  .contains(QString::fromLatin1(IntendProtocol::kFirewallRuleName));
}

bool ensureFirewallRule()
{
    if (firewallRulePresent())
        return true;
    const QString params =
        QStringLiteral("advfirewall firewall add rule name=\"%1\" dir=in action=allow "
                       "protocol=TCP localport=%2 remoteip=localsubnet profile=any")
            .arg(QString::fromLatin1(IntendProtocol::kFirewallRuleName))
            .arg(int(IntendProtocol::kPort));
    const std::wstring paramsW = params.toStdWString();
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = L"netsh.exe";
    info.lpParameters = paramsW.c_str();
    info.nShow = SW_HIDE;
    if (ShellExecuteExW(&info) && info.hProcess) {
        WaitForSingleObject(info.hProcess, 20000);
        CloseHandle(info.hProcess);
    }
    return firewallRulePresent();
}

} // namespace IntendNet
