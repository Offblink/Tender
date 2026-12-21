#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wlanapi.h>
#include <iphlpapi.h>

#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Bluetooth.Advertisement.h>
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Devices.WiFi.h>
#include <winrt/Windows.Networking.Connectivity.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Security.Credentials.h>

#include "core/NearbyDiscovery.h"
#include "core/NearbyProtocol.h"

#include <QElapsedTimer>
#include <QHash>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

namespace {

using winrt::Windows::Devices::Bluetooth::Advertisement::BluetoothLEAdvertisementReceivedEventArgs;
using winrt::Windows::Devices::Bluetooth::Advertisement::BluetoothLEAdvertisementWatcher;
using winrt::Windows::Devices::Bluetooth::Advertisement::BluetoothLEAdvertisementWatcherStatus;
using winrt::Windows::Devices::Bluetooth::Advertisement::BluetoothLEScanningMode;
using winrt::Windows::Devices::Bluetooth::BluetoothCacheMode;
using winrt::Windows::Devices::Bluetooth::BluetoothLEDevice;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattCharacteristicProperties;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattCommunicationStatus;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattLocalCharacteristic;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattLocalCharacteristicParameters;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattReadRequestedEventArgs;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattServiceProvider;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattServiceProviderAdvertisementStatus;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattServiceProviderAdvertisingParameters;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattWriteOption;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattWriteRequestedEventArgs;
using winrt::Windows::Devices::WiFi::WiFiAdapter;
using winrt::Windows::Devices::WiFi::WiFiAvailableNetwork;
using winrt::Windows::Devices::WiFi::WiFiConnectionStatus;
using winrt::Windows::Devices::WiFi::WiFiReconnectionKind;
using winrt::Windows::Security::Credentials::PasswordCredential;
using winrt::Windows::Storage::Streams::DataReader;
using winrt::Windows::Storage::Streams::DataWriter;

QString h2q(const winrt::hstring &value)
{
    return QString::fromWCharArray(value.c_str(), int(value.size()));
}

winrt::hstring q2h(const QString &value)
{
    return winrt::hstring{value.toStdWString()};
}

QString hresultText(const winrt::hresult_error &e)
{
    return h2q(e.message());
}

winrt::guid parseUuid(const char *text)
{
    unsigned int d1 = 0;
    unsigned int d2 = 0;
    unsigned int d3 = 0;
    unsigned int b[8]{};
    std::sscanf(text, "%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x", &d1, &d2, &d3, &b[0], &b[1],
                &b[2], &b[3], &b[4], &b[5], &b[6], &b[7]);
    winrt::guid g{};
    g.Data1 = d1;
    g.Data2 = quint16(d2);
    g.Data3 = quint16(d3);
    for (int i = 0; i < 8; ++i)
        g.Data4[i] = quint8(b[i]);
    return g;
}

QString ssidToQString(const DOT11_SSID &ssid)
{
    const size_t n = std::min<size_t>(ssid.uSSIDLength, sizeof(ssid.ucSSID));
    if (n == 0)
        return {};
    return QString::fromUtf8(reinterpret_cast<const char *>(ssid.ucSSID), int(n));
}

QByteArray ssidToBytes(const DOT11_SSID &ssid)
{
    const size_t n = std::min<size_t>(ssid.uSSIDLength, sizeof(ssid.ucSSID));
    return QByteArray(reinterpret_cast<const char *>(ssid.ucSSID), int(n));
}

QString ipv4Text(const sockaddr_in &sin)
{
    const auto *b = reinterpret_cast<const uint8_t *>(&sin.sin_addr);
    return QStringLiteral("%1.%2.%3.%4")
        .arg(quint8(b[0]))
        .arg(quint8(b[1]))
        .arg(quint8(b[2]))
        .arg(quint8(b[3]));
}

QByteArray toBytes(const winrt::Windows::Storage::Streams::IBuffer &buffer)
{
    if (!buffer)
        return {};
    const uint32_t length = buffer.Length();
    QByteArray bytes;
    bytes.resize(int(length));
    if (length > 0) {
        DataReader reader = DataReader::FromBuffer(buffer);
        reader.ReadBytes(winrt::array_view<uint8_t>(
            reinterpret_cast<uint8_t *>(bytes.data()),
            reinterpret_cast<uint8_t *>(bytes.data()) + bytes.size()));
    }
    return bytes;
}

winrt::Windows::Storage::Streams::IBuffer toBuffer(const QByteArray &bytes)
{
    DataWriter writer;
    if (!bytes.isEmpty()) {
        QByteArray copy = bytes;
        writer.WriteBytes(winrt::array_view<uint8_t>(
            reinterpret_cast<uint8_t *>(copy.data()),
            reinterpret_cast<uint8_t *>(copy.data()) + copy.size()));
    }
    return writer.DetachBuffer();
}

} // namespace

QVector<NearbyWifiNetwork> NearbyDiscovery::scanWifi(int waitMs)
{
    QVector<NearbyWifiNetwork> result;
    DWORD negotiated = 0;
    HANDLE handle = nullptr;
    if (WlanOpenHandle(2, nullptr, &negotiated, &handle) != ERROR_SUCCESS)
        return result;

    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    if (WlanEnumInterfaces(handle, nullptr, &interfaces) != ERROR_SUCCESS || !interfaces) {
        WlanCloseHandle(handle, nullptr);
        return result;
    }
    for (DWORD i = 0; i < interfaces->dwNumberOfItems; ++i)
        WlanScan(handle, &interfaces->InterfaceInfo[i].InterfaceGuid, nullptr, nullptr, nullptr);
    WlanFreeMemory(interfaces);
    Sleep(DWORD(std::max(0, waitMs)));

    interfaces = nullptr;
    if (WlanEnumInterfaces(handle, nullptr, &interfaces) != ERROR_SUCCESS || !interfaces) {
        WlanCloseHandle(handle, nullptr);
        return result;
    }
    QHash<QString, int> index;
    for (DWORD i = 0; i < interfaces->dwNumberOfItems; ++i) {
        const WLAN_INTERFACE_INFO &info = interfaces->InterfaceInfo[i];
        PWLAN_AVAILABLE_NETWORK_LIST list = nullptr;
        const DWORD rc = WlanGetAvailableNetworkList(
            handle, &info.InterfaceGuid, WLAN_AVAILABLE_NETWORK_INCLUDE_ALL_MANUAL_HIDDEN_PROFILES,
            nullptr, &list);
        if (rc != ERROR_SUCCESS || !list)
            continue;
        for (DWORD n = 0; n < list->dwNumberOfItems; ++n) {
            const WLAN_AVAILABLE_NETWORK &network = list->Network[n];
            const QString ssid = ssidToQString(network.dot11Ssid);
            if (ssid.isEmpty())
                continue;
            const int signal = int(network.wlanSignalQuality);
            const bool connected = (network.dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED) != 0;
            const bool secure = network.bSecurityEnabled != FALSE;
            auto it = index.find(ssid);
            if (it == index.end()) {
                index.insert(ssid, result.size());
                result.push_back({ssid, signal, secure, connected});
            } else {
                NearbyWifiNetwork &row = result[it.value()];
                row.signal = std::max(row.signal, signal);
                row.connected = row.connected || connected;
                row.secure = row.secure || secure;
            }
        }
        WlanFreeMemory(list);
    }
    WlanFreeMemory(interfaces);
    WlanCloseHandle(handle, nullptr);
    std::sort(result.begin(), result.end(), [](const NearbyWifiNetwork &a, const NearbyWifiNetwork &b) {
        if (a.connected != b.connected)
            return a.connected;
        return a.signal > b.signal;
    });
    return result;
}

QVector<NearbyWifiNetwork> NearbyDiscovery::scanTenderNetworks(int waitMs)
{
    QVector<NearbyWifiNetwork> out;
    const QVector<NearbyWifiNetwork> all = scanWifi(waitMs);
    const QString prefix = QString::fromLatin1(NearbyProtocol::kSsidPrefix);
    for (const NearbyWifiNetwork &network : all) {
        if (!network.ssid.startsWith(prefix))
            continue;
        if (NearbyProtocol::tokenFromSsid(network.ssid).isEmpty())
            continue;
        if (network.signal < 20)
            continue;
        out.push_back(network);
    }
    return out;
}

NearbyWifiSaved NearbyDiscovery::captureCurrentWifi()
{
    NearbyWifiSaved saved;
    DWORD negotiated = 0;
    HANDLE handle = nullptr;
    if (WlanOpenHandle(2, nullptr, &negotiated, &handle) != ERROR_SUCCESS)
        return saved;
    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    if (WlanEnumInterfaces(handle, nullptr, &interfaces) == ERROR_SUCCESS && interfaces) {
        for (DWORD i = 0; i < interfaces->dwNumberOfItems; ++i) {
            const WLAN_INTERFACE_INFO &info = interfaces->InterfaceInfo[i];
            DWORD size = 0;
            void *data = nullptr;
            if (WlanQueryInterface(handle, &info.InterfaceGuid,
                                   wlan_intf_opcode_current_connection, nullptr, &size, &data,
                                   nullptr) != ERROR_SUCCESS
                || !data)
                continue;
            auto *attrs = reinterpret_cast<PWLAN_CONNECTION_ATTRIBUTES>(data);
            if (attrs->isState == wlan_interface_state_connected && saved.valid == false) {
                saved.valid = true;
                saved.interfaceGuid = QByteArray(reinterpret_cast<const char *>(&info.InterfaceGuid),
                                                 int(sizeof(GUID)));
                saved.interfaceName = QString::fromWCharArray(info.strInterfaceDescription);
                saved.profileName = QString::fromWCharArray(attrs->strProfileName);
                saved.ssid = ssidToBytes(attrs->wlanAssociationAttributes.dot11Ssid);
                saved.bssType = quint32(attrs->wlanAssociationAttributes.dot11BssType);
            }
            WlanFreeMemory(data);
        }
        WlanFreeMemory(interfaces);
    }
    WlanCloseHandle(handle, nullptr);
    return saved;
}

bool NearbyDiscovery::isWifiConnectedTo(const NearbyWifiSaved &saved)
{
    const NearbyWifiSaved current = captureCurrentWifi();
    if (!current.valid)
        return false;
    if (!saved.ssid.isEmpty())
        return current.ssid == saved.ssid;
    return current.interfaceGuid == saved.interfaceGuid;
}

bool NearbyDiscovery::reconnectSavedWifi(const NearbyWifiSaved &saved, int timeoutMs, QString *error)
{
    if (!saved.valid || saved.profileName.isEmpty()
        || saved.interfaceGuid.size() != int(sizeof(GUID))) {
        if (error)
            *error = QStringLiteral("没有可恢复的原 Wi-Fi 配置");
        return false;
    }
    GUID guid{};
    std::memcpy(&guid, saved.interfaceGuid.constData(), sizeof(GUID));
    DWORD negotiated = 0;
    HANDLE handle = nullptr;
    if (WlanOpenHandle(2, nullptr, &negotiated, &handle) != ERROR_SUCCESS) {
        if (error)
            *error = QStringLiteral("无法访问 WLAN 服务");
        return false;
    }
    WLAN_CONNECTION_PARAMETERS params{};
    params.wlanConnectionMode = wlan_connection_mode_profile;
    const std::wstring profile = saved.profileName.toStdWString();
    params.strProfile = profile.c_str();
    params.pDot11Ssid = nullptr;
    params.pDesiredBssidList = nullptr;
    params.dot11BssType = dot11_BSS_type_any;
    params.dwFlags = 0;
    const DWORD rc = WlanConnect(handle, &guid, &params, nullptr);
    WlanCloseHandle(handle, nullptr);
    if (rc != ERROR_SUCCESS) {
        if (error)
            *error = QStringLiteral("恢复原 Wi-Fi 失败（错误 %1）").arg(rc);
        return false;
    }
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (isWifiConnectedTo(saved))
            return true;
        Sleep(300);
    }
    if (error)
        *error = QStringLiteral("恢复原 Wi-Fi 超时，请手动连接 %1").arg(saved.ssidText());
    return false;
}

NearbyJoinResult NearbyDiscovery::joinWifi(const QString &ssid, const QString &passphrase,
                                           int timeoutMs)
{
    NearbyJoinResult out;
    try {
        const auto adapters = WiFiAdapter::FindAllAdaptersAsync().get();
        if (adapters.Size() == 0) {
            out.error = QStringLiteral("未找到无线网卡");
            return out;
        }
        bool joined = false;
        for (const auto &adapter : adapters) {
            WiFiAvailableNetwork target{nullptr};
            for (int attempt = 0; attempt < 3 && !target; ++attempt) {
                try {
                    adapter.ScanAsync().get();
                } catch (const winrt::hresult_error &) {
                }
                Sleep(2000);
                for (const auto &network : adapter.NetworkReport().AvailableNetworks()) {
                    if (h2q(network.Ssid()) == ssid) {
                        target = network;
                        break;
                    }
                }
            }
            if (!target)
                continue;
            PasswordCredential credential{};
            credential.Password(q2h(passphrase));
            const auto result =
                adapter.ConnectAsync(target, WiFiReconnectionKind::Manual, credential).get();
            out.status = int(result.ConnectionStatus());
            if (result.ConnectionStatus() != WiFiConnectionStatus::Success) {
                if (out.status == 3)
                    out.error = QStringLiteral("热点密码错误");
                else if (out.status == 4)
                    out.error = QStringLiteral("热点网络不可用");
                else if (out.status == 5)
                    out.error = QStringLiteral("连接热点超时");
                else
                    out.error = QStringLiteral("连接热点失败（状态 %1）").arg(out.status);
                continue;
            }
            joined = true;
            break;
        }
        if (!joined) {
            if (out.error.isEmpty())
                out.error = QStringLiteral("未扫描到附近接收端");
            return out;
        }
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < timeoutMs) {
            out.ipv4 = ipv4ForPrefix(QStringLiteral("192.168.137."));
            out.gateway = gatewayForPrefix(QStringLiteral("192.168.137."));
            if (!out.ipv4.isEmpty() || !out.gateway.isEmpty()) {
                out.ok = true;
                if (out.gateway.isEmpty())
                    out.gateway = QStringLiteral("192.168.137.1");
                return out;
            }
            Sleep(300);
        }
        out.error = QStringLiteral("已连接热点但未获取到 DHCP 地址");
        return out;
    } catch (const winrt::hresult_error &e) {
        out.error = QStringLiteral("加入热点失败: %1").arg(hresultText(e));
    } catch (...) {
        out.error = QStringLiteral("加入热点失败");
    }
    return out;
}

QString NearbyDiscovery::ipv4ForPrefix(const QString &prefix)
{
    ULONG size = 0;
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST
                        | GAA_FLAG_SKIP_DNS_SERVER;
    GetAdaptersAddresses(AF_INET, flags, nullptr, nullptr, &size);
    if (size == 0)
        return {};
    std::vector<uint8_t> buffer(size);
    auto *addrs = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
    if (GetAdaptersAddresses(AF_INET, flags, nullptr, addrs, &size) != NO_ERROR)
        return {};
    for (auto *a = addrs; a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp)
            continue;
        for (auto *u = a->FirstUnicastAddress; u; u = u->Next) {
            if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET)
                continue;
            const QString ip = ipv4Text(*reinterpret_cast<const sockaddr_in *>(u->Address.lpSockaddr));
            if (ip.startsWith(prefix))
                return ip;
        }
    }
    return {};
}

QString NearbyDiscovery::gatewayForPrefix(const QString &prefix)
{
    ULONG size = 0;
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST
                        | GAA_FLAG_SKIP_DNS_SERVER;
    GetAdaptersAddresses(AF_INET, flags, nullptr, nullptr, &size);
    if (size == 0)
        return {};
    std::vector<uint8_t> buffer(size);
    auto *addrs = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
    if (GetAdaptersAddresses(AF_INET, flags, nullptr, addrs, &size) != NO_ERROR)
        return {};
    QString fallback;
    for (auto *a = addrs; a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp)
            continue;
        bool adapterInPrefix = false;
        for (auto *u = a->FirstUnicastAddress; u; u = u->Next) {
            if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET)
                continue;
            const QString ip = ipv4Text(*reinterpret_cast<const sockaddr_in *>(u->Address.lpSockaddr));
            if (ip.startsWith(prefix)) {
                adapterInPrefix = true;
                break;
            }
        }
        for (auto *g = a->FirstGatewayAddress; g; g = g->Next) {
            if (!g->Address.lpSockaddr || g->Address.lpSockaddr->sa_family != AF_INET)
                continue;
            const QString gw = ipv4Text(*reinterpret_cast<const sockaddr_in *>(g->Address.lpSockaddr));
            if (adapterInPrefix && gw.startsWith(prefix))
                return gw;
            if (fallback.isEmpty() && gw.startsWith(prefix))
                fallback = gw;
        }
    }
    return fallback;
}

// ---------------------------------------------------------------- BLE server

struct NearbyBleAdvertiser::Impl {
    struct Shared {
        std::mutex mutex;
        QByteArray payload;
        QByteArray lastWritten;
    };
    winrt::guid serviceUuid{};
    winrt::guid charUuid{};
    GattServiceProvider provider{nullptr};
    GattLocalCharacteristic characteristic{nullptr};
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    std::atomic<bool> running{false};
    std::atomic<int> advStatus{0};
};

NearbyBleAdvertiser::NearbyBleAdvertiser()
    : d(new Impl)
{
    d->serviceUuid = parseUuid(NearbyProtocol::kBleServiceUuid);
    d->charUuid = parseUuid(NearbyProtocol::kBleCharacteristicUuid);
}

NearbyBleAdvertiser::~NearbyBleAdvertiser()
{
    stop();
    delete d;
    d = nullptr;
}

bool NearbyBleAdvertiser::start(const QByteArray &payload, QString *error)
{
    if (!d)
        return false;
    if (d->running.load())
        return true;
    {
        std::lock_guard<std::mutex> lock(d->shared->mutex);
        d->shared->payload = payload;
    }
    try {
        const auto serviceResult = GattServiceProvider::CreateAsync(d->serviceUuid).get();
        if (serviceResult.Error() != winrt::Windows::Devices::Bluetooth::BluetoothError::Success) {
            if (error)
                *error = QStringLiteral("创建 BLE 服务失败（%1）").arg(int(serviceResult.Error()));
            return false;
        }
        d->provider = serviceResult.ServiceProvider();
        GattLocalCharacteristicParameters params{};
        params.CharacteristicProperties(static_cast<GattCharacteristicProperties>(
            static_cast<uint32_t>(GattCharacteristicProperties::Read)
            | static_cast<uint32_t>(GattCharacteristicProperties::Write)
            | static_cast<uint32_t>(GattCharacteristicProperties::Notify)));
        params.ReadProtectionLevel(
            winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattProtectionLevel::Plain);
        params.WriteProtectionLevel(
            winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattProtectionLevel::Plain);
        // Never set StaticValue: Windows would silently drop the Write property.
        const auto charResult =
            d->provider.Service().CreateCharacteristicAsync(d->charUuid, params).get();
        if (charResult.Error() != winrt::Windows::Devices::Bluetooth::BluetoothError::Success) {
            if (error)
                *error = QStringLiteral("创建 BLE 特征失败（%1）").arg(int(charResult.Error()));
            return false;
        }
        d->characteristic = charResult.Characteristic();
        const std::shared_ptr<Impl::Shared> shared = d->shared;
        d->characteristic.ReadRequested(
            [shared](GattLocalCharacteristic const &, GattReadRequestedEventArgs const &args) {
                const auto deferral = args.GetDeferral();
                try {
                    const auto request = args.GetRequestAsync().get();
                    QByteArray data;
                    {
                        std::lock_guard<std::mutex> lock(shared->mutex);
                        data = shared->payload;
                    }
                    request.RespondWithValue(toBuffer(data));
                } catch (...) {
                }
                deferral.Complete();
            });
        d->characteristic.WriteRequested(
            [shared](GattLocalCharacteristic const &, GattWriteRequestedEventArgs const &args) {
                const auto deferral = args.GetDeferral();
                try {
                    const auto request = args.GetRequestAsync().get();
                    const QByteArray bytes = toBytes(request.Value());
                    {
                        std::lock_guard<std::mutex> lock(shared->mutex);
                        shared->lastWritten = bytes;
                    }
                    if (request.Option() == GattWriteOption::WriteWithResponse)
                        request.Respond();
                } catch (...) {
                }
                deferral.Complete();
            });
        d->provider.AdvertisementStatusChanged(
            [this](GattServiceProvider const &,
                   winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::
                       GattServiceProviderAdvertisementStatusChangedEventArgs const &args) {
                d->advStatus.store(int(args.Status()));
            });
        GattServiceProviderAdvertisingParameters adv{};
        adv.IsDiscoverable(true);
        adv.IsConnectable(true);
        d->provider.StartAdvertising(adv);
        // Status briefly reports Aborted before transitioning to Started.
        for (int i = 0; i < 30; ++i) {
            const auto status = d->provider.AdvertisementStatus();
            d->advStatus.store(int(status));
            if (status == GattServiceProviderAdvertisementStatus::Started
                || status == GattServiceProviderAdvertisementStatus::StartedWithoutAllAdvertisementData)
                break;
            Sleep(100);
        }
        const auto finalStatus = d->provider.AdvertisementStatus();
        const bool started = finalStatus == GattServiceProviderAdvertisementStatus::Started
                             || finalStatus
                                    == GattServiceProviderAdvertisementStatus::
                                        StartedWithoutAllAdvertisementData;
        d->running.store(started);
        if (!started) {
            if (error)
                *error = QStringLiteral("BLE 广播启动失败（状态 %1）").arg(int(finalStatus));
            stop();
            return false;
        }
        return true;
    } catch (const winrt::hresult_error &e) {
        if (error)
            *error = QStringLiteral("BLE 广播失败: %1").arg(hresultText(e));
    } catch (...) {
        if (error)
            *error = QStringLiteral("BLE 广播失败");
    }
    return false;
}

void NearbyBleAdvertiser::setPayload(const QByteArray &payload)
{
    if (!d)
        return;
    {
        std::lock_guard<std::mutex> lock(d->shared->mutex);
        d->shared->payload = payload;
    }
    if (!d->characteristic)
        return;
    try {
        if (d->characteristic.SubscribedClients().Size() > 0) {
            const auto ignored = d->characteristic.NotifyValueAsync(toBuffer(payload));
            Q_UNUSED(ignored);
        }
    } catch (...) {
    }
}

void NearbyBleAdvertiser::stop()
{
    if (!d || !d->running.load())
        return;
    d->running.store(false);
    try {
        if (d->provider)
            d->provider.StopAdvertising();
    } catch (...) {
    }
    d->characteristic = nullptr;
    d->provider = nullptr;
}

bool NearbyBleAdvertiser::running() const
{
    return d && d->running.load();
}

QByteArray NearbyBleAdvertiser::lastWritten() const
{
    if (!d)
        return {};
    std::lock_guard<std::mutex> lock(d->shared->mutex);
    return d->shared->lastWritten;
}

// ---------------------------------------------------------------- BLE scanner

struct NearbyBleScanner::Impl {
    struct Shared {
        std::mutex mutex;
        QHash<quint64, NearbyBleDevice> found;
    };
    winrt::guid serviceUuid{};
    BluetoothLEAdvertisementWatcher watcher{nullptr};
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    std::atomic<bool> running{false};
};

NearbyBleScanner::NearbyBleScanner()
    : d(new Impl)
{
    d->serviceUuid = parseUuid(NearbyProtocol::kBleServiceUuid);
}

NearbyBleScanner::~NearbyBleScanner()
{
    stop();
    delete d;
    d = nullptr;
}

bool NearbyBleScanner::start(QString *error)
{
    if (!d)
        return false;
    if (d->running.load())
        return true;
    try {
        d->watcher = BluetoothLEAdvertisementWatcher{};
        d->watcher.ScanningMode(BluetoothLEScanningMode::Active);
        const winrt::guid serviceUuid = d->serviceUuid;
        const std::shared_ptr<Impl::Shared> shared = d->shared;
        d->watcher.Received(
            [serviceUuid, shared](BluetoothLEAdvertisementWatcher const &,
                                  BluetoothLEAdvertisementReceivedEventArgs const &args) {
                bool ours = false;
                for (const auto &uuid : args.Advertisement().ServiceUuids()) {
                    if (uuid == serviceUuid) {
                        ours = true;
                        break;
                    }
                }
                if (!ours)
                    return;
                NearbyBleDevice device;
                device.address = args.BluetoothAddress();
                device.rssi = args.RawSignalStrengthInDBm();
                device.name = h2q(args.Advertisement().LocalName());
                device.addressString = QStringLiteral("%1:%2:%3:%4:%5:%6")
                    .arg((device.address >> 40) & 0xFF, 2, 16, QLatin1Char('0'))
                    .arg((device.address >> 32) & 0xFF, 2, 16, QLatin1Char('0'))
                    .arg((device.address >> 24) & 0xFF, 2, 16, QLatin1Char('0'))
                    .arg((device.address >> 16) & 0xFF, 2, 16, QLatin1Char('0'))
                    .arg((device.address >> 8) & 0xFF, 2, 16, QLatin1Char('0'))
                    .arg(device.address & 0xFF, 2, 16, QLatin1Char('0'))
                    .toUpper();
                std::lock_guard<std::mutex> lock(shared->mutex);
                shared->found.insert(device.address, device);
            });
        d->watcher.Start();
        d->running.store(true);
        return true;
    } catch (const winrt::hresult_error &e) {
        if (error)
            *error = QStringLiteral("BLE 扫描启动失败: %1").arg(hresultText(e));
    } catch (...) {
        if (error)
            *error = QStringLiteral("BLE 扫描启动失败");
    }
    return false;
}

void NearbyBleScanner::stop()
{
    if (!d || !d->running.load())
        return;
    d->running.store(false);
    try {
        if (d->watcher)
            d->watcher.Stop();
    } catch (...) {
    }
    d->watcher = nullptr;
}

QVector<NearbyBleDevice> NearbyBleScanner::devices() const
{
    QVector<NearbyBleDevice> out;
    if (!d)
        return out;
    {
        std::lock_guard<std::mutex> lock(d->shared->mutex);
        for (auto it = d->shared->found.constBegin(); it != d->shared->found.constEnd(); ++it)
            out.push_back(it.value());
    }
    std::sort(out.begin(), out.end(), [](const NearbyBleDevice &a, const NearbyBleDevice &b) {
        return a.rssi > b.rssi;
    });
    return out;
}

// ---------------------------------------------------------------- BLE client

bool nearbyBleReadInfo(quint64 address, QByteArray *infoJson, QString *error)
{
    try {
        const winrt::guid serviceUuid = parseUuid(NearbyProtocol::kBleServiceUuid);
        const winrt::guid charUuid = parseUuid(NearbyProtocol::kBleCharacteristicUuid);
        const auto device = BluetoothLEDevice::FromBluetoothAddressAsync(address).get();
        if (!device) {
            if (error)
                *error = QStringLiteral("BLE 设备不可达");
            return false;
        }
        auto serviceResult =
            device.GetGattServicesForUuidAsync(serviceUuid, BluetoothCacheMode::Uncached).get();
        if (serviceResult.Status() != GattCommunicationStatus::Success
            || serviceResult.Services().Size() == 0) {
            Sleep(600);
            serviceResult =
                device.GetGattServicesForUuidAsync(serviceUuid, BluetoothCacheMode::Uncached).get();
        }
        if (serviceResult.Status() != GattCommunicationStatus::Success
            || serviceResult.Services().Size() == 0) {
            if (error)
                *error = QStringLiteral("未发现 BLE 服务（状态 %1）")
                             .arg(int(serviceResult.Status()));
            return false;
        }
        const auto service = serviceResult.Services().GetAt(0);
        const auto charResult =
            service.GetCharacteristicsForUuidAsync(charUuid, BluetoothCacheMode::Uncached).get();
        if (charResult.Status() != GattCommunicationStatus::Success
            || charResult.Characteristics().Size() == 0) {
            if (error)
                *error = QStringLiteral("未发现 BLE 特征");
            return false;
        }
        const auto characteristic = charResult.Characteristics().GetAt(0);
        const auto readResult =
            characteristic.ReadValueAsync(BluetoothCacheMode::Uncached).get();
        if (readResult.Status() != GattCommunicationStatus::Success || !readResult.Value()) {
            if (error)
                *error = QStringLiteral("BLE 读取失败（状态 %1）").arg(int(readResult.Status()));
            return false;
        }
        const QByteArray bytes = toBytes(readResult.Value());
        if (infoJson)
            *infoJson = bytes;
        return true;
    } catch (const winrt::hresult_error &e) {
        if (error)
            *error = QStringLiteral("BLE 读取失败: %1").arg(hresultText(e));
    } catch (...) {
        if (error)
            *error = QStringLiteral("BLE 读取失败");
    }
    return false;
}

bool nearbyBleWrite(quint64 address, const QByteArray &data, QString *error)
{
    try {
        const winrt::guid serviceUuid = parseUuid(NearbyProtocol::kBleServiceUuid);
        const winrt::guid charUuid = parseUuid(NearbyProtocol::kBleCharacteristicUuid);
        const auto device = BluetoothLEDevice::FromBluetoothAddressAsync(address).get();
        if (!device) {
            if (error)
                *error = QStringLiteral("BLE 设备不可达");
            return false;
        }
        auto serviceResult =
            device.GetGattServicesForUuidAsync(serviceUuid, BluetoothCacheMode::Uncached).get();
        if (serviceResult.Services().Size() == 0) {
            Sleep(600);
            serviceResult =
                device.GetGattServicesForUuidAsync(serviceUuid, BluetoothCacheMode::Uncached).get();
        }
        if (serviceResult.Status() != GattCommunicationStatus::Success
            || serviceResult.Services().Size() == 0) {
            if (error)
                *error = QStringLiteral("未发现 BLE 服务");
            return false;
        }
        const auto service = serviceResult.Services().GetAt(0);
        const auto charResult =
            service.GetCharacteristicsForUuidAsync(charUuid, BluetoothCacheMode::Uncached).get();
        if (charResult.Status() != GattCommunicationStatus::Success
            || charResult.Characteristics().Size() == 0) {
            if (error)
                *error = QStringLiteral("未发现 BLE 特征");
            return false;
        }
        const auto characteristic = charResult.Characteristics().GetAt(0);
        const auto status = characteristic
                                .WriteValueAsync(toBuffer(data), GattWriteOption::WriteWithResponse)
                                .get();
        if (status != GattCommunicationStatus::Success) {
            if (error)
                *error = QStringLiteral("BLE 写入失败（状态 %1）").arg(int(status));
            return false;
        }
        return true;
    } catch (const winrt::hresult_error &e) {
        if (error)
            *error = QStringLiteral("BLE 写入失败: %1").arg(hresultText(e));
    } catch (...) {
        if (error)
            *error = QStringLiteral("BLE 写入失败");
    }
    return false;
}
