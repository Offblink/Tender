# Handoff：InTend（手机接入）— PC 侧已落地，下一轮做手机端（InTend）

- 日期：2027-01-02
- 仓库：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender`（GitHub `Offblink/Tender`）
- 权威规格：`docs/SPEC-INTEND.md`（线协议权威；状态行已记 PC 已实现） + `C:\Users\37549\Desktop\Vibe Coding\useful\InTend\docs\SPEC.md`（手机端行为）
- 相关技能：`intend-feasibility-and-stack`（实现文件地图/坑/Capacitor 9 事实全在这）、`tender-shell-integration`、`fungi-transfer`、`fungi-webui-and-sessions`、`windows-network`、`android-gradle-build-via-bash-this-box`
- 本文件副本：`C:\Users\37549\Tools\handoffs\handoff-tender-intend.md`

---

## 0. 一句话现状

Tender（PC）侧 InTend HTTP 桥已按 `docs/SPEC-INTEND.md` 全部实现（47658、15 端点、/m 调试页、设置页 QR/地址/防火墙、10 组单测、全量 ctest 2/2 绿），已部署 `dist/Tender.exe`、已推远端 main。**用户已 review 过 PC 设置页第一轮并提了一条 UI 修正（已修）**；**下一轮继续移动端（InTend Capacitor 9）**，手机端尚未建工程。

- 用户 review 反馈 1（已修，上一提交）：设置页「全部地址」原来挤成一段文字 → 改为**每条地址一行、每行一个「复制」按钮**（主 URL 行也加了复制按钮；`SettingsIntendPage.qml`）。
- 用户 review 反馈 3（已修，本轮提交）：整列全部地址太占屏/太雷 → **默认收起**：只显示「全部地址：N 个（虚拟网卡/回环等备用地址） [展开全部地址]」；点展开才列出逐行地址+复制按钮，按钮切回「收起」（`showAllUrls` 默认 false；delegate `visible` 跟随，注意 `Repeater` 自身没有 visible 视觉语义）。
- 修 1 过程中发现的真实缺陷（已修）：`inten.json` 已存在时 `QSaveFile` 改名偶发瞬时失败会让首次启用生成 token 静默落空（表现为 URL 只剩 `?t=`、QR 无 token）→ `IntendStore::saveConfigObject` 改为 4 次重试（50ms 间隔）、`ensureToken` 重试并只返回已持久化的 token；`IntendHttpServer::start` 在 token 持久化失败时写 `listenError="无法写入 inten.json（配对令牌），InTend 未启动"` 并拒绝监听（设置页显示红字）。
- 用户 review 反馈 2（待办）：**下一轮继续移动端**。

## 1. 提交与部署台账（2027-01-02）

| 项 | 值 |
|---|---|
| PC 侧首提交 | `78e9702171` `feat(intend): HTTP phone bridge on Tender side (47658)`（30 文件，已推 origin/main） |
| Review 修正提交 | 本轮小提交：地址分条+复制定位、token 持久化重试/启动报错、`docs/HANDOFF-INTEND.md`（下一次 `git log -1` 为准；`git log --oneline -3` 里看） |
| 部署 exe | `build/release/Release/Tender.exe` → `dist/Tender.exe`，sha256 `dcf853951be473c85f204250b6387ffc3326ba8e9fdf00aff91aa8b3109701cf`；已重启，pid 30992（下次重启会变） |
| 推送 | HTTPS 直连 reset、Clash 代理常不可用 → `git push ssh://git@ssh.github.com:443/Offblink/Tender.git main:main` 后 `git fetch ssh://git@ssh.github.com:443/Offblink/Tender.git main:refs/remotes/origin/main` |

## 2. PC 侧实现地图（细节与坑全在技能 `intend-feasibility-and-stack`）

- `src/core/`：`IntendProtocol.{h,cpp}`、`IntendRange.{h,cpp}`（唯一 Range 实现）、`IntendStore.{h,cpp}`（inten.json/票据/审计；读写都走内部 mutex；写失败重试）、`IntendUploads.{h,cpp}`（窗口上传/Spans/sidecar/.intend-parts/keepBothName 落地）、`IntendNet.{h,cpp}`（LAN IP/防火墙 `Tender InTend`）、`QrCodec.{h,cpp}`（自实现 QR；oracle 是 python-qrcode，别用 segno）、`IntendHttpServer.{h,cpp}`（QObject 供 QML + HTTP 线程/连接线程）。
- `AwayService.{h,cpp}`：`intend*` 线程安全方法、`acceptIncomingHumanChat`、`runCourierTask` http 渠道（免 TCP、票据、tape）、`/requests` job、`phone:` 发送、`setEnabled` 前置；测试钩子 `setTestLlmTransport`、env `TENDER_AWAY_NO_LISTEN`。
- `main.cpp`：`IntendHttpServer intendServer` + context `Intend` + `intendqr` image provider；`--intend-probe`、`--intend-port`。
- UI：`qml/pages/SettingsIntendPage.qml`（开关/QR/主 URL+复制/全部地址逐行复制/重置令牌/地址列表/防火墙三态/权限提示）、`SettingsPage.qml`（sections + 搜索 + 确认框）、`AwayPage.qml`（phone 会话标「手机」）。
- `resources/intend/{m.html,m.js,m.css}` + `intend.qrc`：`/m` 调试页（会话流式、窗口上传、直连下载、票据、`/requests`）。
- 测试：`tests/test_core.cpp` 新增 10 组（`intendRangeParse/intendQrCodec/intendHttpBasics/intendAuthTokenAndRevoke/intendUploadWindows/intendDownloadDirect/intendTickets/intendMessagesAndCourierParity/intendEventsTape/intendRequestsRelay`）；`tests/data/intend_qr_expected.json`。

## 3. 已拍板决策（不可擅改）

- 手机消息默认与 PC 一致（`away.enabled` + API 配置 → 信使）；写/删/移动/改名/建目录只经 PC Agent；直连只读 `GET /download?path=` 无白名单（token=主人设备，依 Windows ACL，逐次审计）；上传只入 `awayReceiveDir` inbox。
- 固定端口 47658；Bearer 主用 + `?t=`；loopback 免 token；静态 `/m*` 免 token；v1 单令牌 `phone:owner`；QR = `http://<lan_ip>:47658/m?t=<token>`；重置令牌=全体失效。
- Capacitor 9（Node 24）、Android 先、Web 层可移植；Cap 坑：Android 17 `ACCESS_LOCAL_NETWORK` 自写插件、`androidScheme:'http'` + 收敛 cleartext、**别开 CapacitorHttp**、扫码 ZXING（AVD 无 Play）。
- **手机端直连下载做断点续传**（用户 2027-01-02 拍板）：Tender 侧 Range 契约已备（200/206/416、忽略多点/后缀），手机端用持久化记账（建议按 sid/path 记已落区间，Range 补缺）。

## 4. 验证/开发配方

- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8`（改 QML 慢 ~15s；改 C++ 时 Tender 目标可能触发全量 QML cache AOT ~10–14 分钟——尽量把 C++ 改动攒一批再构建；TenderTests 增量 ~45s）。
- 测试：`ctest --preset windows-msvc-release --output-on-failure`（core + tokens，2/2）；跑单个组：`PATH="C:/Qt/6.8.3/msvc2022_64/bin;C:/Users/37549/Tools/opencv-4.10.0/opencv/build/x64/vc16/bin;$PATH" build/release/Release/TenderTests.exe intendHttpBasics ...`（PATH 必须 Windows 风格）。
- 真机 HTTP 冒烟（scratch）：拷 `dist` → scratch `app/`，覆盖 build exe；`cfg/config.ini` 写 `away.hotspotFallback=false`、`away.receiveDir=<scratch>/inbox`；`cfg/inten.json` 写 `{"v":1,"enabled":true}`；env `TENDER_CONFIG_DIR=<cfg>`、`TENDER_INTEND_NO_FIREWALL=1`（避免无人值守弹 UAC）、`QT_FORCE_STDERR_LOGGING=1`；参数 `--allow-multiple --no-hook --no-desktop-layer --show-page settings --settings-section intend --intend-port 47699 --quit-after 12000`。2027-01-02 实测：ping/静态/局域网 403·Bearer 200·?t= 200/messages/sessions/窗口上传+落行/直连 meta+206+416/events/audit/probe 全通。
- 截图验收：同参数换 `--grab-window pageWindow --grab-file settings.png --grab-delay 3000`；cv2 `QRCodeDetector` 可把截图 QR 解成 `http://<lan_ip>:47699/m?t=<token>`；截图确认地址默认收起（仅标题行+展开按钮）、展开后逐行+复制按钮+完整 token。
- **scratch 坑（2026-01-02 实测）**：用 MSYS bash 的 `printf >` / `cat >` 创建 `cfg/inten.json` 会导致该文件**无法被 Windows 原子 rename 替换**（`QSaveFile::commit` 重试全失败、Python `os.replace` 也 PermissionError 拒绝访问；文件本身 ACL 正常、内容可原地写）→ 表现为 App 报「无法写入 inten.json（配对令牌）」且 URL 只剩 `?t=`。scratch 写 cfg 文件一律用 Python `open().write` 或让 App 自己生成（或在应用退出后删掉重建）；这是 MSYS 文件环境坑，不是 App/真实配置问题。
- 部署：`dist/Tender.exe --quit` 等其退出（可 ~20s）→ cp build exe → `Start-Process dist\Tender.exe --restore-taskbar -Wait -WindowStyle Hidden` → Start-Process dist\Tender.exe → 核对 pid/Responding/sha。
- 提交：eval `commit.draft({ repo: "C:/Users/37549/Desktop/Vibe Coding/useful/Tender" })` → `d.commit(...)`。

## 5. 下一轮：手机端（InTend）开工清单

1. 先读 `C:\Users\37549\Desktop\Vibe Coding\useful\InTend\docs\SPEC.md` 与技能 `intend-feasibility-and-stack`（§手机端待办 + Capacitor 9 事实）。PC 端真实服务可用（本机 Tender `%APPDATA%\Tender` 默认未开 inten；测试用 scratch 配置 + `--intend-port`，模拟器连 `10.0.2.2:<port>`）。
2. 初始化 Capacitor 9 工程（Node ≥24；npmmirror；appId 可 `com.offblink.intend`），Web 层保持平台无关。
3. 原生：`LocalNetwork` 自定义插件（`ACCESS_LOCAL_NETWORK` 运行时权限）+ `server.androidScheme:'http'` + `network_security_config` 收敛 cleartext + `@capacitor/barcode-scanner`（zxing）。
4. Web：设备/扫码配对（校验 `/ping`）、会话列表/详情（`/events` NDJSON live 快照→终稿、`/session?after=N` 3s 兜底、msgId 幂等）、`/requests` 中转（`/peers`、409 busy）、窗口上传（4MiB×4 并发×3 tries×3 轮 missing、sid 持久续传、`X-Session-Id` 落行、显示 path）、**直连下载（带断点续传）**、票据下载（meta→Range→sha256 校验→保存/Share）、设置（phoneName）。
5. 验收 M0–M3（SPEC-INTEND §11.2 / InTend SPEC §8）：模拟器 10.0.2.2 ping → 扫码/手输配对 → 聊天流式（信使开/关）→ 上传/直连（含断点续传）/票据 → 手机→A→B 中转（B 不在信任列表报错）→ 真机同 Wi-Fi + 防火墙 UAC 一次。

## 6. 未决/注意

- 防火墙自动 UAC 真机点击路径未测（自动化冒烟用 env 关了弹窗）；`IntendNet::firewallRulePresent/ensureFirewallRule` 逻辑已写，真机首启时在设置页确认一次三态与 UAC。
- `/events` tape 服务端 80ms 轮询；`/requests` 完成依赖 GUI 线程 queued invoke；票据过期即 410（启动清理仅删过期超 24h 者）；PC 端手动回复手机会话走 `/session` 轮询（不进 `/events` 实时）。
- `--intend-port` 仅测试/验收用；正式固定 47658。
