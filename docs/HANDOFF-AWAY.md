# Handoff：Tender「离开一下」（Away）Agent — M1/M2/M3 已落地，下一步 M4

- 日期：2026-12-22
- 仓库：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender`（GitHub `Offblink/Tender`）
- HEAD：`3ebf0f4355 feat(away): M3 file tools with backups, recycle bin, audit and tests`（已推 `origin/main`）
- 上一提交：`0bdbe34 fix(capture): include Tender's own app windows in the window picker`；更早 Away M2 `6d73bf762e`
- 权威规格：`docs/SPEC-AWAY.md`（行为/协议/字段/限制仍以此为准）
- 原始交接（仅历史）：`git show 2a99e87:docs/HANDOFF-AWAY.md`
- 本文件副本：`C:\Users\37549\Tools\handoffs\handoff-tender-away.md`
- 相关：`docs/HANDOFF-NEARBY-TRANSFER.md`（附近传输已落地，Away 复用其身份/信任/热点底座）
- 必读技能：`tender-away-m3-file-tools`、`tender-away-m2-session-cli`、`tender-away-agent`、`tender-nearby-transfer-dev`、`tender-shell-integration`、`tender-file-manager-takeover`、`interag`、`agent-scratch-discipline`

---

## 0. 一句话现状

Away 的 **M0（基线）+ M1（协议/存储/备份）+ M2（会话/发现/facade/CLI）+ M3（文件工具/写前备份/回收站/审计 + 测试）已完成、单测全绿、已提交并推送**。
**下一步 M4（`AwayAgent` 真 LLM + 工具循环）**；UI 卡片/AwayPage/设置页是 M5；生命周期/热点/双机验收/部署是 M6。

**工作区现状（2026-12-22 实测）**：capture/voice 改动已由 `8cad0e7`、`0bdbe34` 提交，M3 提交后树干净。
- 改共享文件仍只增量加 Away 自己的行；提交用 eval `commit.draft({ repo: "C:/Users/37549/Desktop/Vibe Coding/useful/Tender" })`，只选 Away 文件/行。
- `src/main.cpp` 里 Away 的 CLI 选项注册放在单独的 `parser.addOptions({...})`（紧跟大块 addOptions 之后、`parser.process` 之前），避免依赖 capture 对原大块的逗号改写；别挪回大块里。
- `tests/test_core.cpp` 里 capture 测试和 Away 测试同文件；draft 里若 Away 新测试落到 `unrecorded`，用 `await d.take("tests/test_core.cpp", grep="away...")` 选中；提交后核对 `git show HEAD:tests/test_core.cpp | grep -c <新测试名>`，并确认 capture 测试仍是 0 条（`captureModelUndoEraseAndRender` 等）。

---

## 1. M1 已完成（commit `7bf6996`）

新增文件 `src/core/`：
- `AwayProtocol.{h,cpp}`：端口常量（TCP 47656 / UDP 47657）、`MessageKind`、16-hex 信封编解码/校验、`ExchangeGuard`、`PeerRateLimiter`、`ToolLoopGuard`、`fallbackSummary`、数据记录结构（`AwayExchange/AwayMessage/AwayAction/AwayTransfer`）。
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
  - `setEnabled(true)` 检查锁、`trustedPeers()`、`apiConfigured()`；worker 常驻监听 47656 + 启动 UDP Responder，每个连接建 `AwaySession`，handler 目前是 M2 占位回执（`已收到请求：<text>`），交换记录写入 `away.json`；**M4 替换成 AwayAgent**。
  - `probeJson(Settings&)`：输出 enabled/listening/activePeer/apiUrl/model/apiConfigured/receiveDir/backupBeforeWrite/trustedPeers/exchangeCount/lastSummary/backupDir/auditPath/storePath，**不含 API Key**。
  - 静态 CLI：`runListenCli(dir, seconds, fakeLlm, outFile, port)`、`runRequestCli(target, text, host, seconds, fakeLlm, outFile, sendFiles, port)`。
    - `--away-listen` 是**一次性**：处理第一个成功 exchange 即退出 0（无请求到 `seconds` 超时退出 1）；GUI worker 才常驻。
    - fake LLM 脚本：数组 `[{content, tool_calls}]`（按顺序回放；`tool_calls` M3 起为通用 dispatcher，支持全部 AwayTools 工具）或 `{alwaysReply:true, replies:[...]}`。M2 未实现真 LLM/工具循环（M4）。
    - `--away-request` 的接收目录取 `config.ini` 的 `away.receiveDir`，空则 `%USERPROFILE%/Downloads/TenderAway`；`--away-dir` 主要用于 `--away-listen`。
    - `--away-send <file>`（可重复）是额外加的 M2 测试入口：在 request 前把文件 offer 给 executor。
- `src/main.cpp`：新增 10 个 `--away-*` 选项与分支、`--away-probe` 单独模式、`Away` context property = `controller.awayService()`。
- `src/shell/ShellController.{h,cpp}`：持有 `m_away = new AwayService(m_settings, this)`（`setLockChecker(lockActive)`），`awayService()` getter，`shutdown()` 调 `m_away->shutdown()`。
- `CMakeLists.txt`：`NearbySecureChannel`、`AwayDiscovery`、`AwaySession` 同时进 Tender 与 TenderTests；`AwayService` 只进 Tender（TenderTests 不需要 QSettings/QObject facade）；M3 起 `AwayTools` 同时进两者。

### 2.2 实测踩坑（必须记住）

1. **系统代理会拦非 loopback 的 QTcpSocket**：本机 Clash 系统代理开着时，`QTcpSocket::connectToHost("10.1.2.184"/"192.168.91.1", 47656)` 直接失败并报 `The proxy type is invalid for this operation`；`127.0.0.1` 因系统代理绕过而正常。修法：连接前 `socket.setProxy(QNetworkProxy::NoProxy);`（已加在 `AwayService` 的 requestWorker/runRequestCli）。NearbyTransport 未改，后续若同报错同样加。
2. **UDP 广播需要 SO_BROADCAST**：Qt 公共 `QAbstractSocket::SocketOption` 没有 Broadcast 项；`AwayDiscovery.cpp` 用 `#if defined(_WIN32)` + `<winsock2.h>/<ws2tcpip.h>` 对 `socket.socketDescriptor()` 调 `::setsockopt(SOL_SOCKET, SO_BROADCAST)`。注意预处理守卫用 `_WIN32`（在 Qt 头前 `Q_OS_WIN` 尚未定义，曾因此编不过）。
3. **同机多网卡发现会返回虚拟网卡地址**：本机 scratch 单机 listen+request 通过 UDP 发现得到 `host=192.168.91.1`（VMnet8），加 NoProxy 后能连通；真实双机 LAN 上应答源地址应为 A 的 LAN 地址。本机 CLI 快速测试推荐直接 `--away-host 127.0.0.1`。不要把这个地址写死进逻辑。
4. **`emit` 是 Qt 宏**：测试里 lambda 取名 `emit` 会编译报错；改名（如 `sendWire`）。
5. **`AwaySession::beginExchange` 前 executor 没有 exchangeId**：executor 用第一个合法信封（可能是 pre-request `offer`）初始化 `m_exchangeId` 与 `ExchangeGuard`；guard 仍要求 final 之前必须先有 request。
6. **文件传输消息同样要过本地 guard**：发送/接收两侧都对每个 JSON 信封调 `admit`；DATA 帧不过 guard。chunkAck 不能算 64 条 Agent 控制预算（见 §1）。
7. **构建时间**：改 `CMakeLists.txt` 会触发 Qt QML 全量重编译，曾耗时约 10 分钟；只改 `src/core/*.cpp` 时增量约 40 秒。`TenderTests` 链接无需 WinRT hotspot 模块；`AwayService.cpp`（用了 `NearbyDiscovery`? 没有）目前不依赖 WinRT，M6 若加热点需把相关源/链接加进 Tender 或拆分 helper。
8. **`--show-page away` 未加**：`qml/pages/AwayPage.qml` 属 M5，当前强行传 `--show-page away` 不会打开页面（`PageWindow.qml` 尚无 `away` 路由）；M5 同时补 `--show-page` 说明/合法列表、`QML_FILES` 与上下文属性已有 `Away`。

### 2.3 验证记录（2026-12-21 实测）

- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8` 通过。
- `ctest --preset windows-msvc-release --output-on-failure`：**118 passed / 1 failed**；唯一失败仍是既有日期敏感用例 `routineServiceRecurrenceCompletionAndSnooze`（写死 2026-12-20，不是回归，别顺手改）；`tokens` 通过。
- 新增 M2 单测全绿（`tests/test_core.cpp`）：
  - `awayDiscoveryProtocolAndUdpLoopback`：find/here 编解码、UDP Responder + findPeers 回环、同端口冲突失败、stop 后不再应答。
  - `awaySessionLoopbackTransfer`：trusted 自动认证；request+progress+result；B→A pre-request 多文件；A→B 反向多文件（0 字节、中文名、同名 keep-both 保留旧文件）；SHA-256；`transfers` 方向/状态；无 `.tender-part` 残留。
  - `awaySessionUntrustedAndResume`：未信任双向拒绝 `untrusted` 且 handler 不执行；已知 deviceId 但公钥变化在握手被拒；9 MiB+321 文件断线后保留 `.tender-part`（约 8 MiB），第二次同名续传 `resumedFrom=partSize`、`bytesOnWire<fileSize`、最终 SHA 一致、无残留。
- CLI scratch 冒烟（scratch 已删）：`C:/tmp/scratch/away-m2` 复制 dist + 新 exe，两份 `TENDER_CONFIG_DIR`（cfgA executor / cfgB requester）经 `--away-probe` 生成 nearby.json 后手写互相 trustedPeers；fake LLM 用 `send_files` 工具调用。
  - `--away-listen --away-dir recvA --away-seconds 15 --away-fake-llm fake-send.json --away-probe listen.json` + `--away-request <A deviceId> --away-text ... --away-send req-payload.txt --away-probe request.json`：
    - 走 UDP 自动发现（host=192.168.91.1）成功，或 `--away-host 127.0.0.1` 成功；双向文件落盘、SHA 正确、`request.json` 含 actions/files/transfers/reply，`away.json` 两侧落 exchange 与 summary，`--away-probe` 无 API Key。
- **未验**：真实双机（PC-B 未启动、未起 interAG relay）；热点兜底/生命周期；真 LLM（M4）；UI（M5）。

---

## 3. M3 已完成（commit `3ebf0f4355`）

新增 `src/core/AwayTools.{h,cpp}`：`AwayTools::execute(name, args, ctx, &action)` 统一 dispatcher，供 CLI fake LLM 与 M4 `AwayAgent` 共用；`AwayTools::resolvePath` 支持绝对路径、`%ENV%`（`ExpandEnvironmentStringsW`）、`~`/相对路径按用户主目录、保留 `\\?\` 长路径。所有工具在 worker 线程同步执行，无目录白名单、不提权。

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
- `ask_peer`：M3 在 executor 侧明确返回 `forbidden`（M4 requester 再实现）。
- 未知工具 → `unknown_tool`；所有错误统一 `{ok:false, code, message}`。常见 code：`invalid_argument/invalid_path/not_found/is_directory/not_a_directory/exists/parent_missing/access_denied/busy/backup_failed/disk_full/io_error`。

### 3.2 写前备份、审计、接线

- 写前备份复用 `AwayBackup`：`op` 取 `write_file:overwrite`、`write_file:append`、`move_path:overwrite`、`copy_path:overwrite`、`delete_path:permanent`；manifest 六字段照旧。备份成功后调 `cleanup(now, 7 天, 2 GiB)`，有删除时写一条 `backup_cleanup` 审计；备份失败（含 configDir 下 `away-backup` 被文件占位）→ `backup_failed`，被保护操作不执行。
- 每次 `execute` 都追加 `AwayStore::appendAudit(peer, exchangeId, op, path, ok, bytes, error)` 到 `<configDir>/away-audit.jsonl`；`path` 对 move/copy 记 `src -> dst`，send_files 记分号拼接；**不写文件正文与 API Key**。
- `AwayService.cpp`：`makeFakeHandler(script, configDir)` 改为通用 dispatcher——解析 `tool_calls`（兼容 `{function:{name,arguments}}` 与 `{name,arguments}`，arguments 可为对象或 JSON 字符串），逐条调 `AwayTools::execute`，action 进 `reply.actions`；`content` 为空时回复为 tool 结果 JSON（单条输出对象、多条输出数组）。`ctx.session=&session`，`exchangeId/peer` 取自 session，`backupBeforeWrite` 读 `config.ini` 的 `away.backupBeforeWrite`（默认 true）。
- `CMakeLists.txt`：`AwayTools.{h,cpp}` 同时加入 Tender 与 TenderTests。
- GUI `listenWorker` 的 M2 占位回执未改（M4 换 `AwayAgent`）。

### 3.3 测试与实测（2026-12-22）

- 新增 3 个单测（`tests/test_core.cpp`）：
  - `awayToolsPathAndReadWrite`：路径解析（`%USERPROFILE%`、`~`、相对路径）、write create/overwrite/append + 备份内容与 manifest、base64 二进制、offset/截断/EOF、只读拒绝与备份失败中止、list/stat/create_directory、`\\?\` 长路径、审计不含正文。
  - `awayToolsMoveCopyRenameDelete`：copy/move 文件与目录、冲突与 overwrite 备份、rename 冲突/非法名、permanent 删除（文件/目录）+ 备份失败中止、默认回收站 + `FileTransferService::enqueueRestore` 还原、审计。
  - `awayToolsSearchAndErrors`：fallback 搜索、limit/truncated、中文查询、深度/访问上限、Everything 可用或回退、System32 权限拒绝、锁定文件（读 `busy` / 覆盖 `access_denied`）、send_files 校验、`ask_peer` forbidden、loopback 经 dispatcher `send_files` 真实落盘。
- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8` 通过。
- `ctest --preset windows-msvc-release --output-on-failure`：**121 passed / 1 failed**；唯一失败仍是既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`（写死 2026-12-20，不是回归）。
- CLI scratch（`C:/tmp/scratch/away-m3` 已删）：cfgA `--away-listen --away-fake-llm`（一条脚本 11 个 tool_calls：write/read/stat/overwrite/list/search/copy/rename/move/delete permanent/send_files）+ cfgB `--away-request --away-host 127.0.0.1`：
  - 11 个 action 全 `ok:true`；overwrite 与 permanent 删除各生成 backup 目录 + manifest（`write_file:overwrite`、`delete_path:permanent`）；`away-audit.jsonl` 11 行；`request.json`/`listen.json` 均输出；`recvB/hello.txt` 落盘、sha256 与源一致；listener/requester 均 exit 0。
- **未验**：真实双机 AW-04/05/06（PC-B 不在线）；真 LLM（M4）；UI（M5）。

### 3.4 下一步：M4（AwayAgent）

- `AwayAgent`（OpenAI 兼容 chat completions）：worker 线程 `QNetworkAccessManager`，60s 超时、失败重试 1 次（≤2s 退避），工具循环上限 8 轮 / 16 调用 / 重复参数 2 次停（`ToolLoopGuard`）；工具 dispatcher 直接复用 `AwayTools::execute`；系统提示词固定（executor 只通过工具行动、不执行 shell）。
- summary 优先轻量 LLM（无工具、≤120 字、20s、1 次），失败回退 `AwayProtocol::fallbackSummary`。
- 接入 `AwayService` worker handler（替换 GUI 占位回执）；`--away-fake-llm` 接真工具循环 + `alwaysReply` 坏 Agent 压测；错误文案（未配置/401/超时/离线/磁盘满/ACL）。
- M5：`Settings` 接管 `away.*` + 卡片归一化白名单 + `StartScreen` away 卡片 + `AwayPage.qml` + `--show-page away` + SettingsPage API 区 + 截图验收。
- M6：生命周期（`away.enabled` 恢复、锁屏不停、`SetThreadExecutionState` 防空闲睡眠、退出清理）+ 热点兜底与 `nearby-hotspot-backup.json` 单一所有权 + 双机 AW-01..10 + 部署 dist + 更新 handoff/技能。

---

## 4. 复用地图（不要重造）

| 需求 | 现有落点 |
|---|---|
| 身份/信任/DPAPI | `NearbyCrypto.{h,cpp}`（含新增 `protectData(plain, description, error)`）、`NearbyStore.{h,cpp}` |
| 握手/帧/分块/续传/命名 | `NearbySecureChannel.{h,cpp}`（Away 与 Nearby 共用）、`NearbyProtocol.{h,cpp}` |
| Away 会话/文件互传 | `AwaySession.{h,cpp}`（M2，已可用 `sendFiles/receiveOffer`） |
| Away 文件工具/备份/回收站/审计 | `AwayTools.{h,cpp}`（M3 dispatcher；`AwayBackup`/`AwayStore`） |
| Away 协议/预算/摘要 | `AwayProtocol.{h,cpp}` |
| Away 持久化/审计/备份 | `AwayStore.{h,cpp}`、`AwayBackup.{h,cpp}` |
| Away 发现/facade/CLI | `AwayDiscovery.{h,cpp}`、`AwayService.{h,cpp}`、`src/main.cpp` `--away-*` |
| 整机搜索 | `src/core/EverythingSearch.{h,cpp}`（静态 `buildQueryPacket/parseList2/rankResults` 被 AwayTools 复用） |
| 目录/文件操作语义 | `FileManagerService.{h,cpp}`、`FileTransferService.{h,cpp}`（参考 COM/长路径/回收站，不走其 GUI 队列） |
| 热点/发现/BLE | `HotspotController.{h,cpp}`、`NearbyDiscovery.{h,cpp}`、`SystemStatus::setHotspotExternalBusy` |
| GUI worker 模式 | `NearbyTransferService.{h,cpp}`、`AwayService`（已搭好同类 facade） |
| 测试 | `tests/test_core.cpp`（Away M1/M2/M3 在文件末尾附近，约 7977-10250 行）；`CMakeLists.txt` 源列表与 TenderTests |

---

## 5. 验收命令（scratch）

```bash
# 构建与测试（当前基线 121 passed / 1 failed=既有 routine 日期用例）
cd "C:/Users/37549/Desktop/Vibe Coding/useful/Tender"
cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8
ctest --preset windows-msvc-release --output-on-failure

# scratch 运行：拷 dist 目录（带 Qt DLL）+ 覆盖 build 新 exe
mkdir -p C:/tmp/scratch/away-m4
cp -r dist C:/tmp/scratch/away-m4/app
cp build/release/Release/Tender.exe C:/tmp/scratch/away-m4/app/Tender.exe
# 两份 TENDER_CONFIG_DIR（cfgA/cfgB）：先 --away-probe 生成 nearby.json，再互相加 trustedPeers
TENDER_CONFIG_DIR=.../cfgA ./app/Tender.exe --away-probe probeA.json
# 注意：config.ini 里 away.receiveDir=... 是点字面量（QSettings INI）
TENDER_CONFIG_DIR=.../cfgB ./app/Tender.exe --away-probe probeB.json

# 单机 CLI 闭环（listener 一次性；fake LLM 通用 tool_calls 驱动 AwayTools）
TENDER_CONFIG_DIR=.../cfgA ./app/Tender.exe --allow-multiple --no-hook \
  --away-listen --away-dir .../recvA --away-seconds 25 \
  --away-fake-llm fake-tools.json --away-probe listen.json &
sleep 2
TENDER_CONFIG_DIR=.../cfgB ./app/Tender.exe --allow-multiple --no-hook \
  --away-request <cfgA deviceId> --away-text "执行文件操作" \
  --away-host 127.0.0.1 --away-seconds 20 --away-probe request.json
```

- 隔离配置手写 `config.ini` 键是 `away.enabled=true`、`away.receiveDir=C:/...`、`away.backupBeforeWrite=true` 这类点字面量；不要写 `[away]` 节。
- `QSettings` 值带逗号会被读成 QStringList（与 Tender 其它配置同理）。
- fake LLM 的 `tool_calls` 写法：`{"name":"write_file","arguments":{...}}` 或 `{"function":{"name":...,"arguments":"<json string>"}}`；`arguments` 可为对象或 JSON 字符串。
- 临时件只写 `C:/tmp/scratch/<task>/`，收尾删；常驻探针才放 `C:/Users/37549/Tools/`。
- 提交：eval `commit.draft(repo=...)` 只选 Away 行；推送：
  `git push ssh://git@ssh.github.com:443/Offblink/Tender.git main:main`
  `git fetch ssh://git@ssh.github.com:443/Offblink/Tender.git main:refs/remotes/origin/main`
  `git ls-remote ... refs/heads/main` 核对与 `HEAD` 相等。

---

## 6. 已知未决/风险

- **双机未验**：PC-B 本轮不在线，AW-01/02/04/05/06 真实跨机与 interAG 协调留待 PC-B 在线；M2/M3 已做本机 TCP 回环和 CLI 单机双配置实测。
- **热点兜底未做**：按 `docs/SPEC-AWAY.md §10` 归 M6；当前 `AwayDiscovery` 只有同局域网 UDP 发现 + `--away-host` 兜底，没有切热点/恢复 Wi-Fi。
- **`--show-page away`/AwayPage/卡片/设置页**归 M5；QML 已可访问 `Away` 属性但目前没有页面绑定。
- **dist 未部署**：`build/release/Release/Tender.exe` 是最新（含 M3），`dist/Tender.exe` 仍是 M2 前构建且用户真实实例在跑；按用户硬规矩部署放在 M6/UI 收尾，部署前注意停旧进程/恢复 `Shell_TrayWnd`/clean env/核对 SHA（见 `skill://tender-shell-integration`）。
- **AwayService 未接 SystemStatus 热点协调**；M6 接 `setHotspotExternalBusy` 时注意 Nearby 已有连接。
- **API Key 目前仅有 DPAPI 存取/probe 脱敏**；真实 LLM 与「测试连接」在 M4/M5。探针/日志/transcript 始终不能出现 Key 明文。
- `AwayTools::search_files` 的 Everything 路径未拉起 Everything（与 EverythingSearch 的自动拉起不同），没有客户端时才走 fallback；M4/M5 若需「未安装 Everything」提示可在 UI 层补。
- 不要改 `routineServiceRecurrenceCompletionAndSnooze` 既有日期敏感失败（不属于 Away）。
