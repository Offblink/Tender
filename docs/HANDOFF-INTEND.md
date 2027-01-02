# Handoff：InTend（手机接入）— PC 侧与手机端已落地；任务 B（CORS）已修；**第四轮：默认地址 = 电脑桌面 + 设置「文件 → 默认地址」复用目录树选目录已完成（InTend `02551622f3`（含 N=5 长目录折叠），Tonight `5d77a918da` + `0ebd40748a` 已推；APK `43,824,824 B / sha256 8a2174b8…`）**；Tender 侧 `GET /fs?path=@desktop` 已上线（Tender `85977f3e…` 已推 origin/main，dist `Tender.exe` sha256 `40ffbf8b…c7ac712f`，build5 exit 0、ctest 2/2、实测 `/fs?path=@desktop` 返回桌面真实路径）；Tender 侧其它待办见 `InTend/docs/TENDER-SIDE-PENDING.md`

> **2027-01-02 深夜追加（本会话）**：
> - **InTend 第五轮（PC 文件浏览 + 称谓）**：`f75315d870` 目录导航 `‹ › ↑`（历史栈 + 上一级/盘符根→电脑）+ 当前文件夹搜索（`filterDirEntries`，只过滤当前目录；`.t-dir-toolbar`/`.t-search` 由 Tonight/web 先出）；`fe19cf3626` 称谓：顶层状态改「离开一下已开启」，「信使」保留为离开一下底下的名词（`对方信使`/`对方信使正在生成…`/`信使出错`）。Node 单测 52 绿；APK 重打 43,824,824 B / sha256 `dbc2b7b507c0e99d7e446db1c640ec2ce05dcbc5a418ade3478295bf8ba4ecad`。
> - **Tonight**：`d5d5e976a5`（round 5：`.t-dir-toolbar`/`.t-dir-nav__btn`/`.t-search` + 画廊文件页/默认地址画框/输入展台 + README + 截图 1280×10381）+ `7ccd5ab3b5`（称谓），均已推 origin/main。
> - **Tender（PC）**（本会话同仓处理，build/release/Release/Tender.exe 路径）：文件窗口当前文件夹搜索（`FileListModel` 过滤/`FileManagerService.searchQuery`/`FileWindow.qml` 搜索框 + Ctrl+F/Esc）、称谓「离开一下/信使」+ 附近说明精简、设置 → 个人信息（头像 + 名称，`lock.json` `profile`，`ProfileAvatarProvider`，锁屏封面/卡片显示）、配置默认值对齐用户当前 `config.ini` + 开始屏排布（`defaultStartCardLayout` 等）；详见 `Tender/docs/SPEC-FILE-MANAGER.md` §67–§69、`SPEC-AWAY.md`、`SPEC-IDLE-LOCK.md`。

## 已完成待办（2027-01-02 深夜，Tender commit `db8fd7e393`，已推 origin/main；build exit 0，ctest 2/2；dist SHA256 `b758618eda303862bb40a567220f4a6410bd8fb0cb77c70b937a686ffd4a8bdf`，pid 18272 Responding）

> 原 3 条待办均由用户 2027-01-02「all」点名实现：
> 1. 手机标识：`AwayPage.qml` 设备行标题取 `name`（非空且非 deviceId），回退「手机」；手机来源 caption 只显示「手机」（不再出现 `phone:owner` 与 `InTend 手机接入（HTTP）`）；设备会话页 subtitle 用 `peerSubtitle()`（手机 → 「手机 · N 个会话」）。
> 2. 开关旁文案：`AwayPage.qml` 开关行固定四字「离开一下」（状态由 Toggle 表达）。
> 3. 头像圆形截取窗口：新增 `qml/AvatarCropWindow.qml`（objectName `avatarCropWindow`，520×584 无边框置顶 Tool 窗；仿 Get It `avatar_cropper.py`：图片等比缩放进 440×388 预览区、初始圆 = 短边/3 居中；圆内拖动=移动、圆外 12px 环带拖动/滚轮=缩放（±8px，min 2–20）、`clampPosition`/`clampRadius` 限界；Canvas evenodd 遮罩 + accent 圆环；Esc 取消、Enter/确定确认）。`ShellController::openAvatarCrop/applyAvatarCrop/closeAvatarCrop` + `m_avatarCropWindow/m_avatarCropPath`；`handlePickerResult` 的 `profile.avatar` 改为先开裁剪窗；`LockService::setProfileAvatarFromCrop(path, cxNorm, cyNorm, radiusNorm)`（QImageReader autoTransform，按归一化圆心/半径裁方、512×512 圆形 alpha PNG 写 `<configDir>/profile-avatar.png` 并清旧扩展名、刷新 `profileAvatarUrl`；同文件自裁时先销毁 reader 再写入）。锁屏/关闭页面/关机/Show Desktop/`--avatar-crop <image>` 探针接线；`docs/SPEC-IDLE-LOCK.md` 更新。测试 `lockServiceAvatarCrop`（映射/圆形 alpha/旧扩展名清理/超大半径夹紧/自裁/provider）。
> 验收：build exit 0；`ctest --preset windows-msvc-release` 2/2 Passed（core 70.6s）；scratch `--show-page settings --settings-section profile --avatar-crop assets/default_wallpaper.png --grab-window avatarCropWindow` 截图正常（无 QML 报错）；`--show-page away` 截图确认开关旁「离开一下」+ 设备行「我的手机 / 手机」。未做 e2e（用户口径）。

## 历史待办记录（以下 3 条曾是 2027-01-02 夜记录、现已全部实现）

> 原始记录（Tender HEAD `fedff7e927` → 现 `db8fd7e393`）：

1. **附近会话里的手机标识「不知所云」**（用户原话「不知所云的说」+ 截图 `手机 · phone:owner · InTend 手机接入（HTTP）`）
   - 来源：`Tender/qml/pages/AwayPage.qml` ~1170–1178，会话/设备行的 caption 直接拼 `"手机 · " + modelData.deviceId`，非信任手机再加 `" · InTend 手机接入（HTTP）"`；`kPhoneDeviceId = "phone:owner"` 在 `src/core/IntendProtocol.h:27`。用户认为 `phone:owner` 和「InTend 手机接入（HTTP）」这类内部标识出现在 UI 里看不懂。
   - 待改：手机来源的会话行只显示友好名称（如手机名 / 「手机」），不暴露内部 deviceId 与协议字样；具体友好文案实现前与用户确认或取最小改动。

2. **开关旁文案「离开一下已开」→「离开一下」**（用户原话「大哥你写个离开一下四字不就好啦」+ 截图：`离开一下已开` 紧挨 Toggle）
   - 来源：`Tender/qml/pages/AwayPage.qml:931` `text: Away.enabled ? "离开一下已开" : "离开一下关闭"`（附近页面开关行标签）。状态已由 Toggle 本身表达，标签固定四字「离开一下」。
   - 实现时顺带核对 `StartScreen.qml` / `AwayPage.qml` 其它状态行是否需要同步精简（用户只点名开关旁这一处）。

3. **头像圆形截取窗口（可缩放 + 移动）**（用户原话：「效仿我以前开发过的项目，写一个圆形截取，可以缩放和移动位置的窗口，用于截取头像」「至于第三个你需要先遍历，找出实现最成熟的效仿」）
   - 已遍历（只读）：只有 **Get It** 项目做过头像圆形截取，两份实现：
     - **最成熟（效仿蓝本）**：`C:\Users\37549\Desktop\Vibe Coding\useful\Get It\get_it_pyqt\源文件\widgets\avatar_cropper.py`（PyQt6，2026-07-20）：`AvatarCropper(QDialog)` + `_CropperPreview(QWidget)`；图片等比缩放进 400px 预览区；半透明遮罩用 `QPainterPath`（整图减圆）+ 红色圆描边；hit-test：圆内拖动=移动、圆边 ±12px=缩放、滚轮 ±5 半径；`_clamp_crop_position` / `_clamp_crop_radius` 限界；确认时按 scale 映射回原图坐标，PIL 生成圆形 alpha 遮罩并缩为 100×100 圆形头像。
     - 旧版：`get_it_tkinker\源文件\头像截取器.txt`（Tkinter，2026-02-12，同套交互；较旧，不效仿）。
   - 待实现（Tender）：在「设置 → 个人信息」点「选择头像…」→ 先选图片文件，再弹 Tender QML 自绘圆形裁切窗口（圆形遮罩 + 拖动移动 + 滚轮/边缘缩放，视觉按 Expressive/Tender 风格，不直接搬 Get It 的 PyQt 代码），确认后落盘为 `<configDir>/profile-avatar.<ext>` 并刷新 `Lock.profileAvatarUrl`；替换当前 `ShellControllerPages.cpp` 里 requester `profile.avatar` 直接复制的路径。参考 Get It 的交互与坐标映射公式即可。

- 第四轮（2027-01-02 晚）：用户「将访问PC的默认地址改为桌面，并在设置中提供默认地址设置入口，也是复用树状结构以供用户选择目录」→ 只改 InTend + Tonight/web；详见 §6.5。InTend HEAD `02551622f3`（含 N=5 长目录折叠；本地）；Tonight HEAD `0ebd40748a`（已推 origin/main）；APK 43,824,824 B / sha256 `8a2174b8c9cfa2f6c187085c2fc152955fa14d00b31d893553dbf5c6ffc14e46`；Node 单测 50 绿。Tender 仓库本轮零改动（Tender 侧改动由 23840/26536 提交：`85977f3e…` 已推并部署）。

- 日期：2027-01-02 晚（本次更新：第四轮「默认地址 = 电脑桌面 + 设置里选目录」+ 追加「长目录 N=5 折叠」已完成并全链路上线：InTend `256ce87f9c` → **`02551622f3`**（本地）、Tonight `5d77a918da` + `0ebd40748a` 已推（第 9 画框「默认地址选择」+ 截图 1280×10285）、APK 重打 **43,824,824 B / sha256 `8a2174b8c9cfa2f6c187085c2fc152955fa14d00b31d893553dbf5c6ffc14e46`**、Node 单测 50 绿；Tender `GET /fs?path=@desktop` 已上线（Tender commit `85977f3e…` 已推 origin/main，dist `40ffbf8b…` 已部署；实测 200））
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
  - **真机结果：连接成功**（用户 2027-01-02 晚贴图确认已连上 `10.1.2.184:47658`），随即提出 10 条反馈 → 已做第二轮改版，见 §6.4。
- **第二轮改版（2027-01-02 晚，InTend `cfad9b8b52`，本地提交；APK 已重建；Tonight `5cc221e01d` + `92a10a035c` 已推 origin/main）**：
  - 手机端已完成：分段 droplet 动效（参照 Tender `CaptureOverlay.qml` `DropletBar`；设备页外壳跨标签复用）、会话左滑三按钮（收藏/重命名/删除）+ 标题行/收藏星/溢出修复、聊天思维链置底、去 relay 入口（不调用 `/requests` `/peers`）、上传并入输入栏（右侧圆钮 + 临时托盘；**不传 `X-Session-Id`**；过滤 `kind=upload` 旧行）、文件卡在会话内内联下载（进度/取消/完成分享/重试）、文件页目录树浏览（`GET /fs`）取代输入框、删除上传区/上传记录。
  - **Tender 侧未做（用户明确：「设计 tender 的地方暂且不做，记进文档，因为现在有别的 agent 在做这个。你只负责 intend」）**：契约 + PC 端 UI 待办全部写在 **`InTend/docs/TENDER-SIDE-PENDING.md`**（会话 `POST /session/favorite|rename|delete` + `/sessions` 字段 `favorite/title`；`GET /fs?path=`；上传不再 `intendAppendUploadLine`；PC 会话卡右侧常驻三按钮 + 悬停 + **注意事件穿透**）。Tender 仓库本轮零改动；`Tender/docs/HANDOFF-INTEND.md` 副本未同步（留给 Tender 侧 agent 合并）。
  - 详见 §6.4。
- **第三轮改版（2027-01-02 深夜，用户追加 4 条反馈 + 「下载抽屉/最近下载也改打开」；只改 InTend + Tonight/web，Tender 仍零改动；InTend `d619d3755e` → `26076cb8aa` 本地提交，Tonight `df1fa8177a` → `e0e494a574` 已推 origin/main）**：
  - ① 思维链改回气泡顶部（头行 → 思维链 → 正文 → 工具卡 → 传输说明 → 文件卡 → 重试；live 同：头行 → 思维链 → 文本/占位 → 工具卡）。
  - ② 本地上传文件卡：上传成功后当前会话追加自己气泡 + `.t-ticket-card--upload`（`✓ 已上传到电脑 · 大小`，无按钮）；Preferences `intend.uploads.<deviceId>.<sessionKey>`（load/add/move，上限 200），新会话 `'new'` 键首次发送后迁移到真实 sessionId；电脑端仍不写会话记录（不传 `X-Session-Id`），旧 `kind=="upload"` 系统行仍过滤。
  - ③ 文件卡 done 状态「分享」→「打开」（**随后下载抽屉完成态与最近下载行也统一为「打开」**，InTend `26076cb8aa`）：`.md/.markdown/.mdown/.mkd` 应用内 Markdown 阅读器（底部抽屉 `.t-sheet` + `.t-md`，`readDownloadedText`，>2 MiB 拒绝）；其它文件走新增 Android 插件 `FileOpenPlugin`（`FileProvider` + `ACTION_VIEW`，`file_paths.xml` 加 `<files-path>`，MainActivity 注册，vendor 重打）；抽屉内点打开先 `dismissModalThen` 关抽屉再 `openSavedFile`；最近下载行点打开直接打开文件（整行点击仍开下载抽屉）；`platform.shareDownloaded` 保留但 UI 不再调用。
  - ④ Markdown 渲染增强（纯 DOM）：h1–h4、粗体/斜体/粗斜体/删除线、行内代码、围栏代码块、有序/无序/嵌套/任务列表、引用块、分隔线、GFM 表格（对齐 + 横滚）、`[文字](https)` 与裸链接（剔除中文句末标点）。
  - 验证：Node 单测 42 → **48** 全绿（+`isMarkdownName`、+`tests/storage.test.js` 5 项）；无头 Chromium（`http://localhost` 源 + mock Tender，390×844）全链路验收（详见 §6.4.1；追加验证：下载抽屉完成态按钮「打开」「完成」→ 点打开先关抽屉再弹 `.t-md`；最近下载行「打开」→ md 直接弹阅读器、xlsx toast 不支持且不弹抽屉；文件页无「分享」文案）；APK 重打 **43,824,824 B** / sha256 `6f4691d63bd3be7cbf407f526eb5dfa25b246c36fbcbb936b1b9952ef4b1bcfb`（assets 与 www 逐字节一致，dex 含 FileOpenPlugin）。

## 1. 提交与部署台账（2027-01-02）

| 项 | 值 |
|---|---|
| Tender PC 侧提交 | 代码：`78e9702` 首提交 → `7ace999` 逐行复制按钮+token 重试 → `6ac813f` 地址列表默认收起 → `381b78c806` **任务 B：IntendHttpServer 加 CORS（代码+SPEC+测试）**；文档：`fa3ecfc`/`34f1284`/`70a7205` → `90ff4c0`/`0970c31` → `372efdc`（任务 B 取证 handoff）；本次 handoff 更新见 `git log -1`（已推 origin/main） |
| InTend 提交（本地，无远端） | `ea78208` v0.1.0（Capacitor 9 工程 + 37 单测 + APK）→ `9bd3f39` `docs/DESIGN.md` → `8c5bc5f` UI 按 DESIGN.md/Tonight web 重写 → `e6c0634` 启动页 Splash（DESIGN.md §6.11 + www/splash + SplashActivity + 截图）→ `e61b84d` 应用图标换双 T（adaptive 矢量前景 + 全套 mipmap + 删 Capacitor 默认图标）→ `cfad9b8b52` 第二轮改版（droplet 动效 / 左滑会话操作 / 文件卡 / 目录浏览 / 上传并入输入栏 / 思维链置底 / 去 relay / 溢出修复；测试 42；docs/DESIGN §13、SPEC §12、新增 TENDER-SIDE-PENDING.md）→ `d619d3755e` 第三轮改版（思维链置顶 / 本地上传文件卡 / 文件卡「打开」+ .md 阅读器 + FileOpen 插件 / Markdown 渲染增强；测试 48；docs/DESIGN §14、SPEC §13）→ `26076cb8aa` 下载抽屉完成态 + 最近下载行也改「打开」→ **`256ce87f9c` 第四轮（默认地址=桌面 @desktop + 设置「文件 → 默认地址」复用目录树选目录；测试 50；docs/DESIGN §15、SPEC §14、TENDER-SIDE-PENDING §2.3）** |
| Tonight 提交（已推 origin/main） | `f01d866` 重建为 InTend 组件库 → … → `1644078` 补件（`add`/ol/进度错误/骨架气泡/页面转场）→ `c503ed3` 启动页 `.t-splash*` + 画廊第 8 画框 + 重播按钮 + 截图（1280×8905）→ `a82e7a1` 双 T 颜色提前到 10%–32%（避免 accent-on-accent 消失）→ `5cc221e01d` 第二轮（`js/components.js` TonightUI：droplet 指示条 + 左滑行；文件卡/上传钮/上传托盘/目录面包屑；会话卡标题行；移除 relay 卡；画廊新 `#s-sessions`；README + 截图 1280×9074）→ `92a10a035c` components.js `collect()` 修复 → `df1fa8177a` 第三轮（思维链置顶 / 上传文件卡 / done「打开」/ `.t-md` 与 Markdown 排版；README + 截图 1280×9389）→ `e0e494a574` 最近下载/下载抽屉画框也改「打开」+ 截图重出 → **`5d77a918da` 第四轮（设置画框「文件 → 默认地址」行 + 第 9 画框「默认地址选择」+ README）→ `0ebd40748a` 截图重出（1280×10285）** |
| APK（当前） | `InTend/android/app/build/outputs/apk/debug/app-debug.apk`，**43,824,824 B**，sha256 `2411479dfd7d5eb9bab9f907776aa3daeea7ae79c03c8cb2785d916a5d957040`（第四轮默认地址；`cap sync` 后 `assets/public/` 与 `www/` 逐字节一致（除 Capacitor 生成的 cordova.js/cordova_plugins.js）；`launchable-activity` = `SplashActivity`；`icon=res/mipmap-anydpi-v26/ic_launcher.xml`；dex 含 `FileOpenPlugin`/`LocalNetworkPlugin`；未装模拟器） |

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

### 6.4 第二轮改版（2027-01-02 晚，真机反馈 10 条；**只改 InTend + Tonight/web**）

> 用户原话（节选）：「动效哪去了？会话、文件和设置那个，你可以参考 tender 的截屏工具设计」「请在移动端和 PC 端都加上会话的收藏、重命名和删除」「移动是左滑抽出三个按钮，PC 是常驻卡片右侧（加悬停效果，注意事件穿透）」「从电脑取文件能不能直接传一个目录树状结构到移动设备？这样我们就可以取代掉输入框」「上传文件功能合并到会话模块里面，输入框右侧按钮」「上传功能合并后，记录就可以省略了」「请求别的电脑那个，融入普通对话中」「回答的思维链不在顶部，而在底部」「会话名称溢出了」「手机上传的文件不要莫名奇妙出现在我的会话里给我下载」「一个会话的文件下载仅通过该会话里的文件卡片」「文件卡片目前未实现」「你可以把设计 tender 的地方暂且不做，记进文档，因为现在有别的 agent 在做这个。你只负责 intend」。

**已完成（InTend `cfad9b8b52`；Tonight `5cc221e01d` + `92a10a035c` 已推）**：
- **分段 droplet 动效**：参照 Tender `qml/CaptureOverlay.qml` `DropletBar` → `Tonight/web/js/components.js`（`TonightUI.mountSegmented`）：共享指示条 x 260ms OutCubic；宽度 170ms OutCubic 到 1.22×；再 120ms OutBack(1.04) 收回；无 JS 回退填色。InTend 设备页外壳缓存 `app.shell`（切标签只换内容 + `setActiveTab(..., true)`），动效可见。
- **会话列表**：`.t-swipe-row` 左滑三按钮（收藏/取消收藏 accent、重命名、删除 error）；标题行（`title || peerName` + 收藏星）+ meta + 预览（全部单行省略，修「会话名称溢出」）；收藏置顶 `sortSessions`；`showPrompt` 输入框（留空恢复默认）；删除 danger 确认；调 `POST /session/favorite|rename|delete`（不存在时 toast「电脑端暂不支持…」）。
- **聊天**：删除 relay 头部按钮/抽屉/卡片/`renderRelays` 等（前端不再调 `/requests` `/peers`）；思维链移到气泡底部（头行→正文→工具卡→传输说明→文件卡→思维链；live 同）——**⚠️ 用户后续更正：思维链应在顶部，见 §6.4.1 第 1 条（待改回，本轮不实现）**；正文/系统行去掉路径下载链接（`inlineTokens` 删 path 类型）；**文件卡**内联下载（`chat.fileCards` 状态机：idle/meta/running/done/error；`ticketMeta` + `downloadResumable` + Range 续传 + 进度条/取消/分享/重试 + 写「最近下载」+ toast）；`appendMessage` 过滤 `via=system && kind=upload`。
- **输入栏**：输入框右侧 `.t-composer__upload` 圆钮 + 隐藏 `<input type=file multiple>` + `.t-upload-tray` 临时托盘（上传中取消 / 失败重试·关闭 / 完成 1.5s 自动消失 + toast「已上传：name」）；`runUpload` **不再传 `sessionId`（无 `X-Session-Id`）**；文件页删除上传区与上传记录。
- **文件页**：目录树浏览取代输入框（`client.fsList(path)` → `GET /fs?path=`；面包屑 `pathParts`；目录行进入 / 文件行点击开下载抽屉）；空目录/截断/`unknown_route`→「这台电脑暂不支持文件浏览，请更新电脑端后重试。」/`access_denied`/404 文案；保留「最近下载」。
- **逻辑/测试**：`api.js` + `sessionFavorite/sessionRename/sessionDelete/fsList`；`protocol.js` + `sortSessions/sessionTitle/pathParts`；Node 单测 37 → **42** 全绿。
- **无头 Chromium 验收**（`http://localhost` 源 + 临时 mock Tender，390×844；scratch 已删）：配对 → 会话三操作（请求体断言）→ droplet 动画（WAAPI 2 条、宽~1.22×、落位对齐）→ 目录浏览（根→C:\→Users→Public→文件 + 面包屑回退）→ 聊天（无 upload 行、无 relay、路径非 `<a>`、思维链最后子节点、文件卡下载 ✓ 已保存·分享）→ 输入栏上传（`POST /upload` 无 `X-Session-Id`、托盘 ✓→1.5s 消失+toast、会话消息数不变、无 `/requests`）→ 文件页直连下载 + 最近下载；errors 0；会话列表 390 宽 `scrollWidth==clientWidth`。
- **APK**：43,824,824 B / sha256 `832529a4fee28a59d13faf7d4e877317aca8b38be010102d177fa3864dd6b8fe`（assets 与 www 逐字节一致；`launchable-activity` = SplashActivity；未装模拟器——用户未要求）。
- **文档**：`InTend/docs/DESIGN.md`（§4.4/§4.15/§5/§6.1/§6.5/§6.6/§6.7/§10/§13）、`InTend/docs/SPEC.md`（§5.2/§5.3/§6/§7/§12）、`InTend/README.md`、**`InTend/docs/TENDER-SIDE-PENDING.md`**（§1 会话管理端点契约 + PC 端 UI 待办 / §2 `/fs` 契约 / §3 上传不落会话 / §4 文件卡保持形状 / §5 中转并入对话 / §6 其它 UI / §7 复测清单）。
- **Tender 仓库未动**（开工时工作区有另一 agent 的 qml/src 改动）；`Tender/docs/HANDOFF-INTEND.md` 与 `Tender/docs/SPEC-INTEND.md` 未同步本轮（Tender 侧 agent 落地 §6.4 待办时一并更新）。

**下一轮（Tender 侧 agent 或用户点名后）**：按 `InTend/docs/TENDER-SIDE-PENDING.md` 在 Tender 侧实现 `POST /session/favorite|rename|delete`、`GET /fs?path=`、上传不落会话行、PC 会话卡右侧常驻三按钮（hover + 事件穿透）+ 单测；然后真机复测 §7 清单。手机端无需再改（除真机发现的新问题）。

### 6.4.1 用户后续反馈（2027-01-02 晚追加；**✅ 第三轮已完成，InTend `d619d3755e`，2027-01-02 深夜**）

**完成结果（2027-01-02 深夜）**：① 思维链改回气泡顶部（`bubbleNode`/`renderLive` 顺序 meta → reasoning → body → actions → transfers → tickets；live meta → reasoning → text/placeholder → actions；画廊/README 同步）；② 本地上传文件卡（上传成功后自己气泡 + `.t-ticket-card--upload` `✓ 已上传到电脑 · 大小`，无按钮无下载；`storage.js` load/add/moveLocalUploads 持久 `intend.uploads.<deviceId>.<sessionKey>` 上限 200；新会话 `'new'` 键首次发送迁移；`runUpload` 成功后落卡；托盘 1.5s 消失与 toast 不变）；③ 文件卡 done「分享」→「打开」（`openSavedFile`：`isMarkdownName` → `readDownloadedText` → `.t-sheet` + `.t-md` 应用内阅读器；其他 → `openDownloaded` → 新增 `FileOpenPlugin.java`（FileProvider + ACTION_VIEW，`file_paths.xml` 加 `<files-path>`，MainActivity 注册，vendor 重打）；**随后下载抽屉完成态与最近下载行也统一为「打开」（`26076cb8aa`）**）；④ Markdown 渲染增强（`renderMarkdown` 纯 DOM：h1–h4 / strong / em / del / code / pre / 嵌套列表 / 任务列表 / blockquote / hr / GFM 表格对齐+横滚 / link + 裸链剔除中文句末标点）；测试 42→48；无头 Chromium mock 全流程验收通过（见 §1/§6.4 与 DESIGN §14）。

> 原始用户原话（按编号照录）：

> 用户原话 4 条（按编号照录，等下一轮实现时先读这里）：
> 1. 「思维链的位置就是要在顶部，请修正」
> 2. 「没看见文件卡片，我上传文件后」
> 3. 「但是他发过来的文件有卡片，只是我想要分享改为打开」
> 4. 「md渲染」

**逐条口径 / 落地待办（仅记录，未实现）**：
1. **思维链置顶（更正第二轮）**：第二轮按「不在顶部，而在底部」把 `.t-reasoning` 放到了气泡最后（`bubbleNode` / `renderLive` 顺序：meta → body → actions → transfers → tickets → reasoning）。用户更正：**思维链就应该在顶部**（气泡顺序改回 meta → **reasoning** → body → actions → transfers → tickets；live 气泡同：meta → reasoning → 文本/占位 → 工具卡）。需同步改：`www/js/main.js` 的 `bubbleNode`/`renderLive`、`InTend/docs/DESIGN.md` §4.15/§13 第 7 行、`InTend/docs/SPEC.md` §5.2/§12、`Tonight/web/index.html` 聊天气泡示例 + README 第二轮说明、重提测试/截图。
2. **手机上传后没看见文件卡片**：第二轮把上传做成输入栏上方临时托盘（1.5s 后消失、不落会话记录、无文件卡）；用户反馈「没看见文件卡片，我上传文件后」→ 期望上传文件后在会话里能看到对应的**文件卡片**（大概率要区分方向：手机→电脑的上传也应显示一张文件卡/上传凭据，而不是只有一闪而过的托盘；与之前「手机上传的文件不要莫名出现在会话里给我下载」不冲突的口径需下轮向用户确认：上传文件卡应显示但**不给下载入口**（仅状态/文件名/大小/已存到电脑），不是像现在完全过滤不显示）。待实现时：可能需要 Tender 侧提供落行/凭据形状（当前手机端停发 `X-Session-Id` 且过滤 `kind=upload`；若要做「仅展示不可下载」的上传文件卡，改为由手机端本地持久（或 Tender 轻量落行但不带 path/下载）并渲染成 file card 的 upload 变体）。
3. **文件卡「分享」改「打开」**：PC 发来的文件卡下载完成后（状态 done）当前按钮是「分享」（`shareDownloaded` → 调系统 Share）；用户要求改为「**打开**」（用系统/应用内打开已下载文件，Android 需 `ACTION_VIEW` + FileProvider 或 Capacitor 打开插件；Web/无头环境降级行为待定）。涉及：`main.js` `fileCardNode` done 状态的按钮文案与动作、`platform.js` 新增 `openDownloaded(name)`（或复用 Capacitor 打开能力；注意 Android 7+ FileProvider 配置）、`DESIGN.md` §4.15 文件卡 done 状态、`Tonight/web` 画廊文件卡示例、`SPEC.md` 与 README。注意：下载抽屉（文件页直连下载）里的「分享」是否一起改成「打开」/保留两者，下轮与用户确认。
4. **md 渲染**：待下轮明确具体所指（用户只写了「md渲染」）。可能方向：① 文件卡片里 `.md` 文件预览/打开渲染；② 聊天气泡的 Markdown 渲染增强（当前 `renderMarkdown` 只支持粗体/行内代码/围栏代码/列表/外链，未支持标题/表格/引用/斜体/删除线等）；③ 下载后的 md 文件打开渲染。实现时先问清是消息正文渲染还是 md 文件卡片「打开」后渲染（与第 3 条「分享改打开」可能相关）。

- 本轮（2027-01-02 晚追加消息）**只记录进 handoff，未改任何代码/文档/APK**；第二轮 InTend 提交仍是 `cfad9b8b52`、APK 仍是 `832529a4…`。

### 6.5 第四轮改版（2027-01-02 晚，默认地址 = 桌面 + 设置选默认目录；**✅ 已完成**）

> 用户原话：「将访问PC的默认地址改为桌面，并在设置中提供默认地址设置入口，也是复用树状结构以供用户选择目录」。只改 InTend + Tonight/web；Tender 仓库零改动。

- **默认地址 = 电脑桌面**：`storage.js` 新增 `DESKTOP_DIR = '@desktop'`、`intend.defaultDir.<deviceId>`（未设置/空串 = `@desktop`）、`normalizeDefaultDir` / `defaultDirLabel`（`@desktop` → `桌面`）/ `getDefaultDir` / `setDefaultDir`（设 `@desktop` 即移除键）/ `resetDefaultDir`。文件页进入时 `load(getDefaultDir(...))` → `GET /fs?path=@desktop`；Tender 需把 `@desktop` 解析为桌面已知文件夹并返回真实绝对路径（见 `InTend/docs/TENDER-SIDE-PENDING.md` §2.3；已与 Tender agent 23840 对齐，其等构建锁释放后落地）。旧版 Tender 返回 `400 invalid_path` 时 `createDirBrowser` 自动静默回退 `GET /fs`（盘符根），不报错。
- **目录树复用**：`main.js` 抽出 `createDirBrowser({ client, onOpenFile, onPathChange, directoriesOnly })`（面包屑 + 目录/文件行 + 3 条骨架 + 空态 + 错误重试 + `@desktop` 回退；`directoriesOnly` 只列文件夹）。文件页用 `onOpenFile` → 下载抽屉；设置选择抽屉用 `directoriesOnly:true` + `onPathChange` 控制「使用此文件夹」禁用态。
- **设置入口**：设置页新增「文件」分组 + `.t-link-row`「默认地址」（`folder` 图标 + sub = `桌面` 或自定义路径）。点击 → `openDefaultDirSheet` 底部抽屉「选择默认地址」：当前值起步浏览，动作区「恢复默认（桌面）」「取消」「使用此文件夹」（当前是盘符根列表 / 加载中 / 错误时禁用）；选目录后 `setDefaultDir` + 即时刷新设置行 + Toast，恢复默认 `resetDefaultDir` + `已恢复默认地址：桌面`。
- **组件库**：Tonight/web 第四轮（提交 `5d77a918da` feat + `0ebd40748a` 截图，已推）：设置画框加「文件 → 默认地址」LinkRow；新增第 9 个画框「默认地址选择」（静态底部抽屉：`.t-crumbs` 5 段 + 仅 3 条 folder `.t-file-row` + 三动作按钮）；README 补第四轮补件/验证/截图尺寸 **1280×10285**；无新 CSS 组件。
- **验证**：Node 单测 48 → **50** 绿（`tests/storage.test.js` +2）；无头 Chromium（`http://localhost:48731` 源 + 临时 mock Tender，390×844，errors 0）：文件页默认请求 `/fs?path=%40desktop` → 面包屑 电脑 › C: › Users › Blinvo › Desktop，行 文档/截图/报表.xlsx（2.1 MB）；设置「文件 → 默认地址（桌面）」→ 选择抽屉（Desktop 仅列 文档/截图，不列 报表.xlsx；使用此文件夹可用）→ 点「电脑」回盘符根（使用此文件夹禁用，列出 C:\、D:\）→ D:\ → 工作 → 使用此文件夹 → 设置行 `D:\工作`、`CapacitorStorage.intend.defaultDir.d1` = `D:\工作` → 文件页请求 `/fs?path=D%3A%5C工作` 列 资料/readme.txt；再次打开选择抽屉从 `D:\工作` 起步；「恢复默认（桌面）」→ 设置行 `桌面`、键移除、文件页恢复 `@desktop`；`/__alias?enabled=0` 模拟旧 Tender（`@desktop` → 400 invalid_path）→ 自动 `/fs` 回退，面包屑「电脑」列 C:\、D:\，无错误横幅；全程无横向溢出、errors 0。
- **APK**：`app-debug.apk` **43,824,824 B**，sha256 `2411479dfd7d5eb9bab9f907776aa3daeea7ae79c03c8cb2785d916a5d957040`；`cap sync` + `assembleDebug` 成功；`assets/public/` 与 `www/` 逐字节一致（除 Capacitor 生成的 cordova.js/cordova_plugins.js）；`launchable-activity` = `SplashActivity`、`icon='res/mipmap-anydpi-v26/ic_launcher.xml'`；dex 含 `FileOpenPlugin`/`LocalNetworkPlugin`。
- **提交**：InTend 本地 `256ce87f9c`（7 文件：storage/main/tests/README/DESIGN §6.7·§6.9·§15/SPEC §5.3·§5.4·§14/TENDER-SIDE-PENDING §2.3）；Tonight `5d77a918da` + `0ebd40748a` 已推 origin/main。**未做真机/模拟器验证**（用户口径 e2e 暂缓）。
- **Tender 侧 `@desktop` 已上线（2027-01-02 晚，agent 23840）**：`IntendHttpServer.cpp` `handleFs` 支持 `path=@desktop`（`QStandardPaths::DesktopLocation` → 空回退 `%USERPROFILE%\Desktop` → 仍空 400 `invalid_path`；Desktop 不存在 404 `not_found`；响应 `path` = 规范化绝对路径、`entries`/`truncated` 同普通目录）；`intendFsList` 加断言；`docs/SPEC-INTEND.md` §5.6/§4.1 已写。**已推 origin/main：Tender commit `85977f3ed3aa0da434977e35faf913e2aeee6d6d`（32 paths，含 session/fs API + 附近合并）；build5 BUILD_EXIT=0、ctest 2/2 PASS、dist 已部署（`Tender.exe` sha256 `40ffbf8b…c7ac712f`，pid 28248）**；本机实测 `curl -H "Authorization: Bearer <token>" http://127.0.0.1:47658/fs?path=@desktop` → 200，`entries` 为桌面内容。手机端无需再改（旧版回退保留）。
- **长目录折叠（N = 5，2027-01-02 追加入口）**：用户问「默认桌面后文件多，加高度上限用滚动条还是展开」→ 结论**展开、不做内嵌滚动条**；拍板 N=5：单目录 >5 项先渲染前 5 行 + `.t-btn--text.t-btn--block`「显示全部 N 项」按钮，点击原地展开全部（按钮消失）；进子目录/切换目录重置折叠；≤5 项无按钮。`main.js` `createDirBrowser` 内 `DIR_COLLAPSE_LIMIT = 5` + `renderEntries(entries, expanded)`（文件页与选择抽屉共用；选择抽屉按过滤后的文件夹数计）。无头验收：3 项无按钮；文件页 12 项 → 5 行 + 「显示全部 12 项」→ 12 行无按钮；进子目录再回面包屑 → 恢复 5 行 + 按钮；抽屉 6 个文件夹 → 5 行 + 「显示全部 6 项」→ 6 行；宽度无溢出。Node 单测 50 绿。APK 重打 **43,824,824 B / sha256 `8a2174b8c9cfa2f6c187085c2fc152955fa14d00b31d893553dbf5c6ffc14e46`**。InTend 提交 `02551622f3`（`256ce87f9c` 之后；4 文件：main.js / README / DESIGN / SPEC）；Tonight 无改动。

## 7. PC 侧测试/构建/部署配方（沿用）

- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8`（改 QML ~15s；改 C++ 可能触发全量 QML cache AOT ~10–14 分钟）。
- 测试：`ctest --preset windows-msvc-release --output-on-failure`；单组：`PATH="C:/Qt/6.8.3/msvc2022_64/bin;C:/Users/37549/Tools/opencv-4.10.0/opencv/build/x64/vc16/bin;$PATH" build/release/Release/TenderTests.exe intendHttpBasics ...`（PATH 必须 Windows 风格）。
- 真机 HTTP 冒烟（scratch）：拷 `dist` → scratch `app/`，覆盖 build exe；`cfg/config.ini` 写 `away.hotspotFallback=false`、`away.receiveDir=<scratch>/inbox`；`cfg/inten.json` 写 `{"v":1,"enabled":true}`（**用 Python 写**）；env `TENDER_CONFIG_DIR=<cfg>`、`TENDER_INTEND_NO_FIREWALL=1`、`QT_FORCE_STDERR_LOGGING=1`；参数同上。
- 部署：`dist/Tender.exe --quit` 等退出（~20s）→ cp build exe → `Start-Process dist\Tender.exe --restore-taskbar -Wait -WindowStyle Hidden` → Start-Process dist\Tender.exe → 核对 pid/Responding/sha。
- 推送：HTTPS 直连常 reset、Clash 代理常不在 → `git push ssh://git@ssh.github.com:443/Offblink/Tender.git main:main` 后 fetch 同步 `refs/remotes/origin/main`。

## 8. 未决/注意

- **任务 B（§6.3）已验证通过**：真机连接成功；第二轮 10 条反馈已改手机端（§6.4，InTend `cfad9b8b52`）。
- **Tender 侧待办（`InTend/docs/TENDER-SIDE-PENDING.md`）已全部上线（2027-01-02 晚，Tender commit `85977f3e…`，32 paths，已推 origin/main；build5 exit 0 / ctest 2/2 / dist 已部署）**：会话 `POST /session/favorite|rename|delete` + `/sessions.favorite/title`、`GET /fs?path=`（含 `path=@desktop` 别名）、上传不写会话行、PC 会话卡右侧三按钮 + hover + 事件穿透。**待真机复测 PENDING §7 清单**（e2e 用户暂缓）；`Tender/docs/HANDOFF-INTEND.md` 副本未同步。
- **第四轮（§6.5）已完成并全链路上线（2027-01-02 晚）**：默认地址 = 电脑桌面（按设备偏好 `intend.defaultDir.<deviceId>`，未设置 = `@desktop`）；设置 → 文件 → 默认地址复用目录树选择抽屉；长目录 >5 项折叠「显示全部 N 项」；旧版 Tender 自动回退盘符根。InTend `256ce87f9c` → **`02551622f3`**（N=5 折叠，4 文件，本地）、Tonight `5d77a918da` + `0ebd40748a`（已推）、APK 43,824,824 B / sha256 `8a2174b8c9cfa2f6c187085c2fc152955fa14d00b31d893553dbf5c6ffc14e46`、Node 单测 50 绿。**Tender `85977f3e…` 已合入并部署（`@desktop` 上线，实测 200）**；手机端无需再改。
- **手机端追加 4 条（§6.4.1）+「下载抽屉/最近下载也改打开」已完成（2027-01-02 深夜，InTend `d619d3755e` → `26076cb8aa`；Tonight `df1fa8177a` → `e0e494a574`）**：① 思维链置顶；② 本地上传文件卡（本地持久、无下载/打开入口）；③ 文件卡、下载抽屉完成态、最近下载行统一「打开」（.md 应用内渲染，其他系统打开；FileOpen 插件，未做真机实测）；④ Markdown 渲染增强。无头 Chromium 补验：抽屉完成态为「打开」「完成」（无「分享」）→ 点打开先关抽屉再弹 `.t-md`；最近下载行「打开」→ md 直接弹阅读器、xlsx toast 不支持且不弹抽屉；文件页无「分享」文案。**未做真机验证**（用户：不用 e2e；FileOpen 的 ACTION_VIEW/FileProvider 仅编译/Web 验证，需真机点一次确认）。`InTend` 本地提交 `d619d3755e` + `26076cb8aa`，APK 已重打（43,824,824 B / sha256 `6f4691d6…`）。
- e2e 全量 M0–M3 未跑（用户暂缓）；`ACCESS_LOCAL_NETWORK` 真机弹窗/被拒流程未实测（插件逻辑按 Capacitor 权限注解实现，编译通过——这也可能是任务 B 的一环，先取证）。
- 手机端尚未建 GitHub 远端（InTend 本地 git 提交）；如要推 GitHub 需用户确认仓库名/可见性。
- 手机端 `files` 页清缓存调用 `fsStore.listDownloadDirs/listDownloadedFiles` 清空 Data；未做后台服务、未做公共 Downloads 导出（设计如此）。
- 路径 linkify 不支持含空格路径（聊天文本里截断；文件页粘贴完整路径可用）。
- PC 端 `--intend-port` 仅测试用；正式固定 47658。
- 模拟器注意：关窗后先看 `adb devices` 是否还有 `emulator-5554`（快照要写 ~20s，别立刻重启撞 multiple emulators）；别 `adb unroot`（会挂死 adbd）；`/c/...` 形式执行 adb/emulator 在 git-bash 报 command not found，用 `C:/...`。
