# Handoff：InTend（手机接入）— PC 侧与手机端已落地；启动页 Splash + 同源应用图标已完成；**任务 B（扫码配对「无法连接」）已修复并部署（缺 CORS）**

- 日期：2027-01-02（本次更新：任务 B 复现并修复 —— IntendHttpServer 加 CORS，已部署 dist 并推送；任务 A 启动页 + 应用图标已完成）
- Tender 仓库：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender`（GitHub `Offblink/Tender`）
- InTend 仓库目录：`C:\Users\37549\Desktop\Vibe Coding\useful\InTend`（Capacitor 9 工程，已 `assembleDebug` 出 APK；本地 git，无远端）
- Tonight 仓库目录：`C:\Users\37549\Desktop\Vibe Coding\useful\Design\Tonight`（GitHub `Offblink/Tonight`；`web/` = InTend Web 组件库）
- 权威规格：`Tender/docs/SPEC-INTEND.md`（线协议权威） + `InTend/docs/SPEC.md`（手机端行为 + §11 实现说明） + `InTend/docs/DESIGN.md`（InTend UI/UX 设计规范，含 §6.11 启动页 + 应用图标同源）
- 相关技能：`intend-feasibility-and-stack`（主技能：两份规格、PC/手机端实现地图、构建环境、e2e 暂缓口径）、`intend-splash-and-launcher-icon`（启动页与同源图标的设计/实现/坑/验收，含 Gradle 资源合并陷阱）、`tonight-web-port-and-tender-sync`（Tonight `web/` 结构、组件/令牌对照）、`tender-shell-integration`、`fungi-transfer`、`windows-network`、`android-gradle-build-via-bash-this-box`
- 本文件副本：`Tender/docs/HANDOFF-INTEND.md` ↔ `C:\Users\37549\Tools\handoffs\handoff-tender-intend.md`

---

## 0. 一句话现状

- **Tender（PC）侧** InTend HTTP 桥已实现并部署（47658、15 端点、/m 调试页、设置页 QR/地址/防火墙、10 组单测、ctest 2/2 绿，已推 origin/main；文档提交台账见 §1）。
- **InTend（手机端）v0.1.0 已实现，debug APK 可装可跑**：
  - Capacitor 9（`@capacitor/core|android|cli` 9.2.1）；`LocalNetwork` 自定义插件（API 37 `ACCESS_LOCAL_NETWORK`）；`androidScheme:'http'` + `network_security_config.xml`；扫码 ZXING；未开 CapacitorHttp；Web 层无框架 ESM；Node 单测 **37 项全绿**。
  - 功能齐全：扫码/手输配对（`/ping` 校验）、设备/会话/聊天（`/events` NDJSON + `/session?after=N` 轮询 + msgId 幂等 + live 气泡 + 系统行/票据卡/路径 linkify）、中转 `/requests`+`/peers`、窗口上传（4MiB×4 并发×3 tries×3 轮缺段修复 + sid 续传）、**直连下载断点续传**（4MiB 分块 Range + Data 分块落盘 + 组装 + sha256≤64MiB + 200/416）、票据下载、设置、rescan overlay。
  - UI 已按 `InTend/docs/DESIGN.md` 重写：`www/css/{expressive,intend,app}.css` + `www/js/{icons,main}.js`（Tonight/web 组件库）；逻辑模块未动（InTend commit `8c5bc5f`）。
  - **启动页 Splash + 同源应用图标已落地（2027-01-02，任务 A 完成）**：
    - 设计：`InTend/docs/DESIGN.md` §6.11 —— 两个紫色「T」从左右飞入 → 收束成应用图标（32 圆角 `#AA00FF` 方块 + 双 T 白字标）→ 底部淡入「InTend」字标；总动效 ~1.2s；深浅跟随系统；reduced-motion 直接终态。
    - 组件：`Tonight/web/css/intend.css` 末尾 `.t-splash*` + 画廊第 8 个手机画框 + 「重播动画」（Tonight `c503ed3` → `a82e7a1` 颜色时序修正，已推 origin/main）→ 已拷进 `InTend/www/css/intend.css`。
    - InTend：`www/splash.html` + `www/css/splash.css`；Android `SplashActivity`（`LAUNCHER` 从 `MainActivity` 移交、`Theme.InTend.Splash`、原生按 `uiMode` 拼 `#t=light|dark` 传首帧、`onPageFinished` 后 2.2s 跳 `MainActivity` + 5s 死线、values/values-night 底色 `#FEF7FF`/`#141218`、API31 空白系统 splash 图标）；应用图标 = adaptive icon（`#AA00FF` 底 + 矢量双 T 前景，居中 72dp 映射 `translate 18, scale 72/116`）+ 全套 mipmap PNG（方形圆角/圆形/透明前景），删掉了 Capacitor 默认图标。InTend commits `e6c0634`（splash）、`e61b84d`（icon），均本地。
    - 产物：`InTend/docs/screenshots/{splash-dark,splash-light,splash-motion,splash-device-light,splash-device-dark,app-icon-device}.png`。
  - **APK（当前）**：`InTend/android/app/build/outputs/apk/debug/app-debug.apk`，**43,824,748 B**，sha256 `0ea4caba1e4229934557b504cd68af1c5dbc27297051adf8aa3d97b03c2033be`；`launchable-activity: com.offblink.intend.SplashActivity`；`application: icon='res/mipmap-anydpi-v26/ic_launcher.xml'`。
  - 已验证：37 单测绿；`cap sync android` + `assembleDebug` 成功；无头 Chromium 启动页深浅终态/确定性动效帧/`prefers-reduced-motion` errors 0；模拟器 `Small_Phone` 冷启动浅/深两套主题均正确渲染启动页并自动进 `MainActivity`（无 FATAL）、设置→应用详情页显示新图标。**e2e（M0–M3）仍暂缓**（用户 2027-01-02：不用 e2e）。
- **任务 B（§6.3）已修复并部署（2027-01-02，commit `381b78c806`，已推 origin/main）：Tender HTTP 桥缺 CORS**。
  - 复现（修前）：以 `http://localhost:47999` 源的无头 Chromium 页面 `fetch http://10.1.2.184:47658/ping`（带 Bearer）与 `/m` 均 13ms 内 `TypeError: Failed to fetch`；`curl -X OPTIONS .../ping` → 403 无 `Access-Control-*`。
  - 修复：`IntendHttpServer` 在 `/m*` 分支与 token 校验之前拦 `OPTIONS` → 204（`Access-Control-Allow-Origin: *`、`Allow-Methods: GET, POST, OPTIONS`、`Allow-Headers: Authorization, Content-Type, Range, X-Session-Id, X-Intend-Filename, X-Intend-Sha256`、`Max-Age: 600`）；所有响应（JSON 成功/错误、403/404/405/429/416、静态 `/m*`、NDJSON 流、下载 200/206/票据）带 `Access-Control-Allow-Origin: *`，文件类另带 `Access-Control-Expose-Headers`（`Content-Range, Content-Length, Accept-Ranges, Content-Disposition, X-Intend-Sha256`）。认证语义不变（Bearer / `?t=`；loopback 免 token；`/m*` 静态）。文档 `docs/SPEC-INTEND.md` §4/§11.1/§14。
  - 验证：10 组 intend 单测全绿（`TenderTests` 12 passed，新增 preflight/ACAO/Expose 断言）；已部署新版 dist 重启（sha256 `d8543465…`，pid 新起，监听 `0.0.0.0:47658`）；修后同源页面两轮跨源探测：`/ping` 200、`/m` 200、`Range 206` 且 JS 可读 `Content-Range: bytes 0-9/231`、`POST /messages {}` → 400 `invalid_text`（预检后读到 JSON）、`GET /upload` + `X-Intend-Filename` 预检 200、无 token `/ping` → 403 `unauthorized` 可读；`curl OPTIONS` 204 + `/upload|/download|/events|/m` 全 204。
  - 手机端 `www/` 未改、APK 未重打（不在 APK 里）。**真机重试仍待用户确认**；若仍「无法连接」再按 §6.3 备选并查项（QR IP/虚拟网卡、AP 隔离/访客网、`ACCESS_LOCAL_NETWORK` 权限、ZXING 清洗）。任务 A 已完结，不再重做。

## 1. 提交与部署台账（2027-01-02）

| 项 | 值 |
|---|---|
| Tender PC 侧提交 | 代码：`78e9702` 首提交 → `7ace999` 逐行复制按钮+token 重试 → `6ac813f` 地址列表默认收起 → `381b78c806` **任务 B：IntendHttpServer 加 CORS（代码+SPEC+测试）**；文档：`fa3ecfc`/`34f1284`/`70a7205` → `90ff4c0`/`0970c31` → `372efdc`（任务 B 取证 handoff）；本次 handoff 更新见 `git log -1`（已推 origin/main） |
| InTend 提交（本地，无远端） | `ea78208` v0.1.0（Capacitor 9 工程 + 37 单测 + APK）→ `9bd3f39` `docs/DESIGN.md` → `8c5bc5f` UI 按 DESIGN.md/Tonight web 重写 → `e6c0634` 启动页 Splash（DESIGN.md §6.11 + www/splash + SplashActivity + 截图）→ `e61b84d` 应用图标换双 T（adaptive 矢量前景 + 全套 mipmap + 删 Capacitor 默认图标） |
| Tonight 提交（已推 origin/main） | `f01d866` 重建为 InTend 组件库 → … → `1644078` 补件（`add`/ol/进度错误/骨架气泡/页面转场）→ `c503ed3` 启动页 `.t-splash*` + 画廊第 8 画框 + 重播按钮 + 截图（1280×8905）→ `a82e7a1` 双 T 颜色提前到 10%–32%（避免 accent-on-accent 消失） |
| APK（当前） | `InTend/android/app/build/outputs/apk/debug/app-debug.apk`，43,824,748 B，sha256 `0ea4caba1e4229934557b504cd68af1c5dbc27297051adf8aa3d97b03c2033be`（含启动页 + 新图标；模拟器上已装但模拟器已关） |

## 2. PC 侧实现地图（细节与坑全在技能 `intend-feasibility-and-stack`）

- `src/core/`：`IntendProtocol.{h,cpp}`、`IntendRange.{h,cpp}`（唯一 Range 实现）、`IntendStore.{h,cpp}`（inten.json/票据/审计；读写走 mutex；`saveConfigObject` 5 次重试）、`IntendUploads.{h,cpp}`（窗口上传/Spans/sidecar/.intend-parts/keepBothName 落地）、`IntendNet.{h,cpp}`（LAN IP/防火墙 `Tender InTend`）、`QrCodec.{h,cpp}`（自实现 QR；oracle 是 python-qrcode）、`IntendHttpServer.{h,cpp}`（QObject + HTTP 线程）。
- `AwayService.{h,cpp}`：`intend*` 线程安全方法、`acceptIncomingHumanChat`、`runCourierTask` http 渠道（免 TCP、票据、tape）、`/requests` job、`phone:` 发送、`setEnabled` 前置；测试钩子 `setTestLlmTransport`、env `TENDER_AWAY_NO_LISTEN`。
- `main.cpp`：`IntendHttpServer intendServer` + context `Intend` + `intendqr` image provider；`--intend-probe`、`--intend-port`。
- UI：`qml/pages/SettingsIntendPage.qml`（开关/QR/主 URL+复制/全部地址默认收起逐行复制/重置令牌/地址列表/防火墙三态/权限提示）、`SettingsPage.qml`、`AwayPage.qml`（phone 会话标「手机」）。
- `resources/intend/{m.html,m.js,m.css}` + `intend.qrc`：`/m` 调试页。
- 测试：`tests/test_core.cpp` 10 组（`intendRangeParse` … `intendRequestsRelay`）；`tests/data/intend_qr_expected.json`。

## 3. 手机端实现地图（InTend 目录）

- `www/index.html`、`www/css/{expressive,intend,app}.css`、`www/js/{icons,main}.js`：单页应用（首页/设备三段外壳/会话/聊天/文件/设置/抽屉/对话框/rescan/Toast）；`main.js` 是 UI 控制器 + hash 路由（`#/`、`#/d/<id>/sessions|chat/<sid>|files|settings`）。
- **`www/splash.html` + `www/css/splash.css`**：启动页（`#splash.t-splash`；内联脚本读 `#t=light|dark` 设置 `data-theme`、非 reduced-motion 加 `.is-play`；双 T 内联 SVG；样式在 `intend.css` 的 `.t-splash*`）。
- `www/js/api.js`：`IntendClient`（Bearer、JSON 错误→`IntendError{status,code}`、`events`/`requests` NDJSON、`uploadWindow`、`fetchRange`/`fetchFull`、`onUnauthorized` 只在 401/`403 unauthorized` 触发，`403 access_denied` 不触发）。
- `www/js/protocol.js`：`parsePairing`/`normalizeBaseUrl`/`newMsgId`/`newSid`/`findPathLinks`/`parseContentRange`/`planChunks`/`missingChunkIndices`/`windowsFromMissing`/`planUploadWindows`/`hashKey`。
- `www/js/ndjson.js`：`NdjsonLineBuffer`、`readNdjsonStream`（容忍半行/CRLF/坏行/多字节跨 chunk/abort）。
- `www/js/upload.js`：`uploadFileWindowed`（sid 按 name+size 存 Preferences；404/409 自动换 sid；3 tries；3 轮缺段修复；409 自动清记录重试一次；空文件拒绝）。
- `www/js/download.js`：`downloadResumable`（4MiB 分块；缺块 Range 206 落 `dl/<key>/c-n.bin`；200 整流回退；416 与 Content-Range 末尾被夹紧 → `stale_meta`；429/5xx/网络重试 3 次；sha256≤64MiB 不符丢缓存；组装）；`MemoryChunkStore` 用于单测。
- `www/js/storage.js`：`PrefStore`、设备记录（按 `pcDeviceId`/`baseUrl` 合并；重配对更新 token）、`phoneName`、上传 sid 记录。
- `www/js/platform.js`：Capacitor 适配（`ensureLocalNetwork`/`checkLocalNetwork`/`openAppSettings`/`scanQr`（ZXING）/`FsChunkStore`/`shareDownloaded`/`onNetworkChange`/`onAppResume`）。
- `www/js/vendor/capacitor.js`：esbuild bundle（`vendor/entry.js` + `vendor/build.mjs` 重建）。
- `android/`：Cap 9 模板（AGP 9.4.1 / Gradle 9.8.2 / compileSdk 37 / minSdk 26 / Java 21）；`SplashActivity.java`（`LAUNCHER`、`Theme.InTend.Splash`、WebView 加载 `file:///android_asset/public/splash.html#t=…`、`onPageFinished` + 2.2s 跳 `MainActivity`、5s 死线、console 落 logcat tag `intend-web`）；`MainActivity.java`（`exported=false`、保留 `registerPlugin(LocalNetworkPlugin.class)` 在 `super.onCreate` 前）；`LocalNetworkPlugin.java`（`ensureLocalNetwork`/`checkLocalNetwork`/`openAppSettings`，返回 `{granted,state,canAskAgain,sdkInt}`）；`res/xml/network_security_config.xml`；`AndroidManifest.xml`（allowBackup=false、networkSecurityConfig、ACCESS_LOCAL_NETWORK、CAMERA）；`res/values{,-night}/{colors,bools}.xml` + `values/styles.xml` + `values-v31/styles.xml`（启动页主题）；`res/drawable/ic_launcher_foreground.xml` + `res/drawable/splash_blank.xml` + `mipmap-*/ic_launcher{,_round,_foreground}.png` + `mipmap-anydpi-v26/ic_launcher{,_round}.xml`；`gradle-mirrors.init.gradle`（mavenCentral 直连不通时的阿里云镜像）。
- `tests/`：`protocol.test.js`、`ndjson.test.js`、`api.test.js`、`upload.test.js`、`download.test.js`（37 项）。
- `docs/DESIGN.md`（UI/UX 规范；§6.11 启动页 + 应用图标同源）、`docs/SPEC.md`、`docs/screenshots/`、`README.md`（构建环境/命令/设计事实/验收状态/已知限制）。

## 4. 已拍板决策（不可擅改）

- 手机消息默认与 PC 一致（`away.enabled` + API 配置 → 信使）；写/删/移动/改名/建目录只经 PC Agent；直连只读 `GET /download?path=` 无白名单（token=主人设备，依 Windows ACL，逐次审计）；上传只入 `awayReceiveDir` inbox。
- 固定端口 47658；Bearer 主用 + `?t=`；loopback 免 token；静态 `/m*` 免 token；v1 单令牌 `phone:owner`；QR = `http://<lan_ip>:47658/m?t=<token>`；重置令牌=全体失效。
- Capacitor 9（Node 24）、Android 先、Web 层可移植；`androidScheme:'http'` + 收敛 cleartext；**别开 CapacitorHttp**；扫码 ZXING（AVD 无 Play）。
- **手机端直连下载做断点续传**（2027-01-02 拍板）：统一分块引擎（直连/票据共用）。
- 手机端 v1：无后台服务/推送；下载成品存应用私有目录（Data/downloads），导出走 Share（Cache/share 拷贝）。
- 启动页/图标（2027-01-02 用户定稿）：视觉 = 两个 T 动画合成图标样式 → 底部显示 InTend；不设 tagline/版本号/加载圈；深浅跟随系统、reduced-motion 直接终态；应用图标与启动页图标同源。

## 5. 本机构建环境（已验证）

- Node 24：`C:/Users/37549/Tools/node-v24.24.0-win-x64/node.exe`（system PATH 是 v22，跑 `cap` CLI 必须用全路径 node；git-bash 里带盘 PATH 会被冒号拆，直接全路径最稳）。
- JDK 21：`C:/Users/37549/Tools/jdk21-extract/jdk-21.0.13.1+2`（Cap 9 模板 sourceCompatibility 21，JDK 17 不够；barcode-scanner 的 `jvmToolchain(21)` 也要求 JDK 21）。
- Gradle 9.8.2：`C:/Users/37549/Tools/gradle-9.8.2`；Android SDK：`C:/Android/AndroidSDK`（build-tools 36.0.0、platforms 37.x；`adb`/`aapt2` 全路径）。
- 构建命令（bash 必须单斜杠 `cmd /c`）：
  ```bash
  cd "C:/Users/37549/Desktop/Vibe Coding/useful/InTend"
  "C:/Users/37549/Tools/node-v24.24.0-win-x64/node.exe" node_modules/@capacitor/cli/bin/capacitor sync android
  cd android
  export JAVA_HOME="C:\\Users\\37549\\Tools\\jdk21-extract\\jdk-21.0.13.1+2"
  export ANDROID_HOME="C:\\Android\\AndroidSDK"
  export ANDROID_SDK_ROOT="C:\\Android\\AndroidSDK"
  cmd /c "C:\Users\37549\Tools\gradle-9.8.2\bin\gradle.bat assembleDebug --console=plain -I gradle-mirrors.init.gradle"
  ```
  首次构建 7m10s，增量 ~6–16s。
- 单测：`"C:/Users/37549/Tools/node-v24.24.0-win-x64/node.exe" --test tests/*.test.js`（37 通过，~1.5s）。Node 24 不接受 `--test tests/` 目录参数，要用通配。
- **Gradle 增量资源合并陷阱（2027-01-02 实测）**：删除/新增 drawable 文件（如 `drawable-v24/ic_launcher_foreground.xml` → `drawable/ic_launcher_foreground.xml`）后 `assembleDebug` 报 `resource drawable/… not found`，而 `mergeDebugResources` 仍 UP-TO-DATE（merger.xml 有记录但 `merged_res` 无 `.flat`）。修法：`cmd /c "C:\Users\37549\Tools\gradle-9.8.2\bin\gradle.bat :app:mergeDebugResources --rerun-tasks --console=plain -I gradle-mirrors.init.gradle"` 再 `assembleDebug`。
- 产物校验：`C:/Android/AndroidSDK/build-tools/36.0.0/aapt2.exe dump badging app-debug.apk`（package/targetSdk 37/permissions/`launchable-activity: com.offblink.intend.SplashActivity`/`application: icon=…`）；`unzip -l` 确认 `assets/public/` 与 `res/`；多 dex 查类用 `unzip -p APK 'classes*.dex' | strings | grep LocalNetworkPlugin`。
- `www/**` 同步：`cap sync android` 会拷到 `android/app/src/main/assets/public/`（该目录被 `android/.gitignore` 忽略，不入 git）；改 Tonight 组件 CSS 后先 `cmp` 拷进 `InTend/www/css/`。
- 无头 Chromium 验 `file://` 页面：改了 CSS 后要 `page.setCacheEnabled(false)`（或新 tab），且同 URL 只改 hash 不重载（要重新 goto）；`tab.run` 里是独立 Bun 运行时，无 `document`，DOM 断言放 `tab.evaluate`；`tab.errors()` / `tab.console({level:'error'})` 必须空。
- 模拟器 `Small_Phone`（Android 17 / API 37，AVD `~/.android/avd/Small_Phone.avd`）：用 bash 工具 `name=emu-small` + `ready port 5554` 跑服务（别用普通后台 job，30s deadline 会杀）；`adb shell getprop sys.boot_completed` 等 1（冷启 ~40s）；`C:/Android/AndroidSDK/platform-tools/adb.exe`。启动页抓帧：`am force-stop` → `am start -n com.offblink.intend/.SplashActivity` → Activity 显示约 +2s、WebView 加载后再 2.2s 才跳，有效窗口 +2.3s～+4.5s（单张 `exec-out screencap -p` ~0.4s）；深浅：`adb shell cmd uimode night yes|no`（完事改回 no）；收尾 `adb emu kill`，再删 `C:\tmp\scratch\...`。

## 6. 任务台账与下一轮（按顺序）

### 6.0 按 Tonight/web 重写 InTend UI —— **已完成（2027-01-02，commit `8c5bc5f`）**

- `InTend/docs/DESIGN.md` 已写（`9bd3f39`）；Tonight/web 组件库已补件并推送（`1644078`）；InTend `www/` 已重写并保留全部行为契约（路由 `#/`、`#/d/<id>/sessions|chat/<sid>|files|settings`；`/session?after=N` 只 append 零 DOM 变更；`/events` 1.2s 重连；msgId 幂等；`X-Session-Id`；rescan 仅 401/`403 unauthorized`；`stale_meta` 重试一次；上传 sid 持久/404/409 换 sid；`shareDownloaded`；`ensureLocalNetwork`；`onNetworkChange`；`onAppResume`）。
- 后续组件改动规则（用户口径）：**缺件先补 `Tonight/web/`（CSS/JS + 画廊展示 + README + 无头 Chromium 验收 + 截图 + 推 origin/main），再拷进 InTend `www/`**；不要引 `gallery.css`/`gallery.js`。
- 组件/画框现状（2027-01-02）：画廊 **8 个 390×844 手机画框**（首页/会话/聊天/文件/设置/下载抽屉/rescan/**启动页 Splash**）+ 组件展台；46 个内嵌 SVG 图标；`.t-splash*` 组件（基线态 = 终态，`.is-play` 播动画）；截图 `Tonight/docs/screenshots/intend-gallery-{dark,light}.png`（1280×8905）。细节见 `Tonight/web/README.md` 与技能 `tonight-web-port-and-tender-sync`。

### 6.1 e2e（用户发话再做，暂缓）

1. 起 PC Tender scratch 实例（见 §7）：`TENDER_CONFIG_DIR=<scratch>/cfg`、`TENDER_INTEND_NO_FIREWALL=1`、`--allow-multiple --no-hook --no-desktop-layer --show-page settings --settings-section intend --intend-port 47699 --quit-after 12000`（scratch 写 cfg/inten.json 要用 Python 写，别用 MSYS bash 重定向）。
2. 模拟器 `Small_Phone`：`emulator -avd Small_Phone`；`adb install -r android/app/build/outputs/apk/debug/app-debug.apk`；模拟器访问主机 `10.0.2.2:47699`（手输地址 + 从 PC 设置页/`inten.json` 拿 token；扫码需相机，模拟器用手输兜底）。
3. M0：`curl http://127.0.0.1:47699/ping`；未授本地网络权限时请求超时现象；授权后 403/200。
4. M1：配对 → 新建会话 → 发消息（关信使只存不回；开信使假 LLM → live 气泡 → 终稿）；重置 PC token → 手机 rescan overlay；`after=N` 轮询无新行零 DOM 变化。
5. M2：上传 100MB+（断网重试/缺段/续传/落行）；直连下载小文件分块拼装 + 中断续传（关 App 重开再点同一路径，验证只拉缺块）+ CJK 名 + 403/404 文案；票据（PC 假回合 `send_files`）。
6. M3：`/requests` 手机→A→B（A 忙 409、B 不在信任列表）；真机同 Wi-Fi + PC 防火墙首次 UAC。
7. 截图验收：adb screencap / `--grab-window`（PC 设置页）。

### 6.2 任务 A：启动页 Splash + 应用图标 —— **已完成（2027-01-02；不再重做）**

- 结果：DESIGN.md §6.11；Tonight/web `.t-splash*` + 画廊第 8 画框（`c503ed3`/`a82e7a1`，已推）；InTend `www/splash.html`/`css/splash.css`/`SplashActivity`/launcher icon（`e6c0634`/`e61b84d`，本地）；APK 43,824,748 B / sha256 `0ea4caba…c2033be`；`InTend/docs/screenshots/` 6 张产物。
- 细节、动画时间线、图标几何、Gradle `--rerun-tasks` 坑、模拟器抓帧配方：见技能 `intend-splash-and-launcher-icon`。

### 6.3 任务 B（**已修复 2027-01-02**）：排查真机扫码配对显示「无法连接」（根因 = Tender HTTP 桥缺 CORS）

> 用户原话：「目前手机端扫描PC二维码显示无法连接，但是显然tender已开启，而且都位于同一wifi下」

**已修复（2027-01-02）——根因确认 = 缺 CORS；提交 `381b78c806`（已推 origin/main），dist 已部署重启**：
- 修前复现：无头 Chromium 打开 `http://localhost:47999` 源页面（复刻 Capacitor WebView 源 `http://localhost`），`fetch http://10.1.2.184:47658/ping`（`Authorization: Bearer <token>`）与 `fetch /m` 均 13ms 内 `TypeError: Failed to fetch`；`curl -X OPTIONS .../ping` → 403 `unauthorized` 无 `Access-Control-*`。
- 修复（`src/core/IntendHttpServer.cpp`）：`route()` 在 `/m*` 分支与 token 校验**之前**拦 `OPTIONS` → `sendPreflight()` 204 + `Access-Control-Allow-Origin: *` + `Allow-Methods: GET, POST, OPTIONS` + `Allow-Headers: Authorization, Content-Type, Range, X-Session-Id, X-Intend-Filename, X-Intend-Sha256` + `Max-Age: 600`；`sendJson`/`sendBytes`/`sendNdjsonHeaders`、下载 200·206·416（`/download` 与 `/files/{id}` 两处）统一带 `Access-Control-Allow-Origin: *`，文件类另带 `Access-Control-Expose-Headers: Content-Range, Content-Length, Accept-Ranges, Content-Disposition, X-Intend-Sha256`。认证语义不变（Bearer / `?t=`；loopback 免 token；`/m*` 免 token）。SPEC：`docs/SPEC-INTEND.md` §4/§11.1/§14。
- 验证：
  - 单测：`TenderTests` 10 组 intend 全绿（12 passed / 10.1s；`intendHttpBasics` 新增 OPTIONS 204×7 路径 + 403/静态/NDJSON ACAO，`intendDownloadDirect` 200/206/416 ACAO+Expose，`intendTickets` 206 ACAO+Expose）。
  - 部署：`dist/Tender.exe` 换新（sha256 `d8543465c7f6bfdebe90be3749c7059d4d4dfe30a69c12d092a05454dc49e3b9`），重启后监听 `0.0.0.0:47658`、Responding。
  - `curl`（部署后）：`OPTIONS /ping` → 204 + 全套 Allow-*；`OPTIONS /upload|/download|/events|/m` 全 204（均不带 token）；带 Bearer `/ping` → 200 + ACAO；无 token → 403 + ACAO；`Range: bytes=0-9` → 206 + ACAO + Expose-Headers。
  - 浏览器（`http://localhost:47999` 源，连跑两轮）：`/ping` 200 `ok:true`；`/m` 200；`/download` Range → 206 且 JS 读到 `Content-Range: bytes 0-9/231`；`POST /messages {}` → 400 `invalid_text`（通过预检并读到 JSON）；`GET /upload` + `X-Intend-Filename` → 200 `parts:true`；无 token `/ping` → 403 `unauthorized`。全部不再是 `Failed to fetch`。
- 手机端 `www/` 未改、APK 未重打（服务端修复，不在 APK 里）。**真机重试仍待用户**；若仍失败，按下面备选/并查项（QR IP/虚拟网卡、AP 隔离/访客网、`ACCESS_LOCAL_NETWORK` 权限、ZXING 清洗）。

**以下为修前只读取证记录（2027-01-02 早先，供回溯）**：

**本轮（2027-01-02，用户只要求写 handoff）只读取证，未改任何代码；高置信度疑似根因 = Tender HTTP 桥缺 CORS（WebView 跨源 fetch 被拦）**：
- **主机取证（实测）**：
  - Tender.exe 正在运行（pid 22188），监听 `0.0.0.0:47658`；`inten.json`：`enabled=true`、`port=47658`、`token` 有效。
  - 防火墙规则 `Tender InTend` 存在且已启用：入站、TCP 本地端口 47658、远程 IP `LocalSubnet`、配置文件 `域,专用,公用` → 不是防火墙缺规则。
  - 网卡：WLAN `10.1.2.184`（GW 10.1.2.1，默认路由 metric 胜利）；Radmin VPN `26.239.252.87`；VMnet1/VMnet8/VBox 为 `192.168.*`。`IntendNet::primaryLanIp()`（UDP connect 8.8.8.8 路由法）应取到 WLAN `10.1.2.184`（`looksVirtual` 还会把 `26.*` 标虚拟，仅备选）。**QR 里的 IP 待下轮从设置页/探针再核一次**（确认不是旧缓存或 Radmin）。
  - `curl -H "Authorization: Bearer <token>" http://10.1.2.184:47658/ping` → **200 OK**（`apiConfigured:true, listening:true, port:47658`）；不带认证 → 403 `code=unauthorized`。说明服务端本身通、token 对。
  - **关键**：`curl -X OPTIONS http://10.1.2.184:47658/ping -H "Origin: http://localhost" -H "Access-Control-Request-Method: GET" -H "Access-Control-Request-Headers: authorization"` → **403 unauthorized，响应无任何 `Access-Control-Allow-*` 头**。grep `src/core/IntendHttpServer.{h,cpp}` / `IntendProtocol.*`：**零 `Access-Control`、零 `OPTIONS` 处理**。
- **机理（疑似根因 #1，高置信）**：InTend WebView 源是 `http://localhost`（Capacitor `androidScheme:'http'`），请求 `http://10.1.2.184:47658` 是**跨源**；`IntendClient.authHeaders` 带 `Authorization: Bearer` → 触发浏览器 CORS 预检 `OPTIONS /ping`（无 Authorization 的简单 GET 也要读响应，同样需要 `Access-Control-Allow-Origin`）。服务端对 OPTIONS 返回 403 JSON 且无 ACAO → Chromium WebView 拦截响应 → `fetch` reject TypeError → `api.js` → `IntendError{code:'network'}`（或 8s 超时 `timeout`）→ `main.js mapPairError` 显示「无法连接电脑。请确认手机和电脑在同一 Wi-Fi、电脑上的 InTend 已开启。」——与用户现象完全吻合。之前从未做过真机/模拟器配对（e2e 暂缓），mock 冒烟跑在同一/browser 环境下未覆盖 WebView 跨源。**下轮第一步应先复现确认（localhost 源页面 fetch 10.1.2.184:47658 的 CORS 报错 + 修后 200）再改**。
- **修复方向（待下轮确认后动手）**：在 `IntendHttpServer` 统一加 CORS：
  - `OPTIONS` 任意路径（或预检路径）直接回 `204`，带 `Access-Control-Allow-Origin: *`、`Access-Control-Allow-Methods: GET, POST, OPTIONS`、`Access-Control-Allow-Headers: Authorization, Content-Type, Range, X-Session-Id`、`Access-Control-Max-Age: 600`；
  - 所有响应（`sendJson`/`sendErrorJson`/403 unauthorized/下载 200·206·416/NDJSON 流 `/events`·`/requests`/`/m` 静态）统一带 `Access-Control-Allow-Origin: *`（或回显 Origin），下载响应加 `Access-Control-Expose-Headers: Content-Range, Content-Length`（客户端读 Content-Range 做续传）；
  - 不改认证语义（token 仍 Bearer / `?t=`；loopback 免 token 不变）；注意 403/405 等错误响应也必须带 ACAO，否则前端仍显示网络错误。
  - 改 C++ 后按 §7 构建/测试（会触发 QML AOT ~10–14 分钟）/部署 dist 重启 Tender；手机端 `www/` 无需改（若顺便拆 `timeout`/`network` 文案与诊断日志再动 `main.js`，重跑 37 单测 + `cap sync` + `assembleDebug` 并更新 §1 APK size/sha）。
- **备选/并查项**（修 CORS 后若仍失败）：`primaryLanIp` 是否选中虚拟网卡（若 QR 显示 26.x 或 192.168.* 虚拟网卡则改）；路由器 AP 隔离/访客网络（10.1.2.x 疑似热点/校园网，需真机浏览器直开 `http://10.1.2.184:47658/m` 验证）；Android 17 手机上的 `ACCESS_LOCAL_NETWORK` 运行时权限（`LocalNetworkPlugin` 请求/回调；未授权目前会显示「需要本地网络权限…」而非「无法连接」）；ZXING 扫码结果清洗。
- **emu↔PC 联调可行性（回答用户 2027-01-02 提问）**：
  - **可行**：Android 模拟器 `Small_Phone`（API 37）可直连本机 Tender：① `http://10.0.2.2:47658`（模拟器 NAT 的宿主机 loopback 映射；免防火墙入站路径，验 WebView/逻辑/CORS）；② `http://10.1.2.184:47658`（宿主机 WLAN IP，经 qemu NAT 出去，可验 QR 里的 LAN IP 可达性——但仍是宿主机本机发起回环，不经过真实 Wi-Fi 入站与路由器隔离判定）。
  - **覆盖**：WebView 跨源 CORS、配对 `/ping`+token、权限弹窗（API 37 真弹 `ACCESS_LOCAL_NETWORK`）、聊天/上传/下载全流程。**不覆盖**：真实手机相机 ZXING 扫码（模拟器需把手输 URL 当扫码文本喂 `parsePairing`/手输路径，或相机出图测试）、路由器 AP 隔离/访客网、真实 Wi-Fi 入站防火墙路径。
  - **不需要腾电脑/不需要真机**：无头 Chromium（localhost 源）可复现 CORS；模拟器可装 APK 用手输完整 URL（把 Tender 设置页 QR 文本从 `inten.json` token + IP 拼出）跑通配对；只有重启/部署 Tender 时需要本机运行（可恢复）。
  - 用户 2027-01-02 指示：**本轮只写进 handoff，不开始修**；下一轮按上面顺序先确认（CORS 复现）再修。

- **现象**：手机端 InTend 扫描 PC 上 Tender 设置页的 InTend 二维码 → 界面显示「无法连接」（当前对应 `main.js` `mapPairError` 的 timeout/network 文案：「无法连接电脑。请确认手机和电脑在同一 Wi-Fi、电脑上的 InTend 已开启。」）；但 Tender 已开启 InTend、两者在同一 Wi-Fi。**未取到现场证据前不要盲改**（先分清是：二维码 IP 不可达 / 防火墙或路由器隔离 / 未监听 / 本地网络权限 / 扫码内容/解析问题 / 客户端 fetch 限制）。
- **下轮排查顺序与证据（先做）**：
  1. **确认 QR 内容与失败阶段**：临时加诊断（开发版 UI 或 logcat，注意最终 UI 不展示技术细节）：`scanQr()` 返回的原始字符串（应为 `http://<lan_ip>:47658/m?t=<token>`，是否有多余空白/换行/被截断/URL 编码问题）；`parsePairing` 后的 `baseUrl`、token 是否合法；失败时 `IntendError{code,status}` 到底是什么（`timeout`=8s Abort；`network`=fetch TypeError；403=令牌；`no_permission`=权限）。当前 `mapPairError` 把 timeout/network 合并同一句，需拆分定位；可在 `pairWith`/`pingWithTimeout` 临时 `console.log` 并用 `adb logcat` / WebView debugging 查看。
  2. **核对二维码里的 IP 是否是手机可达的 Wi-Fi 网卡 IP**：Tender `SettingsIntendPage` 的主 URL/二维码来自 `IntendNet::primaryLanIp()`（UDP connect 8.8.8.8:80 路由法）；多网卡（Hyper-V/WSL/VMware/虚拟网卡/VPN/公共网络）或路由表可能选错网卡，显示的是虚拟网卡 IP 而非 Wi-Fi IP；对照 `ipconfig` 的 Wi-Fi 适配器 IPv4；展开 Tender 设置页「全部地址」逐项核对；用手机浏览器直接打开二维码 URL（`/m` 免 token；`/ping?t=<token>` 验证 token）判断手机→PC 是否真通；也检查是否连到同一 SSID/网段（2.4G/5G 不隔离则同网段；访客网络/AP 隔离则不通）。
  3. **PC 侧监听与防火墙**：
     - 监听：`netstat -ano | findstr 47658` 应有 `0.0.0.0:47658 LISTENING`（或对应进程 PID）；本机 `curl http://127.0.0.1:47658/ping` 应 200（loopback 免 token）；`inten.json` 是否 `{"v":1,"enabled":true}`；确认用户跑的是最新 `dist/Tender.exe`（旧 exe/`enabled=false` 不监听；端口被占/启动失败看日志/设置页错误）。
     - 防火墙：Tender `IntendNet::firewallRulePresent()`/`ensureFirewallRule()` 用管理员 `netsh advfirewall firewall add rule name="Tender InTend" dir=in action=allow protocol=TCP localport=47658 remoteip=localsubnet profile=any`；用户未批准 UAC/检测未做则可能没有规则；核对 `netsh advfirewall firewall show rule name="Tender InTend"` / `Get-NetFirewallRule -DisplayName 'Tender InTend' | fl`；Windows 当前网络配置是「专用」还是「公用」；第三方安全软件（火绒/360 等）拦截；`Tender` 设置页防火墙三态显示什么。
     - PC 上其他阻挡：VPN/代理虚拟网卡、Windows 防火墙对 Java/Qt 程序的入站提示、端口转发、Tender 进程是否真在监听（`--intend-probe`）。
  4. **Android 17 本地网络权限**：`ACCESS_LOCAL_NETWORK` 运行时权限是否真的 granted（设置页 InTend「权限」状态；`adb shell dumpsys package com.offblink.intend | grep -i ACCESS_LOCAL_NETWORK`；`android/app/src/main/java/.../LocalNetworkPlugin.java` 请求逻辑）；若未授权，按当前文案应提示「需要本地网络权限…」而非「无法连接」，需确认 `ensureLocalNetwork()` 返回值与前端分支；权限已授予但系统/路由器阻止仍需按步骤 2–3 查。
  5. **客户端/传输层**：`network_security_config.xml` cleartext true 是否生效（minSdk 26 / targetSdk 37；`androidScheme:'http'`；别开 CapacitorHttp）；`/ping` 是否因 token 错返回 403（那是「配对令牌已失效」文案，不是「无法连接」）；扫码 ZXING 是否返回异常字符串（`scanQr` trim/`ALL` hint）；检查手机 WebView 版本/控制台报错（`chrome://inspect` 或 logcat）。
  6. **修复与验证**：先修根因（如主 IP 选错网卡 → `primaryLanIp`/QR/地址选择优化；防火墙未添加 → 引导/自动规则；AP 隔离/网络问题 → 文案与引导；权限 → 权限请求/提示；客户端解析 → 修 `parsePairing`/`scanQr` 结果清洗）。也可改进错误区分（`timeout`/`network`/`no_permission`/`unauthorized` 文案/诊断日志，最终用户文案仍按 DESIGN.md §8）。验证用同网段真机/手机必测（用户报告是真实场景；模拟器 `10.0.2.2` 只能验证代码路径）；e2e 仍暂缓，别擅自跑大范围模拟器 e2e。
- **注意**：本机 `ipconfig`、`netstat`、`netsh advfirewall`、Tender 设置页截图/`--intend-probe` 都可直接取证；涉及改 Tender C++（如 `primaryLanIp`）需按 §7 构建/测试/部署（改 C++ 会触发全量 QML AOT ~10–14 分钟）；改手机端 `www/js/*` 也要重跑 37 单测 + `cap sync` + `assembleDebug`（新 APK 落 `app-debug.apk`，更新 §1 的 size/sha）。

## 7. PC 侧测试/构建/部署配方（沿用）

- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8`（改 QML ~15s；改 C++ 可能触发全量 QML cache AOT ~10–14 分钟）。
- 测试：`ctest --preset windows-msvc-release --output-on-failure`；单组：`PATH="C:/Qt/6.8.3/msvc2022_64/bin;C:/Users/37549/Tools/opencv-4.10.0/opencv/build/x64/vc16/bin;$PATH" build/release/Release/TenderTests.exe intendHttpBasics ...`（PATH 必须 Windows 风格）。
- 真机 HTTP 冒烟（scratch）：拷 `dist` → scratch `app/`，覆盖 build exe；`cfg/config.ini` 写 `away.hotspotFallback=false`、`away.receiveDir=<scratch>/inbox`；`cfg/inten.json` 写 `{"v":1,"enabled":true}`（**用 Python 写**）；env `TENDER_CONFIG_DIR=<cfg>`、`TENDER_INTEND_NO_FIREWALL=1`、`QT_FORCE_STDERR_LOGGING=1`；参数同上。
- 部署：`dist/Tender.exe --quit` 等退出（~20s）→ cp build exe → `Start-Process dist\Tender.exe --restore-taskbar -Wait -WindowStyle Hidden` → Start-Process dist\Tender.exe → 核对 pid/Responding/sha。
- 推送：HTTPS 直连常 reset、Clash 代理常不在 → `git push ssh://git@ssh.github.com:443/Offblink/Tender.git main:main` 后 fetch 同步 `refs/remotes/origin/main`。

## 8. 未决/注意

- **任务 B（§6.3）已修复并部署（2027-01-02，`381b78c806` 已推 origin/main；dist 已换新重启），待用户真机重试确认**；若手机仍显示「无法连接」，再查 §6.3 备选并查项（QR 里的 IP 是否 WLAN `10.1.2.184`、路由器 AP 隔离/访客网、`ACCESS_LOCAL_NETWORK` 权限）。任务 A（启动页/图标）已完结（§6.2）。
- e2e 全量 M0–M3 未跑（用户暂缓）；`ACCESS_LOCAL_NETWORK` 真机弹窗/被拒流程未实测（插件逻辑按 Capacitor 权限注解实现，编译通过——这也可能是任务 B 的一环，先取证）。
- 手机端尚未建 GitHub 远端（InTend 本地 git 提交）；如要推 GitHub 需用户确认仓库名/可见性。
- 手机端 `files` 页清缓存调用 `fsStore.listDownloadDirs/listDownloadedFiles` 清空 Data；未做后台服务、未做公共 Downloads 导出（设计如此）。
- 路径 linkify 不支持含空格路径（聊天文本里截断；文件页粘贴完整路径可用）。
- PC 端 `--intend-port` 仅测试用；正式固定 47658。
- 模拟器注意：关窗后先看 `adb devices` 是否还有 `emulator-5554`（快照要写 ~20s，别立刻重启撞 multiple emulators）；别 `adb unroot`（会挂死 adbd）；`/c/...` 形式执行 adb/emulator 在 git-bash 报 command not found，用 `C:/...`。
