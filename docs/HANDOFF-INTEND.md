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
