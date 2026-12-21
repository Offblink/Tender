# Handoff：Tender 附近传输（Round 2 · 已落地，待双机验收）

- 日期：2026-12-21（Round 2 交接）
- 交接对象：下一个开发 / 验收 agent
- 权威规格：`docs/SPEC-NEARBY-TRANSFER.md`（行为/字段语义以此为准）
- 开发事实与踩坑：技能 `tender-nearby-transfer-dev`（本轮实现细节、CNG/QSettings/loopback/部署坑）
- 上一轮探针事实：技能 `tender-nearby-transfer-probe`（硬件/双机结论）
- 本文件副本：`C:\Users\37549\Tools\handoffs\handoff-tender-nearby-transfer.md`

## 0. 一句话现状

Nearby Transfer M0–M4 已实现并单机验收通过，**commit `b9539a9802`** 已推 `origin/main`（SSH 443）：
- 设置页 = 开关（启用 / 蓝牙辅助发现 / 已信任设备自动接受）
- 开始页顶部 `nearby` 卡片 = 通讯界面入口（`qml/pages/NearbyPage.qml`）
- `dist\Tender.exe` 已部署（当前运行 pid 27656，SHA256 `C0B54E0C…F267F2B`）
- **待办：双机 NT-01..NT-13 验收（PC-B 本轮不在线）**

> ⚠️ 工作区仍有 **capture（PrtSc 截屏/录屏/OCR）模块的未提交改动**（`CMakeLists.txt`、`Settings.*`、`main.cpp`、`ShellController.*`、`SettingsPage.qml`、`tests/test_core.cpp` 及未跟踪的 `Capture*/Ocr*/Screen*`、`docs/SPEC-CAPTURE.md`）。**不要 revert/覆盖**；编辑共享文件前先看 `git diff`，只增量加自己的行；提交用 eval `commit.draft` 只选自己写的行（见 §6）。

---

## 1. 身份与网络（本机现在是哪一端、什么 IP、什么端口）

| 项 | 值 |
|---|---|
| 本机（PC-A）角色 | **服务端 / 接收端（热点 host）** + **interAG relay 主机** |
| PC-B 角色 | **客户端 / 发送端**（加入热点 → 连 TCP）；PC-B 的 LAN IP 由其自报 |
| 本机 WLAN LAN IPv4 | **`10.1.2.184`**（`ipconfig` 的「无线局域网适配器 WLAN」；忽略 `26.239.x`/Radmin、`192.168.56.1`/`192.168.91.1`/`192.168.139.1` 虚拟网卡） |
| interAG relay | `http://10.1.2.184:8765`（脚本 `C:\tmp\interAG\interag.py`；**当前已停**，下轮开工先起：`python C:/tmp/interAG/interag.py serve --host 0.0.0.0 --port 8765`，ready 正则 `interAG relay listening`） |
| Nearby Transfer TCP | **`0.0.0.0:47654`**（接收端监听，固定端口）；发送端连 `192.168.137.1:47654` |
| 接收端热点虚拟网卡 IP | **`192.168.137.1`**（代码用 `GetAdaptersAddresses` 找，取不到兜底 192.168.137.1；客户端 DHCP 拿 `192.168.137.x`，网关 `192.168.137.1`） |
| 热点 SSID / 口令 | 每次会话 `Tender-<6 位 Crockford token>`；口令 = `"T" + Base32(SHA256("Tender-Nearby-v1|"+token))[:15]`（16 字符，公开派生，真正安全靠 SAS+ECDH+ECDSA+AES-GCM） |
| 当前热点/Wi-Fi 状态 | 无活跃会话；原热点已恢复为 `🐠` 且关闭（`wasOn=false`）；无 `nearby-hotspot-backup.json` 残留 |
| 当前 Nearby 配置 | 真实 `%APPDATA%\Tender`：已生成 `nearby.json` 身份；`nearby.enabled` 未显式设置 = 默认 **false**（用户需在「设置 → 附近传输」打开开关；CLI 不受该开关限制） |
| 运行中的 Tender | `dist\Tender.exe` pid 27656（Responding）；无其他 Nearby 会话 |

> interAG 说明：本轮已用 relay 向 PC-B 发消息并 `poll --since 1 --timeout 25`，25s 无回复（PC-B agent 不在线），随后已停 relay。下轮重起 relay 后发消息即可。

---

## 2. 本轮已完成（不要重做）

- **M0**：`HotspotController` 从 `SystemStatus` 抽出（行为不变）；`SystemStatus::setHotspotExternalBusy` 协调托盘热点开关。
- **M1**：`NearbyCrypto` / `NearbyProtocol` / `NearbyStore` 纯逻辑 + 4 组单测（`tests/test_core.cpp`：`nearbyCryptoPrimitives` / `nearbyProtocolFramesAndNames` / `nearbyStoreIdentityTrustAndPersistence` / `nearbyTransportHandshakeAndLoopback`）。
- **M2**：`NearbyDiscovery`（WLAN 扫描 / 入网 / 原 Wi-Fi 恢复）+ `NearbyTransport`（握手/SAS/AES-GCM/offer/resume/chunkAck/续传/原子改名/自动重连）+ `NearbyTransferService` + CLI `--nearby-host` / `--nearby-send` / `--nearby-probe` / `--nearby-loopback`。
- **M3（部分）**：BLE GATT 广播（`Read|Write|Notify`，无 StaticValue，payload 含 deviceId/name/token/ssid/pass/host/port/state）、BLE 扫描、GATT 客户端 Uncached 读取（`nearbyBleReadInfo`）；发送端扫描时用 BLE 读 name/token 富化发现列表；BLE 不可用自动降级纯 Wi-Fi。
- **M4**：`qml/pages/NearbyPage.qml`（设备身份、接收/发送、文件队列、进度/速度/ETA、SAS 6 位确认弹层、offer 接受/拒绝弹层、信任设备忘记）；`StartScreen.qml` 顶部 `nearbyCard`（已进 `start.cardOrder/cardLayout` 白名单）；`SettingsPage.qml` 三个 `ToggleRow` 开关；`PageWindow.qml` 路由 `nearby`；`--show-page nearby`。
- **健壮性**：热点备份 `nearby-hotspot-backup.json` + 启动恢复（`NearbyTransferService` 构造时）、发送端原 Wi-Fi 恢复、退出 `aboutToQuit → ShellController::shutdown() → nearby->shutdown()`、锁定时禁止启动、FAT32 >4GiB 拒绝、磁盘空间检查、长文件名 part 名哈希化。

### 单机实测已过（可直接复跑）
- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8`
- ctest：**105 passed / 1 failed**；唯一失败 `routineServiceRecurrenceCompletionAndSnooze` 是 HEAD 既有日期过期用例（写死 `2026-12-20`，今天 12-21），**不是 Nearby 回归，别顺手改**；`tokens` 测试通过。
- Nearby 4 组单测：全绿（含 ECDH/ECDSA/AES-GCM/RFC5869/RFC4231、文件名净化、ChunkWindow、Store 损坏恢复/未知字段、loopback 正常 + 中断续传 + 0 字节）。
- CLI loopback：2 MiB 约 18 MB/s；中断续传 `resumedFrom>0`、`bytesOnWire<size`、无 `.tender-part` 残留。
- 真机热点 host：`--nearby-host --nearby-seconds 8` → 热点切到 `Tender-XXXXXX`、监听 47654、BLE 广播启动；结束后恢复原 SSID `🐠` + 关闭状态，备份清除；无发送者时退出码 1（`state=timeout`），2s 监听总耗时约 8.5s（配置/启停热点各约 3s）。
- 崩溃恢复：强杀 `--nearby-host` 后备份 active、热点残留 → 再启动 Tender GUI 自动停热点恢复 `🐠` 并删备份。
- GUI 截图：`start-card.png`（顶部卡片正常）、`nearby-page`.png（未启用提示态 + 启用态无 QML 报错）。

---

## 3. 下一轮 agent 要做什么（按顺序）

### 第 0 步：确认 PC-B 在线并起 relay
1. 起 relay（受管服务，name 自取，ready.log=`interAG relay listening`）：
   `python C:/tmp/interAG/interag.py serve --host 0.0.0.0 --port 8765`
2. 给 PC-B 的 URL：`http://10.1.2.184:8765`。
3. 发消息（`--from pcA`）写清测试编号、命令、判据、日志路径，发完立即
   `python C:/tmp/interAG/interag.py poll --url http://10.1.2.184:8765 --since N --timeout 600`；
   **不要等用户传话**。PC-B 不在线就先做 §4 的本地可做项，并如实报告双机项未验。

### 第 1 步：双机 NT-01..NT-13（重点 NT-03/04/05/06/07/09/10）
优先顺序（探针已证明物理前提，本轮只缺 Tender 端到端）：
1. **NT-03 热点自动发现/入网**：PC-A `--nearby-host --nearby-seconds 180 --nearby-probe host.json --nearby-dir <dir>`；PC-B `--nearby-send <file> --nearby-seconds 60 --nearby-probe send.json`；检查 B 扫到 `Tender-<token>`、自动入网拿 `192.168.137.x`、TCP 47654 连通、双方 JSON 的 sas/ssid/timings 一致。
2. **NT-04 小文件多文件**：3 个文件（含 0 字节、中文名、长名/保留名净化），接收端 SHA-256 全等、无 `.tender-part` 残留、`keepBothName` 冲突命名正确。
3. **NT-05 大文件 ≥2 GiB**：生成 2 GiB 文件（Python/`fsutil`），实测吞吐（目标 ≥10 MB/s 记录实际值）、SHA-256 相等、原子改名、防休眠（代码已调 `SetThreadExecutionState` 需实测确认）。
4. **NT-06 断点续传**：PC-B 加 `--nearby-fail-at <bytes>`（约 30–50%）让首次连接中断并自动重连（3 次/2s）；确认 `resume.offset≈已传字节`、最终 SHA 相等、`resumedFrom>0`、`bytesOnWire<fileSize`（或模拟取消/断网；注意 `--nearby-fail-at` 会等首个 chunkAck 后 abort 且窗口=1）。
5. **NT-07 取消/拒绝**：PC-A 拒绝 offer（UI 或错误路径）；PC-B `--nearby-seconds` 超时/停止；确认无 `.tender-part` 残留、热点/原 Wi-Fi 恢复、双方 idle。
6. **NT-09 恢复与强杀**：传输中强杀 PC-A（`Stop-Process -Force`）→ 再启动 Tender → 确认 `nearby-hotspot-backup.json` 触发恢复、端口不残留、可再次接收（单机崩溃恢复已验，可抽查）。
7. **NT-10 重复/冲突/空间**：同名文件 keep-both；小盘/FAT32（逻辑 mock 或小 VHD）确认拒绝清理；`--nearby-host` 目录只读/不存在时的错误提示。
8. **NT-01/02/13 BLE**：PC-B `ble-scan` 看 PC-A 设备名/指纹/RSSI；BLE GATT 读 `token/ssid/host/port` 富化；关掉蓝牙重跑 NT-03 验证降级提示；SAS 双屏显示 6 位一致后继续、不一致拒绝。
9. **NT-11/12 UI**：scratch 启动 `--show-page nearby` / `--show-start`，截 idle/等待/offer/SAS/传输中/完成/错误；铜雀锁定时禁止启动；退出 Tender 时活跃会话同步恢复热点/Wi-Fi 且无备份残留。

**双机操作注意**
- PC-B 加入热点会暂时断 LAN/relay：PC-A 持续 `poll`（自动重试），PC-B 测完先恢复原 Wi-Fi 再回复。
- 每次 PC-A `--nearby-host` 启动前确认无残留进程/热点；结束核对原 SSID `🐠` 与关闭状态。
- 日志落 `C:\tmp\scratch\nearby\...`（结束删）或长期放 `C:\Users\37549\Tools\...`；**真实 SSID/口令/MAC/个人路径不要复制进仓库文档**；CLI JSON 的 `pass` 仅调试用，别公开。

### 第 2 步：已知小修 / 改进（视时间）
- `runSendCli` 的 `name` 用 `store.name()` 而非 `settings.nearbyDeviceName()`（CLI JSON 与 UI 设备名不一致，小改）。
- 发送端多接收端选择：目前自动选信号最强（MVP），UI 未做点选列表；按需加。
- BLE 目前只做发现 + GATT 读信息，未实现 GATT `pair-request/pair-confirm` 写入协议与 Notify 订阅；SAS 走 TCP 握手。如验收要求 NT-02 BLE 控制配对，需补 `nearbyBleWrite` 调用与 payload 状态更新（已实现 `nearbyBleWrite` 工具函数，未接到 UI/流程）。
- 防火墙首次提示 47654 未实测：若 PC-B 连接超时，先查 `Get-NetFirewallProfile`/放行 Tender 专用网络，UI 已有提示文案。
- 命令行 host 的 `--nearby-auto-accept` 参数目前 CLI 恒自动接受（非交互）；文档口径可接受。

### 第 3 步：收尾（沿用既有规矩）
1. `cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8`；`ctest --preset windows-msvc-release --output-on-failure`（除既有日期用例外应全绿；Nearby 新单测必须绿）。
2. **构建+测试通过后自动部署 dist**：停 `dist\Tender.exe`（等 1.5s / 重试复制）→ 复制 `build/release/Release/Tender.exe` → 恢复 `Shell_TrayWnd` → clean env → `Start-Process dist\Tender.exe` → 核对 pid/Responding/SHA。
3. 提交：eval `commit.draft({ repo: "C:/Users/37549/Desktop/Vibe Coding/useful/Tender" })`，**只选自己写的行**（capture 的未提交改动还在工作区，不要 include，不要 revert）；push 走 `ssh://git@ssh.github.com:443/Offblink/Tender.git main:main`，再 `git fetch` 同步 tracking 并 `git ls-remote` 核对。
4. 清理 `C:\tmp\scratch\<task>\`；停 relay 服务。

---

## 4. 本地可做（PC-B 不在线时）
- 复跑 §2 的单机验收命令（scratch 拷贝 dist + 新 exe，`TENDER_CONFIG_DIR` 隔离）。
- 用 `--show-page nearby` / `--show-start` 抓 UI 截图（启用/未启用/传输进度可用注入状态或 loopback 结果辅助）。
- 检查 `dist\Tender.exe` 是否最新（SHA 与 `build/release/Release/Tender.exe` 一致）。

## 5. CLI 速查
```text
--show-page nearby
--nearby-probe <out.json>                          # 输出身份/开关/信任设备/热点状态（不启动传输）
--nearby-host [--nearby-dir <dir>] [--nearby-seconds N] [--nearby-probe <out.json>]
--nearby-send <file1> [file2...] [--nearby-device <auto|SSID|token>] [--nearby-seconds N]
             [--nearby-auto-confirm] [--nearby-fail-at <bytes>] [--nearby-probe <out.json>]
--nearby-loopback <out.json> [--nearby-loopback-size-mb N] [--nearby-loopback-interrupt]
--status-probe <out.json>                          # 看 hotspotEnabled/hotspotSsid/hotspotMessage
```
- scratch 运行：拷贝 `dist` → `C:\tmp\scratch\<task>\app\`，覆盖 `build\release\Release\Tender.exe`；`TENDER_CONFIG_DIR=C:/tmp/scratch/<task>/cfg`；GUI 看 QML 错加 `QT_FORCE_STDERR_LOGGING=1`。
- 隔离 `config.ini` 键是点字面量：`nearby.enabled=true`（不是 `[nearby]` section）。

## 5.1 单机增量（Round 2.1，已做）
- `NearbyTransferService::retry()`（Q_INVOKABLE）：发送端重跑队列 / 接收端重新监听；`NearbyPage` 错误横幅新增「重试」按钮。
- 失败/断线状态收口：`postResults` 在 errorText 非空时把所有 `waiting/transferring/verifying` 条目标为错误；接收 session 网络中断（继续监听重连前）也会标记中断条目。
- CLI JSON `name` 改为取 `Settings::nearbyDeviceName()`（host/send 与 probe/UI 一致）。
- 新增单测 `nearbyTransportRejectConflictAndMultiFile`：同名冲突 keep-both（`send (2).bin`）、多文件含 0 字节与中文名、拒收 offer、拒绝 SAS、trusted 设备公钥变化被拒；`nearbyCryptoPrimitives`/`Protocol`/`Store`/`HandshakeLoopback` 同跑 5 项全绿（约 1s）。
- CLI loopback 64 MiB：`ok=true`、约 **51 MB/s**（仅本机 TCP+加密开销基线，不代表 Wi‑Fi 吞吐）。
- `tests/test_core.cpp` 新增 1 个用例后 ctest：**106 passed / 1 failed**（仍只有既有日期过期失败）。

## 6. 红线复述
1. 大文件必须能传；BLE 只做发现/控制，不传文件内容。
2. 自动发现：不要二维码/扫码/输 IP。
3. 不要物理兜底（USB/网线不做）。
4. 不要求同一局域网；不依赖互联网。
5. 双机调试用 interAG，发完消息就 poll，不让用户传话。
6. 不破坏 capture 未提交改动；不提交真实网络凭据/个人日志；构建+测试通过后按规矩自动部署 dist。
