# Handoff：InTend（手机接入）— PC 侧已落地；手机端 UI 已按 Tonight/web 组件库重写（v0.1.0；e2e 暂缓）

- 日期：2027-01-02（更新：合并 Tonight web 组件库落地 + InTend UI 重写的新口径）
- Tender 仓库：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender`（GitHub `Offblink/Tender`）
- InTend 仓库目录：`C:\Users\37549\Desktop\Vibe Coding\useful\InTend`（Capacitor 9 工程，已 `assembleDebug` 出 APK）
- Tonight 仓库目录：`C:\Users\37549\Desktop\Vibe Coding\useful\Design\Tonight`（GitHub `Offblink/Tonight`；`web/` = InTend Web 组件库）
- 权威规格：`Tender/docs/SPEC-INTEND.md`（线协议权威） + `InTend/docs/SPEC.md`（手机端行为 + §11 实现说明） + `InTend/docs/DESIGN.md`（InTend UI/UX 设计规范，HTML 组件库按它实现）
- 相关技能：`intend-feasibility-and-stack`（含手机端实现地图/构建环境/Capacitor 9 事实）、`tonight-web-port-and-tender-sync`（Tonight `web/` 结构、组件/令牌对照与坑）、`tender-shell-integration`、`fungi-transfer`、`fungi-webui-and-sessions`、`windows-network`、`android-gradle-build-via-bash-this-box`
- 本文件副本：`Tender/docs/HANDOFF-INTEND.md` ↔ `C:\Users\37549\Tools\handoffs\handoff-tender-intend.md`

---

## 0. 一句话现状

- **Tender（PC）侧** InTend HTTP 桥已全部实现并部署（47658、15 端点、/m 调试页、设置页 QR/地址/防火墙、10 组单测、ctest 2/2 绿，HEAD `6ac813f`，已推 origin/main）。
- **InTend（手机端）v0.1.0 已实现并构建出 debug APK**（2027-01-02）：
  - Web 层无框架 ESM + Capacitor 9（`@capacitor/core|android|cli` 9.2.1）；`LocalNetwork` 自定义插件（API 37 `ACCESS_LOCAL_NETWORK`）；`androidScheme:'http'` + `network_security_config.xml`；扫码 ZXING；未开 CapacitorHttp。
  - 功能：扫码/手输配对（`/ping` 校验）、设备列表、会话列表/聊天（`/events` NDJSON 流 + `/session?after=N` 3s 轮询 + msgId 幂等 + live 气泡 + 系统行/票据卡/路径 linkify）、中转请求 `/requests`+`/peers`、窗口上传（4MiB×4 并发×3 tries×3 轮缺失修复+sid 持久续传+落行）、**直连下载断点续传**（4MiB 分块 Range + Data 分块落盘 + 组装 + sha256≤64MiB + 200/416 处理）、票据下载、设置页、令牌失效 rescan overlay。
  - Web 层 Node 单测 **37 项全绿**（`tests/*.test.js`）。
  - APK：`InTend/android/app/build/outputs/apk/debug/app-debug.apk`（42,135,524 B，`com.offblink.intend`，targetSdk 37，sha256 `d6fb16cd22dc7fa59db618ee20d91907d60d446d3c7d04d6b289642f9e3cb65a`；已验证 APK 内含 `assets/public/*`（新 UI 的 css/js/index）、权限 `ACCESS_LOCAL_NETWORK`、dex 含 `LocalNetworkPlugin`）。
- **`InTend/docs/DESIGN.md` 已按本设计完成 UI 重写**（2027-01-02）：`www/` 已换成 Tonight/web 组件库（`css/expressive.css` + `css/intend.css` + `js/icons.js`）+ 视图层 `css/app.css` + 重写的 `js/main.js`（首页/设备外壳/会话/聊天/文件/设置/抽屉/对话框/rescan；`#/d/<id>/sessions|chat/<sid>|files|settings` 路由与全部行为契约保留，逻辑模块与 37 项单测未动）。InTend commit `8c5bc5ffe5`。APK 重建并装模拟器 `Small_Phone` 冷启动到首页核验（新版浅色主题、无崩溃）。
- **`Tonight/web/` 已补件并推送**（2027-01-02，Offblink/Tonight，最新 commit `1644078`）：在组件库补了 InTend 重写需要的 `add` 图标、`.t-bubble__body ol`、`.t-progress__fill.is-error`、`.t-ticket-card` 左对齐、`.t-skeleton--bubble`、`.t-page-enter-forward/back`（先补 HTML 再拷进 InTend）；画廊验证 errors 0，截图重出（1280×8861）。
- **`InTend` 新 APK**：`InTend/android/app/build/outputs/apk/debug/app-debug.apk`，42,135,524 B，sha256 `d6fb16cd22dc7fa59db618ee20d91907d60d446d3c7d04d6b289642f9e3cb65a`（新版 UI；包含 `assets/public/css/{expressive,intend,app}.css`、`js/icons.js`、`main.js` 98,316 B）。
- **e2e 全量验收（M0–M3）未做、仍暂缓**（用户 2027-01-02：不用 e2e）；重写后只做构建级验证（37 单测 + assembleDebug + APK 内容核验 + 模拟器安装启动看首页）与无头 Chromium 页面冒烟（临时 mock 服务，非仓内）。详见 §6.1。
- **下一轮任务（用户 2027-01-02 追加，本轮只写 handoff、下轮实现；按顺序，详见 §6.2）**：① **先做** InTend **启动界面**（效仿 Spore-Mobile：独立 SplashActivity + WebView splash；视觉按用户定稿「**两个 T 动画变换成图标样式，底部显示 InTend**」；深浅主题防白闪）；② 排查**真机扫描 PC 二维码显示「无法连接」**（Tender 已开启 InTend 且同一 Wi-Fi；按 §6.2 的证据链查 QR IP/防火墙/监听/权限/路由器隔离，不盲改）。

## 1. 提交与部署台账（2027-01-02）

| 项 | 值 |
|---|---|
| Tender PC 侧提交 | `78e9702` 首提交 → `7ace999` 逐行复制按钮+token 重试 → `6ac813f` 地址列表默认收起 → `fa3ecfc` handoff → `34f1284` 记录 UI 重写要求 → `70a7205` handoff 更新（已推 origin/main）；本轮再更新 `docs/HANDOFF-INTEND.md`（下一次 `git log -1` 为准） |
| InTend 提交 | `ea78208` v0.1.0（Capacitor 9 工程 + 37 单测 + APK）→ `9bd3f39a2e` `docs/DESIGN.md` → `8c5bc5ffe5` UI 按 DESIGN.md/Tonight web 重写（2027-01-02）；未建 GitHub 远端 |
| Tonight 提交 | `875f6ce`+`f2ab00f` 旧 PC 端口（已弃）→ `f01d866` 重建为 InTend 组件库 → `30fbae3`/`c0b0a4a`/`4075b63`/`64cb68d`/`ac40c0f` → `1644078` 补件（`add` 图标/ol/进度错误/骨架气泡/页面转场，最新，已推 origin/main） |
| APK（当前已装模拟器） | `InTend/android/app/build/outputs/apk/debug/app-debug.apk`，42,135,524 B，sha256 `d6fb16cd22dc7fa59db618ee20d91907d60d446d3c7d04d6b289642f9e3cb65a`（新版 UI） |

## 2. PC 侧实现地图（细节与坑全在技能 `intend-feasibility-and-stack`）

- `src/core/`：`IntendProtocol.{h,cpp}`、`IntendRange.{h,cpp}`（唯一 Range 实现）、`IntendStore.{h,cpp}`（inten.json/票据/审计；读写走 mutex；`saveConfigObject` 5 次重试）、`IntendUploads.{h,cpp}`（窗口上传/Spans/sidecar/.intend-parts/keepBothName 落地）、`IntendNet.{h,cpp}`（LAN IP/防火墙 `Tender InTend`）、`QrCodec.{h,cpp}`（自实现 QR；oracle 是 python-qrcode）、`IntendHttpServer.{h,cpp}`（QObject + HTTP 线程）。
- `AwayService.{h,cpp}`：`intend*` 线程安全方法、`acceptIncomingHumanChat`、`runCourierTask` http 渠道（免 TCP、票据、tape）、`/requests` job、`phone:` 发送、`setEnabled` 前置；测试钩子 `setTestLlmTransport`、env `TENDER_AWAY_NO_LISTEN`。
- `main.cpp`：`IntendHttpServer intendServer` + context `Intend` + `intendqr` image provider；`--intend-probe`、`--intend-port`。
- UI：`qml/pages/SettingsIntendPage.qml`（开关/QR/主 URL+复制/全部地址默认收起逐行复制/重置令牌/地址列表/防火墙三态/权限提示）、`SettingsPage.qml`、`AwayPage.qml`（phone 会话标「手机」）。
- `resources/intend/{m.html,m.js,m.css}` + `intend.qrc`：`/m` 调试页。
- 测试：`tests/test_core.cpp` 10 组（`intendRangeParse` … `intendRequestsRelay`）；`tests/data/intend_qr_expected.json`。

## 3. 手机端实现地图（InTend 目录）

- `www/index.html`、`www/css/app.css`：单页（`#view` + `#sheet` 抽屉 + `#overlay` rescan + `#toasts`）。
- `www/js/main.js`：路由（`#/`、`#/d/<id>/sessions|chat/<sid>|files|settings`）、设备/配对、会话、聊天（live/终稿/系统行/票据卡/路径链接/中转卡/乐观发送+重试）、文件页（上传任务/直连下载抽屉/最近下载）、设置（手机名/设备信息/ping/权限/清缓存/删配对/关于）。
- `www/js/api.js`：`IntendClient`（Bearer、JSON 错误→`IntendError{status,code}`、`events`/`requests` NDJSON、`uploadWindow`、`fetchRange`/`fetchFull`、`onUnauthorized` 只在 401/`403 unauthorized` 触发，`403 access_denied` 不触发）。
- `www/js/protocol.js`：`parsePairing`/`normalizeBaseUrl`/`newMsgId`/`newSid`/`findPathLinks`/`parseContentRange`/`planChunks`/`missingChunkIndices`/`windowsFromMissing`/`planUploadWindows`/`hashKey`。
- `www/js/ndjson.js`：`NdjsonLineBuffer`、`readNdjsonStream`（容忍半行/CRLF/坏行/多字节跨 chunk/abort）。
- `www/js/upload.js`：`uploadFileWindowed`（sid 按 name+size 存 Preferences；404/409 自动换 sid；3 tries；3 轮缺段修复；409 自动清记录重试一次；空文件拒绝）。
- `www/js/download.js`：`downloadResumable`（4MiB 分块；缺块 Range 206 落 `dl/<key>/c-n.bin`；200 整流回退；416 与 Content-Range 末尾被夹紧 → `stale_meta`；429/5xx/网络重试 3 次；sha256≤64MiB 不符丢缓存；组装）；`MemoryChunkStore` 用于单测。
- `www/js/storage.js`：`PrefStore`、设备记录（按 `pcDeviceId`/`baseUrl` 合并；重配对更新 token）、`phoneName`、上传 sid 记录。
- `www/js/platform.js`：Capacitor 适配（`ensureLocalNetwork`/`checkLocalNetwork`/`openAppSettings`/`scanQr`（ZXING）/`FsChunkStore`/`shareDownloaded`/`onNetworkChange`/`onAppResume`）。
- `www/js/vendor/capacitor.js`：esbuild bundle（`vendor/entry.js` + `vendor/build.mjs` 重建）。
- `android/`：Cap 9 模板（AGP 9.4.1 / Gradle 9.8.2 / compileSdk 37 / minSdk 26 / Java 21）；`MainActivity.java`（`registerPlugin(LocalNetworkPlugin.class)`）；`LocalNetworkPlugin.java`（`ensureLocalNetwork`/`checkLocalNetwork`/`openAppSettings`，返回 `{granted,state,canAskAgain,sdkInt}`）；`res/xml/network_security_config.xml`；`AndroidManifest.xml`（allowBackup=false、networkSecurityConfig、ACCESS_LOCAL_NETWORK、CAMERA）；`gradle-mirrors.init.gradle`（mavenCentral 直连不通时的阿里云镜像）。
- `tests/`：`protocol.test.js`、`ndjson.test.js`、`api.test.js`、`upload.test.js`（含模拟服务端：缺段修复/续传/409/404/空文件）、`download.test.js`（206 拼装/续传只拉缺块/200 回退/416/夹紧 Content-Range/sha 正确与不符/空文件/404）。
- `README.md`：构建环境（Node 24、JDK 21、Gradle 9.8.2、SDK）、命令、设计事实、已知限制。

## 4. 已拍板决策（不可擅改）

- 手机消息默认与 PC 一致（`away.enabled` + API 配置 → 信使）；写/删/移动/改名/建目录只经 PC Agent；直连只读 `GET /download?path=` 无白名单（token=主人设备，依 Windows ACL，逐次审计）；上传只入 `awayReceiveDir` inbox。
- 固定端口 47658；Bearer 主用 + `?t=`；loopback 免 token；静态 `/m*` 免 token；v1 单令牌 `phone:owner`；QR = `http://<lan_ip>:47658/m?t=<token>`；重置令牌=全体失效。
- Capacitor 9（Node 24）、Android 先、Web 层可移植；`androidScheme:'http'` + 收敛 cleartext；**别开 CapacitorHttp**；扫码 ZXING（AVD 无 Play）。
- **手机端直连下载做断点续传**（2027-01-02 拍板）：已落地为统一分块引擎（直连/票据共用，见上）。
- 手机端 v1：无后台服务/推送；下载成品存应用私有目录（Data/downloads），导出走 Share（Cache/share 拷贝）。

## 5. 本机构建环境（已验证）

- Node 24：`C:/Users/37549/Tools/node-v24.24.0-win-x64/node.exe`（system PATH 是 v22，跑 `cap` CLI 必须用全路径 node 或前置 PATH——注意 git-bash 里带盘的 PATH `C:/...` 会被冒号拆开，直接全路径调 node.exe 最稳）。
- JDK 21：`C:/Users/37549/Tools/jdk21-extract/jdk-21.0.13.1+2`（Cap 9 模板 sourceCompatibility 21，JDK 17 不够；barcode-scanner 用 Kotlin `jvmToolchain(21)` 也要求 JDK 21）。
- Gradle 9.8.2：`C:/Users/37549/Tools/gradle-9.8.2`（腾讯镜像下载 `-bin.zip`，~16s）。
- 工具安装：Node 24 来自 npmmirror `v24.24.0`；JDK 21 来自清华 Adoptium 镜像 `OpenJDK21U-jdk_x64_windows_hotspot_21.0.13.1_2.zip`。
- 构建命令（bash 必须单斜杠 `cmd /c`）：
  ```bash
  cd "C:/Users/37549/Desktop/Vibe Coding/useful/InTend"
  "/c/Users/37549/Tools/node-v24.24.0-win-x64/node.exe" node_modules/@capacitor/cli/bin/capacitor sync android
  cd android
  export JAVA_HOME="C:\\Users\\37549\\Tools\\jdk21-extract\\jdk-21.0.13.1+2"
  export ANDROID_HOME="C:\\Android\\AndroidSDK"
  export ANDROID_SDK_ROOT="C:\\Android\\AndroidSDK"
  cmd /c "C:\Users\37549\Tools\gradle-9.8.2\bin\gradle.bat assembleDebug --console=plain -I gradle-mirrors.init.gradle"
  ```
  首次构建 7m10s（下依赖/编译 dex），增量 13s。
- 单测：`"/c/Users/37549/Tools/node-v24.24.0-win-x64/node.exe" --test tests/*.test.js`（37 通过，~2s）。注意 Node 24 不接受 `--test tests/` 目录参数（会被当模块解析报错），要用通配。
- 打包产物校验：`aapt2 dump badging app-debug.apk`（permissions/package/targetSdk）；`unzip -l` 确认 `assets/public/js/main.js` 等；dex `strings | grep LocalNetworkPlugin`。

## 6. 下一轮（按顺序）

### 6.0 按 Tonight/web 的 HTML 组件库重写 InTend UI —— **已完成（2027-01-02）**

> 用户原话（最终口径）：「是还没改 intend 对吧？行，按着 htmll 改，有需要增加的先自行写进 html，再写进 intend」「诶算了，你把我的需求写进 Handoff 吧，不实现了本轮」

- **现状（2027-01-02 完成后）**：`InTend/docs/DESIGN.md` 已写（commit `9bd3f39a2e`）；HTML 组件库在 `Tonight/web/`（补件后 commit `1644078`）；**InTend `www/` 已按 DESIGN.md 重写**（InTend commit `8c5bc5ffe5`）：`www/index.html`、`www/css/{expressive,intend,app}.css`、`www/js/{icons,main}.js`；逻辑模块与 37 项单测未动。APK 已重建并装模拟器 `Small_Phone` 冷启动到首页核验（新版浅色主题、无崩溃）。下方固定顺序/行为契约/验收步骤已按原口径执行：先补 Tonight/web（`1644078`）再写进 InTend（`8c5bc5ffe5`）。
- **固定顺序（不可颠倒）**：
  1. **组件源 = `Tonight/web/`**（`C:\Users\37549\Desktop\Vibe Coding\useful\Design\Tonight\web`）：
     - 引 `css/expressive.css`（令牌：深浅色/形状/排版/动效/玻璃；默认跟随系统、强调色 `#AA00FF` 白 ink）+ `css/intend.css`（按 `InTend/docs/DESIGN.md` §4 的 InTend 组件，类名 `.t-*`）+ `js/icons.js`（`TonightIcon.icon` / `mountIcons`，内嵌 24×24 SVG；无图标字体/无 CDN）。
     - **不要直接引 `gallery.css` / `gallery.js`**（仅画廊演示）；交互接线可参考/拷贝 `gallery.js`（主题/强调色/动效、dialog/sheet/rescan、toggle/chip/segmented、reasoning/tool 展开、composer 自增高+发送追加气泡、Toast、Esc）。
     - 类名对照表、令牌对照、已知差异见 `Tonight/web/README.md`；设计规范见 `InTend/docs/DESIGN.md`（§4 组件、§6 页面、§7 交互、§8 文案、§10 重写边界）。
  2. **缺件先补 `Tonight/web/`，再写进 InTend**（用户明确要求）：重写 InTend 过程中若需要 HTML 组件库没有的组件/图标/变体：
     - 先改 `Tonight/web/css/intend.css`（新组件/变体，`.t-*` 命名）与 `web/js/icons.js`（新 SVG 图标）；
     - 在 `Tonight/web/index.html` 画廊加对应展示/交互（必要时补 `web/js/gallery.js` 行为），更新 `web/README.md` 对照表与验证记录；
     - 无头 Chromium 验收：`browser.open({app:'chromium', url:'file:///C:/Users/37549/Desktop/Vibe%20Coding/useful/Design/Tonight/web/index.html'})` → DOM 断言/交互放 `tab.evaluate`（`tab.run` 是 Bun 运行时没有 document）→ `tab.errors()` / `tab.console({level:'error'})` 必须空；重出 `docs/screenshots/intend-gallery-{dark,light}.png`（`tab.run` + `page.screenshot({path, fullPage:true})`）；
     - 提交推送 Tonight（`git push ssh://git@ssh.github.com:443/Offblink/Tonight.git main:main` → `git fetch ... main:refs/remotes/origin/main`；二进制截图提交用 eval `commit.draft(repo=...)` + `d.take(path, [1])`）。
     - 改完 Tonight 后再把组件样式/结构/行为写进 InTend（`InTend/www/` 内自带一份 CSS/JS/HTML，**不依赖 Tonight 仓相对路径**——Capacitor 只打包 `www/`；直接拷贝 `expressive.css`/`intend.css`/`icons.js` 或按需裁剪，`--t-*` 令牌保持一致）。
  3. **重写 InTend 呈现层**（只换 DOM/样式，逻辑层不动）：
     - 改：`InTend/www/index.html`、`www/css/`（废除旧 `app.css` 样式结构）、`www/js/main.js` 的 DOM 渲染/路由（可拆 `js/ui/*`）。
     - **不改**：`www/js/api.js`、`protocol.js`、`ndjson.js`、`upload.js`、`download.js`、`storage.js`、`platform.js`、`www/js/vendor/**`、`android/**`、`tests/*.test.js`（37 项）。
     - 必须保留的行为契约（`InTend/docs/DESIGN.md` §10.2）：路由 `#/`、`#/d/<id>/sessions|chat/<sid>|files|settings`；`history.replaceState` 新会话；`/session?after=N` 只 append（无新行零 DOM 变更，MutationObserver 可验）；`/events` NDJSON 1.2s 重连；`msgId` 幂等重试；`X-Session-Id` 取最近会话；rescan 触发仅 401 或 `403 code=unauthorized`（`access_denied` 不触发，走下载错误文案）；`stale_meta` 自动重取 meta 一次；上传 sid 持久化与 404/409 换 sid；`<input type=file>` 多选保留；`shareDownloaded`（Cache 拷贝再 Share）；`ensureLocalNetwork` 配对/进设备前调用；`onNetworkChange` 离线横幅；`onAppResume` 会话补拉。
     - 页面结构按 DESIGN.md §6：首页（设备/配对 + 手动输入地址抽屉）、设备页外壳（PageHeader + SegmentedControl 会话/文件/设置）、会话列表、聊天（气泡/思维链/工具卡/票据卡/系统行/live/流错误/composer/中转卡）、文件（上传任务卡/直连路径/最近下载）、设置、下载抽屉、rescan 覆盖层、Toast、确认对话框；状态齐全（空态/加载骨架/错误/离线/401）。
     - 文案口径按 DESIGN.md §8：面向用户、简洁；不出现实现限制/免责声明/技术标识（token 全文、sid、inbox 等不入界面）。
  4. **验收（重写后）**：
     - `"/c/Users/37549/Tools/node-v24.24.0-win-x64/node.exe" --test tests/*.test.js` → 37 绿（Node 24 必须全路径 + glob）；
     - `node node_modules/@capacitor/cli/bin/capacitor sync android` → `assembleDebug`（命令见 §5；`JAVA_HOME`=JDK 21、`ANDROID_HOME/ANDROID_SDK_ROOT=C:\Android\AndroidSDK`、`cmd /c gradle.bat assembleDebug --console=plain -I gradle-mirrors.init.gradle`）；
     - 检查 APK 内 `assets/public/` 含新 css/js/html（`unzip -l`）；
     - 模拟器 `Small_Phone` 上 `adb install -r` 覆盖装并启动 `com.offblink.intend/.MainActivity` 看效果（adb 全路径 `C:/Android/AndroidSDK/platform-tools/adb.exe`）；全量 e2e M0–M3 仍按 §6.1 / 用户发话。
- **`Tonight/web/` 现状（2027-01-02 已落地；细节见 `Tonight/web/README.md` 与技能 `tonight-web-port-and-tender-sync`）**：
  - 目录：`web/index.html`（**7 个 390×844 手机画框**：首页 / 会话列表 / 聊天 / 文件 / 设置 / 下载抽屉 / 配对失效覆盖层 + 组件展台：按钮、顶栏 PageHeader、分段、设备卡与 Setting 分组、输入与 Switch、横幅、反馈、Toast、对话框、抽屉、聊天全套、rescan、图标）；`web/css/expressive.css`、`web/css/intend.css`、`web/css/gallery.css`（仅画廊）、`web/js/icons.js`、`web/js/gallery.js`、`web/README.md`。
  - 组件覆盖 DESIGN.md §4 全项：`.t-btn`(+roles/sm/xs/danger/block)、`.t-icon-btn`、`.t-page-header`(back/titles/actions/is-glass)、`.t-segmented`(+`--sm`)、`.t-section`/`.t-setting-row`/`.t-link-row`/`.t-kv-row`/`.t-info-card`/`.t-device-card`/`.t-status-dot`、`.t-input`(+area/composer/error)/`.t-field`/`.t-field-row`、`.t-toggle`、`.t-banner`(+error/warning/info)/`.t-offline-banner`、`.t-progress`(+indeterminate)/`.t-skeleton`/`.t-badge`/`.t-chip`/`.t-empty`、`.t-toast-card`+`.t-toast-host`/`.t-toast`、`.t-dialog`、`.t-sheet`、聊天（`.t-chat`/`.t-msg--self|other`/`.t-bubble--self|other`/`.t-reasoning`/`.t-tool-card`/`.t-ticket-card`/`.t-system-line`/`.t-live-bubble`/`.t-stream-error`/`.t-composer`/`.t-send-btn`/`.t-relay-card`）、`.t-session-card`、`.t-upload-card`、`.t-file-row`、`.t-rescan`、`.t-spinner`。
  - 默认：主题跟随系统（无偏好深色；`:root` 深色 + `[data-theme="light"]`）；强调色 `#AA00FF` / `#FFFFFF`（Tender 出厂 violet；ink 按 WCAG 亮度阈值 0.36 推导）；`?theme=dark|light&accent=%23AA00FF&motion=reduced`；reduced-motion 全部动画/过渡折 1ms。
  - 已踩坑并修（重写别回退）：① Qt 8 位色 `#AARRGGBB` → CSS `rgba()`（`expressive.css` 已换算；CSS 里不留 8 位 hex）；② Switch 开态 knob 必须同时 `width:24px; height:24px`（只设宽会成 24×16 椭圆）；③ base `button{padding:0}` 会抹掉组件 padding → 所有自定义 button 组件显式写 padding；segmented item 定 `padding:0 18px; min-width:max-content; white-space:nowrap`，`.t-segmented` 必须 `align-items:center`（否则 grid item 贴顶）；④ **原生滚动条全局隐藏**（用户要求）：`* { scrollbar-width:none; -ms-overflow-style:none } *::-webkit-scrollbar{display:none}`（覆盖 textarea/页面/手机画框；覆盖 DESIGN.md §7.9 的细滚动条口径，README 已记）。
  - 验证（无头 Chromium，errors 0）：7 画框、46 图标（含 `add`）、50 个 data-icon；主题/强调色/动效、dialog/sheet/rescan 开关+Toast、分段、思维链/工具卡展开、composer 空禁用→输入启用→发送追加并清空、Ticket 演示、开关几何（24×24 右 4 top 4）、segmented 实测（顶栏 124×38 / 项 56×30；展台 390×44 / 项 124×36；手机 342×44 / 项 108×36）、scrollbarWidth none、页面 scrollWidth-clientWidth=0。
  - 截图：`Tonight/docs/screenshots/intend-gallery-dark.png` / `intend-gallery-light.png`（1280×8861）；补件后重出。
  - QML 快照（顺带同步，非 InTend 用）：Tender `qml/components` → Tonight 84 个逐字节一致（新 `SettingsLinkRow`、`PreviewSidebar`、`PreviewToggleButton`；更新 `FileHoverTip`/`FilePreviewPane`/`StartAwayCard`/`StartNearbyCard`/`Tooltip`）；QML `Gallery.qml` 未重编译（新组件只在 web 画廊展示）。
  - Tonight 提交台账：`875f6ce`+`f2ab00f`（旧 PC QML→HTML 端口，已从工作树移除，可 `git show 875f6ce` 找回）→ `f01d866` 重建为 InTend 组件库 → `30fbae3` → `c0b0a4a` → `4075b63` → `64cb68d` → `ac40c0f` → `1644078` 补件（`add`/ol/进度错误/骨架气泡/页面转场，最新，已推 origin/main）。现工作树无 `tonight.css`，组件样式是 `intend.css`。
- **状态**：**已完成**（2027-01-02；InTend commit `8c5bc5ffe5`，Tonight 补件 commit `1644078`）。e2e 全量 M0–M3 未做（用户 2027-01-02：不用 e2e）。

### 6.1 e2e（用户发话再做，暂缓）

1. 起 PC Tender scratch 实例（见 Tender 侧配方 §7）：`TENDER_CONFIG_DIR=<scratch>/cfg`、`TENDER_INTEND_NO_FIREWALL=1`、`--allow-multiple --no-hook --no-desktop-layer --show-page settings --settings-section intend --intend-port 47699 --quit-after 12000`（注意 scratch 写 cfg/inten.json 要用 Python 写，别用 MSYS bash 重定向，否则 QSaveFile 改名失败）。
2. 模拟器 `Small_Phone`（android-37.1，4GB）：`emulator -avd Small_Phone`；`adb install -r android/app/build/outputs/apk/debug/app-debug.apk`；模拟器访问主机 `10.0.2.2:47699`（手输地址 + 从 PC 设置页/`inten.json` 拿 token，或把 QR 文本喂给模拟器——扫码需相机，模拟器可用手输兜底）。
3. M0：`curl http://127.0.0.1:47699/ping`；未授本地网络权限时请求超时现象；授权后 403/200。
4. M1：配对 → 新建会话 → 发消息（关信使只存不回；开信使假 LLM → live 气泡 → 终稿）；重置 PC token → 手机 rescan overlay；`after=N` 轮询无新行零 DOM 变化。
5. M2：上传 100MB+（断网重试/缺段/续传/落行）；直连下载小文件分块拼装 + 中断续传（关 App 重开再点同一路径，验证只拉缺块）+ CJK 名 + 403/404 文案；票据（PC 假回合 `send_files`）。
6. M3：`/requests` 手机→A→B（A 忙 409、B 不在信任列表）；真机同 Wi-Fi + PC 防火墙首次 UAC。
7. 截图验收：adb screencap / `--grab-window`（PC 设置页）。

### 6.2 下一轮任务（用户 2027-01-02 追加；**本轮只记 handoff，下轮实现；按顺序**）

> 用户原话：「目前手机端扫描PC二维码显示无法连接，但是显然tender已开启，而且都位于同一wifi下 / 另外，先做这个任务：为intend设计启动界面，你可以效仿spore-Mobile / 这两个任务写进handoff，下一轮对话实现」

#### 任务 A（先做）：为 InTend 设计启动界面（效仿 Spore-Mobile）

- **目标**：给 InTend 做启动页（Splash），视觉语言沿用 InTend/Tender（M3 Expressive，`Tonight/web` 的 `--t-*` 令牌与深浅主题、violet `#AA00FF`/`#FFFFFF` 强调色；零外部资源/无 CDN/内嵌 SVG；reduced-motion 直接终态），交互/实现形态效仿 Spore-Mobile 的启动页。**先设计**（补 `InTend/docs/DESIGN.md` 新 §6.11 启动页规范：构图/字标/动效时间线/深浅色/文案），**再实现**；若需新组件/图标，按既定顺序先补 `Tonight/web` 画廊再进 InTend。
- **Spore-Mobile 参考实现（本机路径，2026-11 定稿）**：
  - `C:\Users\37549\Desktop\Vibe Coding\useful\spore-kit\Spore-Mobile\app\src\main\assets\web\splash.html` / `splash.css` / `splash.js`（整页 WebView 启动页，纯展示无桥）
  - `app\src\main\java\org\offblink\spore\SplashActivity.java`（独立 Activity 作为 LAUNCHER；`onPageFinished` 后 `SHOW_MS=2200` 跳 MainActivity，`DEADLINE_MS=5000` 死线兜底；`web.setBackgroundColor(R.color.spore_splash_bg)`；`loadUrl("...splash.html#t=" + resolvedTheme)` 把主题交给页面；WebView debugging + console 进 logcat）
  - `app\src\main\res\layout\activity_splash.xml`、`values/themes.xml` + `values-v31/themes.xml`（`Theme.Spore.Splash`：`windowBackground/statusBarColor/navigationBarColor` = `@color/spore_splash_bg`；API31+ `windowSplashScreenBackground` + `windowSplashScreenAnimatedIcon=@drawable/splash_blank` 抹掉系统默认图标闪现）、`values/colors.xml` + `values-night/colors.xml`（`spore_splash_bg` 白 `#FFFFFF` / 深 `#12141C`）、`AndroidManifest.xml`（SplashActivity 为 LAUNCHER，MainActivity 不再是）
  - 动画要点（`splash.js`）：字标（Spore 是英文五字母大字 `font-size:60/weight:800` 用 accent 色）+ 一个 accent 圆点从首字母外侧沿三次贝塞尔弧线飞到尾字母外侧（路径按实测 DOM 锚点算，`offset-path: path(...)` + `offset-distance`，1100ms 时间线：pop 出生 → 弧线飞行 → 落地 `scale(1.75,.5)` 压扁 → 回弹 `scale(.8,1.3)` → 余震 → 静止）；落地后（~700ms）底部 tagline 逐字打字（65ms/字）+ 闪烁 caret；`prefers-reduced-motion` 直接摆终态；Spore 文案为「让答案触手可及」
  - 切页防白闪经验（`spore-mobile-theme-and-icon`）：原生窗口背景 = 启动页底色（values + values-night 双值），WebView 构造后 `setBackgroundColor(...)`，页面 `html,body{background:var(--bg)}`；启动页无桥 → 原生把 resolved 主题拼 hash `#t=light|dark`，页面先读 hash 再回退 `prefers-color-scheme`
- **InTend 落点建议（下轮定稿）**：
  - 设计与文件：`InTend/docs/DESIGN.md` 新增启动页章节；页面实现放 `www/splash.html`（+ `www/css/splash.css` + `www/js/splash.js` 或合并进现有令牌/组件；`cap sync` 会把 `www/**` 拷到 `android/app/src/main/assets/public/`，SplashActivity 可加载 `file:///android_asset/public/splash.html`；注意不引 `gallery.css/js`，只用 `expressive.css`/`intend.css` 令牌与内嵌 SVG）。
  - **视觉（用户 2027-01-02 已定方向，照此设计）**：**两个「T」经过动画变换成图标的样式，然后底部显示「InTend」**。即：开场是两枚 T 字母（accent 色 / 线性或圆体字形，位置可在画面中央左右/上下错落），经过位移、靠近/重叠、旋转/形变或线条合并等动画，最终收束成一个图标样式（App icon 感的圆角容器/圆形徽标 + 双 T 单色字标，`InTend` 应用图标同源）；随后画面底部出现/淡入/上移「InTend」字标。动效时间线与 Spore-Mobile 对齐（总动画 ~1.1–1.4s，onPageFinished 后 ~2.2s 跳主页、5s 死线；reduced-motion 直接摆终态）；深浅色跟随系统（`--t-surface` `#141218`/`#FEF7FF`，accent `#AA00FF`/`#FFFFFF`）；零外部资源/内嵌 SVG 或 DOM/CSS 绘制。具体细节（两 T 如何变形/是否做共享笔画、图标容器形状与圆角、背景色、是否保留 tagline 打字）在设计文档里定稿后实现；**tagline 不是必须**（用户已指定底部只显示 InTend）。
  - 原生：新增 `SplashActivity`（LAUNCHER intent-filter 从 `MainActivity` 移交；`MainActivity` 仍保留 `registerPlugin(LocalNetworkPlugin.class)` 在 `super.onCreate` 前）；`AndroidManifest.xml` 主题改为启动主题（窗口背景=`@color/intend_splash_bg`，values/values-night 两值），API31+ `windowSplashScreenAnimatedIcon` 用空白 drawable 防系统图标闪现；Splash 定时跳 `MainActivity`（时长参考 Spore：动画 ~1.4s + 停留，总 ~2.2s；5s 死线兜底）；**先确认 Capacitor 9 模板工程是否带 AppCompat / Material 主题依赖**（`MainActivity` 继承 `BridgeActivity`；若没有 AppCompat 主题，用 `Activity`+WebView 或沿用 Capacitor 模板主题，不新增重依赖）。
  - 主题传递：InTend v1 跟随系统深浅（无应用内主题设置）；SplashActivity 读 `Configuration.uiMode & UI_MODE_NIGHT_MASK` 得 light/dark 拼 `#t=` 传给 splash.html，页面先读 hash 再回退 matchMedia（同 Spore），确保首帧正确。
  - 行为：启动页纯展示无桥；不改变现有路由/主页逻辑；`boot()` 仍照旧（设备加载/主题切换）；`prefers-reduced-motion` 直接终态；不要新增外部资源。
  - 验收（下轮）：设计与实现分别提交/推送？InTend 无远端 → 本地 commit；`node --test tests/*.test.js` 37 绿；`cap sync android` + `assembleDebug`；APK `assets/public/splash.html` 等存在 + `aapt2 dump badging`/`unzip -p AndroidManifest` 确认 LAUNCHER 为 SplashActivity；无头 Chromium 打开 `splash.html?t`/`#t=dark|light` 检查构图/动效终态/errors 0；模拟器冷启动看启动页（若用户未反对；不做 M0–M3 e2e）。
- **已定 / 待定设计点**：
  - 已定（用户 2027-01-02）：视觉叙事 = **两个 T → 动画变换成图标样式 → 底部显示 InTend**；启动页效仿 Spore-Mobile 的 WebView Splash + 独立 SplashActivity 形态；深浅跟随系统；reduced-motion 直接终态。
  - 待定（设计稿里定，不必再问）：两个 T 的具体字形/动画路径（靠近合并/旋转/笔画共享等）、图标容器（圆形/圆角方/无底）、启动页底色（浅 `#FEF7FF`/深 `#141218` 或纯色）、动画时长与曲线（对齐 `DESIGN.md` §5 的 `--t-ease-*` / OutBack）、是否给图标补一个极简 tagline（默认不加）。

#### 任务 B：排查真机扫码配对显示「无法连接」（Tender 已开启 InTend，且手机与 PC 在同一 Wi-Fi）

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

---

## 7. PC 侧测试/构建/部署配方（沿用）

- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8`（改 QML 慢 ~15s；改 C++ 可能触发全量 QML cache AOT ~10–14 分钟）。
- 测试：`ctest --preset windows-msvc-release --output-on-failure`；单组：`PATH="C:/Qt/6.8.3/msvc2022_64/bin;C:/Users/37549/Tools/opencv-4.10.0/opencv/build/x64/vc16/bin;$PATH" build/release/Release/TenderTests.exe intendHttpBasics ...`（PATH 必须 Windows 风格）。
- 真机 HTTP 冒烟（scratch）：拷 `dist` → scratch `app/`，覆盖 build exe；`cfg/config.ini` 写 `away.hotspotFallback=false`、`away.receiveDir=<scratch>/inbox`；`cfg/inten.json` 写 `{"v":1,"enabled":true}`（**用 Python 写**）；env `TENDER_CONFIG_DIR=<cfg>`、`TENDER_INTEND_NO_FIREWALL=1`、`QT_FORCE_STDERR_LOGGING=1`；参数同上。
- 部署：`dist/Tender.exe --quit` 等退出（~20s）→ cp build exe → `Start-Process dist\Tender.exe --restore-taskbar -Wait -WindowStyle Hidden` → Start-Process dist\Tender.exe → 核对 pid/Responding/sha。
- 推送：HTTPS 直连常 reset、Clash 代理常不在 → `git push ssh://git@ssh.github.com:443/Offblink/Tender.git main:main` 后 fetch 同步 `refs/remotes/origin/main`。

## 8. 未决/注意

- **InTend UI 已按 DESIGN.md 重写**（InTend `8c5bc5ffe5`）：模拟器 `Small_Phone` 已用新 APK 覆盖安装并冷启动到首页核验（新版浅色主题、无崩溃）；截图核验过首页。e2e 未做（用户 2027-01-02：不用 e2e），模拟器与临时 mock 服务已停。
- **Tonight web 组件库已补件并推送**（Tonight `1644078`）：`add` 图标、`ol`、进度错误态、骨架气泡、ticket-card 左对齐、页面转场类；画廊无头 Chromium 验证 errors 0，截图 1280×8861。
- e2e 全量 M0–M3 未跑（用户暂缓）；`ACCESS_LOCAL_NETWORK` 真机弹窗/被拒流程未实测（插件逻辑按 Capacitor 权限注解实现，编译通过）。
- 手机端尚未建 GitHub 远端（InTend 目录本地 git 提交）；如要推 GitHub 需用户确认仓库名/可见性。
- 手机端 `files` 页清缓存调用 `fsStore.listDownloadDirs/listDownloadedFiles` 清空 Data；未做后台服务、未做公共 Downloads 导出（设计如此）。
- 路径 linkify 不支持含空格路径（聊天文本里截断；文件页粘贴完整路径可用）。
- PC 端 `--intend-port` 仅测试用；正式固定 47658。
- 模拟器注意：关窗后先看 `adb devices` 是否还有 `emulator-5554`（快照要写 ~20s，别立刻重启撞 multiple emulators）；别 `adb unroot`（会挂死 adbd）；`/c/...` 形式执行 adb/emulator 在 git-bash 报 command not found，用 `C:/...`。
