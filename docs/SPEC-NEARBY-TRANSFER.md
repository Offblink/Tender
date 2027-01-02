# Tender 附近传输（Nearby Transfer）规格

> 2027-01-02：附近传输页面已并入「附近」（原离开一下）页面；会话聊天框右侧「发送文件」按钮调用本服务发送，收发结果以文件卡片写入会话消息（`AwayService::beginFileSend/finishFileSend/recordIncomingFiles`）。原独立 NearbyPage 已删除。

- 日期：2026-12-21
- 状态：待实现（探针已完成，双机事实见 §2）
- 适用代码：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender`
- 配套交接：`docs/HANDOFF-NEARBY-TRANSFER.md`（另存 `C:\Users\37549\Tools\handoffs\handoff-tender-nearby-transfer.md`）
- 相关技能（下一个 agent 必读）：`interag`、`tender-nearby-transfer-probe`、`tender-shell-integration`、`tender-file-manager-takeover`（构建/部署/验证配方）

---

## 1. 目标与硬红线

### 1.1 目标

给 Tender 增加「附近传输」：两台 Windows PC 靠近后，用户在 Tender 里点几下即可**自动发现**对方并传输**大文件**（GB 级），不依赖路由器、互联网或两台机器连在同一个局域网。

### 1.2 用户红线（不可协商）

1. **大文件是前提**：不能以 Wi-Fi 级带宽传文件的发现方式直接出局；蓝牙/BLE 只能做发现/控制，不传文件内容。
2. **自动发现**：两台 PC 靠近自动出现在列表里；**不要二维码、不要摄像头扫码、不要用户输入 IP**。
3. **不要物理兜底**：不做 USB 数据线、网线直连等方案。
4. 不要求同一局域网；如果恰好同网可以走快路径，但不得成为唯一路径。
5. 不依赖互联网/云中继。
6. 必须能把原系统的 Wi-Fi / 移动热点状态恢复原样（即使中途取消、出错、进程被杀后重启）。

### 1.3 已拍板的路线（基于 2026-12-21 双机实测）

- **主数据链路：移动热点 + Wi-Fi SSID 扫描自动发现/入网 + 可断点续传 TCP**。
- **发现/控制增强：BLE 自动发现 + GATT 读写**（用于"附近设备"列表、6 位配对码确认、热点凭据传递；不传文件内容）。
- **不采用 Wi-Fi Direct 普通模式作主路径**（Intel AX211 ↔ MediaTek MT7920 实测发现不通）。
- Legacy AP 只作为未来可选备选（实测 SSID 可见、可入网，但无 DHCP，需要自配 IP），**MVP 不实现**。

### 1.4 非目标（MVP 明确不做）

- 二维码/扫码、物理线缆、互联网中继、云同步、移动端 App。
- Wi-Fi Direct 普通模式、Legacy AP 数据链路。
- 文件夹递归传输（MVP 只传文件；文件夹可在 UI 展开成文件列表后逐个传，或标记为后续增强）。
- 断点续传以外的多源并发（同一时刻单发送端、单文件串行最简，队列顺序执行）。

---

## 2. 已实测的硬件与系统事实

### 2.1 双机环境（2026-12-21）

| 角色 | 机器 | 系统 | Wi-Fi | 蓝牙 |
|---|---|---|---|---|
| PC-A | HP Pavilion Plus 14-eh1xxx（开发机） | Win11 26300 | Intel Wi-Fi 6E AX211 | Intel 无线 Bluetooth |
| PC-B | 第二台测试机 | Win11 26300 | MediaTek Wi-Fi 6 MT7920 | MediaTek BT |

### 2.2 双机验收结果（探针日志：`C:\Users\37549\Tools\nearby-probe\results\pca-*.log`）

| 测试 | 结果 | 关键证据 |
|---|---|---|
| T1 BLE 自动发现 | **PASS** | PC-B `ble-scan` 发现 PC-A：`BLE MATCH address=E0:8F:4C:6B:A4:26 rssi=-37..-48 name=OWO connectable=yes`，`ourServiceMatches=52`。Windows 本机看不到自己广播，验证必须第二台机。 |
| T1c BLE GATT 读/写 | **PASS（修后）** | 特征属性 `26 = Read, Write, Notify`；PC-B `ReadValueAsync status=0 len=12 text=TENDER_PROBE`、`WriteValueAsync status=0 text=hello`；PC-A 日志 `GATT ReadRequested responded TENDER_PROBE`、`GATT WriteRequested len=5 text=hello option=0`。 |
| T2 Wi-Fi Direct 普通发现 | **FAIL（跨厂商）** | PC-A `wfd` publisher `Start status=1 Started error=0`，但 PC-B 两次 `wfd-scan --seconds 15` 都 `WFD FindAllAsync count=0`，PC-A 无 `ConnectionRequested`。跨厂商 WFD 发现不通。 |
| T3 Wi-Fi Direct Legacy AP | **PARTIAL** | PC-A `wfd-legacy` 自定义 `TenderProbe-Legacy`；PC-B 原生 WLAN 与 WinRT 扫描均见 SSID（rssi≈-38）、`wifi-join status=1 (Success)`；PC-A 日志 `WFD ConnectionRequested`。**但 Legacy AP 无 DHCP，PC-B 只有 link-local IPv6、无 IPv4**。 |
| T4 移动热点 + SSID 扫描自动入网 | **全 PASS（主路径）** | PC-A 热点 `ssid=TenderProbe-22608` / `pass=TenderProbe-Pass-1234`；PC-B `wlan-scan` 见 SSID（rssi≈-27）、`wifi-join status=1`、DHCP 得 `192.168.137.95`、网关 `192.168.137.1`；PC-B `curl http://192.168.137.1:18080/` → `http_code=200`。热点期间 PC-A 原 WLAN 仍保持连接；结束后 PC-A 原热点配置与 Wi-Fi 已恢复。 |

### 2.3 已踩过/必须遵守的 WinRT 坑

1. **GATT `StaticValue` 裁掉 Write**：给 `GattLocalCharacteristicParameters` 设置 `StaticValue` 后，Windows 实际把特征属性压成 `18 = Read|Notify`，`Write(8)` 被静默移除；客户端写报 `无法写入属性 (0x80650003)`。
   - 正确做法：不设 `StaticValue`；`CharacteristicProperties = Read | Write | Notify`；在 `ReadRequested` 事件里 `GetRequestAsync().get()` + `RespondWithValue(...)`，在 `WriteRequested` 里处理写并 `Respond()`（`WriteWithResponse` 时）。
2. **GATT 广播状态先瞬时 `Aborted(3)` 再转 `Started(2)`**：`StartAdvertising` 后不要立刻读状态判失败；订阅 `AdvertisementStatusChanged` 或轮询最多 3 秒直到 `Started`；同时不要紧挨着强杀旧 BLE 进程（强杀后等 2–3 秒再起）。
3. **Windows GATT 缓存**：客户端首次 `GetGattServicesForUuidAsync(uuid)` 可能返回 `status=0 count=0`；使用 `BluetoothCacheMode::Uncached` 发现一次并重试。服务/特征 UUID 沿用或重新定义时写进协议常量。
4. **热点配置 API 名称是 `ConfigureAccessPointAsync(NetworkOperatorTetheringAccessPointConfiguration)`**，不是 `ConfigureTetheringAsync`；`TetheringCapability::Enabled` 才可启动；`StartTetheringAsync` 约 3 秒到 `On`；PBA 热点虚拟适配器名 `Microsoft Wi-Fi Direct Virtual Adapter #2`，默认 IP `192.168.137.1`，`MaxClientCount=8`。
5. **改热点配置必须先备份并在 finally 恢复**（原 SSID 可能含 emoji/中文，命令行传参有 ANSI 编码风险，应用内用 `hstring`/UTF-8 文件）。探针若中途被强杀会留下自定义配置；Tender 必须持久化备份快照，启动时检测并恢复（见 §7）。
6. **热点开启时原 WLAN 仍可保持连接**（AX211 并发 AP+STA，实测热点期间 PC-A WLAN 仍连着原网络）；但发送端 `wifi-join` 会切掉自己的原 Wi-Fi（因此会暂时失去 LAN 上的 interAG 中继连接，恢复原 Wi-Fi 后 Poll 才重新通）。
7. **`WiFiAdapter::ConnectAsync` 只接受扫描到的 `WiFiAvailableNetwork` 对象**，不能直接传 SSID 字符串；流程必须是 `ScanAsync` → `NetworkReport.AvailableNetworks()` 按 `Ssid()` 匹配 → `PasswordCredential` → `ConnectAsync(network, Manual, cred)`。返回 `WiFiConnectionStatus`：`1=Success`、`3=InvalidCredential`、`4=NetworkNotAvailable`、`5=Timeout`。
8. 原生 WLAN API（`WlanScan` / `WlanGetAvailableNetworkList` / `WlanQueryInterface(current_connection)` / `WlanConnect`）和 WinRT `WiFiAdapter` 扫描在本机双机都可用、无需额外授权弹窗。Tender 的 `SystemStatus` 已经在用原生 WLAN API。
9. **Tender 当前 `find_package` 没有 `Qt6Network`**：本机 Qt 6.8.3 有 `Qt6Network.lib`，需在 CMake 加 `Network` 并 link `Qt6::Network`，部署时 `windeployqt` 会带 `Qt6Network.dll`。
10. 本机端口 `8080` 可能被其他程序占用（Spore 后端），探针 TCP 验证用 `18080`；Tender 自身端口选固定高位端口（§5.1），并在启动失败时给出明确错误。
11. **不要用 `StaticValue` / 不要在 BLE 特征里放大文件数据**；BLE 帧只放控制 JSON（几百字节）。

---

## 3. 产品流程与 UX

### 3.1 入口

- 设置页 →「扩展工具」区新增一行「附近传输」，点击 `App.openPage("nearby")`（复用 `ShellController::openPage`；同时在 `PageWindow.qml` 的 `pageSource` 增加 `nearby` → `pages/NearbyPage.qml`，`main.cpp` 的 `--show-page` 加入 `nearby`，QML 文件加入 `QML_FILES`）。
- 支持 `Tender.exe --show-page nearby`；锁定时（`lockActive()`）不可打开、不启动任何传输。
- 可选后续：开始屏卡片、托盘菜单；MVP 不必加，避免触碰 `start.cardOrder/cardLayout` 链路。

### 3.2 页面结构（`qml/pages/NearbyPage.qml`）

参考 `qml/pages/UsagePage.qml` 与 `SettingsPage.qml` 的页面头/列表卡/Expressive token 风格（禁止新造设计体系；遵循现有 Metro/Expressive 规则与 reducedMotion）。

页面分区：

1. **设备与身份**：显示本机设备名（默认计算机名，可编辑存 `nearby.deviceName`）、说明文案"两台电脑靠近，无需同一网络"。
2. **接收区**：
   - 按钮「接收文件」（切换 startReceive/stopReceive）；运行中显示状态："等待附近设备…"、本次热点 SSID（仅调试/排障可折叠显示）、已连接发送端名、已接收文件列表/进度。
   - 收到 offer 时显示确认对话框：发送端设备名 + 文件数/总大小 + 文件名列表 + 「接受 / 拒绝」；首次设备显示 6 位配对码，双方核对一致后确认（二次确认/已信任设备可简化）。
   - 传输中每项显示文件名、大小、已传/总大小、速度、ETA、取消按钮、状态（等待/传输中/校验中/完成/失败）。
3. **发送区**：
   - 「发送文件」按钮 → 通过现有文件选择器（`FilePickerService`/`FileDialogWatcher`/`--file-path` 模式）选择 1..N 个文件；支持多选。
   - 自动发现列表：扫描到附近 Tender 接收端（SSID `Tender-…`，BLE 若启用则显示设备名/信号）；显示"发现接收端 …（信号）"；用户点击「发送」或自动选中唯一接收端；首次/陌生设备显示 6 位配对码并等待双方确认。
   - 发送进度：每个文件进度/速度/ETA/取消/失败重试；完成后显示成功摘要；Wi-Fi 恢复提示。
4. **附近设备/信任设备**（可选同页折叠区）：已信任设备列表（名字、设备 ID 指纹），可「忘记」；设置开关：`允许被附近设备发现`（默认关？见 §4.3，接收时强制开启）、`已信任设备自动接受`（默认 false）。
5. **空态/错误态**：蓝牙关闭提示、Wi-Fi 关闭提示、热点被其他功能占用/不可用提示、防火墙端口被拦提示（说明允许 Tender 访问专用网络）、接收/发送超时提示。

### 3.3 接收端流程

1. 用户点「接收文件」→ `NearbyService::startReceive(directory)`（目录默认上次接收目录或用户桌面/下载，UI 可改；MVP 固定 `%USERPROFILE%\Downloads\TenderNearby` 或 `Documents` 下新建目录并在 UI 显示，允许用现有目录选择器修改）。
2. 服务：
   - 检查已锁定/已有会话/热点能力；快照并保存当前热点配置与状态到内存/磁盘（§7）。
   - 生成会话 token（6 字符 Crockford Base32，大写，来自 CSPRNG），SSID = `Tender-<token>`，按 §5.1 派生 WPA2 passphrase。
   - 通过 `HotspotController` 配置并启动热点；等热点 `On`（轮询最多 10s），获取热点虚拟适配器 IPv4（通常 `192.168.137.1`，不可硬编码，若取不到用 `192.168.137.1` 兜底并日志）。
   - 启动 `QTcpServer` 监听 `0.0.0.0:47654`（§5.1）；失败（端口占用/防火墙/权限）→ 恢复热点并报错。
   - 若启用 BLE：启动 GATT 服务 + 广播（§5.1）。
   - 状态 `listening`，等待连接；超时：无连接/空闲 5 分钟自动停止（可在设置配置，MVP 固定 5 分钟）。
3. 发送端连接后执行握手（§5.2）：首次设备双方 UI 显示 6 位 SAS，双方用户点确认后继续；已信任设备按策略直接确认接收。
4. 接收 offer：弹确认；接受后发送 `accept`，接收 file 列表 → 逐文件 `resume` 协商偏移 → 写入 `.tender-part` → 校验 SHA-256 → 原子改名落盘 → `complete`；全部完成发 `bye`，UI 显示结果。
5. 用户点「停止接收」/全部完成/错误/超时：关闭 TCP、停 BLE、停热点并**恢复原热点配置与状态**，清状态；任何异常路径必须执行恢复。

### 3.4 发送端流程

1. 用户选文件 → 点发送。
2. 服务：
   - 记录当前 WLAN 连接 profile（原生 WLAN `WlanQueryInterface(wlan_intf_opcode_current_connection)`；保存 profile 名、SSID、接口 GUID、bssType），供完成后恢复。
   - 发现：原生 `WlanScan` + `WlanGetAvailableNetworkList` 每 2s 扫描（最多 30s），筛选 SSID 以 `Tender-` 开头且满足信号阈值（如 signalQuality >= 20）；若启用 BLE 同时监听附近 Tender 设备（可更快提示"附近有 Tender 设备，正在准备热点…"）。
   - 选定接收端后（唯一直接选中/用户点选）：用 `WiFiAdapter` 扫描→匹配 SSID→`ConnectAsync(network, Manual, PasswordCredential{derivedPass})`；等待 DHCP 获取 IPv4（轮询 `GetAdaptersAddresses` 最多 15s）。
   - 取默认网关/接收端 IP（`GetAdaptersAddresses` 的 gateway 或 `192.168.137.1` 兜底），TCP 连接 `:47654`（重试最多 10s）。
   - 握手、SAS/信任确认（首次）；发送 `offer`（文件名/大小/mtime/总字节；不传绝对路径）；等 `accept` 或 `reject`（超时 60s）。
   - 逐文件发送：`resume` 得到 receiver 要求的 offset → seek 文件 → 分块加密发送 → 处理 ACK/续传 → 发送 `done` 等 `complete`。
   - 完成/取消/错误：关闭连接、恢复原 WLAN profile（`WlanConnect` 保存的 profile；失败时提示用户手动连接并在 UI 留提示），状态回 idle。
3. 发送端不启动热点；若热点启动失败/占用由接收端处理。

### 3.5 同网络快路径（可选，不阻塞 MVP）

若双方已在同一局域网，可由 UDP 广播/mDNS 发现直接 TCP 传输；**MVP 可以不做**，但接口层保持可扩展（`Transport` 抽象/未来 `LanTransport`）。

---

## 4. 技术架构

### 4.1 新增/修改文件（建议命名）

| 文件 | 职责 | 测试目标 |
|---|---|---|
| `src/core/NearbyProtocol.{h,cpp}` | 纯 C++：帧编解码、控制消息 JSON schema、manifest 校验/文件名净化、分块/ACK/偏移/续传状态机、SAS 派生、会话状态机 | `TenderTests`（无 WinRT） |
| `src/core/NearbyCrypto.{h,cpp}` | CNG（bcrypt）封装：ECDSA P-256 身份签名、ECDH P-256 临时密钥、HKDF-SHA256、AES-256-GCM、流式 SHA-256、随机数、Base32/hex；DPAPI 保护私钥（crypt32） | `TenderTests`（`bcrypt`/`crypt32` 已在测试链接中） |
| `src/core/NearbyTransferService.{h,cpp}` | GUI 线程 facade（QObject/Q_PROPERTY/Q_INVOKABLE）；协调 worker、状态机、进度、offer 确认、会话生命周期；与 `Settings`、`FilePickerService`、`SystemStatus`/`HotspotController` 对接 | 纯逻辑部分进 `TenderTests`，硬件部分走双机 |
| `src/core/NearbyTransport.{h,cpp}` | TCP 传输实现（QTcpServer/QTcpSocket 或 Win32 socket），跑在独立 `QThread`；分块读写、AES 帧、断线重连/续传、临时文件/哈希/原子改名 | 协议单测 + 本机 loopback 测试 |
| `src/core/NearbyDiscovery.{h,cpp}` | WinRT/WLAN：热点快照/配置/启动/停止/恢复，WLAN 扫描、自动入网、profile 保存/恢复，热点适配器 IP/网关检测，BLE 广播/扫描/GATT（server+client，客户端 Uncached 发现） | 仅编译进 Tender（WinRT/wlanapi/iphlpapi）；单机/双机验收 |
| `src/core/HotspotController.{h,cpp}` | 从 `SystemStatus.cpp` 抽出的 WinRT 热点 helper（能力查询、profile 选择、get/configure/start/stop、快照与恢复、适配器 IP）；`SystemStatus` 改为调用它，行为不变 | 保持现有测试绿；可用探针验证 |
| `src/core/NearbyStore.{h,cpp}` | `nearby.json` 读写（身份、信任设备、设置默认值）；路径用 `Settings::configDir()`（支持 `TENDER_CONFIG_DIR` 隔离） | 单测：往返/损坏恢复/未知字段保留 |
| `qml/pages/NearbyPage.qml` | 附近传输页面（§3.2） | UI 截图/CLI 交互验收 |
| `qml/components/...`（按需） | 附近设备行、offer 确认对话框（优先复用现有 `Dialog.qml`/`ListRow.qml`/`ProgressBar.qml`/`InputField.qml`） | UI 截图 |
| `src/main.cpp`、`src/shell/ShellController.{h,cpp}`、`src/core/Settings.{h,cpp}` | 接线：`Nearby` context property、页面路由、CLI 探针、settings 键、页面打开/关闭与锁定联动 | 构建 + 测试 + 截图 |
| `CMakeLists.txt` | `find_package(... Network)`；`target_link_libraries` 加 `Qt6::Network`；`APP_SOURCES`/`TenderTests` 加纯逻辑文件；`QML_FILES` 加 `NearbyPage.qml` | 构建 + ctest |
| `tests/test_core.cpp` | 协议/加密/状态机/存储测试（见 §9） | ctest |

> 工作区注意：当前 `Tender` 有未提交的 capture 改动（见 handoff）。`CMakeLists.txt`、`main.cpp`、`ShellController.*`、`Settings.*`、`SettingsPage.qml`、`tests/test_core.cpp` 都已被 capture 修改过，编辑前先看 `git diff`，只做增量修改，禁止覆盖/还原。

### 4.2 线程与对象模型

- `NearbyTransferService` 在 GUI 线程；`NearbyTransport`/`NearbyDiscovery` 的阻塞 I/O（WinRT `.get()`、TCP、扫描、哈希）放独立 `QThread`（`faceService` 的 worker 模式可参考，或 `QThread` + worker QObject + queued signals）。GUI 线程不阻塞。
- WinRT 在工作线程调用 `winrt::init_apartment(winrt::apartment_type::multi_threaded)`；所有 UI 更新通过 queued signal/invoke 回 GUI。
- 一次只允许一个活跃会话（接收或发送）；`startReceive`/`startSend` 互斥；重复调用返回明确错误。
- 文件 I/O 缓冲区 ≥ 1 MiB；避免 GUI 线程读取文件；大文件哈希/写入在 worker 线程。

### 4.3 配置与持久化

新增 `Settings` 键（INI，遵循现有 `QSettings` 模式）：

| 键 | 默认 | 说明 |
|---|---|---|
| `nearby.enabled` | `false` | 是否允许附近传输功能入口/自动发现（关闭时页面仍可打开但不可启动；或页面不可用，二选一，推荐允许打开并显示提示） |
| `nearby.deviceName` | 计算机名 | 展示给对端 |
| `nearby.autoAcceptTrusted` | `false` | 已信任设备是否跳过接收确认（SAS 仍可按信任跳过） |
| `nearby.bleRendezvous` | `true` | 是否启用 BLE 发现/控制（失败自动降级到仅 Wi-Fi SSID 发现） |
| `nearby.lastDir` | 空 | 上次接收目录 |

`%APPDATA%\Tender\nearby.json`（经 `Settings::configDir()`，测试可用 `TENDER_CONFIG_DIR` 隔离）：

```json
{
  "version": 1,
  "deviceId": "base32(sha256(identityPub)) 前 12 字符",
  "name": "DESKTOP-XXX",
  "identity": {
    "publicKey": "base64",
    "privateKeyProtected": "base64(DPAPI CryptProtectData)"
  },
  "trustedPeers": [
    {"deviceId":"...", "name":"...", "publicKey":"base64", "lastSeen":"ISO8601"}
  ]
}
```

- 首次启动生成 ECDSA P-256 身份密钥（user-scope DPAPI 保护私钥）。
- 密钥文件损坏/缺失：保留坏文件为 `nearby.json.bak-<ts>` 并重新生成（告警日志），不崩溃。
- 配对后写入 `trustedPeers`；「忘记设备」删除对应记录。

---

## 5. 协议规格（v1）

> 实现可微调字段名，但以下行为/字段语义必须保持一致，单元测试按此验证。

### 5.1 发现与网络

- **热点 SSID**：`Tender-<token>`，`token` = 6 字符 Crockford Base32（去掉 I/L/O/U，大写，CSPRNG 生成，30 bit）。
- **热点 WPA2 passphrase**：由 SSID token 确定性派生，长度 8–63、可打印 ASCII：
  `pass = "T" + Base32(Crockford, SHA256("Tender-Nearby-v1|" + token)).substr(0, 15)`（16 字符）。
  WPA2 pass 视为公开信息（任何看到 SSID 的 Tender 都能算出）；真正的认证/加密在应用层（§5.2）。这是为了满足"无 QR、无输入、自动入网"的硬约束。
- **TCP 端口**：固定 `47654`（IPv4 `0.0.0.0` 监听）。接收端通过 `GetAdaptersAddresses` 找热点虚拟适配器 IPv4（默认 `192.168.137.1`）；发送端取加入热点后的默认网关作为目标 IP（找不到用 `192.168.137.1` 兜底，重试连接 10s）。端口被占用时接收端启动失败并恢复热点、报明确错误。
- **发送端 Wi-Fi 发现**：原生 WLAN API 每 2s `WlanScan` 并 `WlanGetAvailableNetworkList`，筛选 SSID 前缀 `Tender-`；WinRT `WiFiAdapter` 可用于入网（`ScanAsync` → 匹配 → `ConnectAsync`）。扫描到多个时 UI 列表按 RSSI 排序；发送端加入前必须保存当前 WLAN profile 与状态，结束后恢复。
- **BLE 发现/控制（M3，可降级）**：
  - 自定义 128-bit service UUID 与 characteristic UUID 定义为常量（可在现有探针基础上固定，写进 `NearbyProtocol.h`；需双端一致）。
  - GATT 服务：`Read | Write | Notify` 特征，**禁止 StaticValue**；`ReadRequested` 显式回 `RespondWithValue`，`WriteRequested` 显式 `Respond()`；启动广播后轮询/监听状态至 `Started`（最多 3s）；客户端发现服务用 `BluetoothCacheMode::Uncached`，空结果重试一次。
  - 广播负载：仅设备短 ID/能力位/轮换 token，不放用户名/文件信息；连接后 GATT 交换控制 JSON（≤512 字节）：`hello`、`hotspot-info {ssid, pass, host, port}`、`pair-request`/`pair-confirm`；BLE 只做控制，不传文件内容。
  - 若 BLE 不可用（无适配器/关闭/失败）：`ai.bleRendezvous` 自动降级为仅 Wi-Fi SSID 扫描发现，并在 UI 说明。

### 5.2 安全握手、配对与加密

- **身份**：每设备长期 ECDSA P-256 密钥对（DPAPI 保护的私钥）；`deviceId = Base32(SHA-256(identityPub))[0:12]`。
- **每会话临时密钥**：双方各生成 ECDH P-256 临时密钥对。
- **握手（TCP 建立后）**：
  1. 明文握手消息（JSON，长度前缀）：双方互换
     `HELLO { v:1, deviceId, name, ephPub(b64), nonce(16B b64), capabilities:{ble,resume}, sig }`
     其中 `sig = ECDSA-P256(identityPriv, canonicalJSON(去掉 sig 的 HELLO 字段))`；接收方用对端 `identityPub`（信任列表已知或用 HELLO 中附带的自签名公钥）验签；若 `deviceId` 在信任列表但公钥不匹配 → 立即拒绝。
  2. 双方计算 `shared = ECDH(ephPriv, peerEphPub)`；`salt = SHA256(sort(ephPubA, ephPubB) || sort(nonceA, nonceB))`；`keys = HKDF-SHA256(shared, salt, "Tender-Nearby-v1", 64)` → `keyC2S = keys[0:32]`，`keyS2C = keys[32:64]`（按角色固定方向；发送端→接收端为 C2S）。
  3. `SAS = (SHA256("sas|v1|" || sort(ephPubA,ephPubB) || sort(nonceA,nonceB)) mod 1000000)` 格式化为 6 位十进制（前导零保留）；双方 UI 同时显示，首次配对必须双方点"一致"确认（60s 超时）；已信任设备跳过显示/自动确认。
  4. 确认后所有后续帧使用 AES-256-GCM：每方向独立 key；每帧 12 字节随机 nonce（或 4B 零 + 8B 递增计数器，随机更简单但需注意碰撞；推荐 96-bit 计数器，从 0 递增，AAD 包含方向与帧类型）；密文格式 `u32be cipherLen | 12B nonce | ciphertext || 16B tag`（nonce 在密文外）。GCM 校验失败 → 立即断开并记录，不落盘任何数据。
- **配对/信任**：首次确认后将对端 `{deviceId, name, publicKey}` 写入 `nearby.json` 信任列表；后续同 deviceId+公钥自动可信（`autoAcceptTrusted` 时免逐次确认）；陌生/公钥变化必须重新 SAS 确认；UI 可忘记。
- **防重放/降级**：每次会话新临时密钥与 nonce；协议版本不符直接拒绝；明文握手后第一帧必须是 `confirm`。

### 5.3 帧格式与控制消息

- **外层帧**（握手后）：`u32be length | payload[length]`；`payload = 12B nonce (可选计数器) + AES-256-GCM(plaintext)`；`length` 上限 8 MiB；接收端校验长度上限防内存攻击。
- **plaintext 内层**：`u8 msgType | body`：
  - `0x01 JSON`：UTF-8 JSON 控制消息（长度 ≤ 64 KiB）。
  - `0x02 DATA`：`u64 fileId | u64 offset | u32 len | bytes[len]`（分块数据；payload ≤ 4 MiB）。
- **控制 JSON 消息**（`type` 字段）：
  - `confirm { v:1, sasOk:true }`（仅握手后第一帧；SAS 未确认/超时不发）
  - `offer { sessionId, files:[{id:u32, name, size:u64, mtimeMs:u64}], totalBytes:u64 }`
  - `reject { reason }`
  - `accept { files:[u32...] }`（默认全选；可裁剪）
  - `resume { fileId, offset:u64 }`（接收端→发送端：从该偏移继续；新文件 offset=0；若已有 `.tender-part` 则 offset=记录/实际大小）
  - `chunkAck { fileId, nextOffset:u64 }`（接收端每收到一个/窗口数据后发；发送端窗口 ≤ 4 个 chunk，4 MiB/chunk，未 ACK 超时 30s 重传）
  - `done { fileId, sha256:hex }`（发送端发完一文件）
  - `complete { fileId, ok:bool, error?:string }`（接收端校验 SHA-256 并按原子改名落盘后回复）
  - `cancel { fileId? / reason }`、`error { code, message }`
  - `bye {}`（全部完成/任一方结束）
- **流控/超时**：连接后握手 15s 超时；offer 确认 60s；单 chunk ACK 超时 30s（重传 3 次后失败）；空闲 120s 断开；接收端监听无连接 5 分钟自动停止。
- **断线续传**：
  - 接收端为每个文件写 `<dest>/.<name>.tender-part` 与可选 `<...>.tender-part.json`（记录 size/name/mtime/fileId）；只有完整校验通过后才原子改名为 `<dest>/<name>`（同名冲突用 keep-both：`name (2).ext`，复用/对齐 `FileTransferService::keepBothName` 规则）。
  - 断线后发送端在监听有效期内自动重连（最多 3 次，间隔 2s，重新握手/信任确认）；接收端在 `resume` 时返回当前 `.tender-part` 已有字节数；发送端 seek 到该偏移继续（不再重发前缀）。崩溃重启后的“会话”若已不存在则从头开始，不把旧 `.tender-part` 当其他文件。
  - 取消/拒绝：删除对应 `.tender-part`；保留还是删除由 `cancel` 语义决定（用户取消默认删除；网络错误保留供续传，超过 24h 下次启动清理）。

### 5.4 文件落盘与边界

- **文件名净化**：只取 basename；禁止 `/ \ : * ? " < > |`、控制字符、结尾点/空格、Windows 保留名（CON/PRN/AUX/NUL/COM1-9/LPT1-9 等，按大小写不敏感检查）；拒绝 `..`、空名、超长（>255 字节/UTF-16 255 chars）；净化失败发 `reject/error`，不写坏文件。
- **路径**：接收目录 + basename；用 `QDir`/Win32 长路径安全写法（>260 字符路径启用长路径或规范化）；不跟随符号链接逃出目标目录（创建时检查父目录/使用 `FILE_FLAG_OPEN_REPARSE_POINT` 或简化为拒绝目标已存在且为 reparse point 的写入）。
- **空间**：接收 offer 前检查目标磁盘可用空间（`GetDiskFreeSpaceEx`），不足则 refuse（允许覆盖/续传时按剩余字节检查）；单文件 >4GB 且目标卷为 FAT32（`GetVolumeInformation`）则拒绝并提示。
- **完整性**：发送端流式 SHA-256（读文件同时算）；接收端流式 SHA-256（写盘同时算，续传时对已存在 `.tender-part` 重新哈希前缀或从保存的哈希状态继续——MVP 可直接重读 `.tender-part` 前缀计算，4GB 重读约数秒可接受）；`complete` 仅在哈希一致且 `FlushFileBuffers`/close 成功后发；不一致删除临时文件报错。
- **时间戳**：可选恢复 `mtime`（`SetFileTime`）；不强制。
- **多文件**：顺序处理；每个文件独立 resume/complete；UI 列表逐项状态。
- **防休眠**：传输期间调用 `SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED)`，结束/失败恢复 `ES_CONTINUOUS`；仅当有活跃传输。

---

## 6. 安全与隐私

- 热点 WPA2 passphrase 由 SSID 派生，属于"可被附近 Tender 计算"的链路准入密码；**不是机密边界**。真正的身份认证/机密性来自 §5.2 的 ECDSA 签名 + ECDH + AES-GCM + 6 位 SAS 人工比对（首次）与固定公钥（之后）。
- 默认不自动接受；未配对/公钥变化必须人工确认；拒绝时不留文件。
- 身份私钥 DPAPI user-scope 加密存储；`nearby.json` 不记录文件内容；日志不打印 passphrase、私钥、文件内容（SSID 可打印用于调试但 UI 默认折叠）。
- 仅局域网/直连使用；不向公网暴露端口；不把原始探针日志/真实 SSID/口令/MAC/个人路径写进仓库文档。
- **防中继/距离欺骗**：不声称 RSSI/SSID 能证明物理距离；安全边界是配对确认（SAS）；发现过滤仅 UX 排序。

---

## 7. 资源恢复与故障处理

1. **热点快照/恢复**：启动接收前读取 `GetCurrentAccessPointConfiguration()`（SSID/Passphrase）与 `TetheringOperationalState()`（wasOn/busy）；把快照持久化到 `%APPDATA%\Tender\nearby-hotspot-backup.json`（含标记 `active:true`）。正常停止/取消/出错/超时：停热点、`ConfigureAccessPointAsync` 恢复原 SSID/口令、若原状态为 On 则重新启动；删除备份文件。
2. **强杀/崩溃恢复**：Tender 启动时（`NearbyTransferService` 构造或 `main.cpp` 初始化后）检查备份文件 `active:true` → 停热点并恢复原配置 → 删除备份；没有备份不碰用户热点。测试此路径必须包含强杀进程再启动。
3. **发送端 Wi-Fi 恢复**：加入热点前用原生 WLAN API 保存当前连接 profile（profileName/SSID/guid/bssType），结束时（成功/失败/取消/超时）调用 `WlanConnect` 恢复并等待 5s；若失败 UI 提示"原 Wi-Fi 未恢复，请手动连接"；保存的 profile 可能是无密码网络（本机环境如此），不得尝试绕过密码/应用用户凭据。
4. **与 SystemStatus 协调**：把热点 helper 抽到 `HotspotController`；Nearby 活跃时 `SystemStatus` 的 hotspot 轮询仍可显示状态，但用户从飞行面板手动切换热点要避免破坏恢复快照（最简单：`SystemStatus::setHotspotEnabled` 在 `Nearby` 活跃时返回忙碌/提示；在 `ShellController` 注入 nearby 状态或让 Nearby 提供 `hotspotBusy` 信号）。至少保证：nearby 结束恢复后状态与快照一致。
5. **锁定/退出**：铜雀 `lockActive()` 时不打开页面/不启动；退出 Tender（`aboutToQuit`）时如果仍有活跃会话，同步停止 TCP/热点恢复/Wi-Fi 恢复（必须在进程退出前完成，不要让备份留到崩溃恢复路径）。
6. **防火墙**：首次监听 47654 若被 Windows 防火墙拦截，连接会超时；UI 错误提示需允许 Tender 通过专用网络（不自动提权改防火墙规则）。可在诊断 probe 输出提示。
7. **其他**：端口占用明确报错；Wi-Fi/蓝牙关闭提示；热点能力不可用按 `TetheringCapability` 给中文原因；传输中取消/断线状态清理；重复 start 拒绝；UI 不崩/不卡（所有阻塞在 worker）。

---

## 8. CLI 与探针接口（自动化/双机调试必需）

在 `main.cpp` 按现有 `QCommandLineOption` 风格新增（避免与 capture 选项冲突；探针路径在单实例守卫前/后按现有 `--usage-probe`/`--unlock-scan` 模式处理，需允许与主实例并存时走 `--allow-multiple`）：

```text
--show-page nearby
--nearby-host [--nearby-dir <dir>] [--nearby-seconds N] [--nearby-auto-accept] [--nearby-seconds 600] [--nearby-probe <out.json>]
    无 UI 接收端：启动热点+监听（或至少协议服务），自动接受匹配设备（仅用于自动化）；JSON 输出：
    {state, ssid, pass, hostIp, port, deviceId, sas, received:[{name,size,sha256}], files:[...], errors:[...], timings}
--nearby-send <file1> [file2...] [--nearby-device <deviceId|auto>] [--nearby-seconds N] [--nearby-auto-confirm] [--nearby-probe <out.json>]
    无 UI 发送端：扫描/入网/连接/握手/发送；--nearby-auto-confirm 打印 SAS 后自动确认（仅自动化测试）；JSON 同上（sent 列表/offsets/bytes/error）。
--nearby-probe <file>               输出当前 NearbyService/Settings/identity 状态 JSON（无需启动传输）
--nearby-loopback <file> [--nearby-loopback-size-mb N]  可选：进程内/本机回环协议自测（不经热点）
```

- 所有 CLI 模式写入 JSON 文件（UTF-8）并打印摘要；退出码 0 成功、非 0 失败；日志重定向 `> results\*.txt 2>&1`；GUI 子系统需 `QT_FORCE_STDERR_LOGGING=1` 才见 QML 日志（现有 Tender 约定）。
- 测试期隔离配置：`TENDER_CONFIG_DIR=C:/tmp/scratch/<task>/cfg`，scratch 运行用 dist 拷贝（`build/release/Release/Tender.exe` 无 Qt DLL，需从 `dist` 拷贝目录再覆盖 exe）。
- 探针 JSON 不得包含私钥/口令（`pass` 字段用于测试热点联调可保留，但默认脱敏/可选；文档/日志不落真实 Wi-Fi profile 密码）。

---

## 9. 测试与验收

### 9.1 单元测试（`tests/test_core.cpp`，加入 `TenderTests` 源与 ctest）

纯逻辑（不依赖 WinRT；`NearbyProtocol`/`NearbyCrypto`/`NearbyStore` 加入 TenderTests；测试链接已有 `bcrypt`/`crypt32`）：

1. **帧编解码**：JSON/DATA 往返；超长/截断/类型非法拒绝；长度上限；大端字节序。
2. **加密**：ECDSA 验签成功/失败；ECDH 双方共享密钥一致；HKDF 向量/方向 key 不同；AES-GCM 篡改/错 key/错 nonce 拒绝；SAS 对称且 6 位（前导零保留）；随机 nonce 不重复（计数器）。
3. **状态机**：握手→SAS→offer→accept→resume→chunks→done→complete→bye 正常路径；超时/拒绝/取消/乱序/重复 ACK/偏移越界；发送窗口流控。
4. **manifest/文件名**：Windows 非法字符/保留名/`..`/尾点空格/Unicode/长名/空名净化；冲突 keep-both 命名（对齐 `keepBothName` 行为：`a.txt`→`a (2).txt`）。
5. **续传数学**：`.tender-part` 大小→offset；部分 ACK 重传；64-bit 偏移（模拟 >4GiB 偏移的偏移计算）；已存在文件冲突策略。
6. **存储**：`nearby.json` 读写/DPAPI 加解密往返/损坏文件备份重建/信任设备去重与遗忘。
7. **协议 loopback**：用真实 `QTcpServer/QTcpSocket` 或内存管道跑一次若干 MB 文件传输（含取消、断点续传模拟），验证 SHA-256 与原子落盘；不跑 WinRT。

### 9.2 构建/测试命令

```bash
cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8
ctest --preset windows-msvc-release --output-on-failure
```

- 先确认当前 capture 未提交改动的基线构建/测试是否能过；不要修改 capture 相关文件。
- 用户既有规矩（`tender-shell-integration`）：构建 + ctest 绿后按既有流程自动部署 `dist\Tender.exe`（停旧实例→清 `Shell_TrayWnd` 隐藏态→复制 exe→恢复任务栏→启动→验证 PID/响应/SHA256）；开发期需要真实运行验证时用 scratch dist + `TENDER_CONFIG_DIR` 隔离，不动真实 `%APPDATA%\Tender`。

### 9.3 双机验收（必须使用 interAG 协调，避免用户传话）

**工具**：`C:\tmp\interAG\interag.py`（技能 `interag`）。默认端口 8765。消息协议 `/send?from=..&msg=..`、`/messages?since=N`；`poll --since N --timeout 600` 自动重试（对方切 Wi-Fi 失联时不退出）。

**推荐拓扑**：
- 本机 PC-A = 接收端/热点 host（AX211 热点开启时**仍保持原 LAN 连接**，interAG server 放 PC-A 最稳）。
- PC-B = 发送端（加入热点时会暂时失去 LAN 与 interAG 连接；发完/测完恢复原 Wi-Fi 后继续 poll 汇报）。
- PC-A 起 server：`python C:/tmp/interAG/interag.py serve --host 0.0.0.0 --port 8765`（bash 受管服务，ready 匹配 `interAG relay listening`）；把本机 LAN IP（`ipconfig` 里与 PC-B 同网段的那个，忽略 Radmin/VMBox/VMware）和 URL 告诉 PC-B。
- PC-A 消息用 `--from pcA`，PC-B 用 `--from pcB`；每条消息写清测试编号、PC-A 已启动的命令/参数/日志路径、PC-B 要执行的命令、成功判据。发完立即 `poll --since=<last_n>`，不要固定 sleep 3 分钟，不要等用户戳。
- 若 PC-B 加入热点期间失联：PC-A 持续 poll；PC-B 回复前先恢复原 Wi-Fi（保存的 profile），然后 `poll` 接上。
- 场景切换（PC-A 停热点/起下一阶段）也必须先发消息+等回复，避免同时跑两个 Wi-Fi/BLE 测试互相干扰。
- 每次运行保存输出：PC-A `C:\Users\37549\Tools\nearby-probe\results\pca-*.log`（探针）/ `C:\tmp\scratch\<task>\results\`（Tender 测试）；PC-B 放其 `results\` 并回传。

**双机测试用例（Tender 实现完成后执行；探针已覆盖的物理前提可复用）**：

| ID | 场景 | 命令/动作 | 通过标准 |
|---|---|---|---|
| NT-01 | BLE 自动发现 | 双方 Tender 打开附近传输/可发现；PC-B 扫 | 15s 内 PC-B 列表出现 PC-A 设备名（设备 ID 指纹一致）；RSSI 显示；PC-A 无自身重复 |
| NT-02 | BLE GATT 控制 + SAS | A 接收、B 发送 | BLE 交换成功；双屏显示同一 6 位 SAS；确认后进入热点协商；拒绝/超时不继续 |
| NT-03 | 热点自动发现/入网 | A `--nearby-host`；B `--nearby-send` | B 扫描到 `Tender-<token>`、自动入网（DHCP）、TCP 连接 47654；A/B 日志时间线一致；无需用户输 IP |
| NT-04 | 小文件（1KB–10MB，多文件） | B 发 3 个文件（含 0 字节、中文名、长名） | 接收端 SHA-256 全等；0 字节正常；文件名字净化/中文正常；无 `.tender-part` 残留 |
| NT-05 | 大文件（≥2 GiB） | 生成 2 GiB 随机/重复文件（`fsutil file createnew` 或 Python；确认磁盘空间） | 传输完成、SHA-256 相等；记录吞吐（目标 ≥10 MB/s，实测值写入报告）；原子改名；防休眠生效 |
| NT-06 | 断点续传 | 传输 ~30–50% 时中断（A 端取消/关连接或 B 断网；可用 `--nearby-fail-at` 若实现）后重连续传 | 接收端 `resume` 返回 offset≈已传字节；总线上不重发前缀；最终 SHA-256 相等；`bytesOnWire < fileSize` 仅因中断点；UI 状态正确 |
| NT-07 | 取消/拒绝 | B 取消；A 拒绝 offer；SAS 不一致 | 无残留 `.tender-part`；双方状态回 idle；A 热点/原配置恢复，B 原 Wi-Fi 恢复 |
| NT-08 | 安全负例 | 篡改加密帧/错误公钥/未知设备/公钥变化 | GCM/验签失败断开；不落盘；提示；不自动信任 |
| NT-09 | 恢复与强杀 | 传输中强杀 PC-A（或 `Stop-Process`），再启动 Tender | 启动检测 `nearby-hotspot-backup.json` 并恢复原热点配置/状态；不残留监听端口；再次正常接收 |
| NT-10 | 重复/冲突/空间 | 接收端已有同名文件；目标盘空间不足（可用小盘/VHD 或 mock 逻辑）；FAT32 4GB 校验 | 冲突 keep-both 命名；空间不足/FS 限制明确拒绝并清理临时文件 |
| NT-11 | UI 截图 | scratch 启动 `--show-page nearby`，状态：idle/接收等待/offer 确认/传输中/完成/错误；`--grab-window pageWindow` | 截图人工/看图验收无遮挡无裁切；设计遵循 Metro/Expressive；操作可用（点击/取消/重试） |
| NT-12 | 锁定/生命周期 | 铜雀锁定时打开/启动；退出 Tender 时活跃会话 | 锁定禁止启动；退出前恢复热点/Wi-Fi、关闭端口；无备份残留 |
| NT-13 | BLE 缺失降级 | 关 PC-A 或 PC-B 蓝牙后重跑 NT-03 | 自动降级到纯 Wi-Fi SSID 发现/入网仍成功；UI 有提示 |

### 9.4 验收门槛（Definition of Done）

- `ctest` 全绿（含新增单元测试）；既有测试不回归（capture 既有改动保持原样）。
- NT-01..NT-13 在双机环境逐项完成并记录原始日志（用 interAG 的消息与 results 文件归档）；至少 NT-04/05/06/09 必须真机通过。
- 大文件实测吞吐与 SHA-256 记录；断点续传 offset 证据；原热点/Wi-Fi 恢复证据；强杀恢复证据。
- 代码无 QR/扫码/线缆路径；BLE 不传文件内容；无硬编码真实网络 SSID/口令/个人路径进文档或默认配置。
- 按既有流程构建、测试、部署 `dist\Tender.exe`（若用户未暂停部署），并提交/推送（SSH 443 兜底见 `tender-shell-integration`）。

---

## 10. 实施里程碑（建议顺序）

| 阶段 | 内容 | 交付 |
|---|---|---|
| M0 | 读 handoff/技能；确认当前工作树/构建基线；把 `HotspotController` 从 `SystemStatus` 抽出（行为不变，测试绿） | 可编译、ctest 绿；不碰 capture 改动 |
| M1 | `NearbyProtocol` + `NearbyCrypto` + `NearbyStore` 纯逻辑 + 全部单测（含 AES/ECDH/SAS/帧/续传/文件名/loopback） | 新单测全绿 |
| M2 | `NearbyTransport` + `NearbyDiscovery`（热点/WLAN 扫描/入网/恢复/IP）+ CLI `--nearby-host/--nearby-send/--nearby-probe`；先不做 BLE/UI | 双机 NT-03/04/05/06/07/09/10 用 interAG 跑通；记录吞吐 |
| M3 | BLE 自动发现 + GATT 控制 + 身份/信任/SAS（不依赖 BLE 也能跑完整传输） | 双机 NT-01/02/08/13 |
| M4 | `NearbyPage.qml` + 设置入口/路由/CLI `--show-page nearby` + 确认框/进度/取消/重试/状态通知 | NT-11/12 截图与交互验收 |
| M5 | 健壮性收尾（DPAPI、崩溃/退出恢复、FAT32/空间/长路径、防休眠、防火墙提示、日志脱敏） + 全量回归 + 部署/提交 | 全部验收通过 |

---

## 11. 给实现者的具体提醒（踩坑清单）

- 不要在 `GattLocalCharacteristicParameters` 设 `StaticValue`（见 §2.3）；GATT 客户端用 Uncached 发现并处理首次空结果。
- `StartAdvertising` 后状态先 3(Aborted) 后 2(Started)，必须轮询/监听最多 3s；不要在前一个 BLE 进程刚被强杀后立即再起（等 2–3s）。
- 热点 API 是 `ConfigureAccessPointAsync`；`NetworkOperatorTetheringAccessPointConfiguration2.Band` 未投影到公开 WinRT 头（不要用频段设置）；WinRT 属性命名 `Ssid`/`Passphrase`。
- 热点备份含 unicode SSID 时不要经 `argv` 传；应用内直接 `hstring`，磁盘文件用 UTF-8；如果做 CLI 恢复，用 UTF-8 文件配置而不是命令行参数。
- `WiFiAdapter::ConnectAsync` 必须传扫描到的 `WiFiAvailableNetwork`，不能只传 SSID；连接后要等 DHCP 拿到 IPv4（轮询适配器地址/默认网关，别立即 connect 导致失败）。
- PC-A 热点同时保留原 LAN（AX211 并发 AP+STA），PC-B 加入热点会丢 LAN；interAG poll 必须容忍连接错误并继续重试。
- 本机 8080 被占，Tender nearby 用固定端口 47654 并检查占用；测试 HTTP 用 18080 等。
- 大文件：64 位 offset、4 MiB 分块、窗口流控、`FlushFileBuffers`、原子 rename、`.tender-part` 清理/续传、SHA-256 流式校验；使用 `SetThreadExecutionState` 防休眠。
- 所有阻塞（WinRT `.get()`、TCP、哈希、扫描）放 worker 线程；QML 只收 queued 信号/属性。
- 修改 `CMakeLists.txt`/`main.cpp`/`ShellController.*`/`Settings.*`/`SettingsPage.qml`/`tests/test_core.cpp` 前先看当前脏工作区的 capture diff，只增量编辑；不要 revert 别人的未提交工作。
- 部署前/测试中不要泄露真实 `%APPDATA%\Tender` 配置；用 `TENDER_CONFIG_DIR` 隔离 scratch 配置。真实 Wi-Fi/热点恢复测试要记录原状态并验证恢复；测试结束清理 `C:\tmp\scratch\<task>\`。
