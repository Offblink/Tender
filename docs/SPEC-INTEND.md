# Tender InTend 手机接入（HTTP 桥）规格

- 日期：2027-01-02
- 状态：Tender（PC）侧已实现（待 review）；InTend 手机端未开始（2027-01-02 起，等 PC 侧 review 后再动）
- 适用代码：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender`
- 手机端规格（客户端行为）：`C:\Users\37549\Desktop\Vibe Coding\useful\InTend\docs\SPEC.md`
- 相关文档：`docs/SPEC-AWAY.md`（离开一下/信使/会话）、`docs/SPEC-NEARBY-TRANSFER.md`（文件/续传/信任基础）、`docs/SPEC.md`
- 参照实现（契约与踩坑，可由下一个 agent 照抄形状，不能搬 Python 代码）：Fungi
  `C:\Users\37549\Desktop\Vibe Coding\useful\基于LLM\Harness\Fungi`
  （`fungi/server.py`、`fungi/landing.py`、`fungi/hub/app.py`、`web/common.js`、`web/m.js`、`fungi/gui/firewall.py`、`fungi/gui/mobile.py`）
- 相关技能：`intend-feasibility-and-stack`、`tender-away-messenger-courier`、`tender-away-streaming-feasibility`、`tender-shell-integration`、`fungi-transfer`、`fungi-webui-and-sessions`、`windows-network`、`tender-nearby-transfer-dev`

---

## 1. 目标与范围

### 1.1 目标

给 Tender 增加 **InTend 手机接入**：手机（InTend，Capacitor 9，Android 先行）通过**同局域网 HTTP** 与一台 PC（A）互联；手机**不跑 Agent**，只是对话框 + 文件面板；PC 侧复用现有「离开一下」信使、会话、文件工具，以及「PC A → PC B」的 requester 中转。

### 1.2 场景

1. 手机给 A 发消息/请求 → A 的信使（`AwayAgent::handleChat`）读写/发送文件 → 手机取文件（Agent 票据或直连通道）。
2. 手机给 A 文件 → 上传落 A 的 inbox（`awayReceiveDir`），再由信使处理（存/改/搬）。
3. 手机让 A 联系 B：`POST /requests` → `AwayService::sendRequest`（配 API 走 requester + `ask_peer`；未配 API 走裸转发 fallback）。
4. 发散：手机按路径直连取 PC 任意文件（只读）、多 PC 设备记录、上传落行、回执。

### 1.3 已拍板决策（2027-01-02，不可擅改）

| 项 | 决策 |
|---|---|
| 手机消息默认行为 | **与 PC 完全一致**：`away.enabled` 开 + API 配置完整 → 手机发来的 `via=human` 消息触发信使；否则纯聊天（不自动回） |
| 文件写/删/移动/改名/建目录 | **只经 PC Agent 工具**（`AwayTools`，默认写前备份 + 审计）；不提供手机直接写/删的 HTTP 入口 |
| 直连文件通道（只读） | **加回**（照 Fungi `/download?path=`）：持 token 的手机可按任意路径读取**当前用户可读**的文件；v1 只读 |
| 上传落点 | 只入 inbox = `awayReceiveDir`；落地后可在指定会话自动落一行（`via="system"`，**不触发信使**） |
| 手机端网络 | 同局域网 HTTP + 扫码配对；不移植 BLE/热点/TCP 47654 二进制协议 |
| 手机端栈 | Capacitor 9（Android 先行，Web 层保持可移植；iOS 留后） |
| 场景 3 | 手机→A→B 中转（复用 `sendRequest` + `ask_peer`） |
| 认证 | `Authorization: Bearer <token>` 为主；保留 `?t=<token>`（`/m` 调试页 / 手输 URL）；loopback 免 token |
| 端口 | **固定 TCP 47658**（与 47654/47656/47657 不冲突） |
| 手机配对与 away.enabled | 已配对手机（`inten.enabled` 且 token 曾被手机成功访问，`lastPhoneSeen` 非空）算满足 `away.enabled` 的「至少一个可信设备」前置 |
| PC 端调试页 | 自带 `GET /m` 简单网页（零 Capacitor 先验协议；浏览器也能测） |
| 二维码 | 桌面配对屏显示 QR（内容 `http://<lan_ip>:47658/m?t=<token>`）+ URL 文本；token 持久化、可重置吊销 |
| 手机身份 | v1 单手机身份：会话 `peerDeviceId="phone:owner"`，`peerName` 取手机上报名称（默认「我的手机」）；每手机独立令牌留后续 |

### 1.4 非目标（v1 明确不做）

- 不改 PC↔PC 链路：TCP 47656 / UDP 47657 / `nearby.json` 信任 / Away 协议与 `chatDelta` 全部不变。
- 不做手机任意路径写/删/上传（写删只经 Agent；上传只入 inbox）。
- 不做 iOS 构建（本机 Windows 无法）、不做 BLE/热点发现、不做跨网中继/公网、不做 TLS/ECDH（v1 局域网明文，v2 可加）。
- 不做手机端 Agent、不做手机监听服务端（手机只发起/拉取）。
- 不把 PC 侧 47656 协议改成 HTTP；不做多用户/多账号。
- 不做后台推送/离线通知；不做手机端未读同步（PC 侧 unread 由 PC 界面对应处理）。

---

## 2. 角色、信任与权限

### 2.1 角色

- **手机（InTend）**：主人设备（扫过配对屏二维码/输入含 token 的 URL）。本地保存设备记录 `{name, baseUrl, token}`。
- **PC（A）**：`IntendHttpServer` 监听 `0.0.0.0:47658`；复用 `AwayService`/`AwayAgent`/`AwayTools`；对外（B）仍是现有 Away TCP。
- **PC B**：只知道 A，不知道手机（不变）。

### 2.2 信任模型（v1 单令牌）

- `inten.token`：首次启用 InTend 时生成（≥32 字节随机 → base64url），持久化在 `<configDir>/inten.json`；重启不变（二维码/手机书签存活，照 Fungi `~/.fungi/webui_token`）。
- 配对 = 手机拿到 token（扫码或手输 URL）。PC 端「重置令牌」→ 生成新 token，旧 token 立即 403（已配对手机全部失效）。
- 手机**不是** `nearby.json` 的 ECDSA 对端：不参与 47656 握手；PC 侧以 `peerDeviceId="phone:owner"`、`peerName=<手机名>` 进入会话（存 `away.json` 的 `sessions`，`extra.channel="http"`）。
- `inten.json` 的 `lastPhoneSeen` 在手机带有效 token 首次成功访问时写入（之后每次成功请求也可更新 `lastSeenAt`）；用于 `away.enabled` 前置判定。
- 静态资源（`/m`、`/m.js`、`/m.css`）免 token（无数据）；其余数据路由一律要 token，回环地址（`127.0.0.1`/`::1`）免 token（桌面调试/本机浏览器）。

### 2.3 权限矩阵（硬边界）

| 能力 | 通道 | 权限口径 |
|---|---|---|
| 会话/聊天/收信使回复 | HTTP `/sessions` `/session` `/events` `/messages` | 持 token = 主人设备；仅返回/操作手机渠道会话（`peerDeviceId` 以 `phone:` 开头） |
| 让 A 联系 B | HTTP `/requests` → `sendRequest` | 沿用 A 信任的 B（`nearby.json` + 47656 握手）；结果回传手机 |
| 读 PC 文件（直连） | HTTP `GET /download?path=...`（只读，Range） | token = 主人设备，与 Agent `read` 工具同级：任意路径、不设白名单、依 Windows 当前用户 ACL；**逐次审计** |
| 取 Agent 发出的文件 | HTTP `GET /files/{ticketId}` | 仅限 Agent `send_files` 产生的票据；带 sha256、过期/一次性记账 |
| 上传文件 | HTTP `POST /upload` 窗口上传 | 只落 inbox=`awayReceiveDir`（冲突改名 keepBothName）；不落任意路径 |
| 写/删/移动/改名/建目录 | **无 HTTP 入口** | 只能由手机消息请求 → A 信使调 `AwayTools`（写前备份 + 审计） |
| 桌面配对/开关/QR/重置 | Tender 设置页（本机 GUI） | 仅本机用户；QR 只在 `inten.enabled=true` 时显示 |
| `/m` 调试页 | `GET /m` `/m.js` `/m.css` | 静态免 token；页面内数据接口仍要 token |

**必须常显的提示文案（设置页/配对屏）**：
「开启后，持有配对令牌的设备可以读取本机当前用户可读的任意文件（直连只读通道），并可经信使读写删本机文件（需信使开启且已配置 API）。可随时关闭开关或重置令牌。」

### 2.4 限流与审计

- `/messages`、`/requests` 复用 `AwayProtocol::PeerRateLimiter` 语义（每设备每分钟上限；超限 429）。`/download` 同一设备并发 ≤4，超过 429。
- `inten-audit.jsonl`（append-only，每行一个 JSON）：`{ts, channel:"intend", op:"download|upload|ticket_download|ticket_create|messages|requests|pair_fail|token_reset", name?, path?, bytes?, range?, status, error?}`；**不记 token 明文、不记文件正文、不记消息正文**。
- 失败（403/404/416 等）也记一行（不含 token）。

---

## 3. 网络、端口与防火墙

- 监听：`0.0.0.0:47658` IPv4，HTTP/1.1。`inten.enabled=false` 时不监听（设置页开关切换即启停）。
- 端口**固定 47658**；bind 失败（被占用）→ 设置页/日志明确报错「端口 47658 被占用」，**不静默换端口**（换端口意味着手机设备记录全部失效）。
- 与既有端口：Nearby TCP 47654、Away TCP 47656、Away UDP 47657 全部不动。
- 明文 HTTP（v1）；要求手机与 PC 同一局域网（AP 隔离/不同网段不通）。
- **防火墙**：启用时检查/添加入站规则（名称 `Tender InTend`，TCP，localport=47658，dir=in，action=allow，profile=any，remoteip=localsubnet），复用 `NearbyTransferService.cpp` 的 netsh + UAC 自愈思路，并吸收 Fungi 教训：
  - 探测与提权不阻塞 GUI（worker/异步，1–3 秒级）；
  - 三态常显：已放行 / 未放行+按钮（自动弹一次 UAC 后仍失败则手动重试）/ 未知（静默）；
  - 每进程只自动弹一次 UAC；用户取消后不再纠缠；
  - 规则按端口（与 `Tender Nearby Transfer` 同类）而非按程序路径，避免 exe 路径变动失配（但仍需注意 `Tender.exe` 改名/换目录时程序路径规则的坑；本规则按端口写，不受影响）。
- **LAN IP 选择**：UDP 路由法（`socket.connect(8.8.8.8:80)` 不发包取本机源地址，照 `fungi/server.py:lan_ip`）；列候选 IPv4 文本（排除 `127.*`/`169.254.*`，标注虚拟网卡如 Radmin `26.x`、VMware、WSL），QR 用路由选中的首选 IP。
- 换网/换 IP：手机端 baseUrl 失效时显示「重新配对/改地址」，不自动发现。

---

## 4. HTTP 协议总则

- HTTP/1.1；请求/响应 UTF-8 JSON（文件与流式除外）；**所有响应 `Connection: close`**（简化实现）。
- 鉴权：`Authorization: Bearer <token>`，或 `?t=<token>`；`127.0.0.1`/`::1` 回环免 token；`/m*` 静态免 token。
- 失败形状：`{"ok":false,"error":"<说明>","code":"<机器码>"}`。
- 状态码约定：`200` 成功；`400` 参数错；`403` 未授权（缺/错 token）；`404` 不存在/未知路由/未知会议；`405` 方法不允许；`409` 忙（requests 已有请求 / sid 与 part 元数据不符）；`410` 票据过期；`413` 窗口过大；`416` Range 越界；`422` sha256 不符；`429` 限流；`500` 内部错。
- 成功 JSON 响应统一含 `"ok": true`。响应头统一 `Cache-Control: no-store`。
- **CORS（2027-01-02，修「手机扫码配对显示无法连接」）**：手机端 WebView 页面源是 `http://localhost`（Capacitor `androidScheme:'http'`），请求 `http://<lan_ip>:47658` 是跨源；带 `Authorization` 的请求触发 `OPTIONS` 预检，且浏览器要求每个响应带 `Access-Control-Allow-Origin` 才把结果交给页面 JS（缺了就是 `TypeError: Failed to fetch` → 手机端显示「无法连接」）。
  - `OPTIONS <任意路径>` → `204 No Content`，**在 token 校验之前处理、不要求 token、不读 body、不返回任何数据**；头：`Access-Control-Allow-Origin: *`、`Access-Control-Allow-Methods: GET, POST, OPTIONS`、`Access-Control-Allow-Headers: Authorization, Content-Type, Range, X-Session-Id, X-Intend-Filename, X-Intend-Sha256`、`Access-Control-Max-Age: 600`。
  - **所有响应**（JSON 成功/错误、403/404/405/413/429、静态 `/m*`、NDJSON 流 `/events`·`/requests`、下载 200/206/416、票据下载）都带 `Access-Control-Allow-Origin: *`；文件类响应另带 `Access-Control-Expose-Headers: Content-Range, Content-Length, Accept-Ranges, Content-Disposition, X-Intend-Sha256`（客户端读 `Content-Range` 做续传）。
  - 用 `*` 而非回显 `Origin`：鉴权是显式 `Authorization` 头（Bearer / `?t=`，无 Cookie / credentials 模式），`*` 合法且不改变 token 语义；预检先于鉴权不构成绕过（204 无 body、无数据）。
- **NDJSON 流式响应**（`/events`、`/requests`）：`Content-Type: application/x-ndjson; charset=utf-8`、`Connection: close`、无 `Content-Length`；每个事件一行 `{"type":"<kind>","content":<any>}\n`（UTF-8，逐行 flush）。流结束关闭连接。**不使用 WebSocket / SSE**（v1）。
- 线程模型：独立 HTTP 线程（`QThread` + `QTcpServer`，或每连接一个 worker）；磁盘/网络/LLM 阻塞不占 GUI 线程；调用 `AwayService` 经 queued invoke；对 `away.json` 的读写沿用 `awayFileMutex()` 锁内 load-modify-save。
- 请求体上限：JSON body ≤ 64 KiB（超 413）；窗口上传单窗 ≤ 16 MiB（超 413）。

### 4.1 端点一览（除标注外都要 token）

| 方法与路径 | 用途 | 返回 |
|---|---|---|
| `GET /ping` | 连通性/身份自检（含 `apiConfigured/awayEnabled/trustedPeerCount`） | JSON |
| `GET /m`, `GET /m.js`, `GET /m.css` | 调试页（静态，免 token） | HTML/JS/CSS |
| `GET /peers` | A 的已信任 PC 列表（给「请求另一台 PC」用） | `{ok, peers:[{deviceId,name,lastSeen}]}` |
| `GET /sessions` | 手机渠道会话列表 | `{ok, sessions:[...]}` |
| `GET /session?id=<id>&after=N` | 会话消息（可增量） | `{ok, id, total, messages:[...]}` |
| `POST /session/favorite` | 收藏/取消收藏手机会话 | `{ok, id, favorite}`；未知 404，非法 400 |
| `POST /session/rename` | 重命名手机会话（trim、≤64；空=恢复默认） | `{ok, id, title}`；未知 404，非法 400 |
| `POST /session/delete` | 删除手机会话及其消息 | `{ok, id}`；未知/已删 404 |
| `GET /events?sessionId=<id>` | 信使流式 tape 重放 + 续流（NDJSON） | NDJSON 流 |
| `POST /messages` | 手机发消息（触发信使同 PC） | `{ok, sessionId, messageId, courier}` |
| `POST /requests` | 手机→A→B 中转请求（NDJSON 流） | NDJSON 流 |
| `GET /upload` | 上传能力探针 | `{ok, parts:true, min_part:4194304}` |
| `POST /upload?sid=<sid>&offset=<n>&size=<total>` | 上传一个窗口（裸字节） | `{ok, done, received, total, missing, path?}` |
| `GET /upload?sid=<sid>` | 上传进度/缺段/落地结果 | 同上 |
| `GET /download?path=<path>[&meta=1]` | **直连文件通道（只读）** | 200/206/416 文件体；meta JSON |
| `GET /files/{ticketId}[?meta=1]` | **Agent 票据下载** | 同 Range 契约；meta JSON |
| `GET /fs[?path=<dir>]` | **电脑目录浏览（只读单层）**；空 path=盘符根；`path=@desktop`=桌面 | `{ok, path, entries:[{name,path,dir,size?,mtimeMs?}], truncated}` |
| `GET /lock/state` | 铜雀应用锁状态（规则列表 + 人脸状态，只下发公开字段） | `{ok, configured, face:{enabled,mainEnrolled,cameraAvailable,modelReady}, rules:[{id,kind,match,name,enabled,hasOwnPin,hasFace}]}` |
| `POST /lock` | 立即锁定电脑（等价 `Win+Shift+P`） | `{ok, locked}` |
| `POST /lock/rule/enabled` | 开关一条铜雀规则（关需主 PIN，开不验） | `{ok, id, enabled}` |
| `POST /lock/rule/pin` | 设置/修改/清除规则独立 PIN（先验主 PIN；`value:""` 清除） | `{ok, id, hasOwnPin}` |
| `POST /lock/rule/delete` | 删除一条铜雀规则（需主 PIN） | `{ok, id}` |
| `POST /lock/face/enabled` | 开关人脸解锁（不验 PIN） | `{ok, enabled}` |
| `POST /lock/face/delete` | 删除主人脸或规则人脸（需主 PIN；`target:""`/省略 = 主人脸） | `{ok, target, mainEnrolled}` / `{ok, target, hasFace}` |

---

## 5. 直连文件通道（`GET /download`，2027-01-02 加回）

### 5.1 语义与安全口径

- 形状照 Fungi `fungi/server.py:1704-1760`：`GET /download?path=<路径>[&meta=1]`，支持 `Range`。
- **权限口径**：持 token 的手机 = 主人设备，与 Agent 的 `read` 工具同级（`AwayTools` 的 `read_file` 本就不设目录白名单，依赖 Windows 当前用户 ACL）→ 直连通道**不新增权限类**，**无目录白名单、无根目录限制**。
- **只读**：v1 不提供写/删/移动/上传到任意路径；这些只能由手机→消息→信使→`AwayTools`。
- 每次访问写 `inten-audit.jsonl`（含 path/size/range/status/name；不含文件内容）。
- 设置页/配对屏常显 §2.3 提示文案。

### 5.2 路径解析

- 复用 AwayTools 的路径解析：把现有内部解析抽成 `AwayTools::resolvePath(raw)`（`write_file`/`read_file` 等与直连通道共用同一实现）：
  - 绝对路径（`C:\...`）原样；
  - `%ENV%` 环境变量展开；
  - `~` 与相对路径按用户主目录解析；
  - `\\?\` 长路径前缀保留。
- 不做白名单、不校验「是否由 Agent 发出」。
- 缺 `path` → 400 `{"ok":false,"error":"missing path","code":"invalid_path"}`。

### 5.3 元信息

- `?meta=1` → 200 JSON `{ok:true, name, size, mtimeMs}`（零字节；客户端据此规划分窗）。

### 5.4 Range 契约（唯一解析实现 `IntendRange::parseRange(value, size)`，语义照 `fungi/hub/app.py:range_window`）

| 请求 Range | 响应 |
|---|---|
| 无 | `200` 全量；`Content-Length: size`；`Accept-Ranges: bytes` |
| `bytes=a-b`（`0 ≤ a ≤ b`） | `206`；`Content-Range: bytes a-b/size`；`Content-Length: b-a+1`；`b` 夹到 `size-1` |
| `bytes=a-` | `206`；`Content-Range: bytes a-(size-1)/size` |
| 起点 `a ≥ size` | `416`；`Content-Range: bytes */size`；`Content-Length: 0`；**不发响应体** |
| 多段 `bytes=0-1,4-5` / 后缀 `bytes=-N` / 非 bytes 单位 / `a>b` / 语法坏 | **忽略 Range，当无 Range → 200 全量**（RFC 9110 允许忽略看不懂的 Range） |
| 空文件（size=0） | 无 Range → `200`、`Content-Length: 0`；`bytes=0-` → `416` `bytes */0` |

- 响应头：`Content-Type`（按扩展名映射；未知 `application/octet-stream`）、`Content-Disposition: attachment; filename="<ascii fallback>"; filename*=UTF-8''<percent-encoded UTF-8 name>`（RFC 5987，CJK 安全）、`Accept-Ranges: bytes`、`Cache-Control: no-store`；206 必须有 `Content-Range`。
- 流式：64 KiB 一块写；客户端断开（BrokenPipe/Reset）→ 停止读、不报错、不补 500。
- 错误：缺 path → `400 code=invalid_path`；不存在/目录/非文件 → `404 code=not_found`；OS 拒绝访问 → `403 code=access_denied`；越界 → `416 code=range_not_satisfiable`。
- 并发：同一设备并发直连下载 ≤4 路，超限 `429 code=rate_limited`。

### 5.5 与票据下载的关系

- **直连通道** = 主人设备任意路径只读（形状照 Fungi；人工/调试/小文件快捷路径）。
- **票据** = Agent 明确发出的文件（带 sha256、会话卡片、一次性记账；见 §7）。
- 两者并存；票据接口不接受 `path` 参数。

### 5.6 电脑目录浏览（`GET /fs`，2027-01-02 第二轮新增）

- `GET /fs`（无 `path` 或空）→ 根：Windows 盘符列表 `{ok:true, path:"", entries:[{name:"C:\", path:"C:\", dir:true}, ...], truncated:false}`。
- `GET /fs?path=<dir>` → 单层直接子项：`{ok:true, path:"<规范化绝对路径>", entries:[{name, path, dir, size?, mtimeMs?}], truncated:false}`；目录在前、文件在后，各自按名称不区分大小写排序；目录项无 `size`，文件项带 `size`（bytes）与 `mtimeMs`；`path` 规范化（`/`→`\`、去末尾多余 `\`、保留盘符根 `C:\`）并在响应中回传（手机端据此画面包屑）；单目录上限 500 条，超出 `truncated:true`。
- `GET /fs?path=@desktop` → 桌面别名：解析 Windows 桌面已知文件夹（`QStandardPaths::DesktopLocation`，为空回退 `%USERPROFILE%\Desktop`）后按普通目录列举，`path` 为规范化后的绝对路径；解析失败 → `400 code=invalid_path`；桌面不存在 → `404 code=not_found`。手机端「访问 PC 默认地址 = 桌面」以此别名作为目录树根。
- 错误：非法路径（非盘符绝对路径/相对路径）→ `400 code=invalid_path`；不存在或不是目录 → `404 code=not_found`；OS 拒绝（Access Denied）→ `403 code=access_denied`；非 GET → 405。
- 权限与安全：只读、只列一层、不递归、不读文件内容；与 `/download` 同一权限模型（主人设备令牌；依 Windows ACL）；不跟随符号链接；每次调用写审计 `op:"fs_list"`（status/name/path/error）。

---

## 6. 手机→PC 上传（`/upload`，只入 inbox）

窗口上传契约照 Fungi spec §51（`UploadParts`/`Spans`/`land_upload`），只落 `Settings::awayReceiveDir()`（默认 `%USERPROFILE%\Downloads\TenderAway`）。

### 6.1 端点

- `GET /upload`（无 sid）→ `{ok:true, parts:true, min_part:4194304}`（能力探针）。
- `POST /upload?sid=<sid>&offset=<n>&size=<total>`：
  - 头：`X-Intend-Filename: <percent-encoded UTF-8 文件名>`（必需）、`Content-Type: application/octet-stream`（裸字节流，不 multipart）、可选 `X-Intend-Sha256: <hex64>`；可选 `X-Session-Id: <sessionId>`（历史兼容字段，**2027-01-02 第二轮起不再向会话落行**，见 §6.2）；
  - body = `[offset, offset+len)` 原始字节；`len = Content-Length`，要求 `0 ≤ offset < size` 且 `offset+len ≤ size` 且 `len > 0` 且单窗 ≤ 16 MiB，否则 400/413；
  - `sid` 必须匹配 `[A-Za-z0-9_-]{1,64}`，非法 **400**（绝不退化成「整文件」）；
  - 返回 `{ok:true, done, received, total, missing:[[lo,hi],...], path?}`；`done:true` 时附 `path`。
- `GET /upload?sid=<sid>` → 同上状态；未知 sid → `404 code=unknown_sid`（客户端按缺全量处理，重发全窗重建会话）。

### 6.2 记账与落地

- 内存会话 `{sid, name, total, spans(区间并集), partPath, sessionId, sha256?, createdAt, lastTouch}`；**同窗重发不重复计数**（并集）。
- part 与 sidecar 放 `<inbox>/.intend-parts/`：`<sid>.part` + `<sid>.json`（`{v:1, name, total, sid, sha256?, ranges:[[lo,hi]...], sessionId?, createdAt}`，每窗完成后原子重写 sidecar）；跨 PC 重启/手机重载可按 sidecar 续传。
- **落地两条件**（缺一不可）：`part 长度 == total` **且** `spans.covers(0, total)`；再（若声明了 sha256）计算整文件 sha256 比对，不符 → 删 part、`422 code=sha256_mismatch`；全过 → **此刻**用 `NearbyProtocol::keepBothName` 在 inbox 选名（不覆盖既有文件）→ 原子改名（需所有写句柄已关；Windows 打开的句柄上 `replace` 会失败，失败时保留 part 并返回 `done:false, missing:[]` 下次重试）→ 返回 `done:true, path, first:true`（只有落地那一窗 `first:true`）。
- 落地后**不写会话**（2027-01-02 第二轮：手机端已不再发送 `X-Session-Id`，Tender 也移除了 `intendAppendUploadLine`；旧 `via="system", kind="upload"` 行由手机端过滤不显示）；上传只落 inbox + 审计 `op:"upload"`。`X-Session-Id` 仍被接受但忽略（不触发信使）。
- 会话 TTL 30 分钟（无访问即从内存移除，part+sidecar 保留）；part 保留 7 天（启动/周期 sweep 删除过期 `.intend-parts/*`）；非法 sid 400；`POST` 同 sid 但 name/total 与既有 part 不符 → `409 code=sid_mismatch`。
- 审计：落地写 `op:"upload"` 行。
- 文件名：只取 basename + `NearbyProtocol::sanitizeFileName`；非法名 400。

---

## 7. Agent 票据下载（`/files/{ticketId}`）

- **触发**：信使（courier 模式）里 `send_files` 工具通过 `AwayToolContext::queueSendFiles`（`AwayService.cpp:1973`）收集的路径；会话 `channel=="http"` 时**不走** AwaySession offer/DATA 投递，改为在回复落盘时生成票据。
- **票据**：`inten-tickets.json`：`{v:1, tickets:[{id(16hex), sessionId, messageId, name, size, sha256?, path, createdAt, expiresAt, downloadedAt?, status}]}`；`expiresAt = createdAt + 24h`（常量，不设配置项）；上限 200（淘汰最旧）；启动时清理过期。
- 回复消息附带票据：`message.extra.tickets = [{id, name, size, sha256?}]`（手机据此渲染文件卡）；同时可追加一行 `via="system"` 提示行（`extra.kind="ticket-file"`, `ticketId`）。
- sha256：票据创建后在后台线程流式计算，就绪前 `sha256=null`；就绪后写入票据与 `meta`/响应头 `X-Intend-Sha256`。
- `GET /files/{ticketId}[?meta=1]`：
  - 未知 id → `404 code=unknown_ticket`；过期 → `410 code=expired`；
  - `meta=1` → `{ok:true, name, size, sha256}`（可为 null）；
  - 文件体：**与 §5.4 完全相同的 Range 契约**（200/206/416/忽略规则/响应头）；路径只来自票据，不接受 `path`；
  - 完成判定：返回 200 全量，或 206 且该段覆盖到 `size-1`（客户端顺序拉窗时即最后一段）→ 设置 `downloadedAt`（只一次），追加审计 `op:"ticket_download"`，并在对应消息/会话的 `transfers` 里登记 `{direction:"out", name, size, sha256, path:<源路径>, status:"done"}`（只记一次）；过期前允许重复下载（不重复记账）。

---

## 8. 会话、消息、信使流与中转请求

### 8.1 手机作为 peer

- 身份：`peerDeviceId="phone:owner"`（v1 单手机）；`peerName` 取手机上报名（`POST /messages` 的 `phoneName` 字段，首次创建会话时写入，默认「我的手机」）；会话 `extra.channel="http"`。
- 消息与 PC 侧同一数据模型（`AwayChatSession`/`AwayChatMessage`，存 `away.json` 的 `sessions`）：
  - 手机发来的消息：`sender="peer", via="human", status="delivered", unread=true`（PC 侧未读红点/通知照旧）；`extra.channel="http"`。
  - 信使回复：`sender="me", via="courier"`（现有字段：`reasoning`/`actions`/`transfers` 照旧，手机渠道多 `tickets`）。
  - 系统行：`via="system"`，`sender="peer"`，`extra.kind="ticket-file"`（不触发信使）；历史 `kind="upload"` 行不再新增（手机端过滤旧行）。

### 8.2 端点

- `GET /sessions` → `{ok:true, sessions:[...]}`：**只返回手机渠道会话**（`peerDeviceId` 以 `phone:` 开头）；按 `updatedAt` 倒序；字段 = 现有 `AwayService` sessions map（`id, peerDeviceId, peerName, createdAt, updatedAt, unreadCount, lastText, lastAt, lastSender, lastVia, messageCount`）+ `channel:"http"` + `favorite`（bool，缺省 false）+ `title`（string，缺省空，空=未重命名，显示 `title || peerName`）。不含 `messages` 数组（列表轻量）。
- `POST /session/favorite` / `POST /session/rename` / `POST /session/delete`（2027-01-02 第二轮新增，body JSON）：
  - 仅手机渠道会话；不存在或非手机渠道 → `404 code=unknown_session`；三者均幂等。
  - favorite：`{id, favorite:bool}` → `{ok:true, id, favorite}`；缺/非 bool → `400 code=invalid_favorite`。
  - rename：`{id, title:string}` → `{ok:true, id, title}`（trim、超 64 截断到 64；空串=清除自定义标题恢复默认）；缺/非 string → `400 code=invalid_title`。
  - delete：`{id}` → `{ok:true, id}`；删除会话及其消息，随后 `/sessions` 不含、`GET /session?id=` 返回 404。
  - 非 JSON/缺 id → `400 code=invalid_session`；favorite/rename **不改 `updatedAt`**；审计 `op:"session_favorite"|"session_rename"|"session_delete"`。
  - 持久化：`AwayChatSession.favorite`/`.title` 写入 `away.json`（旧文件缺字段按默认值读）；PC 会话卡同步展示（收藏置顶、标题 `title || peerName`，右侧常驻收藏/重命名/删除按钮）。
- `GET /session?id=<id>&after=N` → `{ok:true, id, total, messages:[...]}`；`after` 缺省/0 回全量，`after=N` 只回 `messages[N:]`；`messages` 字段 = `AwayStore::chatMessageToJson` 形状（`id, sender, via, text, at, status, unread, actions[], transfers[], reasoning 以及 extra` 里的 `tickets`/`kind`/`path` 等）。非手机渠道或不存在 → `404 code=unknown_session`；`after` 非法（负/非整数）→ 400。
- `POST /messages`：
  - body JSON：`{sessionId?: <id>, text: <string>, msgId?: <16hex>, phoneName?: <string>}`；`text` 去空白后为空 → 400；`text` ≤ 8000 字；`msgId` 非法/重复处理见下。
  - 无 `sessionId` → 新建会话（`peerDeviceId="phone:owner"`, `peerName=phoneName||"我的手机"`, `extra.channel="http"`）；有 `sessionId` → 必须存在且为手机渠道（否则 404）。
  - `msgId` 幂等：若 `msgId` 给且该会话已有同 id 消息 → 直接返回原 `{sessionId, messageId}`，不重写、不重复触发信使；缺省由服务端生成（`AwayProtocol::generateId()`）。
  - 写入消息（§8.1）→ `emit sessionsChanged()`（PC 界面刷新）→ 按 PC 同一条件触发信使：抽出监听线程里的块（`AwayService.cpp:2532-2540`，`away.enabled` + API 配置 + `via=="human"`）为 `acceptIncomingHumanChat(...)`，两条路径共用；返回 `{ok:true, sessionId, messageId, courier:<bool>}`。
- `GET /events?sessionId=<id>`（NDJSON）：
  - 事件序列：`{"type":"sessionId","content":"<sid>"}` →（重放 tape：本会话最近一回合信使的记录事件）→ 若该回合仍在跑，续推新事件 → `{"type":"done","content":null}` → 关闭连接；无活跃/无 tape 时只发 `sessionId` + `done` 即关。
  - 事件类型：
    - `{"type":"live","content":{"messageId":"<id>","text":"<累计正文>","reasoning":"<累计思维链>","actions":[...],"at":"<ISO>"}}`（累计快照；来源 `AwayAgent` 的 `onStream`/`liveReply`）
    - `{"type":"message","content":{<终稿 AwayChatMessage JSON>}}`（信使终稿落盘后发一次）
    - `{"type":"error","content":"<说明>"}`
    - `{"type":"done","content":null}`
  - tape：每会话保留最近一回合事件数组（`QHash<sessionId, QVector<QJsonObject>>`），`done` 后保留 60 秒供重连/切回（照 Fungi `_TURN_TAPES`/`_TAPE_GRACE_S`）。
  - `sessionId` 缺省/未知/非手机渠道 → 400/404（JSON，不走流）。
- `POST /requests`（手机→A→B，NDJSON）：
  - body JSON：`{peer: <deviceId 或名称，≤128>, text: <请求文本，≤4000>}`；空 → 400。
  - 调 `AwayService::sendRequest(peer, text)`（`AwayService.cpp:2590`）包装：已有请求进行中（`m_requestBusy`）→ `409 code=busy`（JSON，不开流）。
  - 事件流：`{"type":"status","content":"<AwayService statusText>"}`（节流 ≥200ms 变化才发）→ `{"type":"result","content":{"ok":bool,"summary":"...","error":"","exchangeId":"..."}}` → `{"type":"done","content":null}`。请求结束（成功/失败/超时）后关流。
  - 与 PC 相同：配 API 走 `runRequesterTurn` + `ask_peer`（A 自发一个 requester 回合问 B）；未配 API 走 `performRequest` 裸转发 fallback（`AwayService.cpp:2903`）；B 必须已在 A 的 `nearby.json` 信任列表，否则结果 `ok:false, error`（沿用现有错误文案/错误码）。
  - 审计写 `op:"requests"`。
- `GET /peers`：`{ok:true, peers:[{deviceId, name, lastSeen}]}`（来自 `m_nearbyStore.trustedPeers()`；不含手机）。

### 8.3 `AwayService` 需要的适配（不改 PC-PC 路径）

1. 抽出信使触发 helper（`acceptIncomingHumanChat`），监听线程与 HTTP 入口共用。
2. `sendMessage` 的「peer 必须在 nearby.json 信任列表」检查对 `phone:` 前缀放行（或 HTTP 入口直接调用写会话 helper，不走 `sendMessage`）。
3. `setEnabled` 前置（`AwayService.cpp:906`）：`trustedPeers().isEmpty()` 改为「`trustedPeers` 为空且 `!IntendStore.hasPairedPhone()`」才拒绝；`probeJson`/UI 同步展示。
4. `runCourierTask`（`AwayService.cpp:1924`）对 `channel=="http"` 会话：
   - 生成开始/增量/结束经 `onStream` 写 tape（`live` 事件）；
   - 不启动 `deliverChatStream`/`deliverOutgoingMessage` 的 TCP/UDP 投递（没有 47656 对端），终稿直接落 `status="delivered"`；
   - `queuedSendFiles` → 建票据并附到终稿 `extra.tickets`（§7）；`transfers` 不写 Away 的 offer/DATA 记录（等票据下载完成再回写）；
   - 完成后 `emit sessionsChanged()`；写 tape `message` + `done`。
5. 手机会话在 PC 端 UI 可见：`AwayPage` 设备列表增加 InTend 手机会话入口（来源标记「手机」），打开后同样展示消息/信使卡片/文件卡；未读、通知沿用现有 `peerMessageReceived` 流（kind="away"）。
6. 手机渠道会话不进 PC↔PC 的 chat 投递队列（`enqueueSend`/`m_sendQueue`/`retryMessage` 不适用）。

---

## 9. 桌面端 UI、二维码与配置

### 9.1 设置页分组「InTend 手机接入」

- 开关 `inten.enabled`（默认 **false**）。
- 启用后显示：
  - 二维码（QR 内容 = `http://<lan_ip>:47658/m?t=<token>`；用新增的 C++ QR 编码器生成，如 vendored 小型库/自实现；缺依赖/失败时明确提示并仍显示 URL）；
  - URL 文本框（可选中复制、光标置首避免长串看起来只剩 token）；
  - 候选 LAN IP 列表（文本，含虚拟网卡标注）；
  - 「重置令牌」按钮（确认后旋转 token，旧手机立即 403；记审计 `token_reset`）；
  - 防火墙状态（三态常显，见 §3）；
  - 最近访问（`lastPhoneSeen` / 最近请求时间）。
- 权限提示文案（§2.3）常显。
- `/m` 调试页（静态资源随 exe 打包）：最小功能 = 输入/读取 token → `/ping` → 会话列表/聊天（NDJSON 流 + 轮询）→ 上传（窗口）→ 直连下载测试（输入 path + meta + 下载）。样式可照 Fungi `web/m.html`/`m.js`/`m.css` 的极简形态。

### 9.2 配置与存储

- `<configDir>/inten.json`（`Settings::configDir()`；未知字段保留；损坏 → `inten.json.bak-<ts>` 重建）：
  ```json
  {
    "v": 1,
    "enabled": false,
    "token": "<base64url >=32B 随机>",
    "tokenCreatedAt": "ISO8601",
    "lastPhoneSeen": null,
    "lastPhoneName": "",
    "port": 47658
  }
  ```
- `<configDir>/inten-tickets.json`：§7。
- `<configDir>/inten-audit.jsonl`：§2.4。
- inbox：`Settings::awayReceiveDir()`；上传暂存 `<inbox>/.intend-parts/`。
- 设置键：`inten.enabled`（QSettings `config.ini` 或独立 inten.json —— 统一放 `inten.json`，`Settings` 暴露 `intendEnabled()`/`setIntendEnabled()` 读写并 emit 信号）。
- 常量：`src/core/IntendProtocol.h`：`kIntendPort = 47658`、`kUploadPartMin = 4*1024*1024`、`kUploadMaxWindow = 16*1024*1024`、`kTicketTtlHours = 24`、`kEventsTapeGraceMs = 60000`、`kUploadSessionTtlMs = 30*60*1000`、`kPartTtlMs = 7*24*3600*1000`。
- 可选 CLI 探针（测试/验收用）：`--intend-probe <file>` 输出 `{enabled, listening, port, hasPairedPhone, lastPhoneSeen, apiConfigured, awayEnabled, trustedPeerCount}`（**不输出 token**）；`--intend-port <n>` 仅测试用（默认 47658）。

---

## 10. 新增文件与现有接线点

### 10.1 新文件（规划，未实现）

| 文件 | 职责 |
|---|---|
| `src/core/IntendProtocol.h` | 常量、路径/文件名辅助声明 |
| `src/core/IntendRange.{h,cpp}` | `parseRange(value, size)`（§5.4 唯一实现）+ 单测 |
| `src/core/IntendStore.{h,cpp}` | `inten.json`（token/开关/lastPhoneSeen）、票据、审计、`hasPairedPhone()`、token 旋转 |
| `src/core/IntendHttpServer.{h,cpp}` | `QTcpServer` HTTP/1.1 服务端：路由、鉴权、JSON/NDJSON/Range/窗口上传、线程；通过 queued 调 `AwayService` |
| `src/core/IntendUploads.{h,cpp}`（可并入 Store/Server） | `UploadParts`/Spans/sidecar/落地（照 Fungi `land_upload`） |
| `qml/pages/SettingsIntendPage.qml`（或设置页分组） | 配对屏（§9.1）+ QR 渲染 + 防火墙状态 |
| `qrcodes/`（vendored C++ QR 编码器） | 生成二维码位图（Tender 现无 QR 代码） |
| `resources/intend/m.html,m.js,m.css`（或 Qt 资源内嵌） | `/m` 调试页 |
| `docs/SPEC-INTEND.md` | 本文件 |

### 10.2 现有代码接线点（只加不改语义）

- `src/core/AwayService.cpp:1352` — `sendMessage` 的 peer 信任检查（`phone:` 放行或绕过）。
- `src/core/AwayService.cpp:906` — `setEnabled` 前置：允许「已配对手机」满足可信设备条件。
- `src/core/AwayService.cpp:2532-2540` — 监听线程里的信使触发块 → 抽 `acceptIncomingHumanChat`。
- `src/core/AwayService.cpp:1792/1924` — `enqueueCourier`/`runCourierTask`；`:1973` `queueSendFiles` → 票据；`runCourierTask` 的投递分支对 `channel=="http"` 跳过网络投递。
- `src/core/AwayAgent.cpp:1394` — `handleChat`（复用）；`:738` executor 工具 11 个（含 `send_files`）；`:869` requester 工具（含 `ask_peer`）；`src/core/AwayTools.cpp:1857` 工具表（路径解析抽 `resolvePath` 共用）。
- `src/core/AwayService.cpp:2590` — `sendRequest`（`/requests` 包装）；`:2903` 未配 API 裸转发 fallback。
- `src/core/AwayProtocol.h:17-18` — 47656/47657 不动；`PeerRateLimiter` 复用。
- `src/core/NearbyProtocol.h:13,27` — 47654/`Tender-` 不动；`sanitizeFileName`/`keepBothName`/`.part`/sha256 helper 复用。
- `src/core/NearbyTransferService.cpp:66,83` — 防火墙 helper 复用/扩展（新端口 47658、规则名 `Tender InTend`）。
- `src/core/Settings.{h,cpp}` — `intendEnabled` 等读写；`configDir()`/`awayReceiveDir()` 复用。
- `qml/pages/AwayPage.qml` + `StartScreen` 卡片 — 手机会话入口/未读/通知（最小：AwayPage 列出手机来源会话）。
- `src/main.cpp` — 启动时按 `inten.enabled` 启动/停止 HTTP server；`--intend-probe`/`--intend-port`。
- `docs/SPEC-AWAY.md` — 追加增补指针（§14），正文不动。

---

## 11. 验收与测试

### 11.1 单测（`TenderTests`，手写 socket 起真实 loopback server；假 LLM 用现有 `AwayAgent` fake transport）

- `intendRangeParse`：无 Range/`bytes=a-b`/`bytes=a-`/起点越界 416/多段忽略/后缀忽略/`a>b` 忽略/末字节夹紧/空文件。
- `intendAuthTokenAndRevoke`：无 token 403；错 token 403；`?t=` 200；Bearer 200；loopback 免；旋转 token 后旧 token 403、新 token 200。
- `intendUploadWindows`：能力探针；乱序窗口逐字节；同窗重发不重复计数；缺段时终名下不存在且 `missing` 精确；截断窗口保留 part；落地时才选名（重名 ` (2)`）；非法 sid 400；sid 元数据不符 409；落地落 inbox 且**不写会话行**（旧 `X-Session-Id` 也忽略）；TTL/重启恢复（sidecar）。
- `intendSessionManage`：`/sessions` 的 `favorite/title` 缺省；favorite true/false/幂等/`invalid_favorite`/404；rename trim/64 截断/空串清除/`invalid_title`/404；favorite/rename 不改 `updatedAt`；`away.json` 重载持久；PC invokable `setSessionFavorite/renameSession/deleteSession`；delete 后 `/sessions` 不含、`/session` 404、二次删 404；审计三类 op。
- `intendFsList`：根盘符列表；临时目录树（CJK + 嵌套）目录在前/文件在后/`size`；嵌套列举；404（不存在/非目录）与 400（非法路径）与 405；`path=@desktop` 解析到桌面绝对路径；>500 截断 `truncated:true`；审计 `fs_list`。
- `intendDownloadDirect`：`?meta=1`；200 全量；206 窗口；416 越界；忽略多段当 200；CJK 文件名 `filename*`；404/403；审计行写入；并发上限 429。
- `intendTickets`：`send_files` 假回合 → 票据生成 + 终稿 `extra.tickets`；`/files/{id}` meta/Range/410/404；完成登记 `transfers` 一次；重复下载不重复记账。
- `intendMessagesAndCourierParity`：`POST /messages` 建会话/追加消息/msgId 幂等；`away.enabled` 关 → 不触发信使且 `courier:false`；开 + 假 LLM → 触发并落 courier 回复；`via=courier` 不自触发；手机配对满足 `setEnabled` 前置。
- `intendEventsTape`：`/events` 重放 tape + 续流 + `done` 关；`done` 后 60s 内重连可重放；无 tape 立即 done；`/session?after=N` 游标只回新行。
- `intendRequestsRelay`：`sendRequest` 包装（假 LLM / 无 API fallback 两种路径）；busy 409；结果事件含 summary/error。
- `intendHttpBasics`：未知路由 404；错方法 405；超大 body 413；`Connection: close`；NDJSON 行可被客户端流式读出（不缓冲整段）；CORS：`OPTIONS` 任意路径 204（先于鉴权、不要求 token）+ Allow-Methods/Headers/Max-Age，JSON/静态/403/NDJSON/下载 200·206·416/票据全部带 `Access-Control-Allow-Origin: *`，文件类响应带 `Access-Control-Expose-Headers`（含 `Content-Range`、`X-Intend-Sha256`）。

### 11.2 HTTP/真机验收（M0–M3）

- **M0**：启用开关 → 本机 `curl http://127.0.0.1:47658/ping`（回环免 token）200；`http://<lan_ip>:47658/ping` 无 token 403、带 token 200；`/m` 页面能加载；`--intend-probe` 输出正确；防火墙规则 `Tender InTend` 存在（或首次 UAC 弹一次）。
- **M1**：手机/浏览器扫码 `http://<lan_ip>:47658/m?t=<token>` → 会话/发消息 → 信使开关开+假/真 API → NDJSON 流与终稿；关信使则只存消息不回；`after=N` 轮询无整表重绘；PC AwayPage 能看到手机渠道会话与信使回复。
- **M2**：上传 100 MB+（乱序窗/断连续传/终名不覆盖/落行）；直连 `/download?path=`（meta、206/416/200、CJK 名、大文件、审计）；票据下载（Agent `send_files` → 手机拿票 → sha256 对 → `transfers` 登记）。
- **M3**：`/requests` 手机→A→B（双 PC + 手机同 Wi-Fi 真机端到端；B 不在信任列表时报错正确）；首次防火墙 UAC 自愈；pc↔pc 既有 `ctest` 回归全绿。

---

## 12. 与现有规格的关系

- 本规格**限定性扩展** `docs/SPEC-AWAY.md`：§1.3 非目标中的「手机端」与 §12「不引入中继/服务器」在「仅限本规格的 HTTP 47658 手机通道」范围内被打开；Away 的 PC↔PC 协议（47656/47657）、信任（nearby.json ECDSA）、防乒乓规则、会话/信使语义不变。
- `docs/SPEC-NEARBY-TRANSFER.md` 不变（BLE/热点/47654 不动）；仅复用其文件名/part/sha256/防火墙 helper。
- InTend 侧客户端行为、页面与 Capacitor 配置见 `useful/InTend/docs/SPEC.md`；**线协议以本文件为权威**。

---

## 13. 参照实现坐标（Fungi，2026-09 实测定档）

- token/QR/LAN IP：`fungi/server.py:52-71`（token 持久化）、`:74-98`（lan_ip/lan_payload）；`fungi/gui/mobile.py:124-155`（segno 二维码 + URL 回退）。
- 鉴权：`fungi/server.py:892-912`（loopback 免、静态放行、`?t=`）。
- 窗口上传：`fungi/server.py:285-430`（UploadParts）、`:445-500`（land_upload）、`:1523+`/`:1634+`（_handle_upload/_handle_upload_status）；`fungi/landing.py:77-170`（Spans：add/covers/end_of_run/gaps）；客户端 `web/common.js:227-430`。
- Range 下载：`fungi/server.py:1704-1760`（_handle_download）；`fungi/hub/app.py:56`（range_window 唯一实现）；`web/common.js:436-720`（分窗/Blob/回退/IndexedDB 记账）。
- NDJSON 流 + tape + after 轮询：`fungi/server.py:817-845`（WebSink）、`:1265-1390`（/chat 流）、`:1483+`（/events tape）；`web/m.js:424-470`（pumpStream）、`:1219-1237`（pollShuttle after=N）。
- 权限注释：`fungi/server.py:1713-1727`（WebUI token = 主人设备，与 Agent read 同身份）。
- 防火墙自愈：`fungi/gui/firewall.py`、`fungi/gui/mobile.py:208-266`；端口坑 `fungi/server.py:1821`（临时端口会让二维码失效 → InTend 固定 47658）。
- 踩坑清单：`skill://fungi-transfer` §12、`skill://fungi-webui-and-sessions` §三/§五、`skill://windows-network`（防火墙/LAN/程序路径）。

---

## 14. 未决/后续

- QR 编码器选型（vendored 小型 C++ 库 vs 自实现）；`/m` 调试页功能范围（最小集见 §9.1）。
- 单令牌 vs 每手机独立令牌（v1 单令牌，重置=全部失效）。
- PC 端 AwayPage 对手机会话的展示深度（v1 最低：列会话、看消息/信使卡片、文件卡；回复是否允许在 PC 端直接输入待定）。
- `send_files` 票据与现有 Away `transfers` 字段的统一/去重细节（实现时定；当前实现：票据下载完成时一次性登记到终稿消息 `transfers`，重复下载不重复登记）。
- 实现说明（2027-01-02，Tender 侧）：`/events` 采用服务端内存 tape + 连接线程每 80ms 轮询（无跨线程信号）；`/requests` 完成状态依赖 GUI 线程 queued invoke，HTTP 测试用 pumped client；票据过期在 `expiresAt` 后即回 410，启动清理只移除过期超过 24h 的条目；二维码编码器为 `src/core/QrCodec.{h,cpp}`（字节模式/ECC M/版本 1-10，已与 python-qrcode 逐掩码比对）；测试 `tests/data/intend_qr_expected.json` 为期望矩阵。
- 手机端大文件直连下载是否要 Range 断点续传：**已拍板做断点续传**（2027-01-02，用户）；Tender 侧已备 Range 契约，客户端策略待手机端实现时落地。
- CORS 修复（2027-01-02）：此前 `IntendHttpServer` 无 `OPTIONS` 处理、响应无 `Access-Control-*`，手机 WebView（源 `http://localhost`）跨源 `fetch` 被 Chromium 拦截 → 扫码配对显示「无法连接」（已用 localhost 源无头页面复现 `TypeError: Failed to fetch`）。现 `OPTIONS` 任意路径 204 + 全响应 ACAO + 下载 Expose-Headers，认证语义不变；手机端 `www/` 未改，无需重打 APK。
- 第二轮 PC 侧落地（2027-01-02）：`POST /session/favorite|rename|delete` + `/sessions` `favorite/title` + `away.json` 持久化；`GET /fs[?path=]`（含 `@desktop` 别名）；上传不再写会话行（移除 `intendAppendUploadLine`）；PC 会话卡右侧常驻收藏/重命名/删除（hover + 点击不吃卡片）；测试新增 `intendSessionManage`、`intendFsList`。契约来源 `InTend/docs/TENDER-SIDE-PENDING.md`。
- 后续：TLS/ECDH（v2）、每手机令牌与吊销列表、跨网中继、手机端后台推送。

---

## 15. 铜雀管理（`/lock*`，2027-01-02 落地；2027-01-03 人脸开关/删除）

手机端（InTend 铜雀标签页）通过本组 7 个端点读写 PC 的铜雀应用锁（`LockService` / `<configDir>/lock.json`）。**手机端契约镜像：`InTend/docs/TENDER-SIDE-PENDING.md` §8（`POST /lock`）、§9（规则端点）与 §9.3（人脸简化管理）**；两边字段/错误码/状态码必须一致。鉴权、CORS、`Cache-Control: no-store`、`Connection: close` 沿用 §4；旧版 Tender 没有这些路由 → 404 `unknown_route`（手机端据此提示更新电脑端；旧版 `/lock/state` 无 `face` 字段/规则无 `hasFace` → 手机端静默隐藏人脸区块）。

### 15.1 契约

所有成功 JSON 含 `"ok": true`；失败 `{"ok":false,"code":"<机器码>","error":"<中文说明>"}`。错误码：`invalid_json`/`invalid_rule`/`invalid_pin`/`invalid_face`（400）、`bad_pin`（403）、`unknown_rule`（404）、`method_not_allowed`（405）、`unauthorized`（403，鉴权失败，先于路由处理）、`unavailable`（500，未接 LockService，如 `--intend-probe` 与旧测试夹具）。

- `GET /lock/state` → 200 `{ok:true, configured:<bool>, face:{enabled,mainEnrolled,cameraAvailable,modelReady}, rules:[{id,kind,match,name,enabled,hasOwnPin,hasFace}]}`。`configured = LockService::configured()`（主 PIN 是否已设置）；`face` 四字段取 `faceEnabled()` / `faceMainEnrolled()` / `faceCameraAvailable()` / `faceModelReady()`；`rules` 按 `LockService::rules()` 原顺序（含默认的「任务管理器」规则），每条只下发上述 7 个公开字段（`hasFace = rule.face.has_value() && rule.face->isValid()`）——**不下发 `pin`/模板/blob/哈希/`faceUsable`/`faceInherited`**。非 GET → 405。
- `POST /lock`（立即锁定，等价 PC `Win+Shift+P` / 托盘「锁定屏幕」；body 空或 `{}` 忽略）→ GUI 线程调 `ShellController::lockNow()`，调用后读 `LockService::idleLockVisible()` 作为 `locked`：已锁屏 `true`；未设主 PIN / 应用锁遮罩显示中 / 已在锁屏 / 未接 `lockNow` 不可用（500）→ `false` 或不可用。200 `{ok:true, locked:<bool>}`。非 POST → 405。审计 `op:"lock"`。
- `POST /lock/rule/enabled` — body `{id, enabled:<bool>, pin?}`：
  - `enabled:true`：**不验 PIN**（镜像 PC `LockPage`；带 `pin` 也忽略）→ `setRuleEnabled(id,true)` → 200 `{ok:true, id, enabled:true}`。
  - `enabled:false`：必须带非空 `pin`（缺失/空/非字符串 → 400 `invalid_pin`，绝不调 `verifyPin("")`）；`verifyPin(pin)` 失败 → 403 `bad_pin`，`error` 原样取 `LockService::actionError()`（含冷却秒数）；成功 → `setRuleEnabled(id,false)` → 200 `{ok:true, id, enabled:false}`。
  - 缺/非字符串 id、`enabled` 非 bool → 400 `invalid_rule`；非 JSON → 400 `invalid_json`；规则不存在 → 404 `unknown_rule`（`error:"规则不存在"`，在 PIN 校验之前判定）。审计 `op:"lock_rule_enabled"`，`status:"ok"|"bad_pin"|"error"`。
- `POST /lock/rule/pin` — body `{id, pin, value}`（`pin` = 主 PIN；`value` = 新独立 PIN，空串/纯空白 = 清除）：
  - 先验主 PIN：失败 → 403 `bad_pin`（`error` 取 `actionError()` 原文）；成功 → `setRulePin(id, value)`：`value` 去首尾空白为空 → 清除（`hasOwnPin:false`）；否则必须 6 位 ASCII 字母数字，不合法 → 400 `invalid_pin`（`error` 原文「独立 PIN 需为 6 位数字或英文字母」），且**不写 `lock.json`**；成功 → 200 `{ok:true, id, hasOwnPin:<bool>}`（按规则当前 `pin.has_value()`）。
  - 缺字段/类型错 → 400 `invalid_json`/`invalid_rule`/`invalid_pin`（`value` 必须出现且为 string）；规则不存在 → 404 `unknown_rule`（先于 PIN 校验）。审计 `op:"lock_rule_pin"`（**不记 pin/value/哈希/salt**）。
- `POST /lock/rule/delete` — body `{id, pin}`：验证主 PIN → `removeRule(id)` → 200 `{ok:true, id}`；错/缺 `pin` 同上 403 `bad_pin`/400 `invalid_pin`；规则不存在 404 `unknown_rule`。审计 `op:"lock_rule_delete"`（不记 pin）。
- `POST /lock/face/enabled` — body `{enabled:<bool>}`：**不验主 PIN**（开/关都不验，镜像 PC `LockPage` 的人脸开关；带 `pin` 也忽略）→ GUI 线程 `setFaceEnabled(enabled)` → 200 `{ok:true, enabled:<LockService::faceEnabled() 实际值>}`。非 JSON/非对象 → 400 `invalid_json`；`enabled` 缺/非 bool → 400 `invalid_face`。关闭会停掉进行中的识别 worker；打开时已有模板且模型未就绪会触发模型下载（PC 原行为）。审计 `op:"lock_face_enabled"`，`status:"ok"|"error"`。
- `POST /lock/face/delete` — body `{target?: "" | ruleId, pin}`（`target` 省略/null/`""` = 主人脸；规则 id = 该规则独立人脸）：
  - 校验顺序：JSON/类型 → `target` 非空时规则存在 → 主 PIN 验证 → `deleteFace(target)`。
  - 非 JSON → 400 `invalid_json`；`target` 非字符串且非 null/省略 → 400 `invalid_face`；`pin` 缺/空/非字符串 → 400 `invalid_pin`（**绝不调 `verifyPin("")`**）；`target` 非空且规则不存在 → 404 `unknown_rule`（`error:"规则不存在"`，在 PIN 校验之前）；错主 PIN → 403 `bad_pin`（`error` 原样取 `actionError()`）。
  - 成功 200：主人脸 `{ok:true, target:"", mainEnrolled:false}`；规则人脸 `{ok:true, target:<ruleId>, hasFace:false}`。幂等：本来没有脸也 200。删除主人脸只清主人脸（`deleteFace("")`），不动规则独立人脸；保存 `lock.json`。审计 `op:"lock_face_delete"`，`name:"main"` 或 ruleId，`status:"ok"|"bad_pin"|"error"`（不记 pin/blob/模板/哈希）。

### 15.2 实现与安全口径

- **线程模型**：`IntendHttpServer` 构造新增 `LockService *lock = nullptr, std::function<void()> lockNow = {}`（`main.cpp` 传 `controller.lockService()` 与 `[&controller]{ controller.lockNow(); }`）。HTTP 连接线程不得直接碰 `LockService`（GUI 线程对象）：每个请求在 `lock` 对象线程上用**一次** `QMetaObject::invokeMethod(..., Qt::BlockingQueuedConnection)` 完成「规则存在性 → `verifyPin` → 变更 → 读 `actionError()`」整段，避免竞态；同线程（单测主线程）直接同步执行。`lockNow` 也在同一 GUI 线程调用后读 `idleLockVisible()`。
- **服务端强制主 PIN**：`LockService::setRuleEnabled/setRulePin/removeRule/deleteFace` 自身不验 PIN（PC 端靠 `LockPage.qml` 弹 `askPin`），HTTP 端点必须在服务端先 `verifyPin`（人脸开关两个方向都不验 PIN，不属此列）；空 `pin` 一律 400 拒绝（`verifyPin("")` 在有人脸/指纹 grant 时会放行并消费 grant，绝不能传进去）。
- 失败计数沿用 `LockService` 全局 guard（与 PC PIN 弹窗共享）：连续 5 次错 → 冷却 30s，10 次 → 300s；成功验证清零；错误文案直接用 `actionError()`。手机输错 PIN 也会让 PC 端 PIN 弹窗进入冷却（预期）。
- **不下发敏感数据**：响应与审计行均不含 PIN 明文、PIN 哈希/salt、人脸模板/blob；`/lock/state` 只给上述公开字段与 `face` 四布尔；审计 `name` 记规则 id（或 `"main"`/空），`error` 记中文错误说明。
- 不提供人脸录入/上传/摄像头预览/继承主人脸开关/按规则人脸开关/模板上传、指纹端点、添加规则、运行中应用枚举、暂停/恢复、改主 PIN、密保/恢复码的 HTTP 入口（写/删/改名仍只经 PC Agent 或本机 GUI）。
- 单测：`tests/test_core.cpp::intendLockBridge`（未接 LockService → 500；`/lock/state` 规则 7 字段 + `face` 四字段与无敏感泄漏（无 pin/blob/templates/faceUsable/faceInherited）；`/lock` 未配置 false / 已配置 true；enabled 开不验/关验 PIN/错 PIN 403/未知规则 404/写盘；rule/pin 错主 PIN、非法格式 400、设置与清除、`lock.json` 无明文；delete 错 PIN/成功/未知；face/enabled 关开无 PIN、非法 400、写盘；face/delete 缺/空 pin 400、target 非 string 400、未知规则 404 先于 PIN、错 PIN 403、删规则脸不动主人脸、删主人脸、幂等、写盘；审计六类 op 且无 PIN/salt/hash/blob/templates；鉴权 403 `unauthorized` 与 CORS 回归）。
