# Tender「附近」（原「离开一下」，Away）规格

> 2027-01-02 合并：原「离开一下」改名为「附近」，原「附近传输」并入同一页面。开始屏只剩一张「附近」卡片（内部 id 保留 `away`）；页面顶部同时有「附近传输」（`Nearby.enabled`，默认关）与「离开一下」（`Away.enabled`）开关；聊天框右侧「发送文件」按钮走附近传输服务（`NearbyTransferService`），文件以 `transfers` 卡片记录在会话消息里（接收完成时自动写入对方会话并通知）。旧 `nearby` 页面 id 重定向到同一页。文内下文仍用 Away 指信使协议与存储。
>
> 2027-01-02 晚 称谓调整（用户口径）：顶层功能/开关/设置/状态/对话框统一称「离开一下」（`Away.enabled` 开关：开启离开一下？、离开一下已开启 / 离开一下关闭、离开一下 API 地址/模型/API Key/测试连接/接收目录、离开一下与安全）；「信使」（`via=courier` 自动回复角色）保留为离开一下底下的名词：消息角色标签「我的信使 / 对方信使」、开启后的处理描述「由本机信使自动处理」、通知 appName「附近 · 对方信使」、调试页 `/m` 的 courier 标记等继续沿用「信使」。`AwayPage` 顶部说明文案同时精简为一句话。

- 日期：2026-12-21
- 状态：规格定稿，待实现
- 适用代码：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender`
- 相关文档：`docs/SPEC-NEARBY-TRANSFER.md`（认证/信任/断点续传的基础）、`docs/HANDOFF-AWAY.md`
- 相关技能：`tender-nearby-transfer-dev`、`tender-shell-integration`、`interag`、`tender-file-manager-takeover`
- 本文件定义行为、协议与边界；实现进度与踩坑写进 HANDOFF / 技能，不在这里堆日志。

---

## 1. 目标与已拍板决策

### 1.1 场景

两台装有 Tender 的 Windows 主机 A、B（不跨互联网、无云中继）：

1. A 在开始页打开「离开一下」（Away）开关，保持在线、等待已信任设备发来请求。
2. B 通过 Tender 的「离开一下」Agent 卡片向 A 发消息（自然语言请求，由 B 的最小 Agent 转成 `request`）。
3. A 端最小 Agent 根据 B 的请求自由操作本机文件并按需回传结果：
   - 查询：搜索 / 列目录 / 读文件 / 看属性；
   - 创建 / 修改：新建、写文件、追加、覆盖、移动、复制、重命名、建目录；
   - 删除：默认进回收站；
   - 传输文件：A→B 发送，B 收到后自动接收；B→A 发送时 A 也自动接收。
4. A 端每完成一次回话，就关闭这一轮 exchange 并写一条总结；对话在开始页卡片（完整记录在 `AwayPage`）查看。
5. A 关闭开关前一直保持离开状态（手动关才关；重启后恢复；锁屏不自动关闭）。

### 1.2 已拍板（不可在实现中自行推翻）

| 项 | 决策 |
|---|---|
| 功能范围 | **只做文件域**；不做日程/提醒读取 |
| 文件访问范围 | **全机可访问**（按 Tender 进程当前用户 ACL），**不设目录白名单** |
| Agent 能力 | 查询、创建、修改、删除、传输文件；不提供任意 shell / 进程 / 服务 / 注册表 / 桌面控制工具 |
| 接收文件 | 已信任对端发送后**自动接收**，不弹确认框 |
| 删除 | **默认回收站**；永久删除是显式可选参数 |
| 写前备份 | **默认开启**；覆盖/追加/截断/永久删除前先把旧文件复制到备份区 |
| 防乒乓 | **协议 + 代码硬限制**，不能只靠 prompt；见 §4.3 |
| 最小 Agent | 开始页卡片查看对话与总结；`AwayPage` 看完整记录并发消息；设置页负责 API 等配置 |
| 生命周期 | **手动关才关**；持久化 `away.enabled`；重启恢复；锁屏不关闭 |
| 网络 | **不跨互联网、无中继**：同一局域网直连或 Nearby 热点兜底（BLE 只做发现/控制） |
| 信任 | 只接受 `nearby.json` 里已信任设备（Nearby 首次 SAS 配对 + 公钥 pinning）；陌生设备一律拒绝 |
| 凭证 | API Key 用 DPAPI 保存；不写进 `config.ini`、日志、transcript、探针输出 |

### 1.3 非目标（v1 明确不做）

- 公网中继、云同步、手机端、跨互联网控制。
- 日程/提醒/状态读写（`RoutineService`/`StateService` 不接入 Agent）。
- 任意命令执行、进程管理、注册表/服务操作、屏幕/键鼠控制（不是桌控工具）。
- 目录整体打包传输（v1 传输以文件为单位；Agent 可列目录后逐文件发送）。
- 自动过期/定时关闭（只手动关）。
- 提权运行（不弹 UAC、不以管理员权限执行工具）。

---

## 2. 角色、信任与权限

### 2.1 角色

- **A = Away 主机 / 执行方（executor）**：打开「离开一下」后启动常驻监听与发现；其 Agent 在收到 `request` 后执行文件操作。
- **B = 请求方（requester）**：在自己的 Tender 里选已信任对端 A，输入消息；B 的最小 Agent 把用户意图整理成 `request` 发给 A，拿到最终 `result` 后关闭本端 exchange 并写总结。
- 两端共用一套最小 Agent 与文件工具；按角色提供工具子集（见 §5.2）。

### 2.2 信任前提

- 复用 Nearby 的长期 ECDSA P-256 身份、DPAPI 私钥与 `nearby.json` 信任列表（`NearbyStore`）。
- 首次配对走 Nearby 的 6 位 SAS 人工确认；信任后公钥固定，`deviceId` 相同但公钥变化必须拒绝（现有 `NearbyStore::isTrusted` 语义）。
- **Away 期间不弹 SAS 确认**：握手后只接受 `trusted` 对端；未知设备或不匹配公钥直接断开并写审计，不进入任何 JSON 处理。
- 打开 Away 开关前必须至少有一个已信任设备，且 API 配置完整；不足时 UI 阻止开启并说明原因。
- 明确的安全提示文案（开始页卡片/AwayPage/设置页均可见）：**「离开一下开启后，已信任设备可以读写、删除本机文件」**。

### 2.3 权限边界（如实说明）

- 工具在 Tender 进程内以**当前用户令牌**执行；能访问的是当前用户可访问的全机路径；`Program Files`、`System32` 等 ACL 只读对象在写/删时返回明确错误，不自动提权。
- 「全机可访问」= 不设应用层白名单，不是绕过 Windows ACL。
- 锁屏/铜雀遮罩：开启 Away 需要在解锁状态操作；**开启后锁屏不关闭 Away**（离开场景的常态），只有手动关闭或退出 Tender（退出后下次启动若 `away.enabled=true` 自动恢复）才停。
- 退出 Tender 前同步关闭监听、取消活跃 exchange、恢复热点/Wi-Fi、释放电源请求；重启时先恢复遗留热点快照，再按 `away.enabled` 恢复监听。

---

## 3. 网络与链路

### 3.1 拓扑

- 不跨互联网、不依赖云中继；只允许：
  1. **同局域网直连（首选）**：A 常驻监听；B 通过 UDP 广播发现 A 后 TCP 直连；不切 Wi-Fi、不开热点。
  2. **Nearby 热点兜底**：双方不在同一局域网时，A 在 Away 期间保持 `Tender-<token>` 热点（复用 `HotspotController` + `NearbyDiscovery` 扫描/入网/BLE 广播），B 扫描并加入后连接网关 `192.168.137.1`；B 传输期间保持连接，完成后可恢复原 Wi-Fi；A 的热点在关闭 Away 前不自动恢复。
- 不使用互联网地址、不做 NAT 穿透、不做公网中继。
- 说明：**LLM API 请求会走设置页配置的端点**（可能经互联网；若要求完全离线可填本地 OpenAI 兼容端点）。「不跨互联网」约束的是 A↔B 设备链路，不是模型端点。

### 3.2 端口

- Away 专用 TCP 端口：**47656**（控制 + 双向文件传输，单连接复用）。
- Away UDP 发现端口：**47657**（局域网广播/应答）。
- 现有 Nearby TCP `47654` 保持不变；Away 不复用 `NearbyTransferService::startSend` 那套「扫描入网 + 发送 + 恢复 Wi-Fi」流程（会拆掉常驻链路），只在热点/BLE 发现层复用 `NearbyDiscovery`/`HotspotController`。
- 启动时检查端口占用，明确报错；防火墙首次拦截时提示允许专用网络。

### 3.3 同局域网发现（AwayDiscovery）

- A 在 TCP `0.0.0.0:47656` 监听，并在 UDP `47657` 应答发现查询。
- B 向 `255.255.255.255:47657`（及各网卡子网广播地址）发：
  `{"type":"away-find","v":1,"deviceId":"<B>","nonce":"<随机>"}`
- A 回单播：
  `{"type":"away-here","v":1,"deviceId":"<A>","name":"<A 设备名>","tcpPort":47656}`
- 发现数据只是提示，不构成认证；随后必须走 §4.1 握手与 trusted 校验。收到伪造应答只会导致连接后握手失败/被拒。
- 找不到 A 时，B 可按 Nearby 热点扫描流程寻找 `Tender-*`（若 A 已启用热点兜底）。

### 3.4 热点兜底与崩溃恢复

- A 开启 Away 且需要热点兜底时（设置 `away.hotspotFallback=true` 或 CLI `--away-hotspot`），复用 `HotspotController` 的热点快照/备份/恢复：备份写入 `nearby-hotspot-backup.json`（`active:true`），关闭 Away/退出/出错时恢复原 SSID、口令、开关状态并删备份。
- 与 `NearbyTransferService` 协调：同一时刻只允许一个模块占用/改写热点；Away 活跃期间通过 `SystemStatus::setHotspotExternalBusy` 等既有协调点阻止 Nearby 同时启停热点；启动顺序必须是「先恢复遗留备份，再进入 Away 监听」。
- BLE 可选：A 可复用现有 BLE 广播/扫描作发现增强；BLE 不传文件内容。

### 3.5 按 exchange 的连接模型

- A 常驻监听；**每次 exchange 由 B 拨号建立一条 TCP 连接**，握手成功后在该连接上双向承载：
  - 控制 JSON（`request`/`progress`/`result`/`error` 及文件控制消息）；
  - 双向 `DATA` 文件分块（`MessageType::Data`）。
- 不要求 B 端常驻监听；A 要向 B 发文件时，直接复用本次 exchange 的已认证连接反向发送 `offer`。
- exchange 关闭（收到 final `result`/`error`、被手动取消、连接断开、超时）后连接可关闭；下次请求重新握手连接（每会话新临时 ECDH 密钥）。
- B 端发起请求后若 A 不可达：明确报错，不无限重试；单次请求可自动重连 1 次。
- 传输中连接断开：保留 `.tender-part`；本轮 exchange 标 `interrupted/failed` 并写总结；重新发起的同名文件 offer 可按现有续传语义从偏移继续（沿用 `.tender-part` 校验规则）。

---

## 4. 协议（AwaySession v1）

> 复用 `NearbyCrypto`（ECDSA/ECDH/HKDF/AES-256-GCM/DPAPI/流式 SHA-256/Base32）与 `NearbyTransport` 的握手、`FrameCodec`、分块/续传/命名逻辑；避免复制一套密码学实现。可把 `performHandshake`/`FrameCodec` 等内部 helper 抽成共享模块，但不要破坏 Nearby 现有协议与测试。

### 4.1 握手与加密

- 连接建立后直接复用 Nearby 握手：`HELLO`（设备 ID/名/临时 ECDH 公钥/nonce/签名）→ 双方 ECDSA 验签 → ECDH + HKDF →（trusted 可跳过 SAS UI，自动确认）→ `confirm`。
- 仅当 `trusted == true` 且公钥匹配时才允许进入 `AwaySession`；否则发送一次可选 `error{code:"untrusted"}` 后断开。
- 握手后所有帧均为 AES-256-GCM（每方向独立 key、计数器 nonce、AAD 含方向与类型），帧结构沿用 Nearby：`u32be length | 12B nonce | ciphertext+tag`；`MessageType::Json=0x01` / `Data=0x02`。
- 控制 JSON 帧上限 64 KiB；DATA 分块 4 MiB（沿用 `NearbyProtocol` 常量）；长度上限 8 MiB；畸形/超限/解密失败立即断开并审计。

### 4.2 消息信封

所有控制 JSON 共用外层信封：

```json
{
  "v": 1,
  "type": "request|progress|result|error|offer|accept|reject|resume|chunkAck|done|complete|cancel|ack",
  "exchangeId": "16 hex chars",
  "msgId": "16 hex chars",
  "seq": 1,
  "hop": 1,
  "maxHops": 3,
  "turnsLeft": 1,
  "deadlineMs": 1766300000000,
  "replyExpected": true,
  "final": false,
  "body": {}
}
```

- `request`（B→A）：`body.text` 为用户/请求方 Agent 的自然语言请求（必填）；`body.ops` 可选结构化提示（供测试/AI 参考）。`replyExpected=true, final=false`；开启一个新 exchange。
- `progress`（双向）：执行/传输状态更新，`replyExpected=false, final=false`；**不触发任何回复或新 turn**。
- `result`（A→B）：`body {ok, reply, ops:[{op,path,ok,error?}], transfers:[...], needInput?, summary?}`；`final=true, replyExpected=false`；终结本轮。
- `error`（任一方）：`body {code, message, retryable}`；`final=true, replyExpected=false`；终结本轮。
- `offer/accept/reject/resume/chunkAck/done/complete/cancel`：文件传输控制，沿用 Nearby 语义，但允许双向（offer 的发送方即文件发送方）；这些消息永不触发 Agent turn。
- `ack`：可选传输确认，永不触发回复。
- `summary` **不走网络**：双方在 exchange 关闭时各自本地生成并落盘（§5.4）。

### 4.3 防乒乓硬规则（核心）

1. **只有 `request` 能触发 Agent 回合**。`result`/`error`/`progress`/`ack` 及文件传输消息都不能让对端自动再起一轮；收到后不得自动发送任何 `request` 或回复。
2. **单轮结构固定**：`request` → 若干 `progress` → **恰好一条终局 `result` 或 `error`**。A 执行方**不反问**；缺参数时在 `result{ok:false, needInput:"..."}` 里说明，必须由 B 的用户发起新的 `request`（新 exchange 或明确续问），B 的 Agent 不得自动续发。
3. **预算硬限制（代码强制执行，可配常量）：**
   - `maxHops = 3`：`hop > maxHops` 直接丢弃并记审计；
   - 每个 exchange：仅允许 1 个 `request`、1 个终局 `result/error`；任何在终局后到达的消息一律丢弃；
   - 重复 `msgId` 去重（已处理集合）；`deadlineMs` 过期丢弃并关闭；
   - 单 exchange 控制消息（不含文件帧）≤ 64 条、`progress` ≤ 50 条；
   - 单 exchange 墙钟上限默认 10 分钟；LLM 单次调用超时 60s；
   - 单 exchange LLM 工具循环不设轮数 / 工具调用次数 / 重复调用上限，仅受墙钟上限约束（工具执行结果逐条作为卡片记录到消息与 `chat` 信封）；
   - 每 peer 限流：每分钟 ≤ 6 个新 exchange、≤ 30 条控制消息；并发 exchange 每 peer ≤ 1；
   - 文件：单 exchange ≤ 100 个文件 offer；单文件大小受磁盘/FAT32 检查约束（沿用 Nearby）。
4. 违反预算/协议：能回则回**一条**终局 `error{code:"budget_exhausted"|"protocol_violation"}`，随后关闭连接，不再等待/回应。
5. 验收必须包含「坏 Agent」测试：构造两端都"每条消息都要求回复"的假 LLM/假 Agent，协议仍必须在硬限制内终止，且终局后无任何新增消息；只测听话模型不算通过。

### 4.4 文件传输（双向、自动接收）

- 文件控制消息与帧复用 Nearby 语义：`offer {files:[{id,name,size,mtimeMs}], totalBytes}` → `accept {files:[id...]}` / `reject {reason}` → 每文件 `resume {fileId, offset}` → DATA 分块（4 MiB、窗口 4、30s ACK 超时、最多重传 3 次）→ `chunkAck` → `done {fileId, sha256}` → `complete {fileId, ok, error?}`；`cancel` 可随时终止。
- `fileId` 在 exchange 内全局唯一（两端分配时避免冲突，例如发送方侧带一位方向位/随机 64 位）；`offer` 中说明发送方角色。
- **自动接收**：对端为 trusted 且 session 已认证时，收到 `offer` **直接接受全部文件**（无确认弹窗）；先检查磁盘空间与 FAT32 4 GiB 限制，不满足则 `reject` 并在结果/审计说明。同名文件用 keep-both（`FileTransferService::keepBothName`），**绝不自动覆盖已有文件**。
- **落盘位置**：`Settings::awayReceiveDir()`（默认 `%USERPROFILE%\Downloads\TenderAway`，可用设置页目录选择器修改）；文件名只取 basename 并走 `NearbyProtocol::sanitizeFileName`；临时 `.tender-part` + SHA-256 校验 + 原子改名沿用 Nearby。
- **A 发文件给 B**：由 A 的 Agent 在 exchange 中调用 `send_files` 工具触发 `offer`；B 端自动接受并展示进度；文件完成后结果写入 `result`。
- **B 发文件给 A**：B 的 Agent 可在 `request` 前/同时发 `offer`（同一连接），A 自动接受落盘到 `awayReceiveDir`，并把落盘路径写入审计与 `result` 上下文。
- 接收的每个文件都要写审计（来源 peer、文件名、大小、sha256、落盘路径、状态）。

---

## 5. Agent、文件工具与总结

### 5.1 最小 AgentCore

- 调用 OpenAI 兼容的 `POST <apiUrl>`（`messages` + `tools`，`tool_calls` 循环），支持流式或非流式（v1 非流式即可，超时 60s）。
- 设置页配置：`away.apiUrl`、`away.model`、API Key（DPAPI）。地址/模型为空或 Key 未配置时，卡片/页面明确提示「未配置 API」，Away 开关不可开启（或开启会立即报错并保持关闭）。
- 两个角色共用核心：
  - **Executor（A）**：系统提示词固定（文件操作执行者；只能通过工具行动；不执行 shell；不反问，把缺信息写进 `result.needInput`；每次操作后如实汇报路径与结果）。
  - **Requester（B）**：系统提示词把用户意图整理成一个 `request.text`（一次用户发言最多调用一次远端 `ask_peer`），收到 `result` 后向用户解释并收尾；不自动追问 A。
- LLM 调用失败/超时/429/5xx：最多重试 1 次（指数退避 ≤ 2s），仍失败则生成终局 `error{code:"llm_failed"}`；不无限重试。
- 对话消息与工具结果不打印 API Key；请求头 `Authorization: Bearer <key>`；日志只记 endpoint/model/状态码/耗时。
- 可配置 `away.systemPrompt`（可选附加，不覆盖安全与协议约束）——若实现成本高可后续再加；v1 至少内置固定提示词。

### 5.2 文件工具（v1 全集）

工具在 worker 线程执行，返回 JSON `{ok, ...}` 或 `{ok:false, code, message}`。路径支持绝对路径、`%ENV%` 展开、`~`/相对路径按用户主目录解析、`\\?\` 长路径；不做任何目录白名单。

| 工具 | 参数 | 行为 |
|---|---|---|
| `search_files` | `query`, `limit`(≤100) | 优先 `EverythingSearch`（Everything 客户端 IPC，带超时）；不可用时回退到有界目录遍历（受时间/深度上限保护，超时返回部分结果+`truncated`） |
| `list_directory` | `path` | 列目录项（名称、类型、大小、mtime；不递归） |
| `stat_path` | `path` | 类型、大小、时间、只读/隐藏等属性、是否存在 |
| `read_file` | `path`, `offset`, `maxBytes`(≤64 KiB) | 文本按 UTF-8 返回（非法字节替换）；二进制返回 base64；`.docx` 用 QZipReader 解包 `word/document.xml` 提取正文纯文本（每段一行、保留制表/换行、跳过已删除文本与域代码；返回 `format:"docx"`、`size`=提取文本 UTF-8 字节数、`sourceSize`=原文件大小，再按 `offset`/`maxBytes` 切片；不是有效 docx 报 `invalid_docx`）；返回 `truncated` |
| `write_file` | `path`, `content`, `encoding`(utf8/base64), `mode`(create/overwrite/append) | 默认 `create`（目标存在则报 `exists`）；`overwrite`/`append` 前必须写前备份；先写同目录临时文件再原子替换（append 直接追加但先备份）；自动创建父目录可选 `createParents` |
| `create_directory` | `path` | 递归建目录（已有则成功/无操作） |
| `move_path` | `src`, `dst`, `overwrite`(默认 false) | 同卷移动/跨卷复制后删源；目标存在且 `overwrite=false` 报 `exists`；覆盖前备份目标 |
| `copy_path` | `src`, `dst`, `overwrite`(默认 false) | 文件或目录复制；规则同上 |
| `rename_path` | `path`, `newName` | 同目录改名；目标存在则报 `exists` |
| `delete_path` | `path`, `permanent`(默认 false) | 默认走**回收站**（`IFileOperation`，`FOF_ALLOWUNDO`）；`permanent=true` 先备份再永久删除；目录同样适用；不存在的路径报 `not_found` |
| `send_files` | `paths:[...]` | 在当前 exchange 内向对端发送文件（仅文件；目录返回 `is_directory`，请先列举后逐文件发）；走 §4.4；对端自动接收 |
| `ask_peer` | `peer`, `text` | 仅 requester 可用；每用户轮最多 1 次；建立/复用一个 exchange 发 `request` 并等待终局 |

- 工具调用参数由 LLM 产出，但**所有路径/操作先做存在性、类型、权限校验**；失败如实返回，不吞错。
- 不提供：执行程序、shell、WMI、注册表、服务、进程结束、屏幕/输入控制。
- 大文件读取/写入走流式，避免一次性加载（读工具本身限 64 KiB）。

### 5.3 写前备份（默认开启）

- 设置 `away.backupBeforeWrite` 默认 `true`；可在设置页关闭，但默认与验收按开启。
- 触发时刻：`write_file` 的 `overwrite`/`append`、`move_path`/`copy_path` 覆盖已有目标、`rename_path` 覆盖（不允许则无需）、`delete_path(permanent=true)` 永久删除前。
- 备份位置：`<configDir>/away-backup/<yyyyMMdd-HHmmss>/`（`configDir` 由 `Settings::configDir()` 决定，支持 `TENDER_CONFIG_DIR` 隔离）；每个备份附 manifest JSON：`{ts, exchangeId, op, originalPath, backupPath, size}`。保留原文件名/扩展名，重名加序号。
- 失败即中止：备份失败/磁盘不足时**不执行**覆盖/追加/永久删除，返回 `backup_failed`。
- 保留策略：默认保留最近 7 天且总量上限 2 GiB（启动时/写入后清理最旧的备份）；清理记录写审计。
- 回收站删除不重复做备份（回收站本身可恢复）；`permanent=true` 必须备份。

### 5.4 每次回话关闭写总结

- exchange 在收到终局 `result`/`error`、被取消、连接断开、超时或进程重启恢复时立即**关闭**：
  1. 若仍有未完成状态，标 `status=interrupted` 并生成错误总结；
  2. 生成本地 `summary`：
     - 优先一次**无工具**的轻量 LLM 摘要（system：一句话概括本轮请求与结果，≤120 字；timeout 20s；最多 1 次；不参与乒乓，不算 exchange 回合）；
     - 失败/无 API 时回退确定性模板：`对方 · 状态 · 执行 N 项操作（path…）· 发送/接收 M 个文件（名字）`；
  3. 写入 transcript，状态置 `closed`；此后该 `exchangeId` 不再接受任何消息（迟到帧丢弃并审计）。
- 两端各自在本机关闭并写自己的 summary（A 侧重执行结果与文件动作；B 侧重请求与收到的答复/文件）。
- 开始页卡片展示最近已关闭 exchange 的 summary；完整消息/操作/传输明细在 `AwayPage` 查看。

### 5.5 存储与隐私

- `<configDir>/away.json`（v1，未知字段尽量保留，损坏移为 `away.json.bak-<ts>` 重建）：

```json
{
  "v": 1,
  "apiKeyProtected": "<base64 DPAPI blob>",
  "exchanges": [
    {
      "id": "…",
      "peerDeviceId": "…",
      "peerName": "…",
      "role": "requester|executor",
      "createdAt": "ISO8601",
      "closedAt": "ISO8601",
      "status": "open|closed|failed|interrupted|aborted",
      "summary": "…",
      "requestText": "…",
      "replyText": "…",
      "messages": [ { "msgId": "…", "type": "…", "at": "…", "text": "…", "final": false } ],
      "actions": [ { "op": "…", "path": "…", "backupPath": "…", "ok": true, "error": "…" } ],
      "transfers": [ { "direction": "in|out", "name": "…", "size": 0, "sha256": "…", "path": "…", "status": "…" } ]
    }
  ]
}
```

- 保留最近 200 个 exchange（超出淘汰最旧；备份/审计不在此列）；单 exchange 消息数受 §4.3 上限约束。写入用临时文件 + 原子替换。
- `<configDir>/away-audit.jsonl`：追加式审计，每行一个 JSON：时间、peer、exchangeId、op、路径、结果、字节数、错误。**不记录 API Key、不记录文件正文**。
- API Key 仅存 `away.json` 的 `apiKeyProtected`（DPAPI user scope，描述串 `TenderAwayApiKey`；可在 `NearbyCrypto` 增加通用 protect/unprotect 或独立 helper，不改变现有 Nearby 行为）。
- 探针/日志/README/测试输出不得出现真实 API Key；API URL 可显示；transcript 含路径与请求文本，仅本机保存。
- 设置页提供「清空对话记录」（清空 exchange 列表，不影响审计与备份/文件）；备份区与审计不随清空删除。

---

## 6. UI 与设置

### 6.1 开始页卡片 `away`

- 加入 `start.cardOrder` / `start.cardLayout` 白名单与默认顺序（同时改 `Settings.cpp` 的 `normalizeStartCardOrder`、`normalizeStartCardLayout`，`StartScreen.qml` 的 `defaults` 与 `cardWidth` 分支，以及 `tests/test_core.cpp` 中针对默认顺序/布局的既有断言——Nearby 当时同步了 3 处）。
- 卡片内容（参考 `nearbyCard` 尺寸/拖拽/悬停/封面打开实现）：
  - 标题「离开一下」；副标题显示状态：
    - 未配置 API：`未配置 API · 去设置`（点击跳设置页）；
    - 已关闭：`已关闭 · 点击查看对话`；
    - 已开启且空闲：`已开启 · 等待已信任设备`；
    - 有活跃 exchange：`处理中 · <peer> · <阶段>`；
    - 未配置信任设备：`需要先配对信任设备`（引导到附近传输页/设置）。
  - **离开一下开关**：卡片内独立点击区（不触发拖拽、不触发打开页面；注意 `preventStealing` 与点击事件隔离），开启前检查：有 API 配置 + 至少一个已信任设备；开启时弹出一次明确警告确认（已信任设备可读写删除本机文件），关闭直接执行。开启/关闭写 `away.enabled`。
  - **对话在这里查看**：卡片主体显示最近 3 条**已关闭 exchange 的 summary**（peer 名 + 一句话总结 + 时间 + 角色/状态图标；新完成的置顶并显示未读点）；当前活跃 exchange 显示进度状态；无记录显示空态说明。
  - 卡片点击（非开关区域）→ `openPageFromCover("away", …)` 打开 `AwayPage`。
  - 有新的已关闭 exchange 且开始页不可见时可发通知（可选，复用现有通知/红点机制；不要新增铃声体系）。
- 卡片需随 `start.cardLayout` 自由摆放与拖拽排序，行为与 `nearbyCard` 一致（含 `naturalWidth/fittedWidth`、`visualSlotX/Y`、`dragId` 等）。

### 6.2 `qml/pages/AwayPage.qml`

- 路由：`PageWindow.qml` 的 `pageSource` 增加 `"away"` → `"pages/AwayPage.qml"`；`main.cpp` `--show-page` 合法性列表加入 `away`；`CMakeLists.txt` 的 `QML_FILES` 加入 `qml/pages/AwayPage.qml`。
- 页面内容（三级子页 + 应用内滑动转场，参照 `PageWindow` 的双 Loader 160ms bellEase 滑动淡入淡出；PageWindow 的 Esc 快捷键对 `away` 让位，由 AwayPage 自己按层级后退）：
  - **主页（信任设备）**：
    - `PageHeader`：标题「离开一下」（无副标题）；
    - 状态区：开关（与卡片一致，可在此关闭；开启时显示醒目警告条「已信任设备可读写删除本机文件」；关闭开关即取消所有活跃 exchange 并断开，不再单独提供「断开 / 急停」按钮）；
    - 信任设备列表：每台设备一行（名称、deviceId、会话数、最近一次会话时间与总结、未读红点与「N 条新回复」）；点击进入该设备的历史会话页。历史里不再信任的设备单独列在末尾（「仅历史」），只能查看；
    - 无信任设备时给出前往「附近传输」配对的按钮与引导。
  - **子页 1（某设备的历史会话）**：
    - `PageHeader`：设备名 + deviceId/会话数，返回主页；
    - 历史会话列表（按时间倒序；方向、状态、时间、summary 预览；有新回复的会话行带红点与「新回复」）；点击进入该会话详情并标记已读；
    - 顶部「清空该设备会话」按钮（二次确认，调用 `Away.clearHistoryForPeer(peerId)`，只清该设备的 exchange 记录，不影响审计/备份/已接收文件）；
    - **底部固定输入区**：多行输入框（Ctrl+Enter 发送、单 Enter 换行）、发送/清空按钮、进度文案；错误横幅与「本地回复（未发送到对端）」提示卡显示在输入区上方。发送后停留在子页 1（不跳详情），回复到达后该会话行顶部出现红点；不可达/未配置 API/对端未开启时给明确中文错误；
  - **子页 2（会话详情）**：
    - `PageHeader`：设备名 + 方向/时间/状态，返回子页 1；
    - 用户请求 → Agent 进度/工具操作（路径+结果）→ 最终答复；文件传输（方向、文件名、大小、完成/失败、路径、SHA-256）；关闭后的 summary 置顶（「本轮已关闭 · 总结」）。
  - 未读语义：`AwayService` 记录未读 exchange id 集合，`exchanges()` 每条带 `unread` 布尔；`markExchangeRead(id)` 打开会话详情时清除单条未读，`markRead()` 清全部；开始页卡片 `Away.unread` 仍为未读会话总数。
- 视图风格沿用现有页面（`PageHeader`、Expressive token、卡片圆角、reducedMotion 支持），不新建设计体系；操作中状态通过 `Away` context property（`Q_PROPERTY`/`Q_INVOKABLE`）驱动。

### 6.3 设置页（API 等）

SettingsPage 增加「离开一下（Away）」区块（可放在扩展工具附近，与附近传输区分）：

| 控件 | 绑定/行为 |
|---|---|
| API 地址（单行输入） | `Away.apiUrl`（写 `away.apiUrl`，回车即保存，遵循本仓输入框习惯） |
| 模型（单行输入） | `Away.model`（写 `away.model`） |
| API Key（密码式单行输入，只显示掩码/占位；保存/清除） | 保存时 DPAPI 加密写入 `away.json`；界面永不回显明文；日志/探针永不输出 |
| 「测试连接」按钮（可选但推荐） | 用当前配置发一次最小 chat 请求（无工具、10s 超时），返回成功/错误文案；不打印 Key |
| 写前备份（ToggleRow，默认开） | `away.backupBeforeWrite` |
| 接收目录（当前路径 + 选择按钮） | `away.receiveDir`（默认 `%USERPROFILE%\Downloads\TenderAway`；可复用 `FilePickerService`/目录选择器） |
| 已信任设备管理 | 说明文字 + 跳转附近传输页（`App.openPage("nearby")`）；不重复实现信任列表 |
| 清空对话记录 | 二次确认后调用 `Away.clearHistory()` |

- 配置键（QSettings INI 的点为字面量，手写隔离配置时写 `away.enabled=true`，不要写节）：
  - `away.enabled`（bool，默认 `false`；仅手动关才清；重启恢复依据）
  - `away.apiUrl`（默认空）
  - `away.model`（默认空）
  - `away.backupBeforeWrite`（bool，默认 `true`）
  - `away.receiveDir`（默认空 → 计算默认 `%USERPROFILE%\Downloads\TenderAway`）
  - `away.lastPeerId`（上次选择的对端，默认空）
  - `away.hotspotFallback`（bool，默认 `false`：开启后 Away 监听期间由本机保持 `Tender-<token>` 移动热点兜底；关闭 Away/退出/出错时恢复原热点与状态；同局域网直连仍可用）
- 说明文字需写明：设备链路只走局域网/热点不跨互联网；模型请求会发往上面填写的 API 端点（本地端点可完全离线）；开启后已信任设备可全机读写删文件。
- 离开一下开关本身以开始页卡片/AwayPage 为主；设置页只放配置项（与 Nearby「设置页只放开关、通讯在卡片/页面」的产品约定一致，但用户已点名卡片是 Agent 对话入口）。

---

## 7. 安全、风险与兜底

1. **信任边界 = 已信任设备**：B 被入侵或 B 的请求被诱导，等价于 A 的本机用户权限被控制（这是「全机访问 + 自动接收」的必然结果）。非限制性兜底：
   - 仅 trusted 设备可连；公钥 pinning，变更即拒；
   - 开启时明确警告 + 开始页/页面常显状态；手动关闭立即取消所有活跃 exchange 并断开；
   - 全量审计（操作、路径、结果、传输、来源 peer）；
   - 写前备份 + 默认回收站；永久删除显式且先备份；
   - 不自动提权；系统 ACL 错误如实返回。
2. **提示注入**：B 的请求文本与文件内容都可能不可信。工具白名单内不存在 shell/执行能力；但 Agent 仍可能被诱导执行删除/外传——只能靠审计 + 备份/回收站可恢复 + 信任管理降低损失，不能声称可完全防御。永久删除/覆盖高风险操作必须在审计中突出记录并在 `AwayPage` 可见。
3. **协议安全**：每会话新临时 ECDH、AES-GCM 双向独立 key；重放由计数器 nonce + msgId 去重 + deadline 限制；超长/畸形帧断开；每 peer 限流；trusted 校验在握手阶段完成。
4. **API Key**：DPAPI user scope；不在 `config.ini`/日志/transcript/探针/错误提示中出现；设置页只显示「已保存」或掩码；清空记录不影响 Key（Key 有单独清除按钮）。
5. **文件安全**：接收只落 basename 到 `awayReceiveDir`，同名 keep-both，不覆盖；`.tender-part` 原子落盘；磁盘空间/FAT32 限制沿用 Nearby；长路径与文件名净化复用 `NearbyProtocol`；写入用临时文件 + 替换，失败保留原件。
6. **生命周期**：手动关才关（`away.enabled` 持久化）；退出前清理监听/连接/热点恢复；崩溃后启动先恢复 `nearby-hotspot-backup.json` 再恢复 Away；锁屏不关闭；Away 期间持有 `SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED)` 防空闲睡眠（关闭时释放），合盖休眠属于系统行为，UI/文档如实说明。
7. **资源**：LLM 超时/预算、工具循环上限、每 peer 限流、备份保留上限、接收磁盘检查；UI 线程不做任何阻塞 IO/网络。

---

## 8. CLI 与探针（调试/双机验收）

沿用现有 `main.cpp` 选项风格；探针/无头模式在单实例守卫前后按既有模式处理（需要并存时用 `--allow-multiple --no-hook`）：

```text
--show-page away
--away-probe <out.json>                 # 输出状态 JSON：enabled/listening/activePeer/apiConfigured/model/trustedPeers/exchangeCount/lastSummary/backupDir/auditPath（绝不含 API Key）
--away-listen [--away-seconds N] [--away-dir <dir>] [--away-port N] [--away-fake-llm <script.json>] [--away-probe <out.json>] [--away-hotspot]
                                         # 无头执行端：监听 47656，接受已信任对端请求（需要已有信任列表/配置）；--away-fake-llm 用于自动化（不调真 API）；--away-hotspot 强制保持 Tender-XXXXXX 热点兜底
--away-request <deviceId|name> --away-text <text> [--away-host <ip>] [--away-seconds N] [--away-fake-llm <script.json>] [--away-probe <out.json>] [--away-hotspot]
                                         # 无头发起端：直接向目标发 request 并输出结果/传输列表；--away-host 可跳过发现用于同一台机器/回环调试；--away-hotspot 跳过局域网发现直接扫描/加入 Tender-* 热点（结束后恢复原 Wi-Fi）
```

- `--away-fake-llm` 脚本格式（测试用，生产 UI 永不启用）：JSON 数组按调用序号回放 `{content, tool_calls}`；或 `{"alwaysReply": true}` 模式（每次返回一个要求对方再回的消息）用于验证防乒乓硬限制必须在 N 轮内终止。
- JSON 输出不含 API Key；路径/文件名可输出用于验收。退出码 0 成功、非 0 失败（超时/未找到对端/协议拒绝/预算耗尽分别给不同非 0 或 JSON `code`）。
- scratch 运行：拷贝 `dist` → `C:/tmp/scratch/<task>/app/`，覆盖 `build/release/Release/Tender.exe`；`TENDER_CONFIG_DIR=C:/tmp/scratch/<task>/cfg` 隔离真实配置；GUI 日志加 `QT_FORCE_STDERR_LOGGING=1` 重定向文件。

---

## 9. 测试与验收

### 9.1 单元测试（`tests/test_core.cpp` / TenderTests，纯逻辑 + 本地回环，不依赖第二台机器）

1. **协议/信封/防乒乓（核心）**
   - 信封字段校验、超长/畸形/重复 `msgId`/过期 `deadline` 丢弃；
   - 只有 `request` 触发 turn：收到 `result`/`progress`/`ack`/文件帧不产生任何新消息；
   - 终局之后所有消息被忽略；
   - **坏 Agent 对打**：两端假 LLM 都返回「继续请求/继续回复」，在 `maxHops`/消息数/墙钟预算内终止，统计发出的控制消息不超过上限、终局后 0 条新增；
   - 单 exchange 预算（超 10 分钟墙钟 / 超 64 条消息）触发 `budget_exhausted` 且只发一条终局 error；工具轮数与重复调用不再设上限。
2. **文件工具**
   - 临时目录内：search（有/无 Everything 回退）/list/stat/read（文本、二进制 base64、截断、offset）；
   - create/write/overwrite/append（含父目录、UTF-8 中文、长路径、`%ENV%`/`~`）；覆盖/追加前备份生成且内容正确、备份失败中止（可注入只读/无效备份目录）；move/copy/rename 冲突与 `overwrite`；create_directory；
   - delete 默认回收站（验证调用/现状；可在真机验收再核回收站）与 permanent 备份；
   - 错误：不存在、是目录却当文件、权限拒绝（写 `C:\Windows\System32` 受保护文件）、非法路径、锁定文件。
3. **协议/传输回环**
   - 真实 `QTcpServer`/`QTcpSocket` + 本机 `AwaySession`：trusted 自动认证；untracked/公钥变化拒绝；`request→progress→result` 单轮；反向 `offer` 自动接收、多文件、0 字节、中文名、冲突 keep-both、SHA-256；断线保留 `.tender-part`；超预算/终局后消息被丢弃。
   - 复用现有 Nearby 握手/加密/分块测试，不回归。
4. **存储与总结**
   - `away.json` 往返、损坏备份重建、exchange 上限淘汰、未知字段保留（如适用）；
   - DPAPI API Key 往返与空/损坏处理；探针 JSON 不含 Key；
   - summary：LLM 失败回退确定性模板；exchange 关闭后再收到消息被丢弃；重启把 `open` 标 `interrupted` 并补总结。
5. **设置/卡片归一化**
   - `startCardOrder`/`startCardLayout` 白名单加入 `away`、去重/补全/旧配置兼容；同步既有默认顺序断言。

### 9.2 构建与测试命令

```bash
cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8
ctest --preset windows-msvc-release --output-on-failure
```

- 已知既有失败：`routineServiceRecurrenceCompletionAndSnooze`（日期写死 2026-12-20，日期敏感；不是本功能回归，不要顺手改）。
- 新单测必须全绿；TenderTests 已链接 `Qt6::Network`、`crypt32` 等，新增源文件加进 CMake 的 Tender/TenderTests 列表。
- 用户硬规矩：构建 + 测试通过后自动部署 `dist\Tender.exe`（先停旧实例 → 恢复 `Shell_TrayWnd` → 复制 exe → clean env → 启动 → 核对 pid/Responding/SHA256；详见 `tender-shell-integration` / `tender-file-manager-takeover`）。

### 9.3 双机验收（interAG 协调；完整清单）

| ID | 场景 | 通过标准 |
|---|---|---|
| AW-01 | 信任前提与未授权拒绝 | 仅已信任 A/B 能进入 Away 会话；陌生设备/公钥变化在握手阶段被拒，无 JSON 处理、有审计 |
| AW-02 | 单轮执行闭环 | B 用户消息 → B Agent 发一个 `request` → A 执行并回 `result` → 两端关闭 exchange 并写总结；开始页卡片出现该总结；终局后 10 分钟内双方无任何自动新增消息 |
| AW-03 | 防乒乓压测 | `--away-fake-llm {"alwaysReply":true}` 两端对打：按硬限制终止，wire 日志显示上限与终局后无消息 |
| AW-04 | 文件 CRUD/查询 | A 全机搜索、列目录、读文件；创建/修改/追加（核对写前备份与恢复）；移动/复制/重命名；删除（文件进回收站、永久删除有备份）；审计逐条对应 |
| AW-05 | 双向文件传输自动接收 | A→B 与 B→A 各发多文件（含 0 字节、中文名、同名冲突）：无确认弹窗自动落盘、keep-both、SHA-256 相等；B→A 落 `awayReceiveDir` |
| AW-06 | 大文件/断点续传 | ≥1 GiB 文件传输成功，SHA-256 相等；中途断线保留 `.tender-part`、同名重发续传（`resumedFrom > 0`），完成后无残留 |
| AW-07 | 生命周期 | 开启后锁屏不关闭；长时间空闲仍在线；重启 Tender 自动恢复监听并先恢复热点快照；只有手动关闭才停；关闭后端口释放、热点/Wi-Fi 恢复、电源请求释放 |
| AW-08 | 两种网络路径 | 同一局域网直连（不切 Wi-Fi/不开热点）可用；不同网时热点兜底可用，B 结束后可恢复原 Wi-Fi |
| AW-09 | 错误与边界 | 未配置 API/401/超时；对端离线/拒绝；写系统目录权限失败；磁盘满；文件被占用；长路径；均返回明确错误且不崩、不静默 |
| AW-10 | 卫生与 UI | 探针/日志/`config.ini`/transcript 无 API Key 明文；卡片（开/关/处理中/总结列表）与 AwayPage/设置页截图验收；清空对话记录可用；QML 无报错 |

### 9.4 Definition of Done

- 新单测全绿；`ctest` 除既有日期用例外全绿；
- AW-01..AW-10 双机通过并留日志（PC-B 不在线时先完成本地项，明确标注未验项）；
- 构建+测试后按用户规矩自动部署 dist；提交用 `commit.draft` 只收本功能行（工作区可能仍有 capture/voice 未提交改动，不要 revert/包含），推送走 SSH 443 并核对 `ls-remote` == `HEAD`；
- 文档：本 spec 与实现的字段/端口/限制一致；HANDOFF 更新实测数字与剩余项。

---

## 10. 里程碑（建议顺序）

| 阶段 | 内容 | 交付 |
|---|---|---|
| M0 | 读 spec/handoff/技能与现有 Nearby/文件服务代码；不改 capture 脏改动 | 基线可编译 |
| M1 | `AwayProtocol`（信封/限制/防乒乓）+ `AwayStore`/审计/备份 + 单测 | 协议单测全绿（含坏 Agent 测试） |
| M2 | `AwaySession` + `AwayDiscovery`/监听 + CLI `--away-listen/--away-request/--away-probe/--away-fake-llm` | 本机回环 + 双机单轮闭环；文件双向自动接收 |
| M3 | `AwayTools`（全部文件工具、备份、回收站、自动接收、审计） + 单测 | 工具单测全绿；双机 AW-04/05/06 |
| M4 | `AwayAgent`（LLM 客户端 + 工具循环 + 总结）接入 `AwayService`（QObject/worker） | AW-02/03/09 部分；真模型与 fake LLM 均可跑 |
| M5 | UI：开始页 `away` 卡片、`AwayPage`、设置页 API 区；卡片归一化与测试 | AW-10 截图；交互可用 |
| M6 | 生命周期/热点协调/电源/崩溃恢复/安全加固 + 双机 AW-01..10 + 自动部署/提交推送 | 全部验收通过 |

---

## 11. 实现提醒

- **不要用 `NearbyTransferService::startSend()` 在 Away 里发文件**：它会扫描/加入接收端热点并在结束后 `restoreWifi()`，会打断 A 的常驻热点/Wi-Fi；Away 的发送走同连接 `AwaySession` 的 `offer`/DATA。
- Away 用独立 TCP 47656 / UDP 47657，避免和 Nearby `47654` 监听冲突；`NearbyTransferService` 的单 worker/`m_active`/5 分钟超时/收完即退出都不适用于 Away。
- 复用 `NearbyCrypto`、`NearbyStore`、`NearbyTransport` 的握手与帧 helper、`ChunkWindow`、`sanitizeFileName`、`keepBothName`；不要复制第二套 ECDH/AES/DPAPI 实现。若需抽 helper，保持 Nearby 测试全绿。
- 热点恢复：Away 与 Nearby 共用 `HotspotController` 与 `nearby-hotspot-backup.json` 的单一所有权；启动顺序先恢复备份再起 Away；`SystemStatus::setHotspotExternalBusy` 协调；不要留下无主备份。强杀恢复要实测。
- 所有阻塞（WinRT、TCP、文件 IO、LLM HTTP）放 worker 线程；`QNetworkAccessManager` 在所属线程创建；QML 仅接收 queued 信号/属性。参考 `NearbyTransferService` 的 GUI 线程 facade 模式。
- 回收站不要直接调用 `FileTransferService::enqueueDelete`（GUI 异步队列）当 worker 工具；在 `AwayTools` 写同步 helper（`IFileOperation` + `FOF_ALLOWUNDO`，注意 COM STA 初始化），语义与 `FileTransferService` 保持一致（系统目录拒绝策略不适用于全机访问，只按 ACL 结果报错）。
- `EverythingSearch` 依赖 Everything 客户端在运行；不可用时给明确回退/降级行为与超时，别卡死。
- 开始页卡片接线点多：`Settings.cpp` 两个 normalize 白名单 + `StartScreen.qml` `defaults`/`cardWidth`/卡片块 + `tests/test_core.cpp` 默认顺序断言（Nearby 当时 3 处）；卡片内开关点击区与拖拽/打开页面的 `MouseArea` 冲突要隔离。
- `QSettings` INI 点字面量；DPAPI 用独立描述串；探针/日志/测试绝不输出 API Key；测试隔离 `TENDER_CONFIG_DIR`。
- 防乒乓一定要有「双方都故意不停回」的自动化测试；`summary` 生成是关闭 exchange 的一步，不是新一轮对话。

---

## 12. 增补（2026-12-31 晚）：离开一下 = 聊天工具 + 可选信使（2026-12-31 拍板）

- **定位**：离开一下是已信任设备之间的聊天工具（类似 Fungi 好友留言）；`away.enabled` 不再是整块功能的开关，而是**信使（courier）开关**（可选）。无论对方是否开启信使，消息都能收发并被存储。
- **消息通道常开**：Tender 运行期间自动监听 TCP 47656 / UDP 47657（仅接受已信任设备），不需要 API 配置、不需要用户打开任何开关；`setEnabled` 只切换信使并做校验（锁定/信任设备/API）。
- **发送 = 人类消息直投**：页 2 底部输入框发送（Ctrl+Enter）；不走 LLM、不需要 API。发送后本地立即写入会话（status `sending`），由后台 chat worker 通过 UDP 发现 + TCP 47656 `chat` 信封（可带文件 offer）投递，收到对端 `ack` 后置 `delivered`；失败置 `failed`（不自动重试，避免周期性发现开销）；聊天页气泡显示「未送达」+「重试」按钮，由用户点击 `Away.retryMessage(sessionId, messageId)` 手动重发（状态回 `sending` 并发起一次投递）。上次运行残留的 `sending` 消息在启动时转为 `failed` 等用户手动重试。不引入中继/服务器（跨网/对方离线时保持未送达）。
- **数据模型**：`away.json` 新增 `sessions` 数组（`AwayChatSession`: id/peerDeviceId/peerName/createdAt/updatedAt/messages[]；`AwayChatMessage`: id(16-hex，同时是信封 msgId，用于幂等去重)/sender(`me`|`peer`，本地视角)/via(`human`|`courier`)/text/at/status/unread/actions/transfers/extra）。旧 `exchanges` 保留兼容。
- **协议**：`AwayProtocol::MessageKind::Chat`（"chat"，replyExpected=false、final=false；body: sessionId/sessionCreatedAt/via/text，可选 `reasoning` 思维链与 `actions` 工具调用卡片数组）；`AwaySession::runChatSend` 握手→可选 `sendFiles`→chat→等待 `ack`（信封上限 64 KiB：超限时先丢最旧工具卡片、再收缩/丢弃思维链）；`AwaySession::runExecutor` 识别首个 `chat` 信封：暂存 `outcome.chatReceived/chat`、回 `ack`、不调用 request handler。发送端以 msgId 去重（重试同一 msgId），接收端按会话+消息 id 幂等落盘。
- **信使（可选）**：接收端监听线程落盘一条新的 `via=human` 对端消息后，若 `away.enabled=true` 且 API 配置完整，把任务放入聊天 worker 的 courier 队列；worker 取该会话截至该消息的历史（新会话只有这一条，形成零上下文；已有会话带本会话上文，`AwayAgent::handleChat` 限制最近 20 条/单条 2000 字/总计 12000 字；本地消息=assistant，对端=user），跑同一个工具循环（不设轮数/次数/重复上限，仅墙钟预算 10 分钟不变；每次工具调用记录名称/参数/结果/耗时，模型返回的 `reasoning_content`/`reasoning` 一并记录），回复作为 `via=courier` 的 `sender=me` 消息写回同一会话并经反向 chat 连接投递给对端（含 `reasoning` 与 `actions`）；文件发送工具在 courier 模式下由 `AwayToolContext::queueSendFiles` 收集，随 courier 回复以 offer/DATA 附带。`via=courier` 消息永不触发对方信使（防乒乓）。打开信使时不补跑旧的未读消息。
- **未读**：对端消息落盘 `unread=true`；会话详情页打开/停留在该会话时调用 `markSessionRead(sessionId)`（`onSessionsChanged` 也会补标），页 1/主页按会话 `unreadCount` 亮红点；`Away.unread` 为未读消息总数。
- **来信通知**：监听线程落盘新的对端消息后发 `AwayService::peerMessageReceived`（queued 到 GUI 线程），`ShellController` 在通知 Toast 插入一张 `kind="away"` 卡片（每会话一张，新消息覆盖旧卡片；5s 自动收起；点卡片调 `activateAwayNotification(key)`：移除卡片 → `openPage("away")` + `Away.requestOpenSession(sessionId, peerDeviceId)`，`AwayPage` 消费 `openRequest` 直接跳到该会话的聊天详情页并标已读；点「忽略」只收起卡片）。正在查看该会话（AwayPage 位于 detail 且 `selectedSessionId` 匹配）时不弹通知。通知铃声复用 `SoundService::Kind::Reminder`（受 `sound.enabled` 控制）。
- **UI（三级）**：
  - 主页：状态卡（右上是「信使」开关，关闭时仍显示「仅聊天 · 可接收消息」）+ 信任设备列表（未读红点/N 条新消息/会话数/最近消息预览）。
  - 页 1（某设备）：顶部工具栏左侧「会话」、右侧**「新建会话」**（主按钮，非底部）+「清空该设备会话」（只清该设备 sessions + 旧 exchanges）；会话列表按 updatedAt 倒序；页 1 没有输入框。
  - 页 2（会话）：消息气泡流（我/我的信使在右，对方/对方信使在左；显示时间、我方的发送中/已送达/未送达将自动重试；信使消息在气泡内依次展示可折叠的「思维链」、每个工具调用一张卡片（工具名/成功失败/耗时/参数/结果/路径/写前备份）、回复正文与文件传输）；**唯一输入框在页 2 底部**。点击「新建会话」进入空草稿页（selectedSessionId 为空），首条消息发送时由 `Away.sendMessage(peerId, "", text)` 创建会话并返回新 id；已有会话继续发送传当前 sessionId；发送后留在页 2。Esc/返回逐级后退，切页沿用双 Loader 160ms bellEase 滑动转场。
- **服务接口**：`sessions` QVariantList 属性 + `sessionsChanged` 信号；`sendMessage(peerDeviceId, sessionId, text) -> QString`、`markSessionRead(sessionId)`、`clearSessionsForPeer(peerId)`；`clearHistory()` 同时清 exchanges 与 sessions；`away.json` 跨线程读改写统一经 `awayFileMutex()`；`AwayService` 私有的 chat worker 线程负责 courier 队列与按任务触发的单次投递（`sendMessage`/`retryMessage` 入队）。
- **测试**：`tests/test_core.cpp::awayChatLoopback`（握手 + chat 信封 + 附件 offer/DATA + ack + handler 不被调用）。

## 13. 增补（2027-01-02）：信使对端流式（chatDelta + chatStream 能力协商）

- **能力协商**：握手后的加密 `confirm` 可选字段 `caps: ["chatStream"]`（旧端忽略未知字段；双方都发送）。仅当对端声明 `chatStream` 时才发送 `chatDelta`；未声明的对端自动回退为「仅终稿」（`runChatStreamSend` 直接失败，错误码 `peer_no_stream`，不发送任何 delta）。
- **协议**：新增 `AwayProtocol::MessageKind::ChatDelta`（"chatDelta"，replyExpected=false、final=false；body: `sessionId`(16hex)、`messageId`(16hex，终稿回复 id)、`via`(可选，默认 courier)、可选 `textDelta`/`reasoningDelta`(增量追加字符串)、`textReset`/`reasoningReset`(bool，先清空再追加)、`actions`(数组，仅在动作数量变化时整表发送)、`sessionCreatedAt`）。每帧是**增量**而非全量快照：发送端对累计快照做前缀 diff（文本/思维链取新增后缀；新工具轮清空正文时非前缀扩展 → `textReset=true` 再发新正文）；信封 msgId 每帧随机唯一（不计入控制消息预算，不受 Progress 50 条限制；整条 exchange 受墙钟 10 分钟约束）。信封仍受 64 KiB 上限（超限先丢 actions 最旧工具卡，再减半 textDelta/reasoningDelta）。接收端在单连接内累计（reset 后 append、actions 整表替换），把累计快照经 `onChatDelta` 回调（不落盘、不回 ack），直到同一连接上的终局 `chat`（msgId = 消息 id）到来：回 `ack`、落盘、幂等去重、清实时气泡。连接建立后先发一帧空增量让对端立即显示「生成中…」。
- **发送端**：`AwaySession::runChatStreamSend(socket, puller, sentOut, error)`——握手（校验对端 caps）→ 循环用 `puller` 拉累计快照、`buildFittedChatDeltaEnvelope` 做增量编码发 `chatDelta` → `Done` 时在同一连接先 `sendFiles` 再发终稿 `chat` 并等 `ack`。`AwayService::runCourierTask` 生成开始时启动独立发送线程（`deliverChatStream`，复用 UDP 发现/热点兜底/trusted 校验与 `expectedPeerDeviceId`），`config.onStream` 把快照写入共享状态（节流由拉取方按 60ms 轮询 + 快照覆盖自然完成；首拉先发空快照）；终稿 ack 成功则本地消息直接落 `delivered`，否则落 `sending` 并走既有 `deliverOutgoingMessage` 可靠兜底（接收端按 msgId 幂等，不会重复落盘）。流连接失败只丢失中间态。
- **接收端**：`AwaySession::runExecutor` 用 `applyChatDelta` 在连接内累计增量（`AwaySessionCallbacks::onChatDelta` 收到的是累计快照）；`AwayService::listenWorker`（GUI 线程 queued）写入 `remoteLiveReply` Q_PROPERTY（sessionId/messageId/peerDeviceId/peerName/text/reasoning/actions/at）并 `emit remoteLiveReplyChanged()`；连接结束（终稿落盘或断线）时清空匹配 messageId 的实时气泡。监听线程处理该连接期间同步等待（与 request 处理回合的既有阻塞模型一致，期间新连接进入 TCP backlog）。
- **UI**：`AwayPage.qml` 内联组件 `LiveBubble` 供两侧复用：本地流式（右、`Away.liveReply`，「我的信使」）与对端流式（左、`Away.remoteLiveReply`，`mine:false`「对方信使」），均显示「生成中…」、思维链（最多 8 行）、紧凑工具卡、Markdown 正文，并受 detailFlick 的贴底跟随控制。
- **兼容口径**：旧端（≤0.2.6）只收终稿不显示对端流式；两端均升级（或只要对端声明 chatStream）才逐字。旧端收到未知 `chatDelta` 会 `protocol_violation`，因此绝不对未协商对端发送。
- **测试**：`tests/test_core.cpp::awayChatStreamLoopback`（chatDelta 增量字段校验、三段快照→增量编码→接收端累计含 textReset 与 actions 去重、终稿 loopback、caps 协商、未声明 caps 时 `peer_no_stream` 回退）。

## 14. 增补（2027-01-02）：InTend 手机接入（独立规格）

- 手机端 InTend（Capacitor 9，Android 先行）通过同局域网 HTTP（固定 TCP **47658**）接入 Tender。完整规格见 `docs/SPEC-INTEND.md`（线协议权威）；手机端页面/构建见 `C:\Users\37549\Desktop\Vibe Coding\useful\InTend\docs\SPEC.md`。
- 本增补**限定性打开** §1.3 非目标里的「手机端」与 §12 的「不引入服务器」：仅限该 HTTP 通道。PC↔PC 协议（TCP 47656 / UDP 47657）、`nearby.json` ECDSA 信任、防乒乓规则、`chatDelta` 流式与所有现有行为不变。
- 手机在 PC 侧为 `peerDeviceId="phone:owner"` 的会话来源（`extra.channel="http"`）；消息与信使触发条件与 PC 端完全一致（`away.enabled` + API 配置 + `via=human`）。已配对手机（`inten.enabled` 且 token 曾被手机成功访问）可满足 `away.enabled` 的「至少一个可信设备」前置（§6 的 `setEnabled` 检查）。
- 新增能力（详见 `docs/SPEC-INTEND.md`）：
  - 直连只读文件通道 `GET /download?path=…[&meta=1]`（token=主人设备，与 Agent `read` 同级，无目录白名单，支持 Range 200/206/416）；
  - Agent `send_files` 票据下载 `GET /files/{ticketId}`（会话消息附 `extra.tickets`，24h 过期，完成回写 transfers）；
  - 窗口上传（`/upload`，只落 inbox=`awayReceiveDir`，落地后可选会话落行 `via="system"`，不触发信使）；
  - 手机→A→B 中转 `POST /requests`（包装 `AwayService::sendRequest` + `ask_peer` / 无 API 裸转发 fallback）；
  - 会话/消息/流式：`/sessions`、`/session?id&after=N`、`/events?sessionId=`（NDJSON tape）、`POST /messages`；PC 端 `IntendHttpServer` 手写 HTTP/1.1（Qt 6.8.3 无 HttpServer/WebSockets 模块）。
- 写/删/移动/改名仍只经 PC Agent 工具（`AwayTools`，写前备份 + 审计）；手机不提供直接写删入口。
- 细节（端点表、Range 契约、上传状态机、NDJSON 事件、配置/审计、测试与验收）全部以 `docs/SPEC-INTEND.md` 为准。
