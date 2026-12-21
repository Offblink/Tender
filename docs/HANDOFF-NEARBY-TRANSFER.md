# Handoff：Tender 附近传输（Nearby Transfer）

- 日期：2026-12-21
- 交接对象：下一个开发 agent
- 开发规格：**先读 `docs/SPEC-NEARBY-TRANSFER.md`**（同目录；本 handoff 只写现状、路径、规则和下一步，不重复 spec 细节）
- 本文件副本：`C:\Users\37549\Tools\handoffs\handoff-tender-nearby-transfer.md`

## 0. 一句话现状

探针阶段已完成并在两台真机（Intel AX211 + Intel BT ↔ MediaTek MT7920 + MediaTek BT）上验收：
**主路径确定为「移动热点 + Wi-Fi SSID 扫描自动发现/入网 + 断点续传 TCP」，BLE 做自动发现/控制/GATT 配对**；
Tender 侧代码**尚未开始**，请按 `docs/SPEC-NEARBY-TRANSFER.md` 从 M0 开始实现。

## 1. 必读技能（按需加载）

| 技能 | 用途 |
|---|---|
| `tender-nearby-transfer-probe` | 本轮全部探针事实、WinRT API 坑、双机验收结论、探针路径/模式 |
| `interag` | **双机调试必须用**：`C:\tmp\interAG\interag.py` 起 relay / 当客户端 / poll 等回信，不要再让用户当传话筒 |
| `tender-shell-integration` | Tender 仓库、构建/测试/部署、自动部署规矩、提交推送（SSH 443 兜底） |
| `tender-file-manager-takeover` / `tender-page-nav-and-flyout-layout` | 部署脚本模板、`PageWindow`/页面/QML 结构与验证配方 |
| `tender-integration-candidates-feel-feng-insight-ophio` | Tender 集成范式（`*Service` + `*Page.qml` + `PageWindow` Loader + `SettingsPage` 扩展工具 + `main.cpp` context property + `tests/test_core.cpp`）；不要另造插件框架 |
| `win-gui-smoke-probes` / `qtgui-verify-this-box` | GUI 截图、探针、DPI/窗口冒烟 |

## 2. 本轮完成的东西（不要重做）

### 2.1 探针（常驻 `C:\Users\37549\Tools\nearby-probe\`，非 Tender 仓内）
- `nearby-probe.exe`：x64 /MT 静态 CRT；当前 hash 见 skill（含 GATT 写修复 + `hotspot-restore`）
- `src\main.cpp`、`CMakeLists.txt`、`README.md`、`SECOND-PC.md`
- 单机/双机日志：`C:\Users\37549\Tools\nearby-probe\results\`（`pca-*.log`；**含本机真实网络 SSID/MAC 等，不要复制进仓库/文档**）
- 探针模式：`ble | ble-advertise | ble-scan | ble-connect <ADDR> [msg] | wfd | wfd-legacy | wfd-scan | wfd-connect [--first|<id>] | hotspot | hotspot-restore --config <file> | wlan-scan | wifi-join <SSID> <PASS> | all`
- 桌面 kit：`C:\Users\37549\Desktop\nearby-probe-agent-kit.rar`（旧 exe hash；如需给第二台机再测，请重新打包当前 exe 并同步源码/文档）

### 2.2 interAG（双 agent 调试脚手架）
- 位置：`C:\tmp\interAG\interag.py`、`C:\tmp\interAG\README.md`；技能 `interag`
- 能力：`serve --host 0.0.0.0 --port 8765`；`send --url ... --from pcA --msg/--msg-file`；`messages --since N`；`poll --since N --timeout 600`（自动重试，容忍断网）；`health`
- 本轮已用它与第二台机 agent 全程协作完成 T1–T4 验收；下次调试直接起 server / 当 client，**发完消息就 poll 等回复**。

### 2.3 双机验收结论（详见 `tender-nearby-transfer-probe` 与 spec §2）

| 测试 | 结果 | 结论 |
|---|---|---|
| T1 BLE 自动发现 | PASS | BLE advertising + scanning 可用；本机看不到自己广播，必须第二台机 |
| T1c BLE GATT 读/写 | PASS（修复后） | 必须不设 `StaticValue`（否则 Write 位被裁成 18）；`Read|Write|Notify`=26；ReadRequested/WriteRequested 显式处理；广告状态先 Aborted 后 Started；客户端 Uncached 发现 |
| T2 Wi-Fi Direct 普通发现 | FAIL（跨厂商） | Intel AX211 广播 Started，但 MediaTek MT7920 两次 `FindAllAsync count=0`；不作主路径 |
| T3 Wi-Fi Direct Legacy AP | PARTIAL | SSID 可被两端扫描看到、`wifi-join status=1`，但**无 DHCP**（只有 link-local IPv6）；MVP 不做 |
| T4 移动热点 + SSID 扫描 | **全 PASS（主路径）** | 自定义 SSID/口令→PC-B 扫到→`wifi-join` 成功→DHCP `192.168.137.95`→网关 `192.168.137.1`→TCP HTTP 200；PC-A 热点期间原 WLAN 仍连接（AX211 并发 AP+STA）；结束后原热点配置与 Wi-Fi 恢复 |

### 2.4 关键事实/坑（实现时必须遵守）
- 热点 API：`NetworkOperatorTetheringManager::ConfigureAccessPointAsync(NetworkOperatorTetheringAccessPointConfiguration)`（不是 ConfigureTetheringAsync）；`TetheringCapability::Enabled`；启动约 3s；热点虚拟网卡 `Microsoft Wi-Fi Direct Virtual Adapter #2`、IP `192.168.137.1`、`MaxClientCount=8`。
- 改热点配置必须备份并恢复；探针被强杀不会恢复，Tender 必须持久化 `nearby-hotspot-backup.json` 并在启动时恢复（spec §7）；原 SSID 可能含 emoji/中文，应用内用 `hstring`，别走命令行/ANSI。
- `WiFiAdapter::ConnectAsync` 只接受扫描到的 `WiFiAvailableNetwork` + `PasswordCredential`（不能只传 SSID）；发送端加入热点前保存当前 WLAN profile 并在结束时 `WlanConnect` 恢复（会断开原 Wi-Fi/interAG 连接，恢复后 poll 继续）。
- 原生 WLAN（`WlanScan`/`WlanGetAvailableNetworkList`/`WlanQueryInterface current_connection`）与 WinRT 扫描双机都可用、无授权弹窗。
- 端口：本机 8080 可能被 Spore 占用；Tender Nearby 协议端口用 **47654**（spec），测试 HTTP 用 18080 等。
- 当前 `CMakeLists.txt` 没有 `Qt6Network`：加 `find_package(... Network)` + link `Qt6::Network`（Tender 与 TenderTests），dist 部署用 `windeployqt` 带 `Qt6Network.dll`。
- 真实 SSID/口令/MAC/个人路径不要写进仓库文档/默认配置；`C:\tmp\scratch\<task>` 用完清理。

## 3. 仓库与环境现状

- 仓库：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender`（GitHub `Offblink/Tender`），当前 `HEAD 5d806e4 docs: record round 46 hover tooltips`
- **工作区是脏的（capture 功能未提交）**：`CMakeLists.txt`、`src/main.cpp`、`src/shell/ShellController.{h,cpp}`、`src/core/Settings.{h,cpp}`、`src/shell/Hotkey*`、`qml/pages/SettingsPage.qml`、`tests/test_core.cpp` 以及未跟踪的 `docs/SPEC-CAPTURE.md`、`qml/Capture*.qml`、`src/core/Capture*.*` 等。
  - **不要 revert/覆盖这些改动**；编辑上述共享文件前先 `git diff` 看懂 capture 的增量，只加自己的修改。
  - 新增 Nearby 文档为本轮产出（`docs/SPEC-NEARBY-TRANSFER.md`、`docs/HANDOFF-NEARBY-TRANSFER.md`），未提交。
- 先跑基线构建/测试确认 capture 改动当前是否绿：
  `cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8`
  `ctest --preset windows-msvc-release --output-on-failure`
  若 capture 改动导致基线红，**如实报告并只处理与 Nearby 相关的问题**，不要顺手改 capture 逻辑。
- 构建环境：VS 2022 Build Tools + CMake（`C:\Users\37549\AppData\Local\Programs\Python\Python313\Scripts\cmake.exe`）、Qt 6.8.3 msvc2022_64、OpenCV 4.10（`C:\Users\37549\Tools\opencv-4.10.0`）、Windows SDK 10.0.26100.0。构建/测试/部署命令见 `tender-shell-integration`。
- 用户规矩：**每次开发完构建+ctest 绿后自动部署 dist**（别等用户说"部署啊"）；验证用 scratch 拷贝 dist + `TENDER_CONFIG_DIR=C:/tmp/scratch/<task>/cfg`（别动真实 `%APPDATA%\Tender`）；提交推送用 eval `commit` 命名空间，push 失败走 SSH 443（`ssh://git@ssh.github.com:443/Offblink/Tender.git main:main`）。

## 4. 下一个 agent 要做什么（按顺序）

严格按 `docs/SPEC-NEARBY-TRANSFER.md` 的里程碑 M0→M5：

1. **M0**：读 spec + 技能；确认仓库基线可构建/测试；把 `SystemStatus.cpp` 里的热点逻辑抽成 `HotspotController`（行为不变、既有测试绿）。
2. **M1**：`NearbyProtocol` / `NearbyCrypto` / `NearbyStore` 纯逻辑 + 单测（帧、ECDH/ECDSA/HKDF/AES-GCM/SAS、状态机、文件名净化、续传偏移、loopback TCP 传输）。
3. **M2**：`NearbyTransport` + `NearbyDiscovery` + CLI `--nearby-host` / `--nearby-send` / `--nearby-probe`；先在**双机**用 interAG 跑通 T4 主路径（热点 + SSID 扫描 + 自动入网 + TCP 传文件、断点续传、取消、恢复），记录吞吐与 SHA-256。BLE 暂不做。
4. **M3**：BLE 自动发现 + GATT 控制 + 身份/信任/SAS（BLE 不可用时降级纯 Wi-Fi）。
5. **M4**：`qml/pages/NearbyPage.qml` + Settings 入口 + `PageWindow` 路由 `nearby` + CLI `--show-page nearby` + 确认框/进度/取消/重试；截图验收。
6. **M5**：健壮性（崩溃恢复、DPAPI、FAT32/空间/长路径、防休眠、防火墙提示、退出恢复）+ 全量双机验收 NT-01..NT-13 + 部署/提交。

## 5. 双机调试流程（必须用 interAG）

1. 本机 PC-A（接收端，热点 host）起 relay（受管服务）：
   `python C:/tmp/interAG/interag.py serve --host 0.0.0.0 --port 8765`
   取本机与 PC-B 同网段的 LAN IPv4（`ipconfig`，忽略 Radmin/VBox/VMware），URL `http://<PC-A-LAN-IP>:8765` 给 PC-B。
2. PC-B 当客户端（`--from pcB`），本机 `--from pcA`；每次发消息写清：测试 ID、PC-A 已启动命令/参数/日志路径、PC-B 要执行的命令与判据；发送后**立刻 `poll --since=<last_n> --timeout 600`**，不要固定等待、不要用户转达。
3. 本机做接收端时，PC-B 加入热点会暂时断 LAN/relay：本机 poll 自动重试；PC-B 跑完传输先恢复原 Wi-Fi，再回复。
4. 每步日志落盘：PC-A `C:\tmp\scratch\<task>\results\pca-*.txt`（长期要留的可放 `C:\Users\37549\Tools\...`）；PC-B 放其 `results\` 回传。消息记录本身也保存一份作为验收证据。
5. 探针物理能力已验收；Tender 实现后优先跑 spec §9.3 的 NT-03/04/05/06/07/09（主路径 + 大文件 + 续传 + 恢复），再补 BLE/UI 项。

## 6. 尚未完成 / 未验证

- Tender 的 Nearby 代码全部未写（本轮只做探针 + 文档）。
- BLE 配对/SAS/信任列表、DPAPI 身份存储、热点备份启动恢复、发送端 Wi-Fi 恢复等均为 spec 设计，尚未在 Tender 里实现/验证。
- 真实大文件吞吐未测（探针只验证了 18080 HTTP 200 连通性）；需在 M2 用 2–4 GiB 文件实测并记录。
- Windows 防火墙对 Tender 监听 47654 的首次提示/拦截行为未测；需在 M2 用例中验证并给用户提示。
- 发送端/接收端任一方切换 Wi-Fi 的边界（热点 host 用有线/VPN、多网卡选路）需在 M2 双机中覆盖。
- 探针 kit rar 里 exe 是旧 hash；如果后续还要给第二台机发探针，重新打包 `Tools\nearby-probe` 当前 exe 并同步 `SECOND-PC.md`/`AGENT-INSTRUCTIONS.md`（注意别打入含真实 SSID 的 results 日志）。

## 7. 红线复述（别再问用户）

1. **大文件必须能传**；BLE 只做发现/控制。
2. **自动发现**：不要二维码/扫码/输 IP。
3. **不要物理兜底**（USB/网线不做）。
4. 不要求同一局域网；不依赖互联网。
5. **用 interAG 做双 agent 调试**，发完消息就 poll，不要用户当传话筒。
6. 不要破坏 capture 未提交改动；不要提交真实网络凭据/个人日志；构建+测试通过后按规矩自动部署 dist。
