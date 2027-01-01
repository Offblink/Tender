# Handoff：Tender「离开一下」（Away）Agent — M0–M5 已落地，下一步 M6

- 日期：2026-12-22
- 仓库：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender`（GitHub `Offblink/Tender`）
- M6 已落地（生命周期/热点兜底/电源/崩溃恢复/安全加固 + 本地验收）；最新提交见 `git log -1`（M5 后为 `2b5b8b3e70` + capture 提交 + M6 提交）。
- M5 代码提交：`cc2f1c00ff feat(away): M5 UI - away card, AwayPage and settings section`
- 之前 Away 提交：`fc3078d895`（M4）、`3ebf0f4355`（M3）、`6d73bf762e`（M2）、`7bf6996`（M1）；M4 后 handoff `a6ae90f`
- 真实配置（2026-12-22）：`%APPDATA%\Tender\config.ini` 已写 `away.model=deepseek-flash`、`away.apiUrl=https://api.deepseek.com/chat/completions`；`%APPDATA%\Tender\away.json` DPAPI 存 `DEEPSEEK_API_KEY`；`--away-probe` = `apiConfigured=true`（`enabled=false`，`trustedPeers=0`）。
- 并行 capture 提交（不属于 Away，别 revert/合并进 Away 提交）：`16690b2`、`9ce8f8f`、`b317380`
- 权威规格：`docs/SPEC-AWAY.md`（行为/协议/字段/限制仍以此为准）
- 本文件副本：`C:\Users\37549\Tools\handoffs\handoff-tender-away.md`
- 相关：`docs/HANDOFF-NEARBY-TRANSFER.md`（附近传输已落地，Away 复用其身份/信任/热点底座）
- 必读技能：`tender-away-m3-file-tools`、`tender-away-m2-session-cli`、`tender-away-agent`、`tender-nearby-transfer-dev`、`tender-shell-integration`、`tender-file-manager-takeover`、`interag`、`agent-scratch-discipline`

---

## 0. 一句话现状

Away 的 **M0（基线）+ M1（协议/存储/备份）+ M2（会话/发现/facade/CLI）+ M3（文件工具/写前备份/回收站/审计）+ M4（AwayAgent：真 LLM 客户端 + 工具循环 + 总结 + 请求方最小 Agent）+ M5（UI：开始页 `away` 卡片、`AwayPage`、设置页 API 区）已完成、单测全绿、已提交**；M5 后补了设置页滚动恢复修复（`2b5b8b3e70`）并把真实配置写成 DeepSeek Flash。
**M6 已在本机落地并验证（2026-12-22）**：生命周期/自动恢复监听/异步关闭/电源请求/热点兜底（A 保持热点 + 备份恢复 + B 扫描入网 Wi-Fi 恢复）/崩溃恢复/安全加固（expected peer、每 peer 限流、拒绝审计）/`--away-hotspot`/设置页热点开关。**剩余未验仅真实双机 AW-01..10（PC-B 本轮不在线，interAG 25s 无回复）与 B 侧热点入网真机路径**；本地等价项已全部通过。详见 §4.6。

**工作区现状（2026-12-22）**：Away 代码已提交（M5 `cc2f1c00ff`、scroll fix `2b5b8b3e70`）；本 handoff 文档提交在其后。注意当前工作区可能还有并行 capture 的未提交改动（`docs/SPEC-CAPTURE.md`、`src/core/CaptureService.*`），不要混入 Away 提交、不要 revert。
- 改共享文件仍只增量加 Away 自己的行；提交用 eval `commit.draft({ repo: "C:/Users/37549/Desktop/Vibe Coding/useful/Tender" })` + `d.only(...)` 只选 Away 文件/行。
- `src/main.cpp` 里 Away 的 CLI 选项注册放在单独的 `parser.addOptions({...})`（紧跟大块 addOptions 之后、`parser.process` 之前），别挪回大块里。
- `tests/test_core.cpp` 里 capture 测试和 Away 测试同文件；提交后核对 `git show HEAD:tests/test_core.cpp | grep -c <新测试名>`，并确认 capture 测试仍存在。

---

## 1. M1 已完成（commit `7bf6996`）

新增文件 `src/core/`：
- `AwayProtocol.{h,cpp}`：端口常量（TCP 47656 / UDP 47657）、`MessageKind`、16-hex 信封编解码/校验、`ExchangeGuard`、`PeerRateLimiter`、`fallbackSummary`、数据记录结构（`AwayExchange/AwayMessage/AwayAction/AwayTransfer`）。（`ToolLoopGuard` 已于 2027-01-01 移除：工具循环不限轮数/次数/重复，仅受 10 分钟墙钟预算约束。）
- `AwayStore.{h,cpp}`：`away.json` 原子写、未知字段保留（顶层 + exchange 级）、损坏/版本不符移 `.bak-<ts>` 重建、200 条 exchange 淘汰、open→interrupted 重启恢复、`closeExchange`、`away-audit.jsonl` 追加、`probeJson()` 脱敏。
  - API Key：`NearbyCrypto::protectData(plain, description, error)` 重载，描述串 `TenderAwayApiKey`；`setApiKey` 只改内存，调用方 `save()`；`apiKey()` 解密失败返回空并报错。
- `AwayBackup.{h,cpp}`：文件/目录写前备份到 `<configDir>/away-backup/<yyyyMMdd-HHmmss>[-N]/`，保留原名、`manifest.json` 六字段、拒绝备份备份区自身、失败清理半成品；`cleanup(nowMs, 7 天, 2 GiB)` 从旧到新删除。

测试（`tests/test_core.cpp`）：`awayProtocolEnvelopeAndAntiPingPong`、`awayStorePersistenceKeyAndSummary`、`awayBackupManifestAndCleanup`。

**M1 后修改的预算口径（M2 改，已入库）**：
`ExchangeGuard` 的 64 条控制消息上限**只统计 Agent 控制消息**（request/progress/result/error/ack）；文件控制消息（offer/accept/reject/resume/chunkAck/done/complete/cancel）不计入 64，否则 ≥1 GiB 文件传输（4 MiB 块 → 256+ chunkAck）会撞上限。`progress ≤ 50`、单 request / 单 final、offer 上限、hop、deadline、重复 msgId 去重仍生效。

---

## 2. M2 已完成（commit `6d73bf7`）

### 2.1 代码落点

- `src/core/NearbySecureChannel.{h,cpp}`：从 `NearbyTransport.cpp` 抽出的共享握手/帧/IO 基础设施（`SocketIo`、`FrameCodec`、`performHandshake`、`sendJson/recvControl/recvMessage`、`hexOf`、`setFileMtime`）。`NearbyTransport.cpp` 使用 `using namespace NearbyChannel;`；Nearby 协议行为不变，5 个 Nearby 单测保持全绿。**Away 禁止再复制第二套密码学/握手逻辑。**
- `src/core/AwaySession.{h,cpp}`：单连接单 exchange 会话。
  - `establish()`：复用 Nearby 握手；`peerTrusted==false` 时发一条加密 `{"type":"error","code":"untrusted"}` 后断开；trusted 自动发 `confirm`（无 SAS 弹窗）。
  - `runRequester()`：可选先发 `offer`（`sendFilesBeforeRequest`，B→A），再发 `request`，循环收 `progress`/`offer`/`result`/`error`；`result` 解析 `ok/reply/ops/needInput/transfers`；本地生成 `summary`。
  - `runExecutor()`：等待（可选的 pre-request offer）+ `request`，调 `AwayRequestHandler`，然后恰好一条 `result` 或 `error`。
  - `sendProgress()`、`sendFiles()`（executor/requester 通用）可用于 M3/M4 handler。
  - 文件传输：`offer → accept/reject → 每文件 resume → DATA 4 MiB → chunkAck → done(sha256) → complete`；`.tender-part` 续传（`resolveResumeOffset`）；同名 `keepBothName`；接收目录自动 mkpath + 空间/FAT32 检查；`fileId` 用 bit52 区分 requester/executor 方向（JSON double 精确范围 <2^53）；`AwaySessionOptions.failAfterBytes` 是测试断线钩子。
  - 预算违规只发一条终局 error（`sendTerminalError`），之后 guard 关闭；迟到/重复/hop 超限丢弃。
- `src/core/AwayDiscovery.{h,cpp}`：UDP 47657，`away-find` / `away-here` 编解码、`Responder`（独立线程阻塞收包、单播回包）、`findPeers()`（发 `255.255.255.255` + 各网卡子网广播 + `127.0.0.1`，显式 `SO_BROADCAST`；按 deviceId/host 去重）。`Responder::start` 支持 `udpPort=0` 自动端口（测试用）并暴露 `boundPort()`。
- `src/core/AwayService.{h,cpp}`：GUI 线程 facade + worker + 无头 CLI。
  - Q_PROPERTY：`enabled/state/statusText/error/apiUrl/model/apiConfigured/backupBeforeWrite/receiveDir/lastPeerId/trustedPeers/exchanges/lastSummary/activePeer/listening/busy`。
  - Q_INVOKABLE：`saveApiKey/clearApiKey/clearHistory/sendRequest/clearError`；`shutdown()` 停 worker。
  - M2 阶段 `away.*` 配置直接读 `QSettings(Settings::configFile())` 的 `away.enabled/apiUrl/model/backupBeforeWrite/receiveDir/lastPeerId`；**M5 应搬进 `Settings` 并同步卡片归一化白名单**。
  - `setEnabled(true)` 检查锁、`trustedPeers()`、`apiConfigured()`；worker 常驻监听 47656 + 启动 UDP Responder，每个连接建 `AwaySession`，交换记录写入 `away.json`；**M4 已把 GUI worker handler 与 CLI 都接到 `AwayAgent`**。
  - `probeJson(Settings&)`：输出 enabled/listening/activePeer/apiUrl/model/apiConfigured/receiveDir/backupBeforeWrite/trustedPeers/exchangeCount/lastSummary/backupDir/auditPath/storePath，**不含 API Key**。
  - 静态 CLI：`runListenCli(dir, seconds, fakeLlm, outFile, port)`、`runRequestCli(target, text, host, seconds, fakeLlm, outFile, sendFiles, port)`。
    - `--away-listen` 是**一次性**：处理第一个成功 exchange 即退出 0（无请求到 `seconds` 超时退出 1）；GUI worker 才常驻。
    - `--away-request` 的接收目录取 `config.ini` 的 `away.receiveDir`，空则 `%USERPROFILE%/Downloads/TenderAway`；`--away-dir` 主要用于 `--away-listen`。
    - `--away-send <file>`（可重复）是额外加的 M2 测试入口：在 request 前把文件 offer 给 executor。
- `src/main.cpp`：新增 10 个 `--away-*` 选项与分支、`--away-probe` 单独模式、`Away` context property = `controller.awayService()`。
- `src/shell/ShellController.{h,cpp}`：持有 `m_away = new AwayService(m_settings, this)`（`setLockChecker(lockActive)`），`awayService()` getter，`shutdown()` 调 `m_away->shutdown()`。
- `CMakeLists.txt`：`NearbySecureChannel`、`AwayDiscovery`、`AwaySession` 同时进 Tender 与 TenderTests；`AwayService` 只进 Tender；M3 起 `AwayTools` 同时进两者；M4 起 `AwayAgent` 同时进两者。

### 2.2 实测踩坑（必须记住）

1. **系统代理会拦非 loopback 的 QTcpSocket**：本机 Clash 系统代理开着时，`QTcpSocket::connectToHost("10.1.2.184"/"192.168.91.1", 47656)` 直接失败并报 `The proxy type is invalid for this operation`；`127.0.0.1` 因系统代理绕过而正常。修法：连接前 `socket.setProxy(QNetworkProxy::NoProxy);`（已加在 `AwayService` 的 requestWorker/runRequestCli）。后续若同报错同样加。
2. **UDP 广播需要 SO_BROADCAST**：Qt 公共 `QAbstractSocket::SocketOption` 没有 Broadcast 项；`AwayDiscovery.cpp` 用 `#if defined(_WIN32)` + `<winsock2.h>/<ws2tcpip.h>` 对 `socket.socketDescriptor()` 调 `::setsockopt(SOL_SOCKET, SO_BROADCAST)`。注意预处理守卫用 `_WIN32`（在 Qt 头前 `Q_OS_WIN` 尚未定义，曾因此编不过）。
3. **同机多网卡发现会返回虚拟网卡地址**：本机 scratch 单机 listen+request 通过 UDP 发现得到 `host=192.168.91.1`（VMnet8），加 NoProxy 后能连通；真实双机 LAN 上应答源地址应为 A 的 LAN 地址。本机 CLI 快速测试推荐直接 `--away-host 127.0.0.1`。不要把这个地址写死进逻辑。
4. **`emit` 是 Qt 宏**：测试里 lambda 取名 `emit` 会编译报错；改名（如 `sendWire`）。
5. **`AwaySession::beginExchange` 前 executor 没有 exchangeId**：executor 用第一个合法信封（可能是 pre-request `offer`）初始化 `m_exchangeId` 与 `ExchangeGuard`；guard 仍要求 final 之前必须先有 request。
6. **文件传输消息同样要过本地 guard**：发送/接收两侧都对每个 JSON 信封调 `admit`；DATA 帧不过 guard。chunkAck 不能算 64 条 Agent 控制预算（见 §1）。
7. **构建时间**：改 `CMakeLists.txt` 或 QML 会触发 Qt QML 全量重编译，曾耗时约 10–15 分钟；并行 agent 同时 build 共享 build 目录时更慢。只改 `src/core/*.cpp` 时增量约 40–140 秒。
8. **`--show-page away` 未加**：`qml/pages/AwayPage.qml` 属 M5，当前强行传 `--show-page away` 不会打开页面（`PageWindow.qml` 尚无 `away` 路由）；M5 同时补 `--show-page` 说明/合法列表、`QML_FILES` 与上下文属性已有 `Away`。

### 2.3 M2 验证记录（2026-12-21 实测）

- 新增 M2 单测全绿（`tests/test_core.cpp`）：`awayDiscoveryProtocolAndUdpLoopback`、`awaySessionLoopbackTransfer`、`awaySessionUntrustedAndResume`。
- CLI scratch 冒烟：UDP 自动发现与 `--away-host 127.0.0.1` 均成功；双向文件落盘、SHA-256、`away.json` 交换记录与 summary、probe 不含 Key。
- **未验**：真实双机（PC-B 不在线）；热点兜底/生命周期；M2 时未验真/假 LLM（M4 已补）；UI（M5）。

---

## 3. M3 已完成（commit `3ebf0f4355`）

新增 `src/core/AwayTools.{h,cpp}`：`AwayTools::execute(name, args, ctx, &action)` 统一 dispatcher，供 CLI fake LLM、M4 `AwayAgent` 共用；`AwayTools::resolvePath` 支持绝对路径、`%ENV%`（`ExpandEnvironmentStringsW`）、`~`/相对路径按用户主目录、保留 `\\?\` 长路径。所有工具在 worker 线程同步执行，无目录白名单、不提权。

### 3.1 工具与行为

- `search_files(query, limit≤100)`：优先同步单发 Everything IPC（`FindWindowW("EVERYTHING_TASKBAR_NOTIFICATION")` + 自有 reply 窗口 + `EverythingSearch::buildQueryPacket/parseList2/rankResults`，250ms 发送 / 400ms 回复上限，不拉起 Everything）；无 Everything 或超时回退 BFS 有界遍历（默认 home + 固定盘，深度 5 / 访问 2 万 / 时间 1.5s，超限返回部分 + `truncated`）。结果 `{source: everything|fallback, count, truncated, results:[{name,parent,fullPath,isDir}]}`。
- `list_directory(path)`：Win32 `FindFirstFileW`，非递归；`entries:[{name,type:file|directory|other,size,mtime}]`，5000 条上限 + `truncated`；排序按名称大小写不敏感。
- `stat_path(path)`：缺失返回 `{ok:true,exists:false,path}`；存在返回 `exists/type/size/mtime/readonly/hidden/system/archive/reparsePoint/isDir`。
- `read_file(path, offset, maxBytes≤64KiB)`：Win32 `CreateFileW` + `SetFilePointerEx` 定位读，最多 64 KiB（自动 clamp）；含 NUL/控制符比例高判二进制 → `base64`，否则 UTF-8（非法字节替换）→ `text`；返回 `size/offset/bytesRead/truncated/eof/encoding`。
- `write_file(path, content, encoding utf8|base64, mode create|overwrite|append, createParents)`：默认 `create`（目标存在报 `exists`）；`overwrite` 同目录 `.name.tender-tmp-<uuid>` 临时文件 + `MoveFileExW(WRITE_THROUGH[|REPLACE_EXISTING])` 原子替换；`append` `FILE_APPEND_DATA` 追加且先备份；`createParents` 递归建父目录（Win32 手写、支持 `\\?\`）；`utf8` 用 `QString::toUtf8`，`base64` 严格解码（非法报 `invalid_argument`）；目标只读 → `access_denied`。
- `create_directory(path)`：递归建目录，已存在为目录返回 `created:false`，同名文件报 `exists`。
- `move_path(src, dst, overwrite)`：`MoveFileExW(COPY_ALLOWED|WRITE_THROUGH)`，同卷移动/跨卷复制删源；目标存在无 overwrite 报 `exists`；overwrite 先备份目标（目标是目录时先备份再递归移除）；目标父目录缺失报 `parent_missing`。
- `copy_path(src, dst, overwrite)`：文件或目录递归复制（不跟随 reparse point）；拒绝 `src==dst` 或目录复制到自身内部（`invalid_argument`）；冲突/覆盖/备份规则同 move；返回 `size/files/backupPath`。
- `rename_path(path, newName)`：同目录改名，拒绝空、`.`/`..`、尾点尾空格、`/\:*?"<>|` 与控制字符；目标存在报 `exists`；同目录大小写改名允许。
- `delete_path(path, permanent)`：默认回收站——worker 内同步 `IFileOperation`（STA：`CoInitializeEx` 仅在首次 S_OK 时 `CoUninitialize`）+ `FOF_ALLOWUNDO|FOFX_RECYCLEONDELETE|FOF_SILENT|FOF_NOERRORUI|FOF_NOCONFIRMATION|FOF_NOCONFIRMMKDIR`，执行后验证路径消失，仍存在报 `busy`；`permanent=true` 先写前备份（失败中止 `backup_failed`）再递归删除（文件先清只读，目录/reparse point 不跟随，junction 只删链接）；不存在报 `not_found`。
- `send_files(paths)`：解析并校验（不存在 `not_found`、目录 `is_directory`），无 session 报 `no_session`，否则调 `AwaySession::sendFiles`（走 §4.4），失败 `send_failed`；返回 `{count, files:[{fileId,name,size,resumedFrom,bytesOnWire,sha256,path,ok,error}]}`。
- `ask_peer(peer, text)`：M3 在 executor 侧返回 `forbidden`；**M4 已实现请求方回调**：`AwayToolContext.askPeer` 为空时仍 `forbidden`，非空时校验 `text` 非空并调用回调，审计记 `op=ask_peer`、`path=peer`（不写请求正文）。
- 未知工具 → `unknown_tool`；所有错误统一 `{ok:false, code, message}`。常见 code：`invalid_argument/invalid_path/not_found/is_directory/not_a_directory/exists/parent_missing/access_denied/busy/backup_failed/disk_full/io_error`。

### 3.2 写前备份、审计、接线

- 写前备份复用 `AwayBackup`：`op` 取 `write_file:overwrite`、`write_file:append`、`move_path:overwrite`、`copy_path:overwrite`、`delete_path:permanent`；manifest 六字段照旧。备份成功后调 `cleanup(now, 7 天, 2 GiB)`，有删除时写一条 `backup_cleanup` 审计；备份失败（含 configDir 下 `away-backup` 被文件占位）→ `backup_failed`，被保护操作不执行。
- 每次 `execute` 都追加 `AwayStore::appendAudit(peer, exchangeId, op, path, ok, bytes, error)` 到 `<configDir>/away-audit.jsonl`；`path` 对 move/copy 记 `src -> dst`，send_files 记分号拼接；**不写文件正文与 API Key**。
- `CMakeLists.txt`：`AwayTools.{h,cpp}` 同时加入 Tender 与 TenderTests（M4 起 `AwayAgent` 也同时加入）。

### 3.3 M3 测试与实测（2026-12-22）

- 新增 3 个单测（`tests/test_core.cpp`）：`awayToolsPathAndReadWrite`、`awayToolsMoveCopyRenameDelete`、`awayToolsSearchAndErrors`。
- M3 时基线 121 passed / 1 failed（既有日期用例 `routineServiceRecurrenceCompletionAndSnooze`，写死 2026-12-20，不是回归）。
- CLI scratch：11 个 action 全 ok；备份/manifest/audit/文件落盘校验通过。

---

## 4. M4 已完成（commit `fc3078d895`）

### 4.1 新文件与接口

`src/core/AwayAgent.{h,cpp}`（同时进入 Tender 与 TenderTests）：

- `AwayAgentConfig`：`configDir/apiUrl/model/apiKey/timeoutMs(60s)/summaryTimeoutMs(20s)/maxRetries(1)/retryBackoffMs(500)/backupBeforeWrite/transport`。
  - `AwayAgent::loadConfig(configDir)` 读 `<configDir>/config.ini` 的 `away.apiUrl`、`away.model`、`away.backupBeforeWrite`；`AwayStore(configDir).apiKey()` 经 DPAPI 解密取 Key（只在内存；不写日志/探针/请求体）。
  - `isConfigured()`：`transport` 非空（测试注入）或 apiUrl/model/apiKey 全齐；缺失返回中文「未配置 API：缺少 …」。
- `AwayAgent::callLlm(config, body)`：OpenAI 兼容 `POST <apiUrl>`，body 为 `{model, messages, tools?, stream:false}`（summary/follow-up 不带 `tools`）；header `Authorization: Bearer <key>`、`Content-Type: application/json`、`User-Agent: Tender-Away/1.0`。
  - 真实 HTTP 在调用线程用局部 `QNetworkAccessManager` + `QEventLoop` + `QTimer` 实现；**localhost/127.0.0.1/::1 强制 `NoProxy`，其它地址读取注册表系统代理**（与 WeatherService 相同口径）。
  - 60s 超时（`timeoutMs`），失败重试最多 1 次（`maxRetries` 默认 1），指数退避 base 500ms、封顶 2s；只对 timeout/offline/429/5xx/408 重试；401/403 不重试。
  - 错误码：`not_configured`、`auth_failed`(401/403，文案含「HTTP 401」与「认证」)、`rate_limited`(429)、`server_error`(5xx)、`http_error`、`timeout`、`offline`（连接失败/连接中断/无有效状态，文案「无法连接模型端点：…」）、`invalid_response`。
  - 响应解析：`choices[0].message.content`（字符串或 parts 数组）与 `tool_calls`（归一化为 `{id,type:"function",function:{name,arguments:string}}`，缺 id 自动生成）。
  - **实测坑**：Qt HTTP 后端发出的 header 名在 wire 上是**小写**（`authorization: Bearer …`），测试断言需大小写不敏感；HTTP 错误状态也带 `QNetworkReply::error()`，所以先判 `status` 再判 `netError`，只把 `status<400` 且 netError 非空归为 offline；服务端在完整响应前断开会触发 `RemoteHostClosedError`，需走 offline 文案。
- 工具定义：
  - `executorToolDefinitions()`：11 个工具（`search_files/list_directory/stat_path/read_file/write_file/create_directory/move_path/copy_path/rename_path/delete_path/send_files`），**不含 `ask_peer`**。
  - `requesterToolDefinitions()`：只有 `ask_peer(peer,text)`。
  - 系统提示词固定中文：executor 只能通过工具行动、无 shell/进程/注册表/桌控、默认回收站与写前备份、不反问只汇报；requester 把意图转成 request.text、一次用户发言最多一次 `ask_peer`、收到结果后解释且不自动追问。
- `handleRequest(requestText, ops, context, config, session)`：
  - 构造 system + user 消息（ops 非空附 JSON 提示）→ 每轮调用 LLM（工具循环不限轮数/次数/重复，仅受 10 分钟墙钟预算约束；每次工具调用记录 callId/arguments/result/elapsedMs，模型返回的 reasoning_content/reasoning 累积到 reply.reasoning）→ 无 tool_calls 时返回最终答复（截断 8000 字）；有 tool_calls 时追加 assistant 消息、逐个解析参数、经 `AwayTools::execute` 执行、把结果作为 `role:"tool"` 消息回灌，继续循环。
  - 每次工具轮后在 exchange 内 `session->sendProgress("已执行工具：…")`（≤8 条，不泄漏正文）。
  - 参数不是合法 JSON 对象时不崩：`{ok:false,code:"invalid_arguments",...}` 回灌模型并记 action 失败。
  - 预算/墙钟超限：返回 `reply.ok=false, errorCode="budget_exhausted"`（session 会发唯一终局 error）。
  - LLM 调用失败：`errorCode="not_configured"` 或 `"llm_failed"`（`errorMessage` 带具体原因，如 401/超时/离线/429/5xx；`retryable` 透传）。
- `summarize(exchange, config, usedLlm)`：优先一次**无工具** LLM 调用（system 要求 ≤120 字一句话；`timeoutMs=summaryTimeoutMs=20s`，`maxRetries=0`），清洗引号/「摘要：」/空白后截 120 字（超长 `…` 结尾）；未配置或失败/空响应回退 `AwayProtocol::fallbackSummary`；请求体不含 `tools`、不含 API Key。
- `runRequesterTurn(userText, peer, config, askPeer)`：
  - 第一次 LLM 带 `tools=[ask_peer]`；模型若直接文字回复（澄清）则不发起远端请求（`askedPeer=false`，`ok=true`）。
  - 若有 `ask_peer`：只允许执行第一个（同一响应第二个返回 `budget_exhausted` 工具错误），通过 `AwayTools::execute("ask_peer", args, ctx)`（ctx.askPeer 回调）触发网络请求并写审计；随后追加 tool 消息，再发一次**无工具** LLM 调用生成给用户的解释（不会再次追问）。
  - 返回 `AwayRequesterResult{ok,error,errorCode,askedPeer,requestText,reply,outcome}`；最终解释失败时回退用 A 的 `replyText`/`error`。
- `AwayTools` 接线：`AwayToolContext` 增加 `std::function<QJsonObject(const QString&, const QString&)> askPeer`；`toolAskPeer` 校验 `text` 非空，`ctx.askPeer` 为空仍返回 `forbidden`（executor 行为不变）；`path` 记 peer。

### 4.2 `AwayService` 接线

- `makeExchangeRecord(outcome, role, summaryConfig)` 改为在关闭 exchange 时调用 `AwayAgent::summarize(exchange, summaryConfig)`（无 API/失败自动回退模板）；所有调用点（GUI listenWorker、GUI requestWorker、runListenCli、runRequestCli）都传入对应配置。
- `makeAgentHandler(agentConfig, configDir)`：构造 `AwayToolContext`（configDir/exchangeId/peer/session/backupBeforeWrite）并调用 `AwayAgent::handleRequest`。
- GUI `listenWorker()`：每个连接重新 `AwayAgent::loadConfig(configDir)`，用 `makeAgentHandler` 替换 M2 占位回执；exchange 记录用该 config 生成 summary。
- GUI `requestWorker(peer, text)`：
  - `performRequest` lambda 封装信任匹配→UDP 发现→TCP 连接→`AwaySession::runRequester`→保存 requester exchange（summary 用 agentConfig）。
  - 若 `AwayAgent::isConfigured(agentConfig)`：走 `runRequesterTurn`，`ask_peer` 回调调用 `performRequest`（peer 参数为空则用请求方选择的 peer）；`askedPeer=false` 时把 agent 文字作为状态返回；成功后 `finish(ok, error, summary)`。
  - 未配置 API 时保持 M2 直发行为（把用户文本作为 `request.text`）。
- 无头 CLI：
  - `runListenCli`：有 `--away-fake-llm` 时把 `makeFakeTransport(script)` 装入 `agentConfig.transport`，summary 强制走确定性模板；无 fake 时读真实配置（无 API 时每个请求返回终局 `not_configured`）。
  - `runRequestCli`：`--away-fake-llm` 非空时走 requester 最小 Agent（fake transport；fake 脚本需给出 `ask_peer` tool_call，callback 复用 `performRequest` 并保存 requester exchange）；无 fake 时保持 M2 直发。fake 分支输出 JSON 额外含 `agentReply`、`agentRequestText`。
  - `FakeScript` 改为 OpenAI 风格 transport（`alwaysReply` / entries 回放 / 脚本耗尽后用最新 tool 结果合成最终 content，兼容 M3 单 entry 多 tool_calls 写法）；`alwaysReply=true`：executor 每次回「收到，请继续回复。」；requester（Tools 含 ask_peer）每次回一次 `ask_peer` 调用，随后无工具 follow-up 结束 → 用于坏 Agent 压测且仍被单轮/单 ask_peer 硬限制收口。
  - `FakeScript` 的 mutex 用 `std::shared_ptr<std::mutex>`（值拷贝 `FakeScript` 需要可复制，直接成员 mutex 会删赋值运算符）。
  - 结果 JSON：listener 的 `code/error` 在 `outcomeToJson` 外层也有顶层字段（`requestD` 实测 `code:"not_configured"`）；requester 未配置/401/超时返回 exit 1 + 明确 `error`。

### 4.3 M4 测试与实测（2026-12-22）

- `tests/test_core.cpp` 新增 4 个用例：
  - `awayAgentToolLoopAndLimits`：执行器工具定义（11 个、无 ask_peer）与 requester（仅 ask_peer）；write+read 真实工具循环（messages 顺序、文件落盘、审计 2 行）；非法参数不崩；重复工具+同参数第 3 次停；8 轮上限；16 次调用上限；未配置 → `not_configured`；transport 401 → `llm_failed` 且文案带 401。
  - `awayAgentHttpClientAndErrors`：真实 `QTcpServer` 本地 HTTP + worker 线程 `QNetworkAccessManager`：成功响应（请求行、Bearer header 小写实测、body model、content+tool_calls 解析）、401 不重试 + 认证文案、500 重试一次成功、150ms 超时、响应中断 → offline、200 非 JSON → invalid_response。
  - `awayAgentSummaryAndRequester`：summary 清洗/120 字截断/无 tools/不含 Key/失败与未配置回退；requester 单 ask_peer + 无工具 follow-up、第二个 ask_peer 被拒且回调只跑一次、无 tool call 只澄清、LLM 失败、未配置。
  - `awayAgentBadAgentLoopback`：真实 `AwaySession` 本机回环，executor 假 LLM 永远返回同一 `stat_path` 调用 → 3 次 LLM 后发终局 `budget_exhausted`，requester 收到 error 且错误文案含「重复」，executor actions 2 条，无后续消息。
- 完整 `ctest --preset windows-msvc-release --output-on-failure`：**125 passed / 1 failed**；唯一失败仍是既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`（不是回归）。tokens 通过。
- CLI scratch（`C:/tmp/scratch/away-m4` 已删）用 `app/Tender.exe`（新 exe + dist DLL）与两份 `TENDER_CONFIG_DIR` 互加 trustedPeers，`--away-port 47766..47769` 避开默认端口：
  - A：listener `--away-fake-llm fakeA.json`（entry1 两个 tool_calls write+read，entry2 content） + requester 直发 → 真工具循环执行 2 action，`workA/hello.txt` 内容正确，`away-audit.jsonl` 2 行，`listen`/`request` 均 exit 0，summary 为模板。
  - B：两端 `--away-fake-llm {"alwaysReply":true}` → requester 走最小 Agent（`agentRequestText` = 用户文本，`agentReply`/回复均为「收到，请继续回复。」），双方 exit 0、各 1 个新 exchange，无自动续发。
  - C：listener fakeA + requester `fakeReq.json`（ask_peer 工具调用）→ `agentRequestText="执行文件操作"`、`agentReply="已请对方处理并收到结果。"`、`reply="已创建并读取 hello.txt"`、2 actions、文件落盘正确。
  - D：listener 无 fake 且 cfgA 无 API 配置 → requester exit 1，`code:"not_configured"`、`error:"未配置 API：缺少 API 地址（…）"`；listener 仍把该终局 error 记为 handled、exit 0。
- **未验**：真实外部模型端点（本机无可用 API Key；HTTP 请求/响应/重试/错误形状已用本地服务器单测覆盖）；真实双机 AW-01..10；UI（M5）；热点/生命周期（M6）。

### 4.4 下一步 M6

- M6：生命周期（`away.enabled` 恢复已由构造函数 `startListening` 预约；锁屏不停、`SetThreadExecutionState` 防空闲睡眠、退出清理）+ 热点兜底与 `nearby-hotspot-backup.json` 单一所有权 + `SystemStatus::setHotspotExternalBusy` 协调 + 双机 AW-01..10 + 部署（本地 dist 已部署 M5）+ 更新 handoff/技能。
- M5 已完成项见 §4.5（含 `AwayService` 新 Q_PROPERTY/Q_INVOKABLE、卡片/页面/设置页截图验收与本地测试连接实测）。

## 4.5 M5 已完成（commit `cc2f1c00ff`）

### 4.5.1 实现落点

- `Settings.{h,cpp}`：新增 `away.enabled/apiUrl/model/backupBeforeWrite/receiveDir/lastPeerId` 存取器（默认 false/""/""/true/""/""，`awayChanged()`）；`normalizeStartCardOrder`/`normalizeStartCardLayout` 白名单与默认顺序加入 `away`（位于 `nearby` 之后）。
- `AwayService.{h,cpp}`：
  - 所有 `away.*` 读写经 `m_settings`（无 `Settings` 时回落 `QSettings`）；`probeJson(Settings&)` 改用 settings 读取，仍绝不输出 Key。
  - 新 Q_PROPERTY：`apiKeySaved`、`testStatus`、`testing`、`unread`；新 Q_INVOKABLE：`testConnection()`（worker 线程调 `AwayAgent::callLlm`，无工具、10s、不重试，状态文案不回显 Key）、`markRead()`、`stopAndCancel()`（停监听/取消请求/写 `away.enabled=false`）、`refresh()`（重载 nearby/away 存储；ShellController 已连 `NearbyTransferService::peersChanged → m_away->refresh()`）。
  - 会话进行中把 `AwaySessionCallbacks::onState/onProgress` 回传 GUI：`m_activePeer` + `m_status`（`处理中 · <peer> · <阶段>` / `请求中 · <peer> · <阶段>`）；listenWorker/requestWorker 结束或新 exchange 落盘时 `m_unread++`，`clearHistory()`/`markRead()` 清零。
  - 取消：listen session 传 `options.cancel = &m_listenStop`，request session 传 `options.cancel = &m_requestCancel`；`stopAndCancel()`/`setEnabled(false)`/`shutdown()` 置位。
  - worker 线程读取 `away.receiveDir` 改为线程内新 `QSettings`，不跨线程碰 `Settings` 对象。
- `qml/StartScreen.qml`：`defaults`/`cardWidth` 加 `away`；`awayCard`（标题、状态副标题「未配置 API · 去设置 / 需要先配对信任设备 / 已关闭 · 点击查看对话 / 处理中 · peer / 已开启 · 等待已信任设备」、卡片内 Toggle + 开启前警告 Dialog、最近 3 条已关闭 summary（peer/角色/时间/总结，最新行未读点）、空态）；未配置时点击副标题跳设置，卡片主体拖拽/`openPageFromCover("away",…)` 与 nearbyCard 同套。
- `qml/pages/AwayPage.qml`（新文件，CMake `QML_FILES` 已加；`PageWindow.qml` 加 `away` 路由；`--show-page` 文案加 `away`）：
  - PageHeader + 错误横幅；状态卡（Toggle 同警告 Dialog、状态文案、常显警告条「已信任设备可读写删除本机文件」、断开/急停、配置 API/去配对按钮）。
  - 请求卡：已信任设备 chips（选中写 `away.lastPeerId`）、多行 `TextEdit`（Ctrl+Enter 发送）、发送/清空输入、目标设备/未配置提示；`canSend()` 要求 API 已配置、有信任设备、非空、不 busy。
  - 对话列表（角色箭头、peer、状态、时间、summary；点击展开详情）；详情卡（「本轮已关闭 · 总结」、请求、消息时间线、工具操作含路径/错误/写前备份、文件传输方向/大小/状态/SHA-256、最终答复）；清空对话记录二次确认。
- `qml/pages/SettingsPage.qml`：新增「离开一下（Away）」区块：API 地址/模型单行（输入即存、回车保存）、API Key 密码框+保存/清除（只显示「已保存/未保存」）、测试连接+结果文案、写前备份 ToggleRow、接收目录 DirRow（`App.openPicker("pickFolder",…,"away.dir")` → ShellController `handlePickerResult` 写 `m_away->setReceiveDir(native)`）、已信任设备管理行（跳 nearby 页，保留 settingsScrollY）、清空对话记录+确认框、说明文字。
- `tests/test_core.cpp`：`settingsDefaultsAndPersistence` 更新 3 处默认卡片顺序（含 `away`）、`away:30:40` 布局白名单断言、`away.*` 默认值/去空白/持久化断言。

### 4.5.2 M5 实测（2026-12-22）

- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 4` 成功（含首次全量 QML 编译约 11 分钟；QML 小改增量重编约 5.5 分钟）；`ctest --preset windows-msvc-release --output-on-failure` = **125 passed / 1 failed**（唯一失败仍是既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）；`settingsDefaultsAndPersistence` PASS；tokens PASS。
- CLI scratch（`C:/tmp/scratch/away-m5`，已删）：cfgA/cfgB 互加 trustedPeers 后 `--away-listen/--away-request`（fake LLM write_file）闭环 exit 0，`workA/hello.txt` 内容正确，双方 `away.json` 各 1 条 exchange，summary 正常（验证 M5 Settings 改造未破坏 CLI）。
- GUI scratch（`dist` 拷贝 + 新 exe，`TENDER_CONFIG_DIR` 隔离，`--allow-multiple --no-hook`）：
  - `--show-start --grab-window startWindow`：未配置状态「未配置 API · 去设置」+ 真实 exchange 总结行；配置 API 后（DPAPI Key 经测试脚本注入）显示「已关闭 · 点击查看对话」；无 QML 错误。
  - `--show-page away --grab-window pageWindow`：未配置/已配置（关闭）截图正常；点击 Toggle 弹出「开启离开一下？」警告 Dialog，点「开启」后 Toggle 变蓝、显示常显警告条+「断开 / 急停」，状态「已开启 · 等待已信任设备」（修掉过一次重复状态行）；点「断开 / 急停」立即回到「已关闭」；点击历史行展开「对话详情」（本轮已关闭·总结/请求/时间线）。
  - `--show-page settings` 滚到「离开一下（Away）」区：API 地址/模型回显、API Key 只显示「已保存（输入新 Key 覆盖）」+「API Key 已保存」、写前备份开关、接收目录、已信任 1 台、清空对话记录；点击「测试连接」对本地 `fake_http.py` 返回「连接成功（HTTP 200，30 ms）」，服务端日志确认 `authorization: Bearer …` 存在、`has_tools=false`、`stream=false`、model=demo-model；扫描 scratch 文件/日志/探针无明文 Key。
- 部署：按硬规矩停旧 dist → 恢复 `Shell_TrayWnd` → 复制新 exe → clean env 启动；`dist` = `build` SHA256 `F10A36A8A3DCE3AF890549D71D84DB66ACDB149D444431D62BA16DC9008C4739`，pid 32140，Responding=true，`tray_exstyle=0x800A8`（metro 正常）。
- **未验**：真实外部模型端点（只验了本地 OpenAI 兼容 HTTP 服务器）；真实双机 AW-01..10；热点/生命周期（M6）。

### 4.5.3 M5 踩坑/注意

- QML 新增文件到 `QML_FILES` 会触发整个 QML 模块重编（10–15 分钟）；构建期间不要改源文件；只改 QML 文件仍会重编全部 QML cpp（约 5.5 分钟）。
- `AwayService` 的 worker 线程不能直接调 `receiveDir()`（会跨线程用 GUI 的 `Settings::m_settings`）；用线程内局部 `QSettings(Settings::configFile())`。
- `AwayPage` 两个状态 Text 曾都显示同一句「已开启 · 等待已信任设备」；第二行已限制为 `Away.busy || Away.activePeer.length > 0` 时才显示。
- GUI scratch 测试别用前台 shell 的后台 `&` 启动（tool deadline 到会带走子进程）；用 PowerShell `Start-Process` 分离启动，测试后按命令行过滤只杀 scratch 进程，别碰用户 dist 实例。
- 不要用 PowerShell 5.1 `Get-Content -Raw` 读 UTF-8 JSON（默认按 ANSI 解析破坏中文并导致 ConvertFrom-Json 失败）；要么 `[IO.File]::ReadAllText(path, UTF8)`，且失败前不要执行 `WriteAllText`（本次曾把 scratch away.json 截成 0 字节，非产品问题）。
- 写前备份行在 SettingsPage 的标签用户可见为「写前备份（覆盖、追加、永久删除前先备份；备份失败则中止操作）」。

### 4.5.4 M5 后补丁/配置（2026-12-22）

- `2b5b8b3e70 fix(ui): keep settings scroll when returning from nearby or away`：`ShellController.cpp` 三处 `setSettingsScrollY(0)` 白名单统一为 `dyn/usage/lock/nearby/away`（`openPage`、`openPageFromCover`、`pageBack`）。此前 `pageBack` 漏 `nearby`，从设置页「已信任设备管理」进附近传输再返回会回到顶部。已 scratch 实测：设置页滚到 Away 区 → 进附近传输 → 返回仍在 Away 区；重新构建并部署 `dist`（SHA `BF2361BB4C52BAD1889048AC0D9819CE084F27F71D620F460C39B04D9CCD27D4`，pid 28444，Responding）。
- 真实配置写入 DeepSeek Flash：用 DPAPI 把 `~/.omp/agent/.env` 的 `DEEPSEEK_API_KEY` 写成 `%APPDATA%\Tender\away.json` 的 `apiKeyProtected`；`config.ini` 写入 `away.model=deepseek-flash`、`away.apiUrl=https://api.deepseek.com/chat/completions`。直连端点实测 `model=deepseek-flash` HTTP 200；`--away-probe` 输出 `apiConfigured=true`、不含 Key；明文 Key 未进 config/探针。当前 `away.enabled=false`、`trustedPeers=0`，要启用仍需先在附近传输配对信任设备。

---

## 4.6 M6 已落地（2026-12-22 本地验证；双机待 PC-B 在线）

### 4.6.1 实现落点

- `Settings.{h,cpp}`：新增 `away.hotspotFallback`（bool，默认 false）+ `awayHotspotFallback/setAwayHotspotFallback`；测试 `settingsDefaultsAndPersistence` 已覆盖默认/持久化。
- `AwaySession.{h,cpp}`：
  - `AwaySessionOptions.expectedPeerDeviceId`：握手后若对端认证 deviceId 不匹配，加密发 `error{code:"peer_mismatch"}` 后断开（请求方 B 不经手发请求给错误可信设备）。
  - `AwaySessionOptions.rateLimiter`（`AwayProtocol::PeerRateLimiter*`）：认证成功即 `tryOpenExchange`（6 次/分/peer、并发 1），入站 Agent 控制消息（request/progress/result/error/ack）逐个 `allowControl`（30 次/分/peer），超限发终局 `rate_limited`；析构 `closeExchange`。
  - `AwaySessionCallbacks.onRejected(peerDeviceId, peerName, code, message)`：握手公钥不一致（由 `NearbySecureChannel::performHandshake` 失败时回填 peer 字段）、未受信任、peer_mismatch、rate_limited 都回调。
  - 对端在 confirm 阶段回任意 `error` 时正确透传 code/message（此前非 untrusted 会变 protocol_violation）。
- `AwayService.{h,cpp}`：
  - 构造时先恢复遗留 `nearby-hotspot-backup.json`；若 `away.enabled=true` 但缺少信任设备/API 配置则写回 `enabled=false` 并显示错误（不再强行监听）。
  - `listenWorker`/`requestWorker`/CLI 线程持有 `ExecutionStateGuard`（`SetThreadExecutionState(ES_CONTINUOUS|ES_SYSTEM_REQUIRED)`，析构/线程退出恢复 `ES_CONTINUOUS`）防空闲睡眠。
  - `stopListening`/`shutdown` 同步 join；`setEnabled(false)`/`stopAndCancel()` 在监听线程活跃时置 `m_listenStop` 并异步收敛（状态 `stopping`→worker 清理后 `stopped`），不阻塞 GUI；`startListening` 会回收已结束的旧线程。`m_listenActive` 原子标志区分运行中/已结束。
  - 热点兜底（A）：`away.hotspotFallback=true`（或 CLI `--away-hotspot`）时在监听线程内 captureBackup → saveHotspotBackup(active) → configureAccessPoint(`Tender-<6位>`/派生口令) → startTethering → waitForState(true) → `hotspotIpv4()`；BLE 广播复用 `NearbyBleAdvertiser`（payload 含 deviceId/name/token/ssid/pass/host/port/state，受 `nearby.bleRendezvous` 控制）；状态文案「已开启 · 热点 <SSID> · 等待已信任设备」；退出/异常/关闭用 ScopeExit 恢复原 AP/开关状态并清备份；热点启动失败非致命（记 `hotspot_fallback` 审计，继续同局域网监听）。
  - 热点兜底（B）：局域网 UDP 未发现目标时自动扫描 `Tender-*`（`NearbyDiscovery::scanTenderNetworks`）、按信号排序逐个 joinWifi、连网关:47656 并在握手校验 `expectedPeerDeviceId`，错误 peer 自动跳过下一个；结束后用 `captureCurrentWifi`/`reconnectSavedWifi` 恢复原 Wi-Fi。GUI 扫描窗口 8s；CLI `--away-hotspot` 跳过局域网发现直接走热点。CLI/GUI 结果 JSON 新增 `networkPath`（direct/lan/hotspot）、`hotspotSsid`、`wifiRestored`。
  - 监听线程持久 `PeerRateLimiter` + `onRejected` 写审计（`op=reject`）；请求方 session 握手失败/未受信任/peer_mismatch/rate_limited 也在本端写 `op=reject` 审计。热点恢复写 `op=hotspot_recover`，热点失败写 `op=hotspot_fallback`。
  - 新 Q_PROPERTY：`hotspotFallback`（配置读写）、`hotspotActive`、`hotspotSsid`；`probeJson` 增 `hotspotFallback`、`hotspotBackupActive`（仍绝不含 API Key）。
  - CLI 签名：`runListenCli(..., quint16 port, bool hotspotFallback=false)`、`runRequestCli(..., quint16 port, bool preferHotspot=false)`。
- 协调：
  - `NearbyTransferService` 新增 `setHotspotBusyChecker` / `hotspotInUse()`；接收 worker 期间 `m_hotspotInUse=true`；`startReceive` 在 Away enabled/listening/hotspotActive 时拒绝并提示。
  - `ShellController` 构造顺序：`m_nearby`（构造时先恢复遗留备份）→ `m_away`（构造时再兜底恢复）→ 双向注 busy checker。
  - `main.cpp`：`--away-hotspot` 选项；`SystemStatus::setHotspotExternalBusy` 改为 nearby receive busy **或** Away enabled/listening/hotspotActive；`SystemStatus` 忙碌文案改「附近传输或离开一下正在使用移动热点」。
- QML：`SettingsPage.qml` Away 区新增「移动热点兜底」ToggleRow；`AwayPage.qml`/`StartScreen.qml` 监听状态在 `hotspotActive` 时显示「已开启 · 热点 Tender-XXXXXX」。
- 测试：`tests/test_core.cpp` 新增 `awaySessionExpectedPeerRateLimitAndReject`（expected peer 拒绝、untrusted onRejected 回调、每 peer exchange 限流、控制消息限流），并扩展 `runAwayLoopback` 支持 executor callbacks/options；`settingsDefaultsAndPersistence` 增加 hotspotFallback。

### 4.6.2 本地实测（2026-12-22，scratch `C:/tmp/scratch/m6`）

- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 4` 成功；之后只改 `AwayService.cpp` 增量重建成功（注意本次 QML 曾被反复全量重编，耗时较长）。`ctest --preset windows-msvc-release --output-on-failure` = **126 passed / 1 failed**（唯一失败仍是既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）；tokens PASS。
- CLI 直连回环（`--away-host 127.0.0.1 --away-port 47780`）：fake LLM write_file 成功、`workA/m6-hello.txt` 内容正确、`networkPath=direct`、`summary` 正常、端口释放（仅 TIME_WAIT）、audit 1 行 write_file。
- UDP 同局域网发现（默认 47656/47657，cfgA `hotspotFallback=false`）：requester 无 `--away-host`，`networkPath=lan`、host 为本机虚拟网卡 `192.168.91.1`、端口 47656、elapsedMs≈1572、exit 0。
- 未受信任拒绝：A 无信任 B、B 信任 A → A 拒绝并不退出继续监听；B 返回 `code=untrusted` exit 1；双方 `away-audit.jsonl` 各一条 `op=reject` 含 peer deviceId。
- expected peer 不匹配：B 用 cfgC deviceId 作目标 + `--away-host 127.0.0.1` 指向 A → B 返回 `code=peer_mismatch`，B audit 记 `op=reject` peer=cfgC deviceId；A 无请求处理。
- 热点兜底 A（`--away-listen --away-hotspot --away-seconds 12 --away-port 47783`）：启动后 `--status-probe` 显示 `hotspotEnabled=true`、`hotspotSsid=Tender-44A4KT`；`cfgA/nearby-hotspot-backup.json` 写入 `{active:true,wasOn:false,ssid:"🐠"}`；TCP 47783 监听；结束/超时后 `listen_hotspot.json` 为 `hotspot:true, hotspotSsid, hotspotIp=192.168.137.1, state:timeout`；系统热点恢复为 `🐠` 关闭、备份删除、端口释放。
- 热点崩溃恢复：`--away-listen --away-hotspot --away-seconds 60` 启动后强杀 → 备份仍在、系统热点仍 `Tender-Z37PTK`；再跑无热点 `--away-listen --away-seconds 1` → 恢复 `🐠` 关闭、备份删除、audit 记 `hotspot_recover`。
- GUI 生命周期：cfgA `away.enabled=true` + DPAPI key + 1 个信任设备；scratch GUI `--show-page away --grab-window pageWindow ... --quit-after 8000` 运行中 TCP 47656 LISTENING、退出后端口释放、截图显示「已开启 · 等待已信任设备」；QML 无报错。
- GUI 热点：cfgA `away.hotspotFallback=true` 重启 GUI → 运行中系统热点 `Tender-45DPEX` + 备份存在 + AwayPage 截图显示「已开启 · 热点 Tender-45DPEX · 等待已信任设备」；退出后系统热点恢复 `🐠` 关闭、备份删除。
- GUI 设置页：截图确认「移动热点兜底（…）」ToggleRow 在 Away 区可见且绑定 `Away.hotspotFallback`；API Key 仅显示「已保存」，明文 `sk-m6-dummy` 未出现在 config.ini / away.json / probe JSON / 日志（grep 0）。
- 崩溃 exchange 恢复：手工写一条 `status=open` exchange → 启动监听进程 → 变为 `status=interrupted` + closedAt + 模板 summary。
- powercfg `/requests` 因本机非管理员返回 rc=1，无法外部读取电源请求；电源保持由 `ExecutionStateGuard` 实现（线程退出恢复 ES_CONTINUOUS），未做外部验证。
- **未验**：PC-B 本轮 interAG 25s 无回复，真实双机 AW-01..10 未跑；B 侧扫描/加入 `Tender-*` 热点并恢复原 Wi-Fi 的真机路径未跑（代码复用 NearbyDiscovery 路径，须双机验证）；锁屏不关闭仅按代码审查（无锁事件停 Away 逻辑）。

## 5. 复用地图（不要重造）

| 需求 | 现有落点 |
|---|---|
| 身份/信任/DPAPI | `NearbyCrypto.{h,cpp}`（含新增 `protectData(plain, description, error)`）、`NearbyStore.{h,cpp}` |
| 握手/帧/分块/续传/命名 | `NearbySecureChannel.{h,cpp}`（Away 与 Nearby 共用）、`NearbyProtocol.{h,cpp}` |
| Away 会话/文件互传 | `AwaySession.{h,cpp}`（M2，已可用 `sendFiles/receiveOffer`） |
| Away 文件工具/备份/回收站/审计 | `AwayTools.{h,cpp}`（M3 dispatcher；M4 加 `askPeer` 回调） |
| Away Agent / LLM / 工具循环 / 总结 / 请求方 | `AwayAgent.{h,cpp}`（M4） |
| Away 协议/预算/摘要 | `AwayProtocol.{h,cpp}` |
| Away 持久化/审计/备份 | `AwayStore.{h,cpp}`、`AwayBackup.{h,cpp}` |
| Away 发现/facade/CLI | `AwayDiscovery.{h,cpp}`、`AwayService.{h,cpp}`、`src/main.cpp` `--away-*` |
| 整机搜索 | `src/core/EverythingSearch.{h,cpp}`（静态 `buildQueryPacket/parseList2/rankResults` 被 AwayTools 复用） |
| 目录/文件操作语义 | `FileManagerService.{h,cpp}`、`FileTransferService.{h,cpp}`（参考 COM/长路径/回收站，不走其 GUI 队列） |
| 热点/发现/BLE | `HotspotController.{h,cpp}`、`NearbyDiscovery.{h,cpp}`、`SystemStatus::setHotspotExternalBusy` |
| GUI worker 模式 | `NearbyTransferService.{h,cpp}`、`AwayService`（已搭好同类 facade） |
| 测试 | `tests/test_core.cpp`（Away M1/M2/M3/M4 在文件末尾附近，约 7977–11000 行）；`CMakeLists.txt` 源列表与 TenderTests |

---

## 6. 验收命令（scratch）

```bash
# 构建与测试（当前基线 125 passed / 1 failed=既有 routine 日期用例）
cd "C:/Users/37549/Desktop/Vibe Coding/useful/Tender"
cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 4
ctest --preset windows-msvc-release --output-on-failure

# scratch 运行：拷 dist 目录（带 Qt DLL）+ 覆盖 build 新 exe
mkdir -p C:/tmp/scratch/away-m5
cp -r dist/* C:/tmp/scratch/away-m5/app/
cp build/release/Release/Tender.exe C:/tmp/scratch/away-m5/app/Tender.exe
# 两份 TENDER_CONFIG_DIR（cfgA/cfgB）：先 --away-probe 生成 nearby.json，再互相加 trustedPeers
TENDER_CONFIG_DIR=.../cfgA ./app/Tender.exe --away-probe C:/.../probeA.json
# cfgB/config.ini 写 [General] 下 away.receiveDir=C:/...
# 用 jq 互写 trustedPeers=[{deviceId,name,publicKey:邻.identity.publicKey}]
TENDER_CONFIG_DIR=.../cfgB ./app/Tender.exe --away-probe C:/.../probeB.json

# 单机 CLI 闭环（listener 一次性；fake LLM 驱动真工具循环）
TENDER_CONFIG_DIR=.../cfgA ./app/Tender.exe --allow-multiple --no-hook \
  --away-listen --away-dir .../workA --away-seconds 25 --away-port 47766 \
  --away-fake-llm fake.json --away-probe listen.json &
sleep 2
TENDER_CONFIG_DIR=.../cfgB ./app/Tender.exe --allow-multiple --no-hook \
  --away-request <cfgA deviceId> --away-text "执行文件操作" \
  --away-host 127.0.0.1 --away-port 47766 --away-seconds 20 --away-probe request.json
```

- 隔离配置手写 `config.ini` 键是 `away.enabled=true`、`away.apiUrl=...`、`away.model=...`、`away.receiveDir=C:/...`、`away.backupBeforeWrite=true` 这类点字面量；不要写 `[away]` 节。
- `QSettings` 值带逗号会被读成 QStringList（与 Tender 其它配置同理）。
- fake LLM 脚本：数组项 `{content, tool_calls}` 按调用顺序回放（tool_calls 兼容 `{name,arguments}` 与 `{function:{name,arguments}}`，arguments 可为对象或 JSON 字符串）；脚本耗尽后若有尾部 tool 消息则以其 JSON 作为最终 content；`{"alwaysReply":true}` 用于坏 Agent 压测。
- 临时件只写 `C:/tmp/scratch/<task>/`，收尾删；常驻探针才放 `C:/Users/37549/Tools/`。
- 提交：eval `commit.draft(repo=...)` + `d.only(...)` 只选 Away 文件；推送：
  `git push ssh://git@ssh.github.com:443/Offblink/Tender.git main:main`
  `git fetch ssh://git@ssh.github.com:443/Offblink/Tender.git main:refs/remotes/origin/main`
  `git ls-remote ... refs/heads/main` 核对与 `HEAD` 相等。

---

## 7. 已知未决/风险

- **并行 agent**：capture 改动可能同时改 `src/main.cpp`、`src/shell/ShellController.*`、`qml/Capture*`、`CMakeLists.txt` 与 `tests/test_core.cpp`；提交前重跑 `git diff --name-only`，只选 Away 文件/行，不要 `git add -A`，不要 revert 别人的改动。
- **真实外部模型端点**：真实配置已填 DeepSeek Flash（`https://api.deepseek.com/chat/completions` + DPAPI Key），直连返回 HTTP 200、`--away-probe` apiConfigured=true；尚未用该真实端点跑完整 Away 工具循环。注意 DeepSeek Flash 在 omp `models.yml` 标注 `requiresReasoningContentForToolCalls: true`，若真机工具调用 400，考虑在 AwayAgent 的 assistant `tool_calls` 消息回传 `reasoning_content`。API URL 按 spec 直接 `POST <apiUrl>`，不自动补 `/chat/completions`。
- **双机未验**：PC-B 本轮不在线，AW-01/02/04/05/06 真实跨机与 interAG 协调留待 PC-B 在线；M2/M3/M4 已做本机 TCP 回环、本地 HTTP 服务器与 CLI 双配置实测。
- **热点兜底未做**：按 `docs/SPEC-AWAY.md §10` 归 M6；当前 `AwayDiscovery` 只有同局域网 UDP 发现 + `--away-host` 兜底，没有切热点/恢复 Wi-Fi。
- **`--show-page away`/AwayPage/卡片/设置页**已在 M5 落地并截图验证（commit `cc2f1c00ff`）。
- **dist 已部署最新构建（含 scroll fix）**：`dist/Tender.exe` = `build/release/Release/Tender.exe`，SHA256 `BF2361BB4C52BAD1889048AC0D9819CE084F27F71D620F460C39B04D9CCD27D4`（2026-12-22，pid 28444，Responding）。后续改代码部署仍按 `skill://tender-shell-integration` / `skill://tender-file-manager-takeover`（停旧进程→恢复 `Shell_TrayWnd`→复制→clean env→启动→核对 SHA）。
- **AwayService 未接 SystemStatus 热点协调**；M6 接 `setHotspotExternalBusy` 时注意 Nearby 已有连接。
- **`AwayAgent` 的 QNAM 在 std::thread 中运行**：已用单测验证（worker 线程 QNAM + QEventLoop 成功），超时 abort 后不要从其它线程销毁 QTimer/Reply；此前 `QTimer::singleShot(300, &loop, ...)` 的兜底会产生跨线程 killTimer 告警，已移除，依赖 `QNetworkReply::abort()` 发 finished。
- **`AwayTools::search_files` 的 Everything 路径未拉起 Everything**（无客户端回退 BFS）；M4/M5 若需「未安装 Everything」提示可在 UI 层补。
- 不要改 `routineServiceRecurrenceCompletionAndSnooze` 既有日期敏感失败（不属于 Away）。
