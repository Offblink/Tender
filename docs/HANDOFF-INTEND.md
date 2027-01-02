# Handoff：InTend（手机接入）— PC 侧 + 手机端代码/APK 均已落地，下一步 e2e（用户暂缓）

- 日期：2027-01-02
- Tender 仓库：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender`（GitHub `Offblink/Tender`）
- InTend 仓库目录：`C:\Users\37549\Desktop\Vibe Coding\useful\InTend`（Capacitor 9 工程，已 `assembleDebug` 出 APK）
- 权威规格：`Tender/docs/SPEC-INTEND.md`（线协议权威） + `InTend/docs/SPEC.md`（手机端行为 + §11 实现说明）
- 相关技能：`intend-feasibility-and-stack`（含手机端实现地图/构建环境/Capacitor 9 事实）、`tender-shell-integration`、`fungi-transfer`、`fungi-webui-and-sessions`、`windows-network`、`android-gradle-build-via-bash-this-box`
- 本文件副本：`Tender/docs/HANDOFF-INTEND.md` ↔ `C:\Users\37549\Tools\handoffs\handoff-tender-intend.md`

---

## 0. 一句话现状

- **Tender（PC）侧** InTend HTTP 桥已全部实现并部署（47658、15 端点、/m 调试页、设置页 QR/地址/防火墙、10 组单测、ctest 2/2 绿，HEAD `6ac813f`，已推 origin/main）。
- **InTend（手机端）v0.1.0 已实现并构建出 debug APK**（2027-01-02）：
  - Web 层无框架 ESM + Capacitor 9（`@capacitor/core|android|cli` 9.2.1）；`LocalNetwork` 自定义插件（API 37 `ACCESS_LOCAL_NETWORK`）；`androidScheme:'http'` + `network_security_config.xml`；扫码 ZXING；未开 CapacitorHttp。
  - 功能：扫码/手输配对（`/ping` 校验）、设备列表、会话列表/聊天（`/events` NDJSON 流 + `/session?after=N` 3s 轮询 + msgId 幂等 + live 气泡 + 系统行/票据卡/路径 linkify）、中转请求 `/requests`+`/peers`、窗口上传（4MiB×4 并发×3 tries×3 轮缺失修复+sid 持久续传+落行）、**直连下载断点续传**（4MiB 分块 Range + Data 分块落盘 + 组装 + sha256≤64MiB + 200/416 处理）、票据下载、设置页、令牌失效 rescan overlay。
  - Web 层 Node 单测 **37 项全绿**（`tests/*.test.js`）。
  - APK：`InTend/android/app/build/outputs/apk/debug/app-debug.apk`（42.1 MB，`com.offblink.intend`，targetSdk 37，sha256 `2d7907fce99473a57e13430719b098a02a465e990d07d245a6ed53ef5cfbd516`；已验证 APK 内含 `assets/public/*`、权限 `ACCESS_LOCAL_NETWORK`、dex 含 `LocalNetworkPlugin`）。
- **用户 2027-01-02 要求：暂时不做 e2e（要用电脑）**。所以模拟器/真机 M0–M3 验收、PC 端联调、截图都还没跑——这是下一轮唯一待办。
- **用户 2027-01-02 新要求（最高优先，待办、未实现）**：手机端 **UI/UX 必须效仿 Tender（PC 外壳）的 UI/UX** 来设计。执行顺序固定：**先写 `InTend/docs/DESIGN.md`（设计文档），再「彻头彻尾」重写 InTend 手机端 UI/UX**（不是小修小补）。当前 `www/` 的通用卡片/蓝色按钮风格按用户判断不合格，需整体推倒重做。详见 §6。

## 1. 提交与部署台账（2027-01-02）

| 项 | 值 |
|---|---|
| Tender PC 侧提交 | `78e9702` 首提交 → `7ace999` 逐行复制按钮+token 重试 → `6ac813f` 地址列表默认收起（已推 origin/main） |
| Tender 本轮文档提交 | 更新 `docs/HANDOFF-INTEND.md`（下一次 `git log -1` 为准） |
| InTend | 新建工程（`www/`、`android/`、`tests/`、`vendor/`、`README.md`、`docs/SPEC.md`）；未建 GitHub 远端（本地 git 提交） |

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

### 6.0 用户 2027-01-02 新要求：效仿 Tender 的 UI/UX（先 design.md，再彻底重写）—— **未实现，用户点名待办**

> 用户原话：「我意识到一个问题 —— 你应该效仿 tender 的 UI/UX 来设计的。先写 design.md，再彻头彻尾改写 UI/UX。请将上述要求记入 handoff，不实现。」

- **结论**：手机端 `www/`（`index.html` + `css/app.css` + `js/main.js` 的 DOM 渲染）现在是通用移动端卡片风格（白卡片、蓝色圆角按钮、系统字体），**不符合用户预期**；要照 Tender（PC Qt6/QML 外壳）的设计语言重做。
- **两步硬顺序**（先文档后代码，不可跳过/合并）：
  1. **先写设计文档**：`InTend/docs/DESIGN.md`。内容至少覆盖：
     - 设计语言来源与对照：Tender 的色板/材质/圆角/阴影/模糊/透明度、字体层级（`TenderText` 排版角色）、组件形态（卡片、按钮、列表项、搜索框、确认框、开关、折叠/展开、Toast、弹层）、动效（时长/缓动/揭示/位移/淡入淡出）、图标体系（`TenderGlyph` 动态矢量/线性图标）、明暗主题（TenderTheme 单例 + ThemeBridge 的深浅切换与强调色）；
     - 手机端如何把 Tender 的桌面密度/交互**翻译**成触屏：底部抽屉/页面转场、顶栏、列表、聊天气泡、文件卡、进度、权限提示、配对屏（二维码/地址/复制），以及安全区/单手可用性；
     - design tokens（CSS 变量：颜色/间距/圆角/字号/动效曲线）与组件清单、每个页面的线框/状态（空态/加载/错误/离线/401 rescan）；
     - 与现有实现的关系：协议层与引擎（`api.js`/`protocol.js`/`ndjson.js`/`upload.js`/`download.js`/`storage.js`/`platform.js`）逻辑不动，UI 层（`index.html`/`app.css`/`main.js` 或拆出的 `ui/*` 组件）彻底重写。
  2. **再「彻头彻尾」重写 UI/UX**：按 `DESIGN.md` 重写全部页面（配对/设备、会话列表、聊天、文件、设置、rescan overlay、弹层/抽屉/Toast），不复用旧 `app.css` 的样式结构（可重命名/重写组件类名），保持现有功能闭环与 37 项 Web 层单测不回归（纯逻辑模块无 UI 依赖）；改完 `cap sync android` + `assembleDebug` 重新验证（命令见 §5），已打开的模拟器可装新 APK 查看。
- **参考资料（先读）**：
  - Tender 源码：`Tender/qml/`（主题单例/组件/各页面，尤其 `SettingsPage.qml`、`AwayPage.qml`、`SettingsIntendPage.qml`、`StartScreen.qml`、通用组件目录与 `TenderText`、`StateLayer`、`TenderGlyph` 等）；
  - 技能：`tender-ui-component-library`（TenderTheme/TenderText/StateLayer/组件库与窗口原语）、`tender-ui-copy-and-preview-sidebar`（界面文案口径：不暴露实现限制/免责声明）、`tender-glyph-and-hover-ui`、`tender-page-nav-and-flyout-layout`、`tender-settings-page-modules`（设置页左导航/模块页/全设置搜索）、`tender-away-reasoning-tool-cards`（聊天气泡：思维链折叠、工具调用卡片、Markdown→RichText）；
  - 现有手机端：`InTend/www/`、`InTend/README.md`、`InTend/docs/SPEC.md` §11。
- **状态**：**未实现**（用户明确「请将上述要求记入 handoff，不实现」）；开工前不要再动 UI，等用户发话。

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

- e2e 全部未跑（用户暂缓）；`ACCESS_LOCAL_NETWORK` 真机弹窗/被拒流程未实测（插件逻辑按 Capacitor 权限注解实现，编译通过）。
- 手机端尚未建 GitHub 远端（InTend 目录本地 git 提交）；如要推 GitHub 需用户确认仓库名/可见性。
- 手机端 `files` 页清缓存调用 `fsStore.listDownloadDirs/listDownloadedFiles` 清空 Data；未做后台服务、未做公共 Downloads 导出（设计如此）。
- 路径 linkify 不支持含空格路径（聊天文本里截断；文件页粘贴完整路径可用）。
- PC 端 `--intend-port` 仅测试用；正式固定 47658。
