#pragma once

#include <QString>
#include <QVector>

/// LAN address enumeration and Windows firewall self-healing for the InTend
/// HTTP bridge (port 47658, rule name "Tender InTend").
namespace IntendNet {

struct LanAddress {
    QString ip;
    QString label; // interface name/description
    bool isVirtual = false;
};

/// Candidate IPv4 LAN addresses (loopback and 169.254 excluded), the
/// route-selected primary address first, physical adapters before virtual
/// ones (VMware / WSL / Hyper-V / Radmin / VPN marked `isVirtual`).
QVector<LanAddress> lanAddresses();

/// Route-selected LAN IPv4 (UDP connect(8.8.8.8:80) trick, no packets sent).
/// Empty when no LAN route exists.
QString primaryLanIp();

/// True when an inbound allow rule named "Tender InTend" exists.
bool firewallRulePresent();

/// Adds the inbound TCP 47658 rule via one UAC prompt (`runas netsh`),
/// blocking until the netsh process exits. Returns the post-check state.
bool ensureFirewallRule();

} // namespace IntendNet
