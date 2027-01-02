# Tender「远程主机」（Remote）规格

> 2027-01-03 范围裁决：**只做两台 Tender 主机（Windows）之间的远程桌面，不涉及移动端 / H5 / WSS / 离线队列**。定位不是 RDP 的替代品，而是 **RDP 缺少的语义壳层远程**：命令优先 + 壳层模型同步 + 按需单帧截图/点击兜底 + 文件/配置直接导入本机。
>
> 复用现有 `NearbyCrypto` / `NearbyChannel` / `NearbyStore` / 文件传输引擎作为底座；**不复用** Away 的 exchange/Agent/自动接收语义，也不复用 InTend 手机桥（47658）与 Away 开关生命周期。

- 日期：2027-01-03
- 状态：规格定稿，待实现
- 适用代码：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender`
- 相关文档：`docs/SPEC-AWAY.md`（附近 / 离开一下）、`docs/SPEC-NEARBY-TRANSFER.md`（信任与断点续传基础）、`docs/SPEC-CAPTURE.md`（WGC 截屏）、`docs/SPEC-INTEND.md`（手机桥，本文不涉及）
- 相关技能：`tender-shell-integration`、`tender-away-wan-relay-vps`、`tender-nearby-transfer-dev`、`tender-capture-record-ocr`、`tender-file-manager-takeover`、`tender-ui-component-library`、`tender-away-m2-session-cli`
- 本文件定义行为、协议与边界；实现进度与踩坑写进 HANDOFF / 技能，不在这里堆日志。

---

## 1. 目标与已拍板决策

### 1.1 场景

两台装有 Tender 的 Windows 主机：**A = 被控端（host）**、**B = 控制端（controller）**。

1. A 在设置 → 扩展工具 →「远程主机」开启被控开关（`remote.enabled`），显示配对入口与在线状态。
2. B 与 A 完成配对（同局域网沿用附近传输的 SAS 配对；跨网用中继配对码 + SAS），双方把对方公钥固定进 `nearby.json`。
3. B 连接 A（同网段优先 UDP 发现 + TCP 直连；跨网经 Go 中继）：
   - B 在本机用 Tender 自己的 QML 组件**本地渲染** A 的开始屏应用、任务栏、窗口列表、通知、远端文件源；交互通过**命令**发给 A 执行，B 端 UI 先响应再校正。
   - B 可以浏览 A 的桌面目录与文件（**只读**）并把选中的文件/目录**拉取到本机**（默认 `Desktop\Tender 远端\<设备名>\`）；可以导出 A 的 Tender 配置为 profile 并在本机预览/按需应用（默认不覆盖本机配置）。
   - 第三方应用内部等无法用命令表达的操作，走**按需单帧截图 + 点击/按键/输入兜底**（默认关闭，需 A 端授权；不是连续视频流）。
4. A 端全程有远程会话指示；可随时断开；铜雀 / 闲置锁屏触发时远程立即暂停并断开；UAC / 登录安全桌面不接管。

### 1.2 已拍板（不可在实现中自行推翻）

| 项 | 决策 |
|---|---|
| 范围 | **仅两台 Tender 主机**（Windows）；不做手机 / H5 / 浏览器端 |
| 定位 | 语义壳层远程 + 命令优先 + 按需像素兜底；**不是 RDP 替代**；不做多会话隔离 |
| 传输 | 同网段 TCP 直连；跨网经 Go 中继；**v1 不做 P2P/WebRTC 打洞** |
| 中继语言与形态 | **Go 单静态二进制**，放本仓 `relay/`；单端口 443 TLS（ALPN `tender-relay/1`），服务端自己用 ACME 管证书；**无 WSS/HTTP API/静态 H5** |
| 中继职责 | 设备注册、配对码转发、逻辑流路由与流控；**不存文件、不存消息、无离线队列**；只看见路由头与外层帧，不解析端到端密文 |
| 端到端加密 | 复用 Nearby 握手与 `AES-256-GCM` 帧；A↔B 之间端到端加密，中继是盲转 |
| 协议语义 | 新增 `RemoteProtocol`/`RemoteSession`；**不复用** Away 的 `request/result` exchange、Agent、防乒乓预算 |
| 文件面 | **只读**：A 只提供列目录 / stat / 搜索 / 拉取；v1 不提供 B→A 的写入、删除、移动、改名；无远程 shell/进程/注册表/服务操作 |
| 配置面 | 只导出安全白名单分区为 profile；绝不导出密钥/凭证/PIN/私钥/模型/用户数据；应用前先备份本机 `config.ini` |
| 权限 | 每台已配对设备有独立能力开关；每次会话默认 A 端人工确认（30s 超时拒绝），可显式设置「自动允许已信任设备」；`input_fallback` 默认关闭 |
| 像素兜底 | 仅**按需单帧**（WGC → 最长边 1280 JPEG q75）；v1 不做连续视频流、不做拖拽/鼠标移动流 |
| 端口 | 远程直连 **TCP 47660**、局域网发现 **UDP 47661**、中继 **TCP 443**；不动现有 47654 / 47656 / 47657 / 47658 |
| 生命周期 | `remote.enabled` 独立于 `away.enabled`；重启恢复；锁屏 / 铜雀应用锁触发即暂停并断开；不后台抓屏 |
| 开关/配对命名 | 功能名「远程主机」（英文 Remote）；页面 `RemotePage.qml`，路由 `remote`；QML context property `Remote` |
| 开关信任 | 远程配对与附近共用 `nearby.json` 身份与公钥 pinning；解除远程授权与「从附近移除信任」是两个动作（见 §7.2） |

### 1.3 非目标（v1 明确不做）

- 不实现 RDP 协议，不远程 Windows 登录界面、UAC 提权框、Ctrl+Alt+Del 安全桌面、DRM 保护画面。
- 不给每个连接独立 Windows 会话，不做多用户同时登录，不做本地锁屏后远程解锁（铜雀 / 闲置锁屏不能经远程输入 PIN）。
- 不做手机 / H5 / 平板客户端，不做官网、账号体系、云同步。
- 不做离线消息队列、不做中继文件存储、不做 P2P 打洞、不做 TURN/WebRTC。
- 不做连续屏幕视频流、音频重定向、剪贴板同步、打印机/智能卡/摄像头重定向。
- 不做远程文件写入/删除、不做远程 shell/终端、不做任意程序安装/卸载。
- 不自动提权；不能操作高完整性级别（管理员）窗口中的点击输入（UIPI 限制如实返回错误）。

---

## 2. 复用的现有机制与边界

### 2.1 直接复用

| 现有资产 | 位置 | 用途 | 改动 |
|---|---|---|---|
| `NearbyCrypto`（CNG + DPAPI） | `src/core/NearbyCrypto.h` | P-256 身份、ECDH、HKDF、AES-256-GCM、SHA-256、Base32 | 零改动 |
| `NearbyChannel` 握手 + `FrameCodec` | `src/core/NearbySecureChannel.{h,cpp}` | 会话 E2E 握手、加密帧、`msgId`/计数器防重放 | 把 `SocketIo` 从 `QTcpSocket*` 抽象为字节流接口（§4.6）；现有 Nearby/Away 行为与测试不变 |
| `NearbyStore` | `src/core/NearbyStore.h` | 设备身份、`nearby.json` 信任列表、公钥 pinning、热点备份（远程不用热点） | 不改文件格式；远程只新增使用方 |
| `AwayDiscovery` 的发现报文模式 | `src/core/AwayDiscovery.{h,cpp}` | 同网段 UDP 发现的模型（无认证提示 + TCP 直连握手） | 新建独立 `RemoteDiscovery`（端口 47661、`remote-find/remote-here`），不共享 Away responder |
| `NearbyTransport` 文件引擎 | `src/core/NearbyTransport.{h,cpp}`、`NearbyTransferService` 中的分块/续传/命名逻辑 | 4 MiB 分块、窗口 ACK、`.tender-part`、SHA-256、keep-both、原子改名、断点续传 | 抽成不依赖热点的共享分块 helper 或直接在远程文件通道复用协议语义；不启动 Nearby 的扫描/入网流程 |
| `FileTransferService::keepBothName`、`NearbyProtocol::sanitizeFileName` | `src/core/` | 导入文件同名不覆盖、文件名净化 | 直接复用 |
| WGC 截屏管线 | `src/core/CaptureService.*`（见 `SPEC-CAPTURE.md`） | 按需单帧抓指定窗口/区域 | 抽取可复用的采集函数，窗口模式不启动录屏/标注 UI |
| 应用注册表 / 窗口枚举 / 主题 | `src/core/AppRegistry.*`、`WindowTracker.*`、`Settings.*` | 壳层模型快照数据源 | 新增只读序列化导出，不改变现有行为 |
| Settings 配置读写 | `src/core/Settings.*` | 新配置键、导出白名单 | 新增 `remote.*` 键 |

### 2.2 明确不复用

| 现有机制 | 不复用原因 |
|---|---|
| `AwayProtocol` 的 `request/progress/result/error` exchange、`AwayAgent`、防乒乓预算、`AwayStore` 会话记录 | 远程桌面是长连接命令/事件协议，与「一问一答 + LLM 工具循环」不同；混用会破坏 Away 现有协议与测试 |
| Away 的「已信任设备自动接收文件 / 全机可写可删」 | 远程文件面 v1 只读且由 B 主动拉取；A 端不接收写入 |
| Away 的 `away.enabled` 开关、监听、热点兜底、InTend 手机桥（47658） | 产品语义不同；远程独立开关/独立服务/独立端口 |
| `SPEC-AWAY.md` 中「不跨互联网、无中继」条款 | 仅约束 Away；远程跨网中继由本规格定义，不修改 Away 现有行为 |
| `AwaySession` 的自动授权/无确认 | 远程控制默认每次人工确认、能力分级、可见指示 |

### 2.3 端口与资源占用

| 用途 | 端口 | 协议 | 说明 |
|---|---|---|---|
| Nearby 传输 | TCP 47654 | TLS（Nearby 握手） | 不动 |
| Away（离开一下） | TCP 47656 / UDP 47657 | Nearby 帧 | 不动 |
| InTend 手机桥 | TCP 47658 | HTTP | 不动；远程禁止使用 |
| **远程直连** | **TCP 47660** | Nearby 握手 + 加密帧 | 同网段/指定主机；防火墙规则名 `Tender Remote` |
| **远程发现** | **UDP 47661** | JSON 广播/单播 | 仅同网段提示，不构成认证 |
| **中继** | **TCP 443** | TLS 1.3（ALPN `tender-relay/1`）+ 中继帧 | 部署在 VPS；Tender 出站连接 |

- 端口占用时明确报错（`port_in_use`），不静默换端口；跨网只用出站 443，无需在路由器做端口映射。
- 远程服务不占用 47656/47657，不要求开启 Away。

---

## 3. 角色、信任与权限

### 3.1 角色

- **A（host / 被控端）**：开启 `remote.enabled` 后监听 47660 + UDP 47661，并向中继注册（若配置 `remote.relayUrl`）。负责授权、提供壳层模型与只读文件/配置数据、执行命令、按需抓屏与输入注入。
- **B（controller / 控制端）**：从已配对列表选择 A，建立会话；本地渲染 A 的壳层模型，发命令、拉文件、导出配置、请求截图/点击。
- **Relay（中继）**：Go 单二进制；设备注册与 token、配对码转发、逻辑流路由与流控、心跳；不解析载荷。

### 3.2 身份、信任与配对

- 身份沿用 `NearbyStore` 的长期 ECDSA P-256 身份（`nearby.json`，DPAPI 私钥）与 `deviceId`。远程不生成第二套身份。
- **同局域网配对**：直接复用现有附近传输的 6 位 SAS 配对流程把对方公钥固定进 `nearby.json`；配对成功后远程立即可用，无需再配对。
- **跨网首次配对**（两台主机从未配对过，或只经中继接触）：
  1. A 在「远程主机」页选择「配对跨网设备」；若尚未注册中继则先完成中继注册，A 向中继发 `pair.create`，中继生成 6 位 Crockford Base32 配对码（一次性、TTL 10 分钟、失败 5 次作废），A 屏幕显示配对码（含过期倒计时）。
  2. B 输入配对码并填写本机显示名后发 `pair.claim`；中继把 `pair.request {hostDeviceId, guestDeviceId, guestName, guestPubKeyHash}` 转给 A；A 弹窗显示对方设备名 / deviceId / 公钥指纹，允许后建立配对逻辑流。
  3. A、B 在该逻辑流上跑现有 Nearby 握手（`NearbyChannel::performHandshake`）：双方验证身份签名、ECDH、显示 6 位 SAS（现有推导 `SHA-256("sas|v1|" + transcript)`，必须覆盖双方身份公钥与临时 ECDH 公钥，防止中继替换公钥）。
  4. 双方核对 SAS 一致并各自点击确认；握手成功后把对方 `deviceId` + 公钥写入 `nearby.json`（`trustPeer`），中继返回 `pair.result {hostDeviceId, hostName, hostPubKeyHash}` 给 B，B 校验公钥指纹与握手一致。
  5. 配对码用后即删；SAS 不一致/一方拒绝/超时（60s）→ 失败，不写入信任列表。
- **已配对设备跨网连接**：B 直接向中继 `open` 到 A（双方凭各自 token 注册），A 用 `nearby.json` 验证 B 的握手身份；不要求配对码，但仍跑完整 E2E 握手与 SAS 校验（已 trusted 时无需人工比 SAS，但握手失败/公钥不匹配一律断开）。
- **中继设备 token**：设备首次向中继注册时签发 32 字节随机 token（服务端只存 SHA-256 哈希）；Tender 用 DPAPI（描述串 `TenderRemoteRelayToken`）保存在 `remote.json`。token 用于中继注册与防止冒用 `deviceId`；中继管理员可 `token revoke` 吊销。吊销只影响中继路由，不影响局域网直连与 Nearby 信任；重新注册需重新配对。

### 3.3 会话授权与权限分级

- **每次远程会话默认需要 A 端确认**：握手验证身份为 `trusted` 后，A 弹出授权对话框：
  - 显示：对方设备名 / deviceId / 公钥指纹、请求的能力（由 B 在 `session.request` 提出）、提示「允许后对方可查看本机壳层信息与只读文件」；
  - 按钮：允许本次 / 总是允许此设备 / 拒绝；30 秒无操作按拒绝处理并回 `session.rejected{code:"timeout"}`。
  - 设置 `remote.autoAllow=true` 或单设备 `autoAllow=true` 时跳过弹窗（自动允许本次）；首次配对默认 false。
- **能力（capabilities）**：会话建立时协商，取「A 对该设备的授权」∩「B 请求」：

| 能力 | 内容 | 默认（A 端） | 备注 |
|---|---|---|---|
| `shell` | 壳层模型快照/订阅（任务栏、窗口、开始屏应用、通知只读） | 开 | 可单独关 |
| `apps` | 启动应用（`app.launch`） | 开 | 只允许 AppRegistry 里已注册应用 |
| `window` | 聚焦/最小化/最大化/还原/关闭/贴靠窗口 | 开 | 仅当前用户可见窗口 |
| `fs_read` | 只读列目录 / stat / 搜索 / 拉取文件 | 开 | 受 Windows ACL；无白名单（与操作者相同权限），但只读 |
| `config_export` | 导出安全白名单配置 profile | 开 | 不导出密钥/凭证（§5.6） |
| `screen_capture` | 按需单帧截图（窗口/区域） | 开 | 频率上限 5 次/秒；不可抓 DRM/安全桌面 |
| `input_fallback` | 点击/按键/文本/滚轮注入 | **关** | 必须 A 端显式开启；开启后每次点击仍可被 A 立即急停 |

- 单设备能力配置存 `remote.json`（按 `deviceId`），可在「远程主机」页逐项开关；B 请求的能力超出授权时在 `session.accepted` 中降级并列出被拒能力，B 对应 UI 禁用并说明原因。
- **A 端可见性与急停**：
  - 会话活跃期间，A 任务栏托盘/Tender 指示区常显「远程会话中 · <B 名称>」；开始屏/页面顶部显示红色提示条；提供「立即断开」按钮，单击立即关闭会话（不等 B 确认），并暂停后续连接 5 秒。
  - 屏幕抓取时若 A 正在被远程操作，A 托盘图标短暂高亮（不弹全屏遮罩，避免打断）；输入注入事件写入审计并可在会话日志查看。
- **单会话限制**：A 同一时刻只允许 1 个活跃远程会话；第二个连接收到 `session.rejected{code:"busy"}`。B 同一时刻只允许 1 个活跃远程会话（切到另一台主机先确认断开旧会话）。

### 3.4 安全边界（如实说明）

- **安全桌面不接管**：Windows 登录界面、UAC 提权框、Ctrl+Alt+Del 安全桌面、锁屏界面不在 Tender 控制范围；抓屏/输入在这些场景返回 `secure_desktop` / `capture_denied`，不做绕过尝试。
- **高完整性窗口**：以普通用户权限运行的 Tender 无法向管理员窗口注入点击/按键（UIPI），返回 `input_blocked_uipi`；`window.close` 等 WM 消息对提权窗口可能被拒绝，如实返回错误。不自动提权。
- **铜雀应用锁 / 闲置锁屏**：锁屏状态一出现（`LockService::overlayVisible()` 或闲置锁屏可见），A 立即暂停远程会话（关闭文件通道与截图、拒绝命令），并广播 `session.paused{reason:"locked"}`；超过 5 分钟未解锁或 B 重连则直接关闭。**远程不能解锁、不能输入 PIN、不能操作铜雀遮罩**。解锁后不自动恢复旧会话，需要 B 重新连接并在 A 端重新确认（除非 autoAllow）。
- **文件面只读**：`fs.*` 与 `transfer.pull` 只能读；没有任何写入/删除/移动/改名/执行命令。即使 B 被攻破，也不能经远程协议修改 A 的文件系统（命令注入面仅 app/window/input）。
- **配置不泄露**：导出白名单只含可移植 UI/偏好设置；密钥类（DPAPI blob、`nearby.json` 私钥、`away.json` API Key、`lock.json`/PIN/密保、`remote.json` token、InTend token、会话/通知/剪贴板/状态/提醒/使用时长等用户数据）一律排除。
- **屏幕内容**：只按需抓取请求的窗口/区域，不做后台连续抓屏；抓取结果仅发给当前已授权 B；不落盘（除非 B 本机保存）；`screen.capture` 与被抓窗口重叠的窗口内容一并可见（WGC 语义），A 端授权文案需说明。
- **中继不可信假设**：中继能看到路由元数据（谁在何时连谁、流量大小、IP）与设备 token 哈希；看不到会话内容（E2E）。配对依赖 SAS 人工核对防御中继 MITM。中继运维者可拒绝服务或做流量分析，无法伪造内容。
- **审计**：见 §7.3；所有连接、授权、命令、文件拉取、截屏、输入注入、断开/失败均记录，不含密钥与输入文本正文。

---

## 4. 网络与传输架构

### 4.1 拓扑

```
同网段：  B ── UDP 47661 发现 ──▶ A ── TCP 47660 直连（Nearby 握手 + E2E 帧）
跨网：    B ── TLS 443 ALPN tender-relay/1 ──▶ Go relay ◀── TLS 443 ── A
                              （逻辑流复用；中继盲转密文）
```

- 选择顺序：配置了 `remote.relayUrl` 且对端在线时优先尝试**中继**（跨网）；若局域网发现到同 `deviceId` 主机且端口可达，优先**局域网直连**（更低延迟、不占中继带宽）。两者同时存在时允许 B 选择「直连优先 / 中继优先」，默认直连优先。
- 中继始终只用出站 443，不需要在 A 侧路由器做端口映射；局域网直连需要防火墙放行入站 TCP 47660/出站 UDP 47661。
- **不做热点兜底**：Away 的 `Tender-*` 热点/BLE 发现不用于远程；不同网络一律走中继。
- **v1 不做 P2P/QUIC 打洞**；后续 v2 可加，但协议保留 `remote.relayUrl` 与直连两条路径不变。

### 4.2 局域网发现与直连

- 新模块 `RemoteDiscovery`（参照 `AwayDiscovery` 的 UDP 模型，端口 **47661**）：
  - B 广播：`{"type":"remote-find","v":1,"deviceId":"<B>","nonce":"<随机>"}`（发往 `255.255.255.255:47661`、各网卡子网广播地址与 `127.0.0.1:47661`）。
  - A 单播应答：`{"type":"remote-here","v":1,"deviceId":"<A>","name":"<A 设备名>","tcpPort":47660}`。
  - 发现只是提示，不构成认证；TCP 连接后必须完成 §4.3 握手与 trusted 校验。
- 直连 TCP 47660：
  - 复用 `NearbyChannel::performHandshake(SocketIo&, NearbyStore&, senderSide)`；trusted 校验沿用 `NearbyStore::isTrusted(deviceId, pubKey)`（公钥不匹配即拒）。
  - 握手完成后进入 `RemoteSession`（§5），与中继会话使用同一套加密帧协议。
  - 握手失败/非 trusted：发送一次 `error{code:"untrusted"}` 后断开并审计；不进入命令处理。

### 4.3 公网中继（Go 服务端）

- 服务端代码放本仓 `relay/`（Go 1.26，优先纯 Go、`CGO_ENABLED=0` 交叉编译 Linux 二进制）；单端口 **TCP 443**，TLS 1.2+（优先 1.3），ALPN 仅接受 `tender-relay/1`（其他 ALPN/HTTP 请求直接关闭或返回 TLS 错误；v1 不提供任何 HTTP/WSS 接口）。证书用 Go `autocert` 自动申请/续期（ACME HTTP-01 需要 80 端口，或 DNS-01；部署时按实际选择，见 §11）。
- **设备注册**：Tender 启动远程服务或连接时建立一条到中继的 TLS 长连接，首帧 `register`：
  - 带 token：中继校验 `deviceId` 与 token 的 SHA-256 哈希匹配且未吊销 → `register-ok`；
  - 不带 token（新设备）：中继为该 `deviceId` 创建记录并签发随机 token（仅在 `register-ok` 返回一次；若 `deviceId` 已存在则返回 `token_required`）；
  - 一个设备可保持 1 条中继连接（新连接替换旧连接并关闭旧连接）；`ping/pong` 20s 保活，60s 无响应关闭；重连指数退避（1s→30s 上限）。
- **配对码**：`pair.create`（需注册）→ `pair.created{code,expiresAt}`；`pair.claim{code,name}` → 中继校验后向 host 连接发 `pair.request{hostDeviceId, guestDeviceId, guestName, guestPubKeyHash}`；host 发 `pair.accept{code,accept}` → 中继创建逻辑流（或转发 `open`）并通知 guest `pair.result{hostDeviceId,hostName,hostPubKeyHash}`；拒绝/过期/5 次失败删码。配对码只做「找到对方并引导 E2E 握手」，中继不因此获得信任。
- **逻辑流**：设备间一条会话由若干逻辑流组成（`control`、`media`、`files`），中继只负责按 `streamId` 转发与流控（§4.5）：
  - 发起方发 `open{stream,to,sessionId}`；中继若目标在线则转发给目标，目标回 `open-ok{stream}` / `open-reject{stream,code}`，中继回传发起方；目标离线回 `open-reject{code:"peer_offline"}`。
  - 流建立后双向 `data{stream,payload}`、`credit{stream,bytes}`、`close{stream,code}`。
  - 中继不解析 `payload`；不落盘、不缓存数据帧（只做内存中流控转发）；目标不在线/流已关闭时丢弃并回 `error`。
- **无离线队列**：目标不在线即失败，B 端显示离线；远程桌面要求双方在线。配对码/device token 之外无持久化业务数据。
- **速率与配额**（默认值，配置可调）：`register` 10 次/分/IP；`pair.create` 5 次/分/设备；`pair.claim` 5 次/分/IP；`open` 30 次/分/设备；每设备最多 16 条逻辑流；每流接收缓冲 ≤ 2 MiB；单帧载荷 ≤ 256 KiB；`ping` 20s。超限返回 `error{code:"rate_limited"|"too_many_streams"}`，严重滥用断开并按 IP 临时限流。
- **服务端日志**：只记连接/断开（deviceId、IP、字节数）、配对事件、错误码、限流；**不记 payload、不记 token**；不写业务内容。

### 4.4 中继外围帧（TLS 内，L1）

- 帧格式：`u32be headerLen | header(UTF-8 JSON) | payload(bytes)`；`headerLen ≤ 8192`；`payload ≤ 262144`（逻辑流的 `data` 帧载荷；更大的应用数据由上层分片）。
- `header` 公共字段：`v:1, type, ...`。类型全表：

| type | 方向 | 字段 | 说明 |
|---|---|---|---|
| `register` | C→S | `deviceId,name,pubKeyHash,token?` | 首帧；token 为空表示新设备注册 |
| `register-ok` | S→C | `deviceId,token?,expiresIn?` | 新设备返回 token（仅此一次）；老设备不返回 |
| `pair.create` | C→S | — | 生成配对码 |
| `pair.created` | S→C | `code,expiresAt` | 6 位 Crockford Base32 |
| `pair.claim` | C→S | `code,name` | guest 认领 |
| `pair.request` | S→C(host) | `code,guestDeviceId,guestName,guestPubKeyHash` | host 弹窗 |
| `pair.accept` | C→S(host) | `code,accept` | host 确认/拒绝 |
| `pair.result` | S→C(guest) | `ok,hostDeviceId,hostName,hostPubKeyHash,error?` | 仅转发；真正 E2E 握手在逻辑流上 |
| `open` | C→S; S→C(peer) | `stream,to?,sessionId,from?` | 请求建立逻辑流；中继填入 `from` |
| `open-ok` / `open-reject` | C→S; S→C(peer) | `stream,code?` | 目标接受/拒绝 |
| `data` | 双向 | `stream` + payload | 原始字节；受 credit 约束 |
| `credit` | 双向 | `stream,bytes` | 增加对端可发送额度 |
| `close` | 双向 | `stream,code?` | 关闭逻辑流 |
| `ping` / `pong` | 双向 | `ts` | 20s 保活 |
| `error` | S→C | `code,message,stream?` | 协议/流控/限流错误 |

- 流控：每个方向初始 credit `1 MiB`；发送方每发 `data` 扣减 `payload.size()`，不得为负；接收方在把数据交给上层消费后发 `credit{bytes}`；中继维护每流每方向待转发上限（`2 MiB`），超限则暂停读取对应连接/反压 TCP，不丢控制流数据。流关闭后归还所有额度。
- 协议错误（超长 header、未知 type、非法 stream、credit 透支）→ `error` 后关闭该流或连接；记录日志。

### 4.5 端到端加密与逻辑流

- **握手**：B 对 A 的 `control` 流上运行现有 `NearbyChannel::performHandshake`（与局域网直连完全同一实现）；握手成功得到 `keyC2S/keyS2C` 与 peer 身份。直连时 `control` 就是 TCP 流；中继时 `control` 是第一条逻辑流（`sessionId` 由 B 生成 16 hex）。
- **子通道密钥**：`media` / `files` 逻辑流不重新握手，使用握手密钥经 HKDF 派生：
  - `ikm = keyC2S || keyS2C`（64 字节）
  - `salt = SHA-256("tender-remote/v1|" + sessionId + "|" + channel + "|" + streamSalt)`，`streamSalt` 为 16 字节随机数，由 B 在加密的 `channel.open` 控制消息中发送；
  - `info = "c2s"` 与 `"s2c"`；各输出 32 字节作为该通道方向 key，计数器从 0 开始，重新实例化 `NearbyChannel::FrameCodec`。
- **通道**：
  - `control`：JSON 帧（复用 `FrameCodec`；握手后沿用握手建立的 codec 计数器），做会话控制/命令/事件/模型同步/配置导出；单帧明文 ≤ 64 KiB。
  - `media`：按需截屏帧与二进制元数据；明文帧格式 `u32be jsonLen | jsonMeta | binaryBody`（JPEG）；单帧 ≤ 512 KiB。
  - `files`：文件分块（§5.5）；明文帧同样 `u32be jsonLen | jsonMeta | binaryChunk`，chunk ≤ 64 KiB 分片（应用层 4 MiB 逻辑块跨多帧）。
- **通道建立**：B 在 `control` 上发加密的 `channel.open{channel:"media"|"files", relayStream:<id>, streamSalt:<hex>}`；A 回 `channel.ok{channel}`；随后双方在该 relay 流上使用派生后的 `FrameCodec`。**所有通道（含 control）在握手完成后统一使用 `ChannelMux` 帧格式**：`u8 channelTag | u32be len | 12B nonce | ciphertext+tag`，`channelTag`：`C=0x01`（control）/`M=0x02`（media）/`F=0x03`（files）；中继模式下每个通道独占一条逻辑流但仍带 tag（保持两端代码统一），直连模式同一 TCP 连接可交错承载三种 tag（`ChannelMux` 按 tag 分发）。`control` 使用握手建立的 `FrameCodec`（计数器继续递增），`media`/`files` 使用 HKDF 派生的 `FrameCodec`（计数器各自从 0 开始）。握手本身（`performHandshake`）仍走裸字节流，不经 `ChannelMux`。
- **上限**：单控制 JSON 帧 ≤ 64 KiB；单 `data` 帧 ≤ 256 KiB；文件/媒体单帧 ≤ 512 KiB；超限断开并审计。重放由每通道独立发送计数器 + 计数器 nonce 防护（沿用 `FrameCodec` AAD 含方向/类型的既有语义）。
- **为什么这样分**：文件/媒体走独立逻辑流 + 独立流控，不阻塞控制命令（无队头阻塞）；中继只看到流级别流量，看不到内容；两个通道也便于后续做媒体丢帧。

### 4.6 客户端传输层抽象

- 现状：`NearbyChannel::SocketIo` 直接依赖 `QTcpSocket*`（`NearbySecureChannel.h`），`AwaySession`/`NearbyTransport` 都用它。为同时支持直连 TCP 与中继逻辑流（且不改 Away/Nearby 现有行为），新增抽象：
  ```cpp
  struct ByteStream {
      virtual bool writeAll(const QByteArray &, qint64 timeoutMs) = 0;
      virtual RecvStatus readExact(int count, QByteArray *out, qint64 timeoutMs) = 0;
      virtual ~ByteStream() = default;
  };
  ```
  `SocketIo` 改为持有 `ByteStream*`；`TcpByteStream` 包装 `QTcpSocket`（现有调用点零行为变化）；`RelayByteStream` 实现逻辑流字节队列（由 `RemoteRelayClient` 的 `data/credit` 喂入，写入时按 credit 分块发送）。中继连接本身用 **`QSslSocket`**（本机 Qt 6.8.3 没有 Qt6WebSockets，也不需要）。
- 控制/媒体/文件通道在直连模式下用 `ChannelMux` 在单 TCP 连接上按 tag 复用；中继模式下每个通道一条 relay 逻辑流。两种模式的 `RemoteSession` 只见 `ByteStream`/通道对象，不见底层传输。

---

## 5. 远程会话协议（RemoteSession v1）

### 5.1 会话建立时序

```
B                                        A
│  open(sessionId) / TCP connect         │
│────────────── 握手 HELLO/confirm ──────▶│  NearbyChannel::performHandshake
│◀───────────── 握手完成（身份 verified）─│
│                                        │ 如果 B 不在 nearby.json / 公钥不符 → error untrusted 断开
│  session.request{requested:[caps],     │
│                  client:{name,version}}│
│───────────────────────────────────────▶│ 校验 remote.enabled / 能力 / 是否需要人工确认
│                                        │   （需要时 A 弹授权框，30s 超时拒绝）
│◀──── session.accepted{sessionId,caps,host:{...},rejectedCaps:[...]}
│  channel.open(media/files) → channel.ok│
│  shell.subscribe{surfaces}             │
│◀──── shell.snapshot + shell.delta ─────│  （模型同步）
│  cmd ... / evt ...                     │  正常交互
│  session.close{reason}                 │
```

- `session.request` 必须是对 `control` 通道握手后的第一条加密业务消息；A 在收到它之后才做开关/能力检查与授权弹窗。A 拒绝时回 `session.rejected{code:"denied"|"timeout"|"busy"|"untrusted"|"disabled"|"locked"}` 后关闭。在 `session.accepted` 之前，双方只允许发送 `session.request` / `session.rejected`；通道建立在 `session.accepted` 之后（见 §4.5）。
- `session.accepted` 字段：`sessionId`（与 B 发起的一致，否则断开）、`caps`（实际授予能力数组）、`rejectedCaps`、`host{name,deviceId,version,os,display:{width,height,scale}}`、`transport:"lan"|"relay"`、`theme`（可选提示）、`limits{captureMaxFps:5, frameMaxWidth:1280, ...}`。
- 心跳：任意加密帧重置空闲；B 每 10s 发 `session.ping{ts}`，A 回 `session.pong{ts}`；30s 无任何入站帧视为断开，双方清理会话。中继层另有自己的 20s ping/pong。
- **断线语义**：任何一端断开/重连都关闭整个会话；v1 不做会话恢复（不续传未完成的屏幕/命令）；文件拉取下次重新发起时由 B 端 `.tender-part` 续传。重连需重新授权（autoAllow 时自动）。
- 同一 A 只允许 1 个活跃会话；A 的 `remote.enabled=false` 时拒绝所有入站（已建立会话立即 `session.close{code:"disabled"}`）。

### 5.2 控制信封（`control` 通道，加密后的 JSON）

```json
{
  "v": 1,
  "type": "cmd|res|evt|session",
  "id": "cmd-a1b2c3d4",
  "cmd": "fs.list",
  "params": { },
  "ok": true,
  "result": { },
  "error": { "code": "not_found", "message": "...", "retryable": false },
  "ts": 1767500000000
}
```

- 请求 `type:"cmd"` 必带 `id`（8–32 字符 `[A-Za-z0-9_-]`）；响应 `type:"res"` 回同一 `id`。事件 `type:"evt"` 带 `event` 名（`shell.delta`、`transfer.progress`、`screen.frame` 等），无 `id` 或带 `reqId`。
- **幂等与去重**：每个方向维护最近 64 个已处理 `id` 的 LRU；重复 `id` 直接返回原响应（或忽略事件回声）；`id` 在会话内唯一。命令默认超时 10s（逐命令表覆盖）；超时回 `error{code:"timeout"}`，A 端能取消的取消执行。
- **取消**：`cmd.cancel{id}` 用于长命令（`fs.search`、`config.export` 等）；文件任务用 `transfer.cancel{jobId}`。
- 单命令响应/事件 JSON ≤ 64 KiB；超过的结果必须分页/分块（`fs.list`、`fs.search`、`shell.snapshot` 按游标/分片）。
- 错误码：`untrusted, denied, timeout, busy, disabled, locked, unsupported, bad_request, not_found, forbidden, exists, too_large, rate_limited, port_in_use, secure_desktop, capture_denied, input_blocked_uipi, window_not_found, cancelled, io_error, disk_full, protocol_violation`。

### 5.3 命令集 v1

命令按命名空间划分；`caps` 为必需能力；未授予能力的命令返回 `forbidden`。

| 命令 | caps | 参数 | 结果 / 说明 |
|---|---|---|---|
| `session.ping` | — | `{ts}` | `{ts}`（内部） |
| `session.close` | — | `{reason?}` | 关闭会话 |
| `shell.snapshot` | `shell` | `{surfaces?:["taskbar","start","windows","notifications"]}` | 见 §5.4；默认全部 |
| `shell.subscribe` | `shell` | `{surfaces:[...]}` | `{rev, ok}`；开始推送 `shell.delta` |
| `shell.unsubscribe` | `shell` | `{surfaces?:[...]}` | 停止推送（缺省全部） |
| `shell.icon` | `shell` | `{iconId}` | `{mime:"image/png", dataBase64, width, height}`（≤ 32 KiB，客户端按 iconId 缓存） |
| `app.list` | `apps` | `{}` | `{apps:[{appId,name,exe,iconId}]}`（来自 AppRegistry） |
| `app.launch` | `apps` | `{appId}` | `{ok, windowId?}`；只允许 AppRegistry 中 app | 
| `window.list` | `window` | `{}` | 等价 `shell.snapshot{surfaces:["windows"]}` 的 windows |
| `window.focus` | `window` | `{windowId}` | SetForegroundWindow；失败返回错误 |
| `window.minimize` / `window.maximize` / `window.restore` | `window` | `{windowId}` | ShowWindow 对应状态 |
| `window.close` | `window` | `{windowId}` | PostMessage WM_CLOSE；不强杀进程 |
| `window.snap` | `window` | `{windowId, position:"left"|"right"}` | 复用现有贴靠逻辑 |
| `fs.roots` | `fs_read` | `{}` | `{roots:[{name:"桌面",path:"C:\\Users\\...\\Desktop",kind:"desktop"}|{kind:"drive",path:"C:\\"}]}` |
| `fs.list` | `fs_read` | `{path, cursor?, limit?≤500}` | `{entries:[{name,type:"file"|"dir",size,mtimeMs,hidden}], next?, path, parent?}`；分页 |
| `fs.stat` | `fs_read` | `{path}` | `{exists,type,size,mtimeMs,attributes}` |
| `fs.search` | `fs_read` | `{query, root?, limit?≤100}` | 优先 Everything IPC，失败回退有界遍历；`{entries, truncated}`；超时 15s |
| `transfer.pull` | `fs_read` | `{items:[{path}], destSubdir?, includeHidden?}` | 见 §5.5；立即返回 `{jobId, files:[{id,relPath,size,mtimeMs}], totalBytes}` 或 `reject{code,message}`；后续走 files 通道 + 进度事件 |
| `config.export` | `config_export` | `{}` | `{manifest, sections}`（§5.6） |
| `screen.capture` | `screen_capture` | `{target:{windowId?|rect?:{x,y,w,h}}, maxWidth?:1280, quality?:75, format?:"jpeg"}` | 异步：先回 `res{ok,reqId}`，图像从 `media` 通道以 `screen.frame` 发回；见 §5.7 |
| `input.click` | `input_fallback` | `{x,y,button:"left"|"right"|"middle",count?:1|2}` | 绝对物理屏幕坐标（见 §5.7）；返回 `{ok}`/错误 |
| `input.key` | `input_fallback` | `{combo:["ctrl","c"]}` | 组合键（最多 4 键同时按下再释放）；返回 `{ok}` |
| `input.type` | `input_fallback` | `{text}` | Unicode 逐字输入，长度 ≤ 2000；`\n` 映射 Enter；返回 `{ok}` |
| `input.scroll` | `input_fallback` | `{x,y,delta}` | 滚轮（±120 的倍数）；返回 `{ok}` |
| `cmd.cancel` | — | `{id}` | 取消未完成命令 |
| `transfer.cancel` | `fs_read` | `{jobId}` | 取消拉取任务并清理 A 端发送状态（B 保留 `.tender-part`） |

- `windowId` 统一用 HWND 的十进制字符串（跨进程窗口句柄在该会话内稳定，窗口关闭后失效）。
- `app.launch` 只允许注册表/开始菜单发现的 app；不提供任意命令行、参数或工作目录。
- 无远程写入/执行类命令（无 `fs.write`、`fs.delete`、`shell.exec`、`process.*`、`registry.*`）。

### 5.4 壳层模型同步（语义层）

同步的 surface（v1）：

| surface | 内容（`shell.snapshot` → `result` 字段） | 数据源 |
|---|---|---|
| `taskbar` | `{pinned:[appId...], running:[{windowId,appId,title,iconId,state:"normal"|"minimized"|"flashing",pinned}]}` | 任务栏固定列表 + 窗口枚举 |
| `windows` | `[{windowId, appId, exeName, title, iconId, state:"normal"|"minimized"|"maximized", rect:{x,y,w,h}, monitor, z}]` | `WindowTracker`/窗口枚举 |
| `start` | `{pinnedApps:[appId...], cardOrder:[...], cardLayout:[...]}`（不含天气/状态等本机内容） | `Settings` + `AppRegistry` |
| `notifications` | `[{id, appName, title, text, ts, source}]`（只读；最近 50 条） | `NotificationService` |

- 快照：`shell.snapshot` 返回 `{rev:<uint64>, surfaces:{...}}`；`rev` 随每次变化单调递增；增量事件：
  ```json
  {"v":1,"type":"evt","event":"shell.delta","rev":123,"changes":{"taskbar":{...},"windows":{...}}}
  ```
  未变化的 surface 不出现；数组类 surface 在变化时送**完整该 surface 的当前值**（窗口数量 ≤ 数百，体积可控），v1 不做逐项 diff；单次 delta ≤ 64 KiB，超过则拆分或降级为 `shell.resync{surface}` 让 B 重新拉快照。
- `shell.subscribe` 后 A 以 **≥50ms 合并**（coalesce）推送变化，不逐事件刷屏；B 端收到 rev 不连续（漏帧）时调用 `shell.snapshot{surfaces:[...]}` 全量重同步。
- B 端用 Tender 自己的 QML 组件渲染这些模型（开始屏应用卡片/任务栏/窗口列表/通知列表），图片/图标按 `iconId` 懒加载缓存（最多 256 个）；**不传输壳层像素**。
- B 端点击本地渲染的远程任务栏按钮/应用图标时：先乐观更新本地态，再发 `app.launch` / `window.focus` / `window.minimize` 等命令；以 A 返回的 `shell.delta` 为最终权威，失败则回滚本地态并提示错误。
- 不在同步范围：时钟、天气、日历/状态、提醒、使用时长、锁状态、剪贴板、附近会话、设置页全部内容（设置仅通过 `config.export` 以静态 profile 形式传递）。

### 5.5 文件拉取（只读，A→B）

- 入口：B 的远程文件视图（浏览 A 的 `fs.roots` / 目录）或远程桌面页的「导入文件」；选中文件/目录后 `transfer.pull`。
- 目标目录：`Settings::remoteImportDir()`（默认 `%USERPROFILE%\Desktop\Tender 远端`，可设置）；实际落盘子目录 `<importDir>/<hostName>/<相对路径>`。目录递归时保留相对层级；顶层选中的是单个文件则落到 `<importDir>/<hostName>/<basename>`。
- **安全路径**：A 返回的每个 `relPath` 由 A 生成（相对所选根），B 重新校验：拒绝 `..`、绝对路径、盘符、UNC、保留设备名（CON/PRN/AUX/NUL/COM1..9/LPT1..9）、控制字符、尾随点/空格；文件名净化复用 `NearbyProtocol::sanitizeFileName`；路径总长走 `\\?\` 长路径。`fs.list` 默认不跟随目录联接/符号链接（返回 `type:"dir"` 但 `reparse:true`，拉取时拒绝或跳过并记录错误），避免循环与越出所选根。
- 交互协议（复用 `NearbyTransport` 语义，改为 B 拉取方向）：
  1. `transfer.pull` → B 得到文件清单与 `jobId`（A 端对每个文件只读打开）；若总字节 > 1 GiB 或文件数 > 10000，B 端先向用户显示汇总并确认（命令参数 `confirmed:true` 才会开始）。
  2. B 发 `offer{jobId}` 确认清单；A 对每个文件逐一开始发送前，B 先对已存在的 `.tender-part` 发 `resume{fileId, offset}`（没有则 offset=0）。
  3. 文件通道：按 4 MiB 逻辑块发送，传输帧每片 ≤ 64 KiB；窗口 4（未 ACK 块数）；每块 `chunkAck{fileId, offset, size}`，30s 超时重传最多 3 次。
  4. 单文件完成：A 发 `done{fileId, sha256, size}`；B 校验 SHA-256 后把 `.tender-part` 原子改名（同名冲突用 `keepBothName` 生成 `名字 (2).ext`，**绝不覆盖**）；回 `complete{fileId, ok, error?}`。
  5. 全部完成/失败/取消：`transfer.done{jobId, ok, files:[...], errors:[...]}`；取消或断线保留 `.tender-part` 供下次续传。
- 事件（`control` 通道）：`transfer.progress{jobId,fileId,done,total,bytesPerSec}` 节流 ≥100ms；`transfer.fileDone`、`transfer.error`。
- 限制：不提供目录压缩成一个包、不提供 A 端删除/移动、不覆盖 B 已有文件（除非用户在 B 端对具体冲突选择「覆盖」时，B 端自行先备份再覆盖——默认 keep-both）。
- 空间检查：B 拉取前检查目标盘可用空间（预留 5% 余量）；不足则 `reject{code:"disk_full"}`。FAT32 4 GiB 限制沿用 Nearby 检查并明确报错。
- 进度与 UI：B 端传输面板显示队列、进度、速度、取消；A 端审计记录每个被拉取文件（路径、大小、sha256、结果）。

### 5.6 配置导出与本机导入（profile）

- `config.export` 返回一个 **profile 包**（JSON，≤ 2 MiB）：
  ```json
  {
    "v": 1,
    "generatedAt": "2027-01-03T12:00:00Z",
    "host": {"deviceId":"...", "name":"...", "tenderVersion":"..."},
    "sections": {
      "appearance": { ... },
      "start": { "cardOrder": [...], "cardLayout": [...] },
      "taskbar": { "pinned": [...] },
      "fileView": { ... }
    },
    "excluded": ["credentials","nearbyIdentity","lock","remote","awayKeys","userData","models"]
  }
  ```
- **导出白名单（allowlist）**：实现上必须用显式 key 白名单生成（不在白名单的键不导出，未知键默认排除），至少包含：
  - 外观/主题：主题模式、强调色、透明度、动效开关（`appearance.*` / 主题相关键）；
  - 开始屏：`start.cardOrder`、`start.cardLayout`、`start.pinned`（仅 appId，不含本机路径/天气城市等机器相关信息）；
  - 任务栏：`taskbar.pinned`、托盘顺序（`taskbar.trayOrder`）；
  - 文件管理器视图偏好：视图模式、排序、侧栏/预览栏开关（不含最近目录/收藏夹路径）；
  - 其他纯 UI 偏好：由 `RemoteConfigProfile` 显式列出并写测试固定。
- **绝不导出**（硬性黑名单，测试断言）：
  - `nearby.json`（身份私钥/信任列表）、`remote.json`（中继 token 与权限）、`lock.json`（PIN/密保/恢复码/规则）、`away.json`（API Key/会话）、`inten.json`、任何 DPAPI blob 或 `*Protected*` 字段；
  - `config.ini` 中的 `away.*`（除可公开的 URL/model？实现默认整段排除更安全；v1 排除全部 `away.*`）、`remote.*`、`intend.*`、`hotkey.*` 中指向本机路径的键、`capture.*` 中本机目录；
  - 用户数据与模型：`states.json`、`routines.json`、`schedules.json`、通知历史、剪贴板历史、会话记录、`usage.db`、`feel.db`、`face-models/`、`models/`、备份、审计日志、`remote/` 目录；
  - 任何绝对本机路径若进入可移植键（如最近目录、收藏夹、同步目标），导出前剥离或排除。
- **保存与导入**：B 收到后保存到 `<configDir>/remote/profiles/<hostDeviceId>/profile.json`（保留历史最近 10 份，旧的自带 snapshot 时间文件名；当前指针写 `latest.json`）。B 端提供：
  - 「查看 profile」：按 sections 展示差异（仅显示允许应用的项，不显示原始 JSON 里的未知项）；
  - 「应用选中分区」：只允许应用白名单中的 `appearance` / `start` / `taskbar` / `fileView` 等纯 UI 分区（不含任何能力/凭证/路径）；应用前自动备份当前 `config.ini` 到 `<configDir>/remote-backups/<timestamp>/config.ini`，然后逐键写入并 `sync()`，重启或热更新相应 QML（v1 要求重启 Tender 生效并提示，避免部分热更新不一致）；失败则用备份回滚。
- 远程配置**不参与** A 设备 token/信任/铜雀/登录/API Key；也不允许把 B 的能力/权限写入 A。

### 5.7 按需截图与点击兜底

- **权限**：`screen.capture` 需 `screen_capture` 能力；`input.*` 需 `input_fallback` 能力（默认关闭）。A 端开启 `input_fallback` 时需二次确认警告：「允许对方在你屏幕上点击/输入，可能操作任意前台应用」。
- **截图（仅单帧）**：
  - `screen.capture{target:{windowId?|rect?:{x,y,w,h}}, maxWidth?:1280, quality?:75, format?:"jpeg"}`；
  - A 端在 worker 线程使用 WGC（复用 CaptureService 的窗口/区域采集实现；不启动录屏与标注 UI）；窗口抓取优先 WGC window capture，区域抓取为桌面区域；首帧会话预热（连接成功后预创建 WGC 会话，见 §6）；
  - 缩放：最长边 ≤ `maxWidth`（默认 1280），保持宽高比；JPEG 质量默认 75；输出 ≤ 512 KiB；超出则降低质量/尺寸；
  - 返回：`control` 先回 `res{ok, reqId}`，随后 `media` 通道发二进制帧：`u32 headerLen | meta{reqId,width,height,originX,originY,scale,mime,windowId?} | jpegBytes`；`originX/Y` 为抓取内容左上角的物理桌面坐标，`scale` 为原始像素/图像像素比（捕获图像坐标 × scale + origin = 物理屏幕坐标）；
  - 错误：`capture_denied`（DRM/受保护内容）、`secure_desktop`、`window_not_found`、`too_large`；
  - 频率上限 5 次/秒/会话；不自动定时抓屏；B 端一次显式点击「刷新画面」只对应一次请求。A 端不缓存超过最近 1 帧。
- **输入（点击/按键/文本/滚轮）**：
  - 坐标：`input.click` / `input.scroll` 使用**物理桌面绝对像素坐标**；B 用最近一次 frame 的 `origin/scale` 换算，若用户未打开过画面则其坐标输入禁用；
  - `input.click{x,y,button,count}`：SendInput 左/右/中键按下+抬起；双击 count=2；先短暂移动到坐标（合成鼠标移动 + 点击）；
  - `input.key{combo}`：最多 4 个键（如 `["ctrl","shift","esc"]`）依次按下再逆序释放；键名表固定（字母数字、F1–F24、ctrl/alt/shift/win、esc/tab/enter/space/backspace/delete/arrows/home/end/pageup/pagedown、常见符号）；`VK` 映射写死，不接受任意原始 VK 码；
  - `input.type{text}`：`SendInput` Unicode 逐字（`KEYEVENTF_UNICODE`），长度 ≤ 2000；`\r`/`\n` 映射 Enter；输入法组合文本不受支持（直接发送 Unicode 字符）；
  - `input.scroll{x,y,delta}`：`delta` 为 ±120 的整数倍，单次 |delta| ≤ 1200；
  - 速率上限 20 事件/秒；命中 UIPI 拒绝/无效坐标返回明确错误；每个输入命令执行结果回 `{ok}` 或错误码；
  - 不提供 `input.move`/`input.drag` 连续事件流（v1）；需要拖拽的操作在 B 端 UI 明确提示「v1 不支持拖拽，请在 A 端操作或使用命令」。
- **流程约束**：点击兜底是「按需截图 → B 显示 → 用户点击 → 发 `input.click` → 用户再刷新/或 B 自动请求一次新帧（可选开关，默认关）」；**禁止**后台循环抓屏/自动逐帧拉取；B 端画面查看器限速 5fps 上限由 A 端强制。
- **A 端可见性**：每次会话启用 `screen_capture`/`input_fallback` 时在 A 端状态栏显示对应图标；输入注入时托盘指示短暂高亮并写审计（记录命令类型、坐标、字符数，不记文本正文）。

---

## 6. 性能与卡顿防线

> 背景：Ophio 的 PC 端实现卡，按它的技术栈（Python + PIL 全屏抓屏 + pyautogui + WebSocket）卡点在采集/编码/传输/渲染管线与无背压排队，不在 Go 中继。本规格用语义优先与硬性队列约束避免同类问题。

### 6.1 硬性规则

1. **语义优先**：日常操作（任务栏、开始屏、窗口切换、文件浏览、启动应用）走命令 + 模型增量，不传壳层像素；模型增量是几十字节到几 KiB 的 JSON。
2. **不排队旧帧**：截图/媒体数据只保留最新请求；A 端对同一会话的截图请求串行化，重复请求合并/拒绝（`rate_limited`），不积压帧队列；B 端收到过期 `reqId` 的帧直接丢弃，队列深度 ≤ 2。
3. **不阻塞 UI**：抓屏、JPEG 编码、文件 I/O、网络收发、解压/校验全部在 worker 线程；QML/主线程只做模型更新与渲染；禁止在主线程等待网络响应。
4. **乐观更新**：B 端点击自己渲染的远程壳层按钮时先在本地更新交互态（按下/选中/打开动画），再发命令；收到 A 的 `shell.delta` 后校正，失败回滚并提示。禁止「点击 → 等待 A 回包 → 才改变本地 UI」的停等式交互。
5. **通道隔离**：`files` 与 `media` 在独立逻辑流/通道，文件拉取不得阻塞控制命令（控制通道独立流控/credit）；中继对每流有界缓冲。
6. **抓屏管线**：只用 WGC（不用 `ImageGrab`/GDI 全屏轮询）；抓指定窗口/区域而非整屏；按需单帧；最长边默认 1280、JPEG q75；WGC 会话在会话建立后预热，避免首帧卡顿；采集与编码并行流水（上一帧编码时准备下一请求）。
7. **无连续流**：v1 不做连续视频流；需要连续画面时提示用户使用本机操作或在 A 端操作；v2 才设计硬件编码 + 丢帧（见 §13）。
8. **列表分页/缓存**：`fs.list` ≤ 500 项/页、`fs.search` ≤ 100 项、`shell.icon` 客户端 LRU 缓存；窗口/应用列表在 A 端变化时 ≥50ms 合并推送，不逐事件刷包。
9. **二进制不进 JSON**：截图/文件块走二进制帧，不 base64（仅小图标 `shell.icon` 允许 base64 且 ≤ 32 KiB）。

### 6.2 性能目标与验收指标

测量环境：本机两实例（隔离 `TENDER_CONFIG_DIR` + `--allow-multiple --no-hook`）或两台同局域网主机（千兆/ Wi-Fi 5）；跨网为香港轻量中继（2C2G/20Mbps，本机↔香港 RTT 记录实测值）。探针 `--remote-probe` 输出时延统计（p50/p95）。

| 指标 | 目标 |
|---|---|
| 壳层命令往返（同局域网） | P95 ≤ 80 ms（`session.ping`、`window.focus`、`app.launch` 不包含应用启动时间） |
| 壳层命令往返（跨网中继） | P95 ≤ RTT 实测 + 120 ms（香港典型 RTT 30–80ms 时 ≤ 250ms） |
| A 端单帧采集+编码（1280 长边 JPEG q75） | ≤ 60 ms（P95，2240×1400@150% 主屏） |
| 按需单帧端到端（请求→B 显示） | LAN P95 ≤ 300 ms；跨网 P95 ≤ 600 ms |
| 模型增量时延（A 变化→B 更新） | P95 ≤ 120 ms + RTT |
| 帧/任务队列深度 | 截图请求队列 ≤ 2；文件分块窗口 ≤ 4；不允许无界队列 |
| 文件传输期间的命令时延 | 同 LAN `session.ping` P95 ≤ 2× 空闲基线 |
| 主线程阻塞 | 探针/日志中单次主线程阻塞 ≤ 50 ms（抓屏/编码/大 JSON 解析不得出现在主线程） |
| 文件拉取吞吐（LAN） | ≥ 50 MB/s（单文件，SSD，4 MiB 块窗口 4） |
| 中继转发开销 | Go 服务端单流转发处理延迟 < 5 ms（不缓冲整帧之外的额外等待） |

---

## 7. 数据、设置与审计

### 7.1 配置键（`config.ini` / QSettings，点为字面量）

| 键 | 类型 | 默认 | 说明 |
|---|---|---|---|
| `remote.enabled` | bool | `false` | 被控端开关；开启后监听 47660/47661 并注册中继（若配置）；重启恢复 |
| `remote.relayUrl` | string | `""` | 中继地址（如 `relay.example.com:443` 或 `tls://relay.example.com`）；空=不连中继，仅局域网/直连 |
| `remote.importDir` | string | `""` | 空=默认 `%USERPROFILE%\Desktop\Tender 远端` |
| `remote.autoAllow` | bool | `false` | 所有已信任设备自动允许会话（仍受单设备能力限制）；默认关 |
| `remote.lastHostId` | string | `""` | 上次连接的主机（UI 预选） |
| `remote.deviceName` | string | `""` | 空=默认设备名（复用 NearbyStore 设备名） |
| `remote.allowLanDirect` | bool | `true` | 是否监听/接受局域网直连 |
| `remote.preferLan` | bool | `true` | 两端都可达时优先直连还是中继 |

- 手写隔离 `config.ini` 时遵循本仓既有 INI 约定（键为字面点，如 `remote.enabled=true`；带逗号字符串需加引号或交给 `QSettings::setValue` 写入）。
- 中继 token、每设备权限、profile 存放于 `remote.json` 与 `remote/` 目录（不写 `config.ini`）。

### 7.2 持久化文件

`<configDir>/remote.json`（v1，临时文件 + 原子替换；未知字段保留；损坏改名 `remote.json.bak-<ts>` 重建）：

```json
{
  "v": 1,
  "relayUrl": "relay.example.com:443",
  "relayTokenProtected": "<base64 DPAPI blob>",
  "relayDeviceId": "<deviceId>",
  "pairings": [
    {
      "deviceId": "…",
      "name": "书房电脑",
      "pubKey": "<base64 公钥，须与 nearby.json 一致>",
      "pairedAt": "2027-01-03T12:00:00Z",
      "autoAllow": false,
      "capabilities": {
        "shell": true, "apps": true, "window": true,
        "fs_read": true, "config_export": true,
        "screen_capture": true, "input_fallback": false
      }
    }
  ],
  "profiles": { "<deviceId>": {"latest": "profile-<ts>.json", "appliedAt": "..."} }
}
```

- token DPAPI 描述串 `TenderRemoteRelayToken`（user scope）；界面/日志/探针永不回显明文 token。
- `pairings[].pubKey` 仅作为能力配置索引；**身份信任权威仍是 `nearby.json`**（`NearbyStore::isTrusted`）。若 `nearby.json` 中已移除该设备（从附近移除信任），远程连接握手直接失败，`remote.json` 中对应配对条目应自动失效并从列表隐藏/清理（保留或删除由实现决定，但不得绕过 `nearby.json`）。
- **解除远程授权（单设备 / 全部）**：只删除 `remote.json` 的 pairing/能力与 profile 引用，**不移除 `nearby.json` 信任**（附近传输不受影响），并通知中继吊销本机为该设备保留的配对码（无）；B 若想再连需重新确认授权/重新配对。
- **从附近移除信任**：走现有 Nearby 信任管理（删 `nearby.json`）→ 远程同时不可用（因为握手不 trusted）；`remote.json` 条目由 UI 同步清理/隐藏。

其他目录：

- `<configDir>/remote/profiles/<hostDeviceId>/profile-<timestamp>.json` 与 `latest.json`。
- `<configDir>/remote-backups/<timestamp>/config.ini`（应用 profile 前自动备份，保留最近 10 份）。
- `<configDir>/remote-audit.jsonl`（追加式审计）。

### 7.3 审计

- 位置：`<configDir>/remote-audit.jsonl`（受 `TENDER_CONFIG_DIR` 覆盖）；每行一个 JSON：
  `{"ts","peerDeviceId","peerName","sessionId","event","cmd","path?","result","bytes?","error?","transport"}`。
- 记录事件：`session.requested/accepted/rejected/paused/resumed-by-reconnect/closed`、`cmd`（含 file list/search 计数）、`transfer`（文件路径、大小、sha256、结果；**不记录文件内容**）、`screen.capture`（窗口/区域尺寸、结果，不存图像）、`input.*`（类型/坐标/字符数，**不记录输入文本**）、`pair`、`token` 异常、协议错误。
- 保留：最近 30 天或 50 MiB（先到为准，启动/写入时裁剪最旧）；不随「清空会话」删除（提供单独「清空远程审计」需 PIN/二次确认？v1 提供清空审计按钮，写一条 audit 清空事件；本机用户可自行删除文件）。
- 日志/探针/README/测试输出：不出现 token、私钥、API Key、输入文本正文、抓屏图像。

---

## 8. UI 与设置

### 8.1 页面 `qml/pages/RemotePage.qml`

- 路由：`PageWindow.qml` 的 `pageSource` 增加 `"remote"` → `"pages/RemotePage.qml"`；`main.cpp` `--show-page` 合法列表加入 `remote`；`CMakeLists.txt` QML_FILES 加入 `qml/pages/RemotePage.qml` 及子组件。
- 入口：设置页「扩展工具」新增行「远程主机 · 两台 Tender 主机之间的远程桌面」→ `App.openPage("remote")`；可选：开始屏卡片（v1 不加开始屏卡片，避免 `start.cardOrder`/布局白名单与既有测试连锁改动；如后续新增卡片另起 spec 节）。
- 页面结构（沿用 `PageHeader` + Expressive token + 卡片，支持 reducedMotion）：
  - **顶部状态区**：本机远程开关（`Remote.enabled` ToggleRow，开启时显示醒目警告条与配对入口）、中继状态（未配置/连接中/在线/离线/错误 + 最近错误）、「立即断开所有远程」按钮（活跃会话时可用）。
  - **已配对设备（被控端权限）**：每台设备一行：名称 / deviceId（截断）/ 最近配对时间 / 在线状态；点击展开能力开关（shell/apps/window/fs_read/config_export/screen_capture/input_fallback，`input_fallback` 切换时弹危险确认）与「自动允许此设备」开关；「解除远程授权」按钮（二次确认，不删 `nearby.json`）；「从附近移除信任」引导到附近页（或直接调用现有 forget）。
  - **远端主机（控制端）**：已配对且启用远程的主机列表：名称 / deviceId / 在线/离线 / 传输方式标签（局域网直连 / 中继）；点击「连接」→ 进入会话视图（或子页）：
    - 连接状态条：`正在等待对方确认…` / `已连接 · 直连|中继 · 延迟 xx ms` / 被拒原因；断开按钮。
    - 远程视图：本地渲染的远程任务栏/窗口列表/开始屏应用网格/通知只读列表（用 Tender 现有组件，数据来自 `Remote.viewModel`）；点击发命令并乐观更新；无权限的能力项显示禁用与原因。
    - 远端文件页签：远端根目录/目录浏览（`fs.*`）+ 多选拉取 + 导入进度（复用传输面板样式）；显示目标目录 `remoteImportDir\<host>\...`；同名冲突默认保留两者。
    - 配置页签：`导出配置` → 保存 profile + 查看差异 → 选择分区「应用到本机」（确认 + 自动备份提示）。
    - 屏幕/点击页签：`刷新画面`（单帧）+ 图像显示（按坐标换算点击）+ 按键组合/文本/滚轮输入区；标明「按需单帧，v1 不支持连续画面/拖拽」；仅在 `screen_capture` / `input_fallback` 被授予时可用。
    - 会话日志页签：本次会话命令/传输/截图/输入审计（来自 `Remote.sessionLog`）。
  - **配对对话框**：
    - 「本机显示配对码」（A）：显示 6 位码 + 倒计时 + 取消；等待期间可看到 B 的 `pair.request` 确认卡（设备名/指纹/允许拒绝）。
    - 「输入配对码」（B）：6 位输入框 + 设备名 + 连接；随后显示 SAS 核对（6 位数字）与「一致，确认配对 / 取消」。
  - **入站授权弹窗**（A 端，非 QML 页面内也可用全局模态）：显示 B 名称/deviceId/公钥指纹、请求能力列表、允许本次/总是允许/拒绝 + 30s 倒计时。
  - **常显指示**：会话活跃期间 A 端托盘/任务栏区显示远程指示 + 点击可打开 RemotePage 急停；`LockService` 锁定时自动隐藏远程会话 UI。

### 8.2 设置页

- 「扩展工具」区新增一行「远程主机」→ `App.openPage("remote")`。
- 「远程主机」页内包含 `remote.relayUrl` 输入（保存后重连中继）、`remote.importDir` 目录选择、`remote.autoAllow` 全局开关、`remote.allowLanDirect`、`remote.preferLan`。
- 危险操作均有明确文案与二次确认（开启 `input_fallback`、应用 profile 覆盖本机配置、解除授权、清空审计）。

### 8.3 CLI 与探针（双机验收/自动化）

沿用 `main.cpp` 选项风格；探针尽量在单实例守卫之前处理（需要并存时用 `--allow-multiple --no-hook`）：

```text
--show-page remote
--remote-probe <out.json>        # 状态 JSON：enabled/listening/relayConfigured/relayState/pairings(capabilities, no token)/activeSession(sessionId,peer,transport,latencyMs)/capture/queueDepth/auditPath；绝不含 token/私钥
--remote-pair-code               # 本机（被控端）向中继创建配对码并输出到文件/标准输出（无头验收用；需已配置 relayUrl）
--remote-listen [--remote-port N] [--remote-relay <url>] [--remote-seconds N] [--remote-fake-auth allow|deny] [--remote-probe <out.json>]
                                 # 无头被控端：监听 47660/47661 并连接中继；--remote-fake-auth 用于自动化（不弹框）
--remote-connect <deviceId|name> [--remote-host <ip[:port]> | --remote-relay <url>] --remote-command <file.json> [--remote-seconds N] [--remote-probe <out.json>]
                                 # 无头控制端：连接并顺序执行命令脚本（JSON 数组），输出结果/传输列表/时延到 probe；--remote-host 可跳过发现做本机回环调试（用隔离配置/端口）
--remote-grab-probe <out.json>   # 会话内抓单帧的耗时/尺寸/字节数（capture+encode）
```

- 探针/日志绝不输出中继 token、私钥、配置敏感值、输入文本正文。
- 中继侧 CLI：`tender-relay serve --config <path>`、`tender-relay devices list`、`tender-relay token revoke <deviceId>`、`tender-relay pair purge`（运维；见 §11）。

---

## 9. 与现有功能的交互

| 功能 | 交互 |
|---|---|
| 附近传输 / 离开一下 | 共享 `nearby.json` 身份与信任；**开关、协议、端口、端口生命周期完全独立**；远程不读写 Away 的 `away.json`/审计/接收目录；Away 的 `Tender-*` 热点与 BLE 发现不用于远程 |
| 铜雀应用锁 / 闲置锁屏 | 锁定出现即暂停远程会话并拒绝命令/截屏/输入；远程无法解锁/输入 PIN；锁屏时 A 端远程指示隐藏、RemoteService 不抓屏；解锁后需重新连接 |
| 截屏/录屏模块 | 复用 WGC 采集实现；远程单帧不启动录屏、不写录像文件、不弹标注；不改变现有 `--capture-*` 行为 |
| 文件管理器 | 远端文件源在远程页面内独立实现，不修改本地文件窗口的数据模型；拉取落盘后可在本地文件窗口查看 `Desktop\Tender 远端\...` |
| 任务栏/开始屏/窗口追踪 | 为远程模型同步提供只读快照接口；不改变本地行为；远程会话活跃时 A 端自身 UI 正常可用（B 与 A 共享同一桌面，非独立会话） |
| 应用锁/提权 | 不请求 UAC、不安装服务、不加载驱动；不做亮度键那类内核级接管 |
| 电源/休眠 | 远程会话活跃期间 A 端持 `SetThreadExecutionState(ES_CONTINUOUS|ES_SYSTEM_REQUIRED)` 防自动睡眠（仅会话期间；断开/暂停释放）；不做合盖阻止；锁屏暂停时释放 |
| InTend 手机桥 | 不改、不共用端口 47658、不复用其 HTTP 服务；远程页面不暴露手机访问 |

---

## 10. 风险与兜底

1. **信任边界**：被授权的 B 仍可能被恶意操作或诱导，经命令打开应用、点击/输入（若 A 开启 `input_fallback`）造成影响；缓解：默认人工确认、能力分项、输入兜底默认关且需二次确认、A 端常显指示与一键断开、全量审计、只读文件面、无远程写入/执行。
2. **恶意中继**：可拒绝服务、观察元数据、尝试替换公钥；缓解：E2E 握手 + SAS 人工核对 + 公钥 pinning；中继无法伪造加密帧内容；token 只用于中继路由且可吊销。
3. **token 泄露**：中继 token 仅允许以某 `deviceId` 注册；攻击者可占用路由/接收 `open`，但无法通过 A/B 的 E2E 握手与 trusted 校验，也无法解密流量；发现异常可吊销 token 并重新配对。
4. **配对 MITM**：配对码 + SAS 必须双端人工核对；SAS 推导必须覆盖双方身份公钥与临时 ECDH 公钥（实现时检查现有 `performHandshake` transcript 构成，不足则扩展并在本规格记录）；配对尝试限流/锁定。
5. **文件路径攻击**：`relPath`/文件名严格净化（§5.5）、拒绝重解析点与越界、长路径、同名 keep-both、`.tender-part` 原子改名、SHA-256 校验、磁盘空间检查；A 端只读打开，不执行任何拉取来的内容。
6. **配置注入/泄露**：导出白名单 + 硬黑名单测试；profile 应用前备份；未知键忽略；绝不导出凭证/用户数据。
7. **权限与输入边界**：`SendInput` 受 UIPI 限制、DRM 截屏被拒、安全桌面拒绝；如实返回错误，不绕过；不自动提权。
8. **资源与卡顿**：队列有界（§6）、worker 线程、限流、文件窗口、单会话限制；A 端会话结束后释放 WGC 会话、线程与电源请求；异常断开清理所有状态。
9. **崩溃恢复**：远程会话不持久化；启动时清理残留（不自动恢复会话、不自动抓屏）；`remote.json`/profile 写入用临时文件原子替换；损坏备份重建。
10. **合规/隐私**：抓屏会包含屏幕上叠加的其他窗口内容；A 端授权文案明确提示；不提供隐藏抓屏或后台监视能力；用户可随时关闭开关/断开。

---

## 11. 中继服务端规格（Go，`relay/`）

### 11.1 仓库布局与构建

```text
relay/
  go.mod                    # module tender-relay; Go 1.26; 纯 Go（CGO_ENABLED=0）
  cmd/tender-relay/main.go  # serve / devices / token revoke / pair purge
  internal/config/          # 配置解析与校验
  internal/server/          # TLS/ALPN listener、帧编解码、设备注册、配对、逻辑流路由、流控、限流
  internal/store/           # 持久化（SQLite 纯 Go 或 bbolt）：设备/token 哈希、配对码
  internal/server/*_test.go # 帧、流控、配对、限流的单元测试
  deploy/tender-relay.service
  README.md                 # 部署/运维/协议摘要
```

- 交叉编译：`CGO_ENABLED=0 GOOS=linux GOARCH=amd64 go build -trimpath -ldflags "-s -w" -o tender-relay ./cmd/tender-relay`；产物单文件。
- 测试：`cd relay && go test ./...`（覆盖帧解析、credit 流控、配对码生命周期、token 校验/吊销、限流、离线对端、并发流）。

### 11.2 配置与运行

- 配置文件 `/etc/tender-relay/config.json`（或 `--config`），字段：
  ```json
  {
    "listen": ":443",
    "domains": ["relay.example.com"],
    "acme": {"email": "you@example.com", "cacheDir": "/var/lib/tender-relay/acme"},
    "dataDir": "/var/lib/tender-relay",
    "tls": {"certFile": "", "keyFile": ""},
    "limits": {
      "maxStreamsPerDevice": 16,
      "streamBufferBytes": 2097152,
      "initialCreditBytes": 1048576,
      "maxFrameHeaderBytes": 8192,
      "maxDataPayloadBytes": 262144,
      "pairTtlSeconds": 600,
      "pairMaxAttempts": 5,
      "heartbeatSeconds": 20,
      "idleTimeoutSeconds": 60
    },
    "healthListen": "127.0.0.1:8080"
  }
  ```
  - 有 `tls.certFile/keyFile` 时用静态证书（可配 Caddy/certbot 签发），否则用 `autocert`（`domains` 必填；HTTP-01 需 80 端口可达，DNS-01 可选）。
  - `healthListen` 仅本机回环，`GET /healthz` 返回 `ok` 与在线设备数/流数（不暴露 deviceId/token）。
- 存储（`dataDir/relay.db`，SQLite 纯 Go 或 bbolt）：
  - `devices(deviceId PK, name, pubKeyHash, tokenHash, createdAt, revokedAt)`
  - `pairingCodes(codeHash PK, hostDeviceId, expiresAt, attempts, guestDeviceId?, createdAt)`
  - 不存消息/文件/流内容；只记必要的元数据（启动/连接/错误日志另写到 stderr/journal）。
- 管理 CLI（离线操作数据文件，需先停服务避免锁竞争）：
  - `tender-relay devices list`（deviceId/name/创建时间/是否吊销；不输出 token 哈希）；
  - `tender-relay token revoke <deviceId>`（标 revokedAt，下次注册/连接失败）；
  - `tender-relay pair purge`（清过期配对码）。

### 11.3 部署（香港/境外轻量 VPS）

- 系统：Ubuntu 24.04 LTS，2C2G（不买 Windows 镜像）；域名 A 记录指向 VPS；防火墙只开 22、443（autocert HTTP-01 需要 80，或改用 DNS-01 则只开 443）。
- 安装：`/usr/local/bin/tender-relay`、`/etc/tender-relay/config.json`（600）、`StateDirectory=tender-relay`（数据/证书缓存）；`deploy/tender-relay.service`：
  - `User=tender-relay`（或 `DynamicUser=yes` + `StateDirectory=tender-relay`），`ExecStart=/usr/local/bin/tender-relay serve --config /etc/tender-relay/config.json`，`Restart=on-failure`，`RestartSec=2`；
  - 加固：`NoNewPrivileges=true`、`PrivateTmp=true`、`ProtectSystem=strict`、`ProtectHome=true`、`ReadWritePaths=/var/lib/tender-relay`、`CapabilityBoundingSet=`（非 root 绑 443 需 `AmbientCapabilities=CAP_NET_BIND_SERVICE` 或前置端口转发）。
- 运维：`systemctl status/restart tender-relay`；`journalctl -u tender-relay`；备份 `/var/lib/tender-relay`（含 token 哈希，无业务内容）；升级替换二进制后重启；监控 `/healthz` 与内存/连接数。
- 容量口径：语义模式流量极小（命令/增量 JSON 为 KiB 级）；按需单帧 JPEG 约 50–300 KiB/次（5fps 上限约 0.4–1.5 MB/s ≈ 3–12 Mbps）；20Mbps/512GB 套餐只适合控制 + 按需单帧 + 文件拉取（文件拉取按带宽与月流量算，大文件频繁请自行评估或后续 P2P）；v1 不做连续视频流。
- 安全：仅出站/入站 443（+80 如用 HTTP-01）；不部署数据库/LB/CDN/公开代理；不放任何用户数据；配置文件与数据目录权限收紧；SSH 密钥登录、禁密码、ufw、自动安全更新。

---

## 12. 实施顺序、测试与验收

### 12.1 分阶段

| 阶段 | 内容 | 验收 |
|---|---|---|
| P0 共享底座 | `NearbyChannel::SocketIo` 抽象为 `ByteStream`（`TcpByteStream`）；`ChannelMux`/`FrameCodec` 通道封装；不改变 Nearby/Away 行为 | 现有 ctest 全绿；Nearby/Away 相关单测与 e2e 不回归；新单测覆盖 ByteStream/多通道计数器/派生密钥一致性 |
| P1 局域网直连 | `RemoteProtocol`/`RemoteDiscovery`/`RemoteSession`/`RemoteService`/`RemoteStore` 基础；Trusted 配对（复用 Nearby）；`session.*`、`shell.*`、`app.*`、`window.*`、`fs.*`（只读）；`RemotePage` 基础 | 两实例（同机回环，隔离配置与端口）直连：握手、授权弹窗（fake-auth）、模型快照/增量、启动应用、聚焦窗口、列目录；未信任设备被拒；A 端锁屏暂停 |
| P2 跨网中继 | `relay/` Go 服务端（注册/token/配对码/逻辑流/流控/限流/TLS ALPN/autocert/sqlite-bbolt）；`RemoteRelayClient`（QSslSocket）；中继配对码 + SAS；中继模式复用 RemoteSession | `go test ./...`；本机回环假中继双实例经中继完成配对/连接/命令；VPS 部署后两真机跨网连接；token 吊销/离线/限流/超限帧错误测试；中继日志无 payload |
| P3 文件/配置/兜底 | `transfer.pull` + 文件通道（续传/keep-both/SHA-256）+ 进度 UI；`config.export`/profile 保存/应用备份；`screen.capture`（WGC 单帧）+ `input.*`（SendInput）；审计/日志页 | 目录递归拉取/重名/中断续传/SHA-256 校验/路径穿越拒绝/磁盘不足；profile 黑名单测试（不含密钥）；截屏+点击在测试窗口生效；UIPI/DRM/锁屏错误码；性能指标（§6.2）实测记录 |
| P4 打磨与验收 | 性能调优（WGC 预热、合并推送、分页）、限流/背压、UI 细节、README/文档同步、双机完整验收 | §12.2 全部通过；`--remote-probe` 输出时延指标满足 §6.2；A 端指示/急停/审计完整 |

### 12.2 测试与验收清单

- **单测（C++，`tests/test_core.cpp` 或新增 `tests/test_remote.cpp`）**：
  - 协议信封编解码、`cmdId` 去重、超时/取消、错误码映射；
  - 通道密钥派生（固定测试向量，两端一致）；`ChannelMux` 帧序列；credit 记账；
  - `RemoteStore` 持久化/损坏恢复/未知字段保留/DPAPI token 不落明文；
  - `RemoteConfigProfile` 白名单/黑名单（断言 `nearby.json` 身份、`lock.json`、`away` API Key、`remote` token、用户数据永不出现在导出结果）；
  - 路径净化（`..`、绝对路径、UNC、保留名、长路径、reparse 跳过）；
  - 文件拉取引擎：续传/keep-both/SHA-256/中断恢复（复用或扩展 Nearby 现有测试夹具）。
- **中继单测（Go）**：帧编解码与长度限制、注册/token 校验/吊销、配对码 TTL/尝试次数、逻辑流 open/credit/data/close、背压缓冲上限、离线对端、并发限流、慢消费者不拖垮其他流、ALPN 拒绝非 `tender-relay/1`。
- **双实例 e2e（本机，隔离 `TENDER_CONFIG_DIR` + `--allow-multiple --no-hook`）**：
  - 直连与「本机假中继」两条路径跑同一命令脚本：配对→连接→授权→shell.snapshot/subscribe→app.launch→window.focus→fs.list→transfer.pull→config.export→screen.capture→input.click/type→session.close；
  - 权限降级：`input_fallback` 关闭时 `input.click` 返回 `forbidden`；`fs_read` 关闭时 `fs.*` 返回 `forbidden`；
  - 安全：未信任设备握手失败；公钥不匹配失败；错误 SAS 配对失败；token 错误注册失败；畸形/超长帧断开且不崩溃；输入/文本不出现在日志与审计；`input.type` 文本不写审计；
  - 生命周期：A 端 `remote.enabled=false` 立即断开会话；铜雀/闲置锁屏触发暂停并拒绝命令，解锁后需重连；B 断开后 A 端指示消失；A 端急停立即断开。
  - 性能：`--remote-probe` 记录命令 RTT、单帧采集+编码、端到端时延、队列深度、文件传输期间 ping 时延；满足 §6.2（同机回环作为 LAN 基线；VPS 双机记录跨网实测）。
- **文档同步**：实现落地时更新 `README.md`「云服务与远程桌面」段（去掉「没有云服务器支持」的旧表述，改为远程主机与中继说明/链接）、`docs/SPEC.md` 相关索引（如需要）、`relay/README.md` 部署步骤与运维命令。
- **回归**：`ctest --preset windows-msvc-release --output-on-failure` 全绿（Nearby/Away/文件管理器/锁屏等既有测试不回归）；`go test ./...` 全绿；部署后按本仓自动部署流程验证（本规格只写文档，实现阶段遵循 `tender-shell-integration` 的构建/部署规则）。

---

## 13. 后续版本（v1 不做，记录方向）

- **连续画面流**：WGC 连续帧 + 硬件编码（H.264/AV1 via Media Foundation/GPU）+ 帧丢弃/背压 + 低延迟传输（QUIC/UDP 或 WebRTC DataChannel）；复用本规格的 `media` 通道与权限/审计模型，但不复用 v1 的「按需单帧」约束。
- **P2P / NAT 打洞**：直连优先（IPv6/UPnP/打洞），中继只做信令与 TURN 兜底；服务端可保留现有逻辑流协议不变。
- **远程写操作**：在只读文件面稳定后再评估 B→A 写入/删除（写前备份、回收站、逐次确认），需单列安全评审。
- **剪贴板/音频/多显示器**：逐项评估隐私与带宽；剪贴板文本 v2 候选，文件剪贴板不做。
- **结构化应用控制（UIA）**：对第三方应用优先用 UIA 语义（按钮/输入框）替代像素点击，减少对截图/坐标的依赖。
- **移动端 / H5**：本规格明确不做；InTend 继续仅做局域网手机接入（47658），不接入中继。
