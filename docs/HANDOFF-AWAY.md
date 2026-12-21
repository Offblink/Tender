# Handoff：Tender「离开一下」（Away）Agent（规格定稿，待实现）

- 日期：2026-12-21
- 状态：**仅规格与交接文档完成，代码尚未开工**
- 权威规格：`docs/SPEC-AWAY.md`（行为/协议/字段/限制以此为准）
- 本文件副本：`C:\Users\37549\Tools\handoffs\handoff-tender-away.md`
- 相关交接：`docs/HANDOFF-NEARBY-TRANSFER.md`（附近传输已落地，Away 复用其握手/信任/备份/续传底座）
- 必读技能：`tender-nearby-transfer-dev`、`tender-shell-integration`、`tender-file-manager-takeover`、`interag`、`agent-scratch-discipline`

---

## 0. 一句话现状

Tender「离开一下」规格已定稿：**只做文件域的全机文件 Agent**——A 打开离开开关后，B 的 Agent 发请求，A 的 Agent 查询/创建/修改/删除/传输文件；B 发来的文件自动接收；默认回收站 + 写前备份；协议/代码级防乒乓；手动关才关；不跨互联网。**代码一行未写**，下一步按 §3 从 M1（协议/存储/单测）开始。开始页卡片 = 对话与总结入口，设置页管 API 等配置。

---

## 1. 仓库与工作区现状（2026-12-21 实测）

- 仓库：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender`（GitHub `Offblink/Tender`）
- HEAD：`5b89887 fix(nearby): retry action, interrupted statuses and reject/conflict tests`（Nearby 已推送）
- **工作区有大量未提交的 capture/voice 改动（不是本轮工作）**：`CMakeLists.txt`、`src/core/Settings.*`、`src/main.cpp`、`src/shell/ShellController.*`、`qml/pages/SettingsPage.qml`、`tests/test_core.cpp`、`HotkeyHook/State`、`NotificationToast.qml`、`tools/package.ps1` 等已修改；`Capture*/OcrService/Screen*/Voice*/SelectionGeometry.h`、`qml/CaptureOverlay.qml`、`qml/VoiceHud.qml`、`docs/SPEC-CAPTURE.md`、`docs/HANDOFF-CAPTURE.md` 等未跟踪。
  - **不要 revert/覆盖**；改共享文件前先看 `git diff`，只增量加自己的行。
  - 提交用 eval `commit.draft` 只收本功能文件/行；不要把 capture/voice 改动塞进 Away 提交。
  - 本次新增文档：`docs/SPEC-AWAY.md`、`docs/HANDOFF-AWAY.md`。
- 构建/测试基线（Nearby handoff 记录）：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8`；`ctest --preset windows-msvc-release --output-on-failure` 当时 **106 passed / 1 failed**，唯一失败 `routineServiceRecurrenceCompletionAndSnooze` 是既有日期敏感用例（写死 2026-12-20），**不是回归，不要顺手改**。
- 部署：`build/release/Release/Tender.exe` → `dist/Tender.exe`（dist 带 Qt DLL；build 目录没有）。用户硬规矩：构建 + ctest 通过后**自动部署 dist**（停旧进程 → 恢复 `Shell_TrayWnd` → 复制 exe → clean env → 启动 → 核对 pid/Responding/SHA256）。
- 提交推送：SSH 443 兜底 `git push ssh://git@ssh.github.com:443/Offblink/Tender.git main:main`，再 `git fetch ssh://git@ssh.github.com:443/Offblink/Tender.git main:refs/remotes/origin/main` 与 `git ls-remote` 核对。

### 现有网络/机器事实（来自 Nearby 交接，开工前重新实测）

- PC-A 开发机 LAN IP 上次为 `10.1.2.184`（以 `ipconfig` 无线网卡为准；忽略虚拟网卡）。
- interAG 中继脚本 `C:\tmp\interAG\interag.py`，默认 `serve --host 0.0.0.0 --port 8765`（ready 日志 `interAG relay listening`）；PC-B 上轮结束时不在线，开工先探测再安排双机项。
- Nearby 现有：身份/信任在 `%APPDATA%\Tender\nearby.json`（DPAPI 私钥 + trustedPeers）；Nearby TCP `47654`；热点备份 `nearby-hotspot-backup.json`；真实配置 `nearby.enabled` 默认 false（CLI 不受限）。
- Away 新端口（规格已定）：TCP **47656**（控制+双向文件，单连接复用）、UDP **47657**（局域网发现）。实现前确认不冲突。
- `%APPDATA%\Tender\away.json` 尚不存在；真实用户目录不要在测试中写，统一 `TENDER_CONFIG_DIR` 隔离 scratch。

---

## 2. 已拍板决策（摘要，详见 spec §1.2）

| 项 | 决策 |
|---|---|
| 范围 | 只做文件域；不做日程/提醒（`RoutineService`/`StateService` 不接入） |
| 访问 | 全机可访问，无目录白名单；当前用户 ACL，不提权 |
| 能力 | 查询/创建/修改/删除/传输文件；无 shell/进程/注册表/桌控 |
| 接收 | 已信任对端发送后自动接收；同名 keep-both，不覆盖 |
| 删除 | 默认回收站；永久删除显式且先备份 |
| 写前备份 | 默认开启；覆盖/追加/截断/永久删除前备份旧文件；失败中止操作 |
| 防乒乓 | 只有 `request` 触发回合；`result/error` 终局；预算/hop/消息数/LLM 工具轮数硬限制（代码强制）+ 坏 Agent 测试 |
| 总结 | 每次回话结束即关闭 exchange 并写 summary（LLM 一句话优先，失败回退确定性模板）；卡片展示总结 |
| UI | 开始页 `away` 卡片（开关 + 总结对话列表）；`AwayPage` 完整记录/发消息；设置页管 API/备份/接收目录 |
| 生命周期 | 手动关才关；`away.enabled` 持久化，重启恢复；锁屏不关闭；退出前清理；Away 期间防空闲睡眠 |
| 网络 | 不跨互联网/无中继：同局域网 UDP 发现 + TCP 直连首选，Nearby 热点兜底；BLE 只做发现 |
| 模型端点 | 设置页配置 OpenAI 兼容 `apiUrl`/`model`/DPAPI `apiKey`；设备链路不跨互联网，模型请求可走该端点（本地端点可离线） |
| 信任 | 复用 Nearby 首次 SAS 配对 + 公钥 pinning；Away 只接受 trusted，不弹 SAS |

**待用户确认（实现中如无异议按 spec 默认执行）**：
1. 「对话在这里查看」落地为：开始页卡片显示最近 3 条已关闭 exchange 的 summary + 活跃状态，点击进 `AwayPage` 看完整 transcript；若要严格全部塞在卡片内，需要改。
2. 请求方 B 也使用最小 Agent（需要配置自己的 LLM API 把用户话整理成 `request`）；若希望 B 只是纯转发文本不调模型，可缩减 B 端成本。
3. v1 传输只支持文件，不支持目录打包。

---

## 3. 下一步实施顺序（给下一个 agent）

### M0：读料 + 基线确认
1. 读 `docs/SPEC-AWAY.md`、`docs/HANDOFF-NEARBY-TRANSFER.md`、技能 `tender-nearby-transfer-dev` / `tender-shell-integration` / `tender-file-manager-takeover`。
2. `git status --short` / `git diff --stat` 确认 capture/voice 脏改动还在；不要碰。
3. 跑一次基线构建/ctest（记录既有日期失败），确认工作区现状可编译。

### M1：协议/存储/预算纯逻辑 + 单测（先红后绿）
新增建议文件（都放 `src/core/`）：
- `AwayProtocol.{h,cpp}`：常量（TCP 47656 / UDP 47657 / 信封字段 / 预算默认值 / 端口）；信封校验；去重/过期/预算检查；summary/termination 状态；纯函数便于单测。
- `AwayStore.{h,cpp}`：`<configDir>/away.json` 读写（v1，原子写、损坏 `.bak-<ts>` 重建、上次 200 条 exchange 淘汰、未知字段尽量保留）；DPAPI API Key（建议在 `NearbyCrypto` 加通用 `protectData(plain, description)` 或新建 helper，不破坏 Nearby）；`away-audit.jsonl` 追加；备份 manifest/清理。
- `AwayBackup.{h,cpp}`（或放 AwayStore）：写前备份到 `<configDir>/away-backup/<ts>/`、manifest、失败即中止、7 天/2 GiB 清理。
- 单测加到 `tests/test_core.cpp`（并把新源加进 `CMakeLists.txt` 的 TenderTests 源列表）：
  - 信封/去重/过期/终局后丢弃；
  - **防乒乓坏 Agent**：两端假 Agent 每条都要求回复，在 `maxHops`/消息数/墙钟预算内终止，终局后 0 条新增；
  - 预算超限只发一条终局 `error{budget_exhausted}`；工具循环上限/重复工具调用检测；
  - Store 往返/损坏恢复/淘汰/DPAPI Key 往返/探针不含明文；summary 回退模板；重启把 open 标 interrupted 并补总结。

### M2：AwaySession + 发现/监听 + CLI 探针
- `AwaySession.{h,cpp}`：复用 `NearbyTransport` 的 `performHandshake`、`FrameCodec`、`NearbyProtocol` 分块/续传/命名（必要时抽共享 helper，Nearby 现有 5 个单测必须保持全绿）；支持 trust 自动确认、双向控制 JSON + DATA、`request→progress→result`、双向 `offer/accept/resume/chunkAck/done/complete`、`.tender-part` 续传、keepBoth、SHA-256、自动接收（trusted）；死链/超时/预算收口。
- `AwayDiscovery.{h,cpp}`：UDP 47657 广播/应答（`away-find`/`away-here`）；同局域网直连；热点兜底复用 `NearbyDiscovery`/`HotspotController`（注意热点单一所有权与崩溃备份恢复）。
- `AwayService.{h,cpp}`：GUI 线程 QObject facade（Q_PROPERTY/Q_INVOKABLE + worker `std::thread`/queued 信号，仿 `NearbyTransferService`；QNetworkAccessManager 在 worker 线程建）。
- `main.cpp` CLI：`--show-page away`、`--away-probe`、`--away-listen`（`--away-seconds/--away-dir/--away-port/--away-fake-llm/--away-probe`）、`--away-request <deviceId|name> --away-text <text> [--away-host <ip>] [--away-seconds N] [--away-fake-llm <script.json>] [--away-probe out]`。
- 回环/双机先跑：trusted 自动认证、未信任拒绝、单轮闭环、反向 offer 自动接收、多文件/0 字节/中文/冲突、断线续传。

### M3：文件工具 + 备份/回收站/审计
- `AwayTools.{h,cpp}`（或拆 `AwayFileOps`）：实现 spec §5.2 全部工具：
  `search_files`、`list_directory`、`stat_path`、`read_file`、`write_file`、`create_directory`、`move_path`、`copy_path`、`rename_path`、`delete_path`、`send_files`、`ask_peer`（仅 requester）。
- 复用：`EverythingSearch`（不可用回退有界遍历+超时）；`FileManagerService` 列目录思路；`NearbyProtocol::sanitizeFileName`；`FileTransferService::keepBothName`。
- 回收站：在 worker 写同步 helper（`IFileOperation` + `FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI`，COM STA 初始化），不要直接拿 `FileTransferService::enqueueDelete`（GUI 异步队列）。
- 写前备份：overwrite/append/永久删除前；失败即中止；原子写入（同目录临时文件 + 替换；append 先备份再追加）。
- 单元测试覆盖 spec §9.1 第 2 项（临时目录、中文/长路径/`%ENV%`/`~`、权限拒绝、目录当文件、备份失败中止、冲突规则）。

### M4：AwayAgent（LLM + 工具循环 + 总结）
- `AwayAgent.{h,cpp}`：OpenAI 兼容 chat completions（`QNetworkAccessManager`、Bearer Key、60s 超时、最多失败重试 1 次）；工具 schema 与调度；executor/requester 两套 system prompt；工具循环硬上限（8 轮/16 调用/重复参数 2 次停）；终局只产出 `result`/`error`，不反问（needInput 在 result 里）。
- summary：exchange 关闭时一次无工具 LLM 摘要（≤120 字、20s、1 次、带失败回退模板）；落盘并更新卡片。
- `--away-fake-llm`：`[{"content":"...","tool_calls":[...]}]` 回放，或 `{"alwaysReply":true}` 供防乒乓压测；生产 UI 不可启用。
- 接进 `AwayService`：配置缺失/401/超时/对端离线/磁盘满/ACL 拒绝等错误文案与终局 error；审计全量。

### M5：UI（卡片/页面/设置）+ 卡片归一化
- `Settings.{h,cpp}`：`away.enabled`（持久，手关才清）、`away.apiUrl`、`away.model`、`away.backupBeforeWrite`（默认 true）、`away.receiveDir`、`away.lastPeerId`；API Key 不放 QSettings，存 away.json DPAPI。`normalizeStartCardOrder` / `normalizeStartCardLayout` 白名单加 `away`（注意既有 `tests/test_core.cpp` 默认顺序/布局断言同步，Nearby 当时同步了 3 处）。
- `qml/StartScreen.qml`：`defaults` 数组加 `away`；`cardWidth` 加 `away` 分支；新增 `awayCard`（参考 `nearbyCard` 2885 行附近）：标题/状态副标题、卡片内开关点击区（与拖拽/打开页面 MouseArea 隔离，`preventStealing`）、最近 3 条已关闭 exchange 总结（新完成置顶、未读点）、活跃状态；点击卡片 `App.openPageFromCover("away", ...)`。
- `qml/pages/AwayPage.qml`：PageHeader、状态/开关/急停警告、对端选择（trusted peers）、消息输入（Ctrl+Enter 发送+按钮）、会话列表与详情时间线（消息/操作路径结果/文件进度/总结）、清空记录（二次确认）。
- `qml/pages/SettingsPage.qml`：新增「离开一下（Away）」区块：API 地址、模型、API Key（掩码保存/清除）、测试连接（可选）、写前备份 ToggleRow、接收目录、已信任设备说明+跳附近传输页、清空记录；说明「设备链路不跨互联网；模型请求发往所填端点；已信任设备可全机读写删」。
- 路由/接线：`qml/PageWindow.qml` `pageSource` 加 `away`；`main.cpp` `--show-page` 列表加 `away`，`setContextProperty("Away", ...)`，`aboutToQuit`/`shutdown()` 调 `AwayService::shutdown()`；`CMakeLists.txt` `QML_FILES` 加 `qml/pages/AwayPage.qml`；`ShellController` 持有 `AwayService`（构造/暴露/锁检查/热点协调）。
- 截图验收：scratch `dist` + `TENDER_CONFIG_DIR` 隔离，`--show-page away`、`--show-start`、`--grab-window`；QML 报错用 `QT_FORCE_STDERR_LOGGING=1` 重定向文件查看。

### M6：生命周期/安全加固 + 双机验收 + 收尾
- Away 开启：检查 API/信任/端口；持久化 `away.enabled=true`；监听 47656 + UDP 47657；需要时热点兜底（`HotspotController` + `nearby-hotspot-backup.json` 单一所有权，启动先恢复备份再进 Away）；`SetThreadExecutionState` 防空闲睡眠；锁屏不关闭。
- 关闭/退出：手动关 → 取消活跃 exchange（标 aborted 并写总结）→ 关连接/监听/发现 → 停 BLE/恢复热点与原 Wi-Fi → 释放电源请求 → 清 `away.enabled`。退出时持久化开关状态、干净收尾；重启若 `away.enabled=true` 自动恢复（先恢复热点备份）。
- 双机验收用 interAG 协调（PC-B 先探测是否在线；发消息后持续 poll，别让用户传话）：按 spec §9.3 AW-01..AW-10 逐项，日志放 `C:\tmp\scratch\away\...`（结束删）或 `C:\Users\37549\Tools\away-probe\results\`（长期）。
- 构建 + ctest 全绿（注明既有日期用例）→ 按用户规矩自动部署 dist → `commit.draft` 只收 Away 文件/行 → push SSH 443 → `git ls-remote` == `HEAD`；更新本 handoff 与技能（实测数字、踩坑）。

---

## 4. 复用地图（不要重造）

| 需求 | 现有落点 |
|---|---|
| 身份/信任/DPAPI | `src/core/NearbyCrypto.{h,cpp}`（ECDSA/ECDH/HKDF/AES-GCM/DPAPI/流式 SHA-256/Base32）、`NearbyStore.{h,cpp}`（`nearby.json`、trustedPeers、公钥 pinning、热点备份） |
| 握手/帧/分块/续传/命名 | `NearbyTransport.{h,cpp}`（`performHandshake`、`FrameCodec`、`sendFiles`/`receiveSession` 语义）、`NearbyProtocol.{h,cpp}`（`ChunkWindow`、`sanitizeFileName`、`keepBothName`、`partFileName`、常量） |
| 热点/发现/BLE | `HotspotController.{h,cpp}`、`NearbyDiscovery.{h,cpp}`、`SystemStatus::setHotspotExternalBusy` |
| 整机搜索 | `src/core/EverythingSearch.{h,cpp}`（Everything IPC `QUERY2W`/`LIST2`、worker 线程、超时/排序） |
| 目录/文件操作语义 | `FileManagerService.{h,cpp}`、`FileTransferService.{h,cpp}`（`keepBothName`、recycle 语义、长路径/锁冲突思路；不要在 worker 直接调它的 GUI 队列） |
| GUI 线程 facade + worker 模式 | `NearbyTransferService.{h,cpp}`（Q_PROPERTY/Q_INVOKABLE/queued 信号/worker `std::thread`；但不要复用它的单角色 `m_active`、5 分钟监听超时、收完即退、`startSend` 入热点+`restoreWifi`） |
| 开始页卡片/页面/封面转场 | `qml/StartScreen.qml` `nearbyCard`（2885 行起）、`App.openPageFromCover(...)`；`qml/PageWindow.qml` `pageSource`；`qml/pages/StateStatsPage.qml` / `NearbyPage.qml` 的 `PageHeader`/卡片样式 |
| 设置页控件 | `qml/pages/SettingsPage.qml` 的 `ToggleRow`、单行输入、附近传输区（约 974 行起） |
| CLI/探针模式 | `src/main.cpp` Nearby 选项区（428 行起、1180 行起分支）、`NearbyTransferService::probeJson`；`--show-page` 列表在 193 行附近 |
| 测试 | `tests/test_core.cpp`（Nearby 测试在 7149 行起；默认卡片顺序断言约 542/594/634 行附近）；`CMakeLists.txt` TenderTests 源（323 行附近） |

---

## 5. 已踩/必避的坑（从 Nearby 与本轮推导）

1. **不要用 `NearbyTransferService::startSend()` 给 Away 发文件**：会扫热点入网并在结束 `restoreWifi()`，打断 A 的常驻链路；走 `AwaySession` 同连接 `offer`。
2. Away 独立端口 47656/47657，避开 Nearby `47654` 监听；`NearbyTransferService` 的单 worker/`m_active`/5 分钟超时/收完 `break` 都别照搬。
3. 热点备份 `nearby-hotspot-backup.json` 只能一个所有者；`NearbyTransferService` 构造时会恢复遗留备份——启动顺序先恢复再起 Away；与 `setHotspotExternalBusy` 协调；强杀恢复要实测。
4. 复用 `NearbyCrypto::protectData/unprotectData` 时注意现有描述串写死 `TenderNearbyIdentity`；给 API Key 用独立描述串（如 `TenderAwayApiKey`）或加通用重载，不改 Nearby 现有语义。私钥/Key 只存 DPAPI blob。
5. `QSettings` INI 键是点字面量：隔离配置手写 `away.enabled=true`，不是 `[away]` 节。带逗号字符串会被读成 QStringList。
6. 开始页卡片接线至少 4 处：`Settings.cpp` 两个 normalize 白名单、`StartScreen.qml` `defaults` + `cardWidth` + 卡片块、`tests/test_core.cpp` 默认顺序/布局断言、`PageWindow.qml`/`main.cpp`/`CMakeLists.txt` 路由/QML 文件。漏一处会出现卡片被清掉/显示不出/页面空白。
7. 卡片内开关点击 vs 拖拽 vs 打开页面：参考 `nearbyCardMouse` 的 `preventStealing`/`dragged` 逻辑，开关要有独立点击区并阻止冒泡/拖拽开始。
8. 回收站工具不要调 `FileTransferService::enqueueDelete`（GUI 异步队列）；worker 内同步 `IFileOperation`（COM STA、`FOF_ALLOWUNDO|FOF_NOCONFIRMATION|FOF_SILENT|FOF_NOERRORUI`）；永久删前先备份，备份失败即中止。
9. 写入用临时文件 + 原子替换；append 先备份；目录/文件锁/权限/长路径/中文名错误结构化返回。`EverythingSearch` 依赖 Everything 客户端，未运行时回退要有超时/降级，不卡 worker。
10. LLM 网络调用在 worker 线程（`QNetworkAccessManager` 线程亲和）；不要跨线程碰 QObject；UI 仅 queued 信号/属性。API Key 不进日志/探针/transcript/`config.ini`/错误文案；`--away-fake-llm` 仅 CLI。
11. 防乒乓必须代码硬限制 + 坏 Agent 自动化测试；summary 是 exchange 关闭步骤（无工具、失败回退模板），不是新回合。
12. 模拟断线续传注意等首个 `chunkAck` 后中断（Nearby 经验）；本地回环用 mutex/cv 传回端口，`QTcpServer` 在接收线程 `listen`。
13. 测试隔离 `TENDER_CONFIG_DIR`；scratch 运行先拷 `dist` 再覆盖新 exe（build 目录缺 Qt DLL）；部署前恢复 `Shell_TrayWnd`；停旧 dist 进程后等占用释放再复制。
14. 不要动 capture/voice 未提交改动；提交用 `commit.draft({ repo: "C:/Users/37549/Desktop/Vibe Coding/useful/Tender" })`，只选自己文件/行；推送 SSH 443 并核对 `ls-remote`。

---

## 6. 验收清单（收尾前逐项打勾）

- [ ] 新单测全绿（协议/防乒乓坏 Agent/工具/备份/回收站/存储/回环）；`ctest` 除既有日期用例零失败
- [ ] 双机 AW-01..AW-10（spec §9.3），PC-B 离线时明确标注未验项与原因
- [ ] 开始页 `away` 卡片（未配置/关闭/开启/处理中/总结列表）与 `AwayPage`、设置页截图验收
- [ ] 手动关才关：锁屏不停、重启恢复、热点备份恢复、退出清理、电源请求释放
- [ ] 全机文件操作 + 写前备份恢复 + 回收站 + 自动接收（双向）
- [ ] 探针/日志/config/transcript 无 API Key 明文；审计逐操作落盘
- [ ] 构建 + 测试通过后自动部署 dist（pid/Responding/SHA 核对）
- [ ] `commit.draft` 只含 Away 改动；SSH 443 push；`git ls-remote` == `HEAD`
- [ ] 清理 `C:/tmp/scratch/away/`；停测试用 interAG relay；更新 HANDOFF/技能实测记录

## 7. 已知未决/风险（交给实现时决定）

- UDP 广播在部分网络（AP 隔离/多网卡）可能发现失败；保留 `--away-host <ip>` 与上次对端地址兜底，热点模式是最终兜底。
- 全机权限是用户明确选择，安全靠 trusted + 警告 + 审计 + 备份/回收站；不要擅自加目录白名单。
- 锁屏/铜雀遮罩下的 UI 交互不要求（开关只能在解锁状态操作）；离开期间后台监听必须继续工作。
- Windows 合盖/睡眠无法由 `SetThreadExecutionState` 阻止；文档与 UI 如实说明。
- LLM 端点异地/联网时文件路径与内容会发给模型服务；设置页需向用户说明，隐私敏感时用本地 OpenAI 兼容端点。
