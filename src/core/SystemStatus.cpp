#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bluetoothapis.h>
#include <shellapi.h>
#include <wlanapi.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <wbemidl.h>
#include <wrl/client.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Networking.Connectivity.h>
#include <winrt/Windows.Networking.NetworkOperators.h>

#include "core/SystemStatus.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QVariantMap>

#include <algorithm>
#include <optional>

namespace {

using winrt::Windows::Devices::Radios::Radio;
using winrt::Windows::Devices::Radios::RadioAccessStatus;
using winrt::Windows::Devices::Radios::RadioKind;
using winrt::Windows::Devices::Radios::RadioState;
using winrt::Windows::Networking::Connectivity::ConnectionProfile;
using winrt::Windows::Networking::Connectivity::NetworkConnectivityLevel;
using winrt::Windows::Networking::Connectivity::NetworkInformation;
using winrt::Windows::Networking::NetworkOperators::NetworkOperatorTetheringManager;
using winrt::Windows::Networking::NetworkOperators::TetheringCapability;
using winrt::Windows::Networking::NetworkOperators::TetheringOperationalState;
using winrt::Windows::Networking::NetworkOperators::TetheringOperationStatus;

std::optional<bool> radioIsOn(RadioKind kind)
{
    try {
        const auto radios = Radio::GetRadiosAsync().get();
        for (const auto &radio : radios) {
            if (radio.Kind() == kind)
                return radio.State() == RadioState::On;
        }
    } catch (...) {
    }
    return std::nullopt;
}

bool setRadioState(RadioKind kind, bool on, QString *message)
{
    try {
        const auto radios = Radio::GetRadiosAsync().get();
        for (const auto &radio : radios) {
            if (radio.Kind() != kind)
                continue;
            const auto status = radio.SetStateAsync(on ? RadioState::On : RadioState::Off).get();
            if (status == RadioAccessStatus::Allowed)
                return true;
            if (status == RadioAccessStatus::DeniedByUser)
                *message = QStringLiteral("系统权限拒绝（请在“设置 > 隐私和安全性 > 常规/无线电”中允许）");
            else if (status == RadioAccessStatus::DeniedBySystem)
                *message = QStringLiteral("系统策略禁止切换");
            else
                *message = QStringLiteral("切换失败（权限不足）");
            return false;
        }
        *message = QStringLiteral("此设备没有可用的无线电");
    } catch (const winrt::hresult_error &e) {
        *message = QStringLiteral("无线电接口错误: %1").arg(QString::fromWCharArray(e.message().c_str()));
    } catch (...) {
        *message = QStringLiteral("无线电接口错误");
    }
    return false;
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
            *message = QStringLiteral("没有可用的网络连接");
            return std::nullopt;
        }
        const TetheringCapability cap =
            NetworkOperatorTetheringManager::GetTetheringCapabilityFromConnectionProfile(profile);
        if (cap != TetheringCapability::Enabled) {
            *message = capabilityMessage(cap);
            return std::nullopt;
        }
        return NetworkOperatorTetheringManager::CreateFromConnectionProfile(profile);
    } catch (const winrt::hresult_error &e) {
        *message = QStringLiteral("移动热点接口错误: %1").arg(QString::fromWCharArray(e.message().c_str()));
    } catch (...) {
        *message = QStringLiteral("移动热点接口错误");
    }
    return std::nullopt;
}

struct HotspotSnapshot {
    bool available = false;
    bool enabled = false;
    bool busy = false;
    int clients = 0;
    QString ssid;
    QString passphrase;
    QString message;
};

HotspotSnapshot queryHotspotState()
{
    HotspotSnapshot snap;
    QString message;
    const auto manager = tetheringManager(&message);
    if (!manager) {
        snap.message = message;
        return snap;
    }
    try {
        snap.available = true;
        const TetheringOperationalState state = manager->TetheringOperationalState();
        snap.enabled = (state == TetheringOperationalState::On
                        || state == TetheringOperationalState::InTransition);
        snap.busy = state == TetheringOperationalState::InTransition;
        snap.clients = int(manager->ClientCount());
        const auto config = manager->GetCurrentAccessPointConfiguration();
        snap.ssid = QString::fromWCharArray(config.Ssid().c_str());
        snap.passphrase = QString::fromWCharArray(config.Passphrase().c_str());
    } catch (const winrt::hresult_error &e) {
        snap.message = QStringLiteral("移动热点状态读取失败: %1")
                           .arg(QString::fromWCharArray(e.message().c_str()));
    } catch (...) {
        snap.message = QStringLiteral("移动热点状态读取失败");
    }
    return snap;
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

bool applyHotspotEnabled(bool enabled, QString *message)
{
    QString msg;
    const auto manager = tetheringManager(&msg);
    if (!manager) {
        *message = msg;
        return false;
    }
    try {
        const auto result = (enabled ? manager->StartTetheringAsync()
                                     : manager->StopTetheringAsync()).get();
        const QString opMessage = hotspotOperationMessage(result.Status());
        if (opMessage.isEmpty())
            return true;
        *message = opMessage;
        if (!result.AdditionalErrorMessage().empty()) {
            const QString extra = QString::fromWCharArray(result.AdditionalErrorMessage().c_str());
            if (!extra.isEmpty())
                *message += QStringLiteral("（%1）").arg(extra);
        }
        return false;
    } catch (const winrt::hresult_error &e) {
        *message = QStringLiteral("移动热点切换失败: %1").arg(QString::fromWCharArray(e.message().c_str()));
    } catch (...) {
        *message = QStringLiteral("移动热点切换失败");
    }
    return false;
}

QString ssidString(const DOT11_SSID &ssid)
{
    if (ssid.uSSIDLength == 0 || ssid.uSSIDLength > sizeof(ssid.ucSSID))
        return {};
    return QString::fromUtf8(reinterpret_cast<const char *>(ssid.ucSSID), int(ssid.uSSIDLength));
}

struct ConnectivitySnapshot {
    bool network = false;
    bool internet = false;
};

std::optional<ConnectivitySnapshot> queryConnectivity()
{
    try {
        ConnectivitySnapshot snap;
        for (const ConnectionProfile &profile : NetworkInformation::GetConnectionProfiles()) {
            const NetworkConnectivityLevel level = profile.GetNetworkConnectivityLevel();
            if (level != NetworkConnectivityLevel::None)
                snap.network = true;
            if (level == NetworkConnectivityLevel::InternetAccess)
                snap.internet = true;
        }
        if (!snap.internet) {
            const ConnectionProfile profile = NetworkInformation::GetInternetConnectionProfile();
            if (profile) {
                const NetworkConnectivityLevel level = profile.GetNetworkConnectivityLevel();
                if (level != NetworkConnectivityLevel::None)
                    snap.network = true;
                if (level == NetworkConnectivityLevel::InternetAccess)
                    snap.internet = true;
            }
        }
        return snap;
    } catch (...) {
        return std::nullopt;
    }
}

struct WifiSnapshot {
    bool enabled = false;
    QString ssid;
    QString message;
    QVariantList networks;
};

WifiSnapshot queryWifi()
{
    WifiSnapshot snap;
    const auto radio = radioIsOn(RadioKind::WiFi);
    snap.enabled = radio.value_or(false);

    HANDLE handle = nullptr;
    DWORD negotiated = 0;
    DWORD rc = WlanOpenHandle(2, nullptr, &negotiated, &handle);
    if (rc != ERROR_SUCCESS) {
        snap.message = QStringLiteral("无法访问 WLAN 服务（错误 %1）").arg(rc);
        return snap;
    }

    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    rc = WlanEnumInterfaces(handle, nullptr, &interfaces);
    if (rc != ERROR_SUCCESS || !interfaces || interfaces->dwNumberOfItems == 0) {
        if (interfaces)
            WlanFreeMemory(interfaces);
        WlanCloseHandle(handle, nullptr);
        if (!radio.has_value())
            snap.enabled = false;
        snap.message = QStringLiteral("未找到无线网卡");
        return snap;
    }

    const WLAN_INTERFACE_INFO info = interfaces->InterfaceInfo[0];
    if (!radio.has_value())
        snap.enabled = info.isState != wlan_interface_state_not_ready;

    if (snap.enabled) {
        DWORD size = 0;
        void *data = nullptr;
        if (WlanQueryInterface(handle, &info.InterfaceGuid, wlan_intf_opcode_current_connection,
                               nullptr, &size, &data, nullptr) == ERROR_SUCCESS && data) {
            auto *attrs = reinterpret_cast<PWLAN_CONNECTION_ATTRIBUTES>(data);
            if (attrs->isState == wlan_interface_state_connected)
                snap.ssid = ssidString(attrs->wlanAssociationAttributes.dot11Ssid);
            WlanFreeMemory(data);
        }

        PWLAN_AVAILABLE_NETWORK_LIST list = nullptr;
        rc = WlanGetAvailableNetworkList(handle, &info.InterfaceGuid,
                                         WLAN_AVAILABLE_NETWORK_INCLUDE_ALL_MANUAL_HIDDEN_PROFILES,
                                         nullptr, &list);
        if (rc == ERROR_SUCCESS && list) {
            struct Row {
                QString ssid;
                int signal = 0;
                bool secure = false;
                bool connected = false;
                bool hasProfile = false;
            };
            std::vector<Row> rows;
            for (DWORD i = 0; i < list->dwNumberOfItems; ++i) {
                const WLAN_AVAILABLE_NETWORK &net = list->Network[i];
                const QString ssid = ssidString(net.dot11Ssid);
                if (ssid.isEmpty())
                    continue;
                const bool connected = (net.dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED) != 0;
                const bool hasProfile = (net.dwFlags & WLAN_AVAILABLE_NETWORK_HAS_PROFILE) != 0;
                const int signal = int(net.wlanSignalQuality);
                auto it = std::find_if(rows.begin(), rows.end(),
                                       [&ssid](const Row &r) { return r.ssid == ssid; });
                if (it == rows.end()) {
                    rows.push_back({ssid, signal, net.bSecurityEnabled != FALSE, connected, hasProfile});
                } else {
                    it->signal = std::max(it->signal, signal);
                    it->connected = it->connected || connected;
                    it->hasProfile = it->hasProfile || hasProfile;
                    it->secure = it->secure || (net.bSecurityEnabled != FALSE);
                }
            }
            std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
                if (a.connected != b.connected)
                    return a.connected;
                return a.signal > b.signal;
            });
            for (const Row &row : rows) {
                QVariantMap map;
                map.insert(QStringLiteral("ssid"), row.ssid);
                map.insert(QStringLiteral("signal"), row.signal);
                map.insert(QStringLiteral("secure"), row.secure);
                map.insert(QStringLiteral("connected"), row.connected);
                map.insert(QStringLiteral("hasProfile"), row.hasProfile);
                snap.networks.push_back(map);
            }
            WlanFreeMemory(list);
        }
    } else {
        snap.message = QStringLiteral("Wi-Fi 已关闭");
    }

    WlanFreeMemory(interfaces);
    WlanCloseHandle(handle, nullptr);
    return snap;
}

void triggerWifiScan()
{
    HANDLE handle = nullptr;
    DWORD negotiated = 0;
    if (WlanOpenHandle(2, nullptr, &negotiated, &handle) != ERROR_SUCCESS)
        return;
    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    if (WlanEnumInterfaces(handle, nullptr, &interfaces) == ERROR_SUCCESS && interfaces) {
        for (DWORD i = 0; i < interfaces->dwNumberOfItems; ++i)
            WlanScan(handle, &interfaces->InterfaceInfo[i].InterfaceGuid, nullptr, nullptr, nullptr);
    }
    if (interfaces)
        WlanFreeMemory(interfaces);
    WlanCloseHandle(handle, nullptr);
}

bool connectWifiProfile(const QString &ssid, QString *message)
{
    HANDLE handle = nullptr;
    DWORD negotiated = 0;
    if (WlanOpenHandle(2, nullptr, &negotiated, &handle) != ERROR_SUCCESS) {
        *message = QStringLiteral("无法访问 WLAN 服务");
        return false;
    }
    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    if (WlanEnumInterfaces(handle, nullptr, &interfaces) != ERROR_SUCCESS || !interfaces
        || interfaces->dwNumberOfItems == 0) {
        if (interfaces)
            WlanFreeMemory(interfaces);
        WlanCloseHandle(handle, nullptr);
        *message = QStringLiteral("未找到无线网卡");
        return false;
    }
    const WLAN_INTERFACE_INFO info = interfaces->InterfaceInfo[0];
    const std::wstring profile = ssid.toStdWString();
    DWORD flags = 0;
    DWORD granted = 0;
    LPWSTR xml = nullptr;
    const DWORD hasProfile = WlanGetProfile(handle, &info.InterfaceGuid, profile.c_str(),
                                            nullptr, &xml, &flags, &granted);
    if (xml)
        WlanFreeMemory(xml);
    if (hasProfile != ERROR_SUCCESS) {
        WlanFreeMemory(interfaces);
        WlanCloseHandle(handle, nullptr);
        *message = QStringLiteral("该网络尚未保存；请先在系统设置中输入密码连接");
        return false;
    }
    WLAN_CONNECTION_PARAMETERS params{};
    params.wlanConnectionMode = wlan_connection_mode_profile;
    params.strProfile = profile.c_str();
    params.pDot11Ssid = nullptr;
    params.pDesiredBssidList = nullptr;
    params.dot11BssType = dot11_BSS_type_any;
    params.dwFlags = 0;
    const DWORD rc = WlanConnect(handle, &info.InterfaceGuid, &params, nullptr);
    WlanFreeMemory(interfaces);
    WlanCloseHandle(handle, nullptr);
    if (rc != ERROR_SUCCESS) {
        *message = QStringLiteral("连接失败（错误 %1）").arg(rc);
        return false;
    }
    *message = QStringLiteral("正在连接 %1 …").arg(ssid);
    return true;
}

QVariantList queryBluetoothDevices(QString *message)
{
    BLUETOOTH_DEVICE_SEARCH_PARAMS params{};
    params.dwSize = sizeof(params);
    params.fReturnAuthenticated = TRUE;
    params.fReturnRemembered = TRUE;
    params.fReturnUnknown = FALSE;
    params.fReturnConnected = TRUE;
    params.fIssueInquiry = FALSE;
    params.cTimeoutMultiplier = 1;
    params.hRadio = nullptr;

    BLUETOOTH_DEVICE_INFO device{};
    device.dwSize = sizeof(device);
    const HBLUETOOTH_DEVICE_FIND find = BluetoothFindFirstDevice(&params, &device);
    if (!find) {
        const DWORD err = GetLastError();
        if (err != ERROR_NO_MORE_ITEMS)
            *message = QStringLiteral("未找到已配对设备（错误 %1）").arg(err);
        return {};
    }

    QVariantList devices;
    do {
        const auto &b = device.Address.rgBytes;
        const QString address = QStringLiteral("%1:%2:%3:%4:%5:%6")
            .arg(b[5], 2, 16, QLatin1Char('0'))
            .arg(b[4], 2, 16, QLatin1Char('0'))
            .arg(b[3], 2, 16, QLatin1Char('0'))
            .arg(b[2], 2, 16, QLatin1Char('0'))
            .arg(b[1], 2, 16, QLatin1Char('0'))
            .arg(b[0], 2, 16, QLatin1Char('0'))
            .toUpper();
        QString name = QString::fromWCharArray(device.szName).trimmed();
        if (name.isEmpty())
            name = address;
        QVariantMap map;
        map.insert(QStringLiteral("name"), name);
        map.insert(QStringLiteral("address"), address);
        map.insert(QStringLiteral("connected"), device.fConnected != FALSE);
        map.insert(QStringLiteral("remembered"), device.fRemembered != FALSE);
        map.insert(QStringLiteral("authenticated"), device.fAuthenticated != FALSE);
        devices.push_back(map);
    } while (BluetoothFindNextDevice(find, &device));
    BluetoothFindDeviceClose(find);
    return devices;
}

struct VolumeSnapshot {
    int percent = 0;
    bool muted = false;
    bool available = false;
};

Microsoft::WRL::ComPtr<IAudioEndpointVolume> defaultEndpointVolume()
{
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(enumerator.GetAddressOf()))))
        return nullptr;
    Microsoft::WRL::ComPtr<IMMDevice> device;
    if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, device.GetAddressOf())))
        return nullptr;
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> volume;
    if (FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                reinterpret_cast<void **>(volume.GetAddressOf()))))
        return nullptr;
    return volume;
}

VolumeSnapshot queryVolumeState()
{
    VolumeSnapshot snap;
    const auto volume = defaultEndpointVolume();
    if (!volume)
        return snap;
    float level = 0.0f;
    BOOL muted = FALSE;
    if (FAILED(volume->GetMasterVolumeLevelScalar(&level)) || FAILED(volume->GetMute(&muted)))
        return snap;
    snap.percent = qBound(0, qRound(level * 100.0f), 100);
    snap.muted = muted != FALSE;
    snap.available = true;
    return snap;
}

bool applyVolumeScalar(int percent)
{
    const auto volume = defaultEndpointVolume();
    if (!volume)
        return false;
    const float level = float(qBound(0, percent, 100)) / 100.0f;
    if (FAILED(volume->SetMasterVolumeLevelScalar(level, nullptr)))
        return false;
    BOOL muted = FALSE;
    if (percent > 0 && SUCCEEDED(volume->GetMute(&muted)) && muted)
        volume->SetMute(FALSE, nullptr);
    return true;
}

bool applyVolumeMute(bool muted)
{
    const auto volume = defaultEndpointVolume();
    if (!volume)
        return false;
    return SUCCEEDED(volume->SetMute(muted ? TRUE : FALSE, nullptr));
}

HRESULT connectWmiRootWmi(Microsoft::WRL::ComPtr<IWbemServices> &services)
{
    Microsoft::WRL::ComPtr<IWbemLocator> locator;
    HRESULT hr = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(locator.GetAddressOf()));
    if (FAILED(hr))
        return hr;
    const BSTR ns = SysAllocString(L"ROOT\\WMI");
    hr = locator->ConnectServer(ns, nullptr, nullptr, nullptr, 0, nullptr, nullptr,
                                services.GetAddressOf());
    SysFreeString(ns);
    if (FAILED(hr) || !services)
        return FAILED(hr) ? hr : E_FAIL;
    return CoSetProxyBlanket(services.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                             RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr,
                             EOAC_NONE);
}

int queryBrightnessState()
{
    Microsoft::WRL::ComPtr<IWbemServices> services;
    if (FAILED(connectWmiRootWmi(services)))
        return -1;
    Microsoft::WRL::ComPtr<IEnumWbemClassObject> enumerator;
    const BSTR lang = SysAllocString(L"WQL");
    const BSTR query = SysAllocString(L"SELECT CurrentBrightness FROM WmiMonitorBrightness");
    const HRESULT hr = services->ExecQuery(lang, query,
                                           WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                                           nullptr, enumerator.GetAddressOf());
    SysFreeString(lang);
    SysFreeString(query);
    if (FAILED(hr) || !enumerator)
        return -1;
    IWbemClassObject *obj = nullptr;
    ULONG returned = 0;
    if (FAILED(enumerator->Next(WBEM_INFINITE, 1, &obj, &returned)) || returned == 0 || !obj)
        return -1;
    int percent = -1;
    VARIANT value;
    VariantInit(&value);
    if (SUCCEEDED(obj->Get(L"CurrentBrightness", 0, &value, nullptr, nullptr))) {
        if (value.vt == VT_UI1)
            percent = int(value.bVal);
        else if (value.vt == VT_I4)
            percent = value.lVal;
        else if (value.vt == VT_UI4)
            percent = int(value.ulVal);
        VariantClear(&value);
    }
    obj->Release();
    return percent >= 0 ? qBound(0, percent, 100) : -1;
}

bool applyBrightness(int percent)
{
    Microsoft::WRL::ComPtr<IWbemServices> services;
    if (FAILED(connectWmiRootWmi(services)))
        return false;

    Microsoft::WRL::ComPtr<IEnumWbemClassObject> enumerator;
    const BSTR lang = SysAllocString(L"WQL");
    const BSTR query = SysAllocString(L"SELECT * FROM WmiMonitorBrightnessMethods");
    const HRESULT queryHr = services->ExecQuery(lang, query,
                                                WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                                                nullptr, enumerator.GetAddressOf());
    SysFreeString(lang);
    SysFreeString(query);
    if (FAILED(queryHr) || !enumerator)
        return false;

    IWbemClassObject *instanceRaw = nullptr;
    ULONG returned = 0;
    if (FAILED(enumerator->Next(WBEM_INFINITE, 1, &instanceRaw, &returned)) || returned == 0
        || !instanceRaw)
        return false;
    Microsoft::WRL::ComPtr<IWbemClassObject> instance;
    instance.Attach(instanceRaw);

    VARIANT pathVar;
    VariantInit(&pathVar);
    if (FAILED(instance->Get(L"__PATH", 0, &pathVar, nullptr, nullptr)) || pathVar.vt != VT_BSTR
        || !pathVar.bstrVal) {
        VariantClear(&pathVar);
        return false;
    }
    const BSTR objectPath = SysAllocString(pathVar.bstrVal);
    VariantClear(&pathVar);

    Microsoft::WRL::ComPtr<IWbemClassObject> cls;
    const BSTR classPath = SysAllocString(L"WmiMonitorBrightnessMethods");
    const HRESULT classHr = services->GetObject(classPath, 0, nullptr, cls.GetAddressOf(), nullptr);
    SysFreeString(classPath);
    if (FAILED(classHr) || !cls) {
        SysFreeString(objectPath);
        return false;
    }

    Microsoft::WRL::ComPtr<IWbemClassObject> methodDef;
    if (FAILED(cls->GetMethod(L"WmiSetBrightness", 0, methodDef.GetAddressOf(), nullptr))
        || !methodDef) {
        SysFreeString(objectPath);
        return false;
    }
    Microsoft::WRL::ComPtr<IWbemClassObject> inParams;
    if (FAILED(methodDef->SpawnInstance(0, inParams.GetAddressOf())) || !inParams) {
        SysFreeString(objectPath);
        return false;
    }

    VARIANT timeout;
    VariantInit(&timeout);
    timeout.vt = VT_I4;
    timeout.lVal = 0;
    VARIANT level;
    VariantInit(&level);
    level.vt = VT_UI1;
    level.bVal = BYTE(qBound(0, percent, 100));
    inParams->Put(L"Timeout", 0, &timeout, 0);
    inParams->Put(L"Brightness", 0, &level, 0);

    const BSTR methodName = SysAllocString(L"WmiSetBrightness");
    Microsoft::WRL::ComPtr<IWbemClassObject> outParams;
    const HRESULT execHr = services->ExecMethod(objectPath, methodName, 0, nullptr,
                                                inParams.Get(), outParams.GetAddressOf(), nullptr);
    SysFreeString(methodName);
    SysFreeString(objectPath);
    return SUCCEEDED(execHr);
}

} // namespace

SystemStatus::SystemStatus(QObject *parent)
    : QObject(parent)
{
    m_wifiTimer.setInterval(15000);
    connect(&m_wifiTimer, &QTimer::timeout, this, &SystemStatus::refreshWifi);
    m_connectivityTimer.setInterval(2000);
    connect(&m_connectivityTimer, &QTimer::timeout, this, &SystemStatus::refreshConnectivity);
    m_bluetoothTimer.setInterval(15000);
    connect(&m_bluetoothTimer, &QTimer::timeout, this, &SystemStatus::refreshBluetooth);
    m_batteryTimer.setInterval(15000);
    connect(&m_batteryTimer, &QTimer::timeout, this, &SystemStatus::refreshBattery);
    m_hotspotTimer.setInterval(20000);
    connect(&m_hotspotTimer, &QTimer::timeout, this, &SystemStatus::refreshHotspot);
    m_levelTimer.setInterval(2500);
    connect(&m_levelTimer, &QTimer::timeout, this, [this]() {
        refreshBrightness();
        refreshVolume();
    });
}

void SystemStatus::start()
{
    refreshBattery();
    refreshWifi();
    refreshBluetooth();
    refreshVolume();
    refreshBrightness();
    refreshHotspot();
    m_wifiTimer.start();
    m_connectivityTimer.start();
    m_bluetoothTimer.start();
    m_batteryTimer.start();
    m_hotspotTimer.start();
    m_levelTimer.start();
}

void SystemStatus::refreshAll()
{
    refreshBattery();
    refreshWifi();
    refreshBluetooth();
    refreshVolume();
    refreshBrightness();
    refreshHotspot();
}

void SystemStatus::applyWifi(bool enabled, bool busy, const QString &ssid,
                             const QString &message, const QVariantList &networks,
                             bool networkConnected, bool internetConnected)
{
    if (m_wifiEnabled == enabled && m_wifiBusy == busy && m_wifiSsid == ssid
        && m_wifiMessage == message && m_wifiNetworks == networks
        && m_networkConnected == networkConnected
        && m_internetConnected == internetConnected)
        return;
    m_wifiEnabled = enabled;
    m_wifiBusy = busy;
    m_wifiSsid = ssid;
    m_wifiMessage = message;
    m_wifiNetworks = networks;
    m_networkConnected = networkConnected;
    m_internetConnected = internetConnected;
    emit wifiChanged();
}

void SystemStatus::refreshWifi()
{
    const WifiSnapshot snap = queryWifi();
    const auto conn = queryConnectivity();
    applyWifi(snap.enabled, false, snap.ssid, snap.message, snap.networks,
              conn ? conn->network : m_networkConnected,
              conn ? conn->internet : m_internetConnected);
}

void SystemStatus::refreshConnectivity()
{
    const auto conn = queryConnectivity();
    if (!conn)
        return;
    if (conn->network == m_networkConnected && conn->internet == m_internetConnected)
        return;
    refreshWifi();
}

void SystemStatus::scanWifi()
{
    m_wifiBusy = true;
    emit wifiChanged();
    triggerWifiScan();
    QTimer::singleShot(1800, this, &SystemStatus::refreshWifi);
    QTimer::singleShot(4000, this, &SystemStatus::refreshWifi);
}

void SystemStatus::setWifiEnabled(bool enabled)
{
    QString message;
    if (!setRadioState(RadioKind::WiFi, enabled, &message)) {
        m_wifiMessage = message;
        emit wifiChanged();
        return;
    }
    m_wifiEnabled = enabled;
    m_wifiMessage.clear();
    emit wifiChanged();
    if (enabled) {
        QTimer::singleShot(1200, this, &SystemStatus::scanWifi);
    } else {
        QVariantList empty;
        const auto conn = queryConnectivity();
        applyWifi(false, false, QString(), QStringLiteral("Wi-Fi 已关闭"), empty,
                  conn ? conn->network : false, conn ? conn->internet : false);
    }
}

void SystemStatus::connectWifi(const QString &ssid)
{
    QString message;
    if (connectWifiProfile(ssid, &message)) {
        m_wifiMessage = message;
        emit wifiChanged();
        QTimer::singleShot(1500, this, &SystemStatus::refreshWifi);
        QTimer::singleShot(3500, this, &SystemStatus::refreshWifi);
    } else {
        m_wifiMessage = message;
        emit wifiChanged();
    }
}

void SystemStatus::openWifiSettings()
{
    ShellExecuteW(nullptr, L"open", L"ms-settings:network-wifi", nullptr, nullptr, SW_SHOWNORMAL);
}

void SystemStatus::applyBluetooth(bool enabled, bool busy, const QString &message,
                                  const QVariantList &devices)
{
    if (m_bluetoothEnabled == enabled && m_bluetoothBusy == busy
        && m_bluetoothMessage == message && m_bluetoothDevices == devices)
        return;
    m_bluetoothEnabled = enabled;
    m_bluetoothBusy = busy;
    m_bluetoothMessage = message;
    m_bluetoothDevices = devices;
    emit bluetoothChanged();
}

void SystemStatus::refreshBluetooth()
{
    const auto radio = radioIsOn(RadioKind::Bluetooth);
    const bool enabled = radio.value_or(false);
    QString message;
    if (!enabled) {
        message = QStringLiteral("蓝牙已关闭");
        applyBluetooth(false, false, message, QVariantList());
        return;
    }
    const QVariantList devices = queryBluetoothDevices(&message);
    applyBluetooth(true, false, message, devices);
}

void SystemStatus::setBluetoothEnabled(bool enabled)
{
    QString message;
    if (!setRadioState(RadioKind::Bluetooth, enabled, &message)) {
        m_bluetoothMessage = message;
        emit bluetoothChanged();
        return;
    }
    m_bluetoothEnabled = enabled;
    m_bluetoothMessage.clear();
    emit bluetoothChanged();
    if (enabled)
        QTimer::singleShot(800, this, &SystemStatus::refreshBluetooth);
    else
        applyBluetooth(false, false, QStringLiteral("蓝牙已关闭"), QVariantList());
}

void SystemStatus::openBluetoothSettings()
{
    ShellExecuteW(nullptr, L"open", L"ms-settings:bluetooth", nullptr, nullptr, SW_SHOWNORMAL);
}

void SystemStatus::refreshBattery()
{
    SYSTEM_POWER_STATUS sps{};
    int percent = -1;
    bool charging = false;
    bool ac = false;
    bool present = false;
    QString status;
    if (GetSystemPowerStatus(&sps)) {
        ac = sps.ACLineStatus == 1;
        percent = sps.BatteryLifePercent == 255 ? -1 : int(sps.BatteryLifePercent);
        present = sps.BatteryFlag != 128 && percent >= 0;
        charging = (sps.BatteryFlag & 8) != 0 || (ac && present && percent < 100);
        if (!present)
            status = ac ? QStringLiteral("已接通电源 · 无电池") : QStringLiteral("无电池信息");
        else if (charging)
            status = QStringLiteral("正在充电 · %1%").arg(percent);
        else if (ac)
            status = QStringLiteral("已接通电源 · %1%").arg(percent);
        else
            status = QStringLiteral("使用电池 · %1%").arg(percent);
    } else {
        status = QStringLiteral("无法读取电池状态");
    }
    if (percent == m_batteryPercent && charging == m_batteryCharging
        && ac == m_batteryAcConnected && present == m_batteryPresent
        && status == m_batteryStatus)
        return;
    m_batteryPercent = percent;
    m_batteryCharging = charging;
    m_batteryAcConnected = ac;
    m_batteryPresent = present;
    m_batteryStatus = status;
    emit batteryChanged();
}

void SystemStatus::openPowerSettings()
{
    ShellExecuteW(nullptr, L"open", L"ms-settings:batterysaver", nullptr, nullptr, SW_SHOWNORMAL);
}

void SystemStatus::refreshVolume()
{
    const VolumeSnapshot snap = queryVolumeState();
    if (snap.available == m_volumeAvailable && snap.percent == m_volume
        && snap.muted == m_volumeMuted)
        return;
    m_volumeAvailable = snap.available;
    m_volume = snap.available ? snap.percent : 0;
    m_volumeMuted = snap.muted;
    emit volumeChanged();
}

void SystemStatus::setVolume(int percent)
{
    if (!m_volumeAvailable)
        refreshVolume();
    if (!m_volumeAvailable)
        return;
    percent = qBound(0, percent, 100);
    if (percent == m_volume && !(m_volumeMuted && percent > 0))
        return;
    if (applyVolumeScalar(percent))
        refreshVolume();
}

void SystemStatus::stepVolume(int delta)
{
    if (delta == 0)
        return;
    if (!m_volumeAvailable)
        refreshVolume();
    if (!m_volumeAvailable)
        return;
    setVolume(m_volume + delta);
}

void SystemStatus::toggleMute()
{
    if (!m_volumeAvailable)
        refreshVolume();
    if (!m_volumeAvailable)
        return;
    if (applyVolumeMute(!m_volumeMuted))
        refreshVolume();
}

void SystemStatus::openSoundSettings()
{
    ShellExecuteW(nullptr, L"open", L"ms-settings:sound", nullptr, nullptr, SW_SHOWNORMAL);
}

void SystemStatus::refreshBrightness()
{
    const int percent = queryBrightnessState();
    const bool supported = percent >= 0;
    if (percent == m_brightness && supported == m_brightnessSupported)
        return;
    m_brightness = percent;
    m_brightnessSupported = supported;
    emit brightnessChanged();
}

void SystemStatus::setBrightness(int percent)
{
    if (!m_brightnessSupported)
        refreshBrightness();
    if (!m_brightnessSupported)
        return;
    percent = qBound(0, percent, 100);
    if (percent == m_brightness)
        return;
    if (!applyBrightness(percent))
        return;
    m_brightness = percent;
    emit brightnessChanged();
}

void SystemStatus::stepBrightness(int delta)
{
    if (delta == 0)
        return;
    if (!m_brightnessSupported)
        refreshBrightness();
    if (!m_brightnessSupported)
        return;
    setBrightness(m_brightness + delta);
}

void SystemStatus::openDisplaySettings()
{
    ShellExecuteW(nullptr, L"open", L"ms-settings:display", nullptr, nullptr, SW_SHOWNORMAL);
}

void SystemStatus::refreshHotspot()
{
    const HotspotSnapshot snap = queryHotspotState();
    if (snap.available == m_hotspotAvailable && snap.enabled == m_hotspotEnabled
        && snap.busy == m_hotspotBusy && snap.clients == m_hotspotClients
        && snap.ssid == m_hotspotSsid && snap.passphrase == m_hotspotPassphrase
        && snap.message == m_hotspotMessage)
        return;
    m_hotspotAvailable = snap.available;
    m_hotspotEnabled = snap.enabled;
    m_hotspotBusy = snap.busy;
    m_hotspotClients = snap.clients;
    m_hotspotSsid = snap.ssid;
    m_hotspotPassphrase = snap.passphrase;
    m_hotspotMessage = snap.message;
    emit hotspotChanged();
}

void SystemStatus::setHotspotEnabled(bool enabled)
{
    if (m_hotspotBusy)
        return;
    m_hotspotBusy = true;
    m_hotspotMessage.clear();
    emit hotspotChanged();
    QString message;
    const bool ok = applyHotspotEnabled(enabled, &message);
    const HotspotSnapshot snap = queryHotspotState();
    m_hotspotAvailable = snap.available;
    m_hotspotBusy = snap.busy;
    m_hotspotEnabled = snap.available ? snap.enabled : (ok && enabled);
    m_hotspotClients = snap.clients;
    m_hotspotSsid = snap.ssid;
    m_hotspotPassphrase = snap.passphrase;
    m_hotspotMessage = message.isEmpty() ? snap.message : message;
    emit hotspotChanged();
}

void SystemStatus::toggleHotspot()
{
    if (!m_hotspotAvailable)
        refreshHotspot();
    if (!m_hotspotAvailable)
        return;
    setHotspotEnabled(!m_hotspotEnabled);
}

void SystemStatus::openHotspotSettings()
{
    ShellExecuteW(nullptr, L"open", L"ms-settings:network-mobilehotspot", nullptr, nullptr, SW_SHOWNORMAL);
}

QString SystemStatus::dumpJson() const
{
    QJsonObject root;
    root.insert(QStringLiteral("wifiEnabled"), m_wifiEnabled);
    root.insert(QStringLiteral("networkConnected"), m_networkConnected);
    root.insert(QStringLiteral("internetConnected"), m_internetConnected);
    root.insert(QStringLiteral("connectivityGlyph"), connectivityGlyph());
    root.insert(QStringLiteral("wifiSsid"), m_wifiSsid);
    root.insert(QStringLiteral("wifiMessage"), m_wifiMessage);
    QJsonArray nets;
    for (const QVariant &v : m_wifiNetworks) {
        const QVariantMap m = v.toMap();
        QJsonObject o;
        o.insert(QStringLiteral("ssid"), m.value(QStringLiteral("ssid")).toString());
        o.insert(QStringLiteral("signal"), m.value(QStringLiteral("signal")).toInt());
        o.insert(QStringLiteral("secure"), m.value(QStringLiteral("secure")).toBool());
        o.insert(QStringLiteral("connected"), m.value(QStringLiteral("connected")).toBool());
        o.insert(QStringLiteral("hasProfile"), m.value(QStringLiteral("hasProfile")).toBool());
        nets.push_back(o);
    }
    root.insert(QStringLiteral("wifiNetworks"), nets);
    root.insert(QStringLiteral("bluetoothEnabled"), m_bluetoothEnabled);
    root.insert(QStringLiteral("bluetoothMessage"), m_bluetoothMessage);
    QJsonArray devs;
    for (const QVariant &v : m_bluetoothDevices) {
        const QVariantMap m = v.toMap();
        QJsonObject o;
        o.insert(QStringLiteral("name"), m.value(QStringLiteral("name")).toString());
        o.insert(QStringLiteral("address"), m.value(QStringLiteral("address")).toString());
        o.insert(QStringLiteral("connected"), m.value(QStringLiteral("connected")).toBool());
        o.insert(QStringLiteral("remembered"), m.value(QStringLiteral("remembered")).toBool());
        devs.push_back(o);
    }
    root.insert(QStringLiteral("bluetoothDevices"), devs);
    root.insert(QStringLiteral("batteryPercent"), m_batteryPercent);
    root.insert(QStringLiteral("batteryCharging"), m_batteryCharging);
    root.insert(QStringLiteral("batteryAcConnected"), m_batteryAcConnected);
    root.insert(QStringLiteral("batteryPresent"), m_batteryPresent);
    root.insert(QStringLiteral("batteryStatus"), m_batteryStatus);
    root.insert(QStringLiteral("volume"), m_volume);
    root.insert(QStringLiteral("volumeMuted"), m_volumeMuted);
    root.insert(QStringLiteral("volumeAvailable"), m_volumeAvailable);
    root.insert(QStringLiteral("brightness"), m_brightness);
    root.insert(QStringLiteral("brightnessSupported"), m_brightnessSupported);
    root.insert(QStringLiteral("hotspotAvailable"), m_hotspotAvailable);
    root.insert(QStringLiteral("hotspotEnabled"), m_hotspotEnabled);
    root.insert(QStringLiteral("hotspotBusy"), m_hotspotBusy);
    root.insert(QStringLiteral("hotspotClients"), m_hotspotClients);
    root.insert(QStringLiteral("hotspotSsid"), m_hotspotSsid);
    root.insert(QStringLiteral("hotspotMessage"), m_hotspotMessage);
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented));
}
