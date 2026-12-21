#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Networking.Connectivity.h>
#include <winrt/Windows.Networking.NetworkOperators.h>

#include "core/HotspotController.h"

#include <QStringList>

#include <algorithm>
#include <optional>
#include <string>

namespace {

using winrt::Windows::Networking::Connectivity::ConnectionProfile;
using winrt::Windows::Networking::Connectivity::NetworkConnectivityLevel;
using winrt::Windows::Networking::Connectivity::NetworkInformation;
using winrt::Windows::Networking::NetworkOperators::NetworkOperatorTetheringManager;
using winrt::Windows::Networking::NetworkOperators::TetheringCapability;
using winrt::Windows::Networking::NetworkOperators::TetheringOperationalState;
using winrt::Windows::Networking::NetworkOperators::TetheringOperationStatus;

QString hstringToQString(const winrt::hstring &value)
{
    return QString::fromWCharArray(value.c_str(), int(value.size()));
}

winrt::hstring qstringToHstring(const QString &value)
{
    const std::wstring wide = value.toStdWString();
    return winrt::hstring{wide};
}

QString capabilityMessage(TetheringCapability cap)
{
    switch (cap) {
    case TetheringCapability::Enabled:
        return {};
    case TetheringCapability::DisabledByGroupPolicy:
        return QStringLiteral("移动热点被组策略禁用");
    case TetheringCapability::DisabledByHardwareLimitation:
        return QStringLiteral("此设备硬件不支持移动热点");
    case TetheringCapability::DisabledByOperator:
        return QStringLiteral("移动运营商禁止移动热点");
    case TetheringCapability::DisabledBySku:
        return QStringLiteral("此 Windows 版本不支持移动热点");
    case TetheringCapability::DisabledByRequiredAppNotInstalled:
        return QStringLiteral("缺少移动热点所需组件");
    case TetheringCapability::DisabledBySystemCapability:
        return QStringLiteral("系统未启用移动热点能力");
    default:
        return QStringLiteral("此设备当前无法使用移动热点");
    }
}

std::optional<NetworkOperatorTetheringManager> tetheringManager(QString *message)
{
    try {
        ConnectionProfile profile = NetworkInformation::GetInternetConnectionProfile();
        if (!profile) {
            for (const auto &candidate : NetworkInformation::GetConnectionProfiles()) {
                if (candidate.GetNetworkConnectivityLevel() != NetworkConnectivityLevel::None) {
                    profile = candidate;
                    break;
                }
            }
        }
        if (!profile) {
            if (message)
                *message = QStringLiteral("没有可用的网络连接");
            return std::nullopt;
        }
        const TetheringCapability cap =
            NetworkOperatorTetheringManager::GetTetheringCapabilityFromConnectionProfile(profile);
        if (cap != TetheringCapability::Enabled) {
            if (message)
                *message = capabilityMessage(cap);
            return std::nullopt;
        }
        return NetworkOperatorTetheringManager::CreateFromConnectionProfile(profile);
    } catch (const winrt::hresult_error &e) {
        if (message) {
            *message = QStringLiteral("移动热点接口错误: %1")
                           .arg(QString::fromWCharArray(e.message().c_str()));
        }
    } catch (...) {
        if (message)
            *message = QStringLiteral("移动热点接口错误");
    }
    return std::nullopt;
}

QString hotspotOperationMessage(TetheringOperationStatus status)
{
    switch (status) {
    case TetheringOperationStatus::Success:
    case TetheringOperationStatus::AlreadyOn:
        return {};
    case TetheringOperationStatus::WiFiDeviceOff:
        return QStringLiteral("Wi-Fi 已关闭，无法开启移动热点");
    case TetheringOperationStatus::MobileBroadbandDeviceOff:
        return QStringLiteral("移动宽带已关闭");
    case TetheringOperationStatus::OperationInProgress:
        return QStringLiteral("移动热点正在切换，请稍候");
    case TetheringOperationStatus::RadioRestriction:
        return QStringLiteral("无线电被系统限制");
    case TetheringOperationStatus::BandInterference:
        return QStringLiteral("频段干扰，无法开启移动热点");
    case TetheringOperationStatus::NetworkLimitedConnectivity:
        return QStringLiteral("当前网络连接受限");
    case TetheringOperationStatus::EntitlementCheckFailure:
    case TetheringOperationStatus::EntitlementCheckTimeout:
        return QStringLiteral("运营商热点校验失败");
    default:
        return QStringLiteral("移动热点切换失败");
    }
}

QString hresultMessage(const winrt::hresult_error &e)
{
    return QString::fromWCharArray(e.message().c_str());
}

bool startStop(const QString &action, bool enabled, QString *message)
{
    QString msg;
    const auto manager = tetheringManager(&msg);
    if (!manager) {
        if (message)
            *message = msg;
        return false;
    }
    try {
        const auto result = (enabled ? manager->StartTetheringAsync()
                                     : manager->StopTetheringAsync()).get();
        const QString opMessage = hotspotOperationMessage(result.Status());
        if (opMessage.isEmpty())
            return true;
        if (message) {
            *message = opMessage;
            if (!result.AdditionalErrorMessage().empty()) {
                const QString extra = hstringToQString(result.AdditionalErrorMessage());
                if (!extra.isEmpty())
                    *message += QStringLiteral("（%1）").arg(extra);
            }
        }
        return false;
    } catch (const winrt::hresult_error &e) {
        if (message)
            *message = QStringLiteral("%1失败: %2").arg(action, hresultMessage(e));
    } catch (...) {
        if (message)
            *message = QStringLiteral("%1失败").arg(action);
    }
    return false;
}

QString ipv4String(const sockaddr_in &sin)
{
    const auto *b = reinterpret_cast<const uint8_t *>(&sin.sin_addr);
    return QStringLiteral("%1.%2.%3.%4")
        .arg(quint8(b[0]))
        .arg(quint8(b[1]))
        .arg(quint8(b[2]))
        .arg(quint8(b[3]));
}

} // namespace

HotspotController::State HotspotController::queryState()
{
    State state;
    QString message;
    const auto manager = tetheringManager(&message);
    if (!manager) {
        state.message = message;
        return state;
    }
    try {
        state.available = true;
        const TetheringOperationalState opState = manager->TetheringOperationalState();
        state.enabled = (opState == TetheringOperationalState::On
                         || opState == TetheringOperationalState::InTransition);
        state.busy = opState == TetheringOperationalState::InTransition;
        state.clients = int(manager->ClientCount());
        const auto config = manager->GetCurrentAccessPointConfiguration();
        state.ssid = hstringToQString(config.Ssid());
        state.passphrase = hstringToQString(config.Passphrase());
    } catch (const winrt::hresult_error &e) {
        state.message = QStringLiteral("移动热点状态读取失败: %1").arg(hresultMessage(e));
    } catch (...) {
        state.message = QStringLiteral("移动热点状态读取失败");
    }
    return state;
}

bool HotspotController::setEnabled(bool enabled, QString *message)
{
    return startStop(enabled ? QStringLiteral("开启移动热点") : QStringLiteral("关闭移动热点"),
                     enabled, message);
}

bool HotspotController::isCapabilityAvailable(QString *message)
{
    QString msg;
    const auto manager = tetheringManager(&msg);
    if (message)
        *message = msg;
    return manager.has_value();
}

HotspotController::Backup HotspotController::captureBackup(QString *error)
{
    Backup backup;
    QString message;
    const auto manager = tetheringManager(&message);
    if (!manager) {
        if (error)
            *error = message;
        return backup;
    }
    try {
        const TetheringOperationalState state = manager->TetheringOperationalState();
        backup.wasOn = (state == TetheringOperationalState::On
                        || state == TetheringOperationalState::InTransition);
        const auto config = manager->GetCurrentAccessPointConfiguration();
        backup.ssid = hstringToQString(config.Ssid());
        backup.passphrase = hstringToQString(config.Passphrase());
        backup.valid = true;
    } catch (const winrt::hresult_error &e) {
        if (error)
            *error = QStringLiteral("读取热点配置失败: %1").arg(hresultMessage(e));
    } catch (...) {
        if (error)
            *error = QStringLiteral("读取热点配置失败");
    }
    return backup;
}

bool HotspotController::configureAccessPoint(const QString &ssid, const QString &passphrase,
                                             QString *error)
{
    QString message;
    const auto manager = tetheringManager(&message);
    if (!manager) {
        if (error)
            *error = message;
        return false;
    }
    try {
        auto config = manager->GetCurrentAccessPointConfiguration();
        config.Ssid(qstringToHstring(ssid));
        config.Passphrase(qstringToHstring(passphrase));
        manager->ConfigureAccessPointAsync(config).get();
        return true;
    } catch (const winrt::hresult_error &e) {
        if (error)
            *error = QStringLiteral("配置热点失败: %1").arg(hresultMessage(e));
    } catch (...) {
        if (error)
            *error = QStringLiteral("配置热点失败");
    }
    return false;
}

bool HotspotController::startTethering(QString *error)
{
    return startStop(QStringLiteral("开启移动热点"), true, error);
}

bool HotspotController::stopTethering(QString *error)
{
    return startStop(QStringLiteral("关闭移动热点"), false, error);
}

bool HotspotController::waitForState(bool enabled, int timeoutMs, QString *error)
{
    QString message;
    const auto manager = tetheringManager(&message);
    if (!manager) {
        if (error)
            *error = message;
        return false;
    }
    const int attempts = std::max(1, timeoutMs / 250);
    for (int i = 0; i < attempts; ++i) {
        try {
            const TetheringOperationalState state = manager->TetheringOperationalState();
            if (enabled) {
                if (state == TetheringOperationalState::On)
                    return true;
            } else {
                if (state == TetheringOperationalState::Off)
                    return true;
            }
        } catch (...) {
        }
        Sleep(250);
    }
    if (error) {
        *error = enabled ? QStringLiteral("移动热点开启超时")
                         : QStringLiteral("移动热点关闭超时");
    }
    return false;
}

bool HotspotController::restoreAccessPoint(const Backup &backup, QString *error)
{
    if (!backup.valid)
        return true;
    QStringList errors;
    QString msg;
    if (!stopTethering(&msg)) {
        // Stopping an already-off hotspot is not fatal; continue with restore.
        if (!msg.contains(QStringLiteral("AlreadyOn")))
            errors.append(msg);
    }
    if (!backup.ssid.isEmpty()) {
        if (!configureAccessPoint(backup.ssid, backup.passphrase, &msg))
            errors.append(msg);
    }
    if (backup.wasOn) {
        if (!startTethering(&msg))
            errors.append(msg);
    }
    if (!errors.isEmpty()) {
        if (error)
            *error = errors.join(QStringLiteral("；"));
        return false;
    }
    return true;
}

QString HotspotController::hotspotIpv4()
{
    ULONG size = 0;
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST
                        | GAA_FLAG_SKIP_DNS_SERVER;
    GetAdaptersAddresses(AF_INET, flags, nullptr, nullptr, &size);
    if (size == 0)
        return QStringLiteral("192.168.137.1");
    std::vector<uint8_t> buffer(size);
    auto *addrs = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
    if (GetAdaptersAddresses(AF_INET, flags, nullptr, addrs, &size) != NO_ERROR)
        return QStringLiteral("192.168.137.1");

    QString virtualAdapterIp;
    QString legacyIp;
    for (auto *a = addrs; a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp)
            continue;
        const QString description = QString::fromWCharArray(a->Description);
        const bool looksHotspot = description.contains(QStringLiteral("Wi-Fi Direct Virtual Adapter"),
                                                       Qt::CaseInsensitive);
        for (auto *u = a->FirstUnicastAddress; u; u = u->Next) {
            if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET)
                continue;
            const auto *sin = reinterpret_cast<const sockaddr_in *>(u->Address.lpSockaddr);
            const QString ip = ipv4String(*sin);
            if (looksHotspot && virtualAdapterIp.isEmpty())
                virtualAdapterIp = ip;
            if (ip.startsWith(QStringLiteral("192.168.137.")) && legacyIp.isEmpty())
                legacyIp = ip;
        }
    }
    if (!virtualAdapterIp.isEmpty())
        return virtualAdapterIp;
    if (!legacyIp.isEmpty())
        return legacyIp;
    return QStringLiteral("192.168.137.1");
}
