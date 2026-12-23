# Feel 原生重写 · HANDOFF（2026-12-23 第二轮会话收尾）

权威规格：`docs/SPEC-FEEL.md`。本文件记录当前真实状态、未提交 WIP、已完成/未完成项与验证配方。

## 0. 仓库与工作区状态（先读）

- 仓库：`C:/Users/37549/Desktop/Vibe Coding/useful/Tender`，`main` HEAD = `5c003a3385`（已推 origin/main）。
- 本轮已提交并部署到 `dist` 的 5 个提交（均在 `3afad27` 之上）：
  1. `a2ca7d6` 资料库卡片网格 + 缩略图、`StageEmptyState`、回收站删除/确认弹层、图片工具栏独立 strip、页间方向滑入动画、独立 Feel 图标、开始屏删 Feel 卡片；顶栏 tabs 重叠修复。
  2. `058bc9c` 资料库筛选行（全部/图片/视频/音频/收藏 chips、扩展名下拉、搜索框 Ctrl+F）、`openLibraryIndex`（队列=筛选结果）、`FeelStore`（feel.db：favorites/bookmarks/rotation/ocr_cache + 旧 `%APPDATA%\Feel\feel.db` 一次性只读导入，TENDER_CONFIG_DIR 下跳过）、收藏（E/♥/收藏筛选）、旋转持久化、重命名（标题/卡片内联、校验、DB 路径迁移、当前文件重开、toast）；新增 `--feel-section` CLI。
  3. `57fe964` `qml/components/FeelIcon.qml` 手绘 Canvas 图标集 + 顶栏/工具栏/排序/空态/卡片 hover 全部图标按钮（带 tooltip/键帽提示）。
  4. `874d13e` 文件夹卡（一级子目录、跳过隐藏属性、同排序、恒在前、FileGlyph）、`libraryPath` 权威目录 + 历史栈(≤50) + 返回/前进(Alt+←/→) + 面包屑（左侧截断「…」不可点）、打开文件夹 picker 改为导航资料库、空态四态、选择模式（顶部已选 N/全选/移入/删除/取消、Ctrl+单击、1D 涂抹加选/减选/回拖缩回、Esc 退出）、多选回收站删除、移入 F7（同名 `name (2).ext`、同目录跳过、禁止移入子孙、跨盘 SHFileOperation 兜底、feel.db 前缀迁移）、快捷键按页面 context 门控；新增 `--feel-selection` CLI。
  5. `5c003a3` 视频首帧缩略图（worker + `FileManagerService::shellThumbnail(320)`，磁盘缓存 `<config>/feel-thumbs/<sha1(path|mtime|size|320x180)>.png`；卡片视频显示缩略图、音频固定 ♪）。
- 线上 `dist/Tender.exe` = 第 5 条（缩略图）的部署（sha256 `677F8F292EA7B2E929514A0E22289E722477AF878ECEAC1B9DC2E10751383037`），**不包含任务 8 WIP**。
- 工作区未提交 WIP = **任务 8（feel.db OCR + 播放引擎 + 书签 + 改绑 UI）**，全部未验证/未部署：
  - 新增：`src/core/FeelMediaEngine.{h,cpp}`、`src/shell/FeelVideoItem.{h,cpp}`
  - 修改：`CMakeLists.txt`（加上述源 + TenderTests 加 FeelMediaEngine）、`src/main.cpp`（`qmlRegisterType<FeelVideoItem>("Tender",1,0,"FeelVideoItem")`）、`src/core/FeelStore.{h,cpp}`（`hasOcrEntry`）、`src/core/FeelService.{h,cpp}`（OCR 调度/缓存/搜索、播放引擎、书签、音量/静音/倍速、播放模式、currentInfo、自动播放、action 路由）、`qml/components/FeelIcon.qml`（+play/pause/volume/muted/bookmark）、`qml/pages/FeelPage.qml`（视频层 FeelVideoItem、音频舞台、底部 mediaBar 进度/播放/模式/倍速/书签/音量、书签弹窗、抽屉三 tab（播放列表/书签/文件信息）、音量 OSD、帮助页键帽点击改绑 + 捕获遮罩）。
  - 验证状态：`TenderTests` 在加入引擎事件常量修复后编过、`feelServiceOpenQueueAndViewState` 通过；**加入播放方法/书签/OCR 后的 TenderTests 未重跑**；peer 的 10:38 构建日志显示 FeelMediaEngine/FeelVideoItem/FeelPage 均编译无错，但两次构建因工具 30 分钟超时被中断、未完成链接；`qmllint` 对 FeelPage/FeelIcon 无语法错误；**运行时播放/OCR/改绑全部未实测**。
- **其他会话（agent pid 28924）在同一工作区有未提交改动，禁止动/禁止提交**：`qml/StartScreen.qml`、`src/core/AppRegistry.cpp`、`src/core/FileShellWatcher.{h,cpp}`、`src/shell/ShellController.cpp`（`setRedirectHandler` 相关）。提交时用 eval `commit` 的 `only()` 只选 Feel 文件；`src/shell/ShellController.cpp` 目前未提交部分属于对方（我们对其的 Feel 改动已在 `874d13e` 提交）。
- 并发构建注意事项：机器上可能同时有 peer 的 cmake/cl 构建；共享 build 目录，别并行构建。peer 在 `C:\tmp\scratch\tender-todos\app` 跑的 Tender 实例与本项目 dist 无关；部署脚本 `C:/tmp/scratch/feel-verify/deploy.ps1` 已改为只杀 `dist\Tender.exe`（不再杀所有 Tender）。
- 构建很慢的原因：`CMakeLists.txt` 或任何 qml 文件改动会触发全量 qmlcachegen/unity 编译（本机实测 15–26 分钟，工具默认超时会被杀）；`--target Tender` 与 `--target TenderTests` 分开跑，命令超时设 ≥1800s。只改 C++ 后端时先用 `--target TenderTests`（约 1 分钟）。

## 1. 本轮已实现（对照 SPEC）

- §5.3 资料库：网格/文件夹卡/面包屑/历史/筛选/排序/搜索（OCR∪文件名∪目录名）、收藏、重命名、删除（回收站，单/多选）、选择模式/涂抹多选、移入 F7、空态四态、右键菜单**未做**（菜单项：打开/移入/重命名/删除）。
- §5.4 设置：跳转步长/音量步长/默认播放模式/OCR 开关/直接删除；日志按钮**未做**。
- §5.6 快捷键：`lib.back/forward/move/search/open/selectAll/rename/delete` 已 implemented；播放动作（toggle/seek/volume/mode/speed/favorite/bookmark）已 implemented；按 page context (`global`/`play`/`library`) 启用，编辑文本/弹窗/捕获态时只留 Esc。
- §5.7 OCR：`OcrService::recognizeFile` 在 1 线程 OCR pool 串行跑（generation 取消）；只跑图片；缓存 `ocr_cache(path,mtime,size,text)`；search 匹配 OCR 文本；F5 清 `ocr_cache` 强制重跑；OCR 关闭时清空 search/取消任务。未实测 WinRT 中文识别。
- §5.2 播放（WIP）：Media Foundation Media Engine frame-server（D3D11 + DXGI manager + TransferVideoFrame → QImage → `FeelVideoItem` QQuickPaintedItem）；打开音视频自动播放；Space 播放/暂停；视频 ←/→ seekStepSec；非视频 ←/→ 上/下一个；↑/↓ 音量；M 模式循环（once/list/one/shuffle，ended 逻辑在 `onMediaEnded`）；[ / ] 倍速（跳过 `IsPlaybackRateSupported=false` 的档位，FLAC >1x 自动跳过）；E 收藏；B 书签弹窗；滑块拖动 seek（拖动中不跟随旧 position）；音量/静音 + OSD；视频单击延迟 230ms 播放/暂停、双击全屏；滚轮/=/- 缩放、拖拽平移、旋转与缩放应用于视频 item；抽屉三 tab（播放列表/书签/文件信息）。
- §5.5 帮助：分组快捷键表、键帽点击进入捕获（Esc 取消、修饰键不提交、冲突保持捕获并 toast 错误）、成功后 `feel.shortcuts` 持久化并刷新。

## 2. 任务 8 剩余缺口 / 未完成 parity

- 播放交互细节：进度条悬停视频预览帧（70ms 防抖 180×132）、长按 ←/→ 临时 0.5×/2×（280ms + GetAsyncKeyState）、倍速/模式下拉菜单（当前点按钮循环切换 + toast）、音量按钮悬停竖向滑块（当前是底栏内联滑块）、书签刻度在进度条上、点击/双击/拖拽阈值精调、`once` 首帧黑帧确认（依赖 FIRSTFRAMEREADY + 泵帧）。
- 视频旋转渲染：当前 rotation 作用在 videoHolder（QML transform），需实测；音频无视频输出。
- OCR：需要实测中文图片识别与结果写入/搜索；检查 `OcrService::recognizeFile` 对中文/空格路径。
- 日志：`logs/feel.log` 1MiB×3 轮转 + 设置页「打开日志文件/目录」按钮未做。
- 帮助页已知限制/鼠标触摸板说明可补全；改绑捕获的键名映射（含 `=`/`-`/`[`/`]`）需实测 `QKeySequence::PortableText` 往返。
- 右键菜单（媒体：打开/移入/重命名/删除；文件夹：重命名/删除）未做。
- 打开方式链路（openWithExecutable → 第二实例 `feel-open:`）真机端到端未验。
- README / SPEC 状态更新、M5 全量验收（媒体矩阵/性能/旧 feel.db 导入）未做。
- 旧 Feel `config.json` 一次迁移（§4.2 键表）未做。
- 内存 LRU 缩略图 provider/`FeelThumbProvider` 未做（当前 QML Image 缓存 + 磁盘缓存；视频缩略图 320×180 PNG）。
- 视频/音频播放窗口释放：切文件/删除/重命名/移入前 `setCurrentFile("")` 会 `m_engine->close()`（Shutdown 释放句柄）；需实测占用释放。

## 3. 用户已拍板的 UI/架构规则（后续不要违反）

1. 独立窗口 `FeelWindow`（对齐 FileWindow），不放进开始屏卡片，只保留设置页「扩展工具 · 媒体查看器 · Feel」入口。
2. 标题栏拖动、8 向 resize、最小化/最大化/关闭、贴边吸附 + Snap Assist、Win+方向键、几何动画统一 `App.animateWindowGeometry(120ms, Expressive.curveMain)` + surface 0.97→1 settle；F 全屏（窗口动画到屏幕可用区、隐藏 chrome），Esc 退全屏 → 关浮层（书签/删除确认/选择模式/抽屉）→ 关窗。
3. 图标：Feel 独立播放三角图标（`makeFeelWindowIcon` / `FileGlyph kind:"feel"` / taskbar `glyph:feel`）；按钮按 Feel 风格用 `FeelIcon` 图标按钮 + tooltip/键帽提示，不要纯文字按钮；空态用图标+文字 pill 按钮。
4. 空态：`StageEmptyState` 统一（居中、无灰底边框、一主一次）；不要放不可点击信息卡。
5. 工具栏：图片工具栏在独立 strip 不遮图；排序图标在资料库标题行右侧；筛选行 chips+扩展名+搜索；顶部打开文件夹只出现一次、刷新在顶栏。
6. 页间切换：旧页淡出+左移 24，新页淡入+从方向侧 36 滑入，220ms curveMain，240ms 后隐藏旧页；reducedMotion 关闭。
7. 删除：回收站（`FOF_ALLOWUNDO`），`directDelete` 仅跳过确认；删除当前媒体先释放 QML/引擎源再删。
8. 触控板缩放发出 `-`/`=` 键，`play.zoomIn="="`、`play.zoomOut="-"` 默认绑定必须保留。
9. 资料库目录权威 = `Feel.libraryPath`（D9），播放队列/当前播放不拖回库目录；筛选/排序不改当前媒体/当前文件。
10. 打开文件夹 picker = 导航资料库（不跳播放页、不自动播放）；CLI `--feel-open <dir>` = 扫描并打开首个媒体；文件入口跟随父目录并 push 历史。
11. 下载/部署硬规矩：构建+ctest 通过后自动部署 dist（停 dist 进程 → 复制 exe → 恢复 Shell_TrayWnd → 清 env → Start-Process dist → 核 sha256）；SSH 443 推送 `ssh://git@ssh.github.com:443/Offblink/Tender.git main:main`，随后 fetch 更新 origin/main tracking。

## 4. 关键实现细节 / 本轮踩坑

- `SHFileOperationW`/`FO_MOVE`：`#define NOMINMAX`、`WIN32_LEAN_AND_MEAN` 后再 include `<windows.h>` + `<shellapi.h>`（源文件顶部已有）。
- TextMetrics 没有 `advanceWidth(text)` 方法：设 `measure.text = t` 后读 `measure.advanceWidth` 属性。
- QML 模块不含 QtQuick.Layouts 部署（dist 的 `qml/QtQuick/Layouts` 为空），不要 `import QtQuick.Layouts`；布局用 Row/Column/Item 手动算。
- `edit` 工具 EBUSY：共享工作区有其他会话构建（cl.exe 读源文件）时会锁文件；等 `pidwait` 构建结束再编辑；绝不提交对方文件。
- 测试 `fileManagerF5Actions` 在锁屏会话下失败（`CutRole` 依赖剪贴板）；与 Feel 改动无关的 pre-existing 环境失败。Feel 测试用 `TenderTests.exe feelServiceOpenQueueAndViewState` 单独跑。
- 部署脚本 `C:/tmp/scratch/feel-verify/deploy.ps1`（只杀 dist Tender，保留 scratch 实例）；scratch app：`C:/tmp/scratch/feel-verify/app`（dist 拷贝 + 覆盖 build exe），`cfg` 用 `TENDER_CONFIG_DIR` 隔离，媒体目录含图片、`album/`、`clip.mp4`（来自 `C:/tmp/scratch/feel-phase10/media/clip.mp4`；更多样例在 `C:/tmp/scratch/feel-phase*/media/`）。
- 截图验收：`Tender.exe --allow-multiple --no-hook --feel-open <path> --feel-section library|play|settings|help [--feel-selection] --grab-window feelWindow --grab-file out.png --grab-delay 2500`；锁屏下 computer 输入不可用，但 `--grab-window` 可用。
- FeelMediaEngine：M0 实测规则写在 SPEC §6.4（必须 ~30fps 泵帧、首帧等 FIRSTFRAMEREADY=1009、暂停 seek 先 Play+SetCurrentTime 再延迟 Pause、FLAC 只支持 0.5/0.75 用 IsPlaybackRateSupported 跳过、ENDED 主动 Pause、Shutdown 释放句柄）。`MF_MEDIA_ENGINE_EVENT_PAUSED` 不存在，枚举是 `..._PAUSE`（9）/`PLAY`(8)/`PLAYING`(13)/`SEEKED`(17)/`DURATIONCHANGE`(21)。
- 播放器轮询：`FeelMediaEngine::tick` 33ms 定时器，视频 `OnVideoStreamTick` + `TransferVideoFrame` → staging → QImage → `frameChanged` → `FeelVideoItem::update()`（QQuickPaintedItem 重绘取 `FeelService::frameImage()`）；`QImage` 读写有 mutex。
- 书签：`bookmarks` 表 `(path,pos_ms)` upsert label/created_at；重命名/移入迁移 `bookmarks/favorites/rotation/ocr_cache`（文件夹用前缀迁移 `renamePathPrefix`）。
- 重命名当前媒体：先 `setCurrentFile("")` 释放源（图片 QML 源 / 引擎 Shutdown）→ 改名 → 回滚或迁移 → 重开新路径；文件夹改名改写 libraryPath/history/列表/当前文件前缀。
- 选择模式：`Feel.selectedPaths` 存完整路径（大小写不敏感比较），`beginMarquee/updateMarquee/endMarquee` 维护锚点与按下时基线；`rebuildLibrary()` 里 `pruneSelection()` 裁掉不可见项（marquee 期间跳过）。
- 快捷键 Instantiator：`Shortcut.enabled = implemented && contextActive && (!editingText || id==="global.esc")`；contextActive 按 `context` 与 `page.section` 过滤。

## 5. 恢复工作的验证顺序

1. 先确认 peer（28924）构建/部署已结束、无人正在构建；`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8`（超时 ≥1800s；若 qmlcachegen 全量约 20-25 分钟；已缓存后增量约 1-3 分钟）。
2. `TenderTests.exe feelServiceOpenQueueAndViewState`（+ 改完 OCR/播放后再跑 `ctest --preset windows-msvc-release --output-on-failure`；`fileManagerF5Actions` 锁屏环境失败属既有）。
3. Scratch 运行时冒烟（`C:/tmp/scratch/feel-verify/app` 复制 dist + 覆盖 build exe）：
   - 视频：`--allow-multiple --no-hook --feel-open C:/tmp/scratch/feel-verify/media/clip.mp4 --grab-window feelWindow --grab-file out.png --grab-delay 3000` → 确认 FeelVideoItem 出帧、mediaBar 时间/进度；Space 暂停/播放（需无锁屏/可用 input 时）；拖动进度条 seek；静音/音量 OSD；M 切换模式、[/] 倍速（FLAC 跳过）；B 书签弹窗 → 抽屉书签 tab 点击跳转/删除；抽屉文件信息 tab。
   - 音频：mp3/flac 样例（`C:/tmp/scratch/feel-phase*/media/` 里有）；OSD 音量/静音。
   - OCR：图片含中文文本 → 资料库搜索该文本命中；`F5` 清缓存重跑；关 OCR 搜索框隐藏、Ctrl+F 不生效。
   - 帮助页：点键帽 → 捕获遮罩 → 按新键（如 `Ctrl+Alt+K`）提交 → 确认 `feel.shortcuts` 持久化与冲突提示；Esc 取消。
4. 通过后按 `only()` 提交 Feel WIP（留 peer 文件在工作区）：`CMakeLists.txt`、`src/main.cpp`、`qml/components/FeelIcon.qml`、`qml/pages/FeelPage.qml`、`src/core/FeelService.{h,cpp}`、`src/core/FeelStore.{h,cpp}`、`src/core/FeelMediaEngine.{h,cpp}`、`src/shell/FeelVideoItem.{h,cpp}`（新文件需 take）；再部署 dist（`deploy.ps1`）并 SSH 443 推送。
5. 收尾缺口按 §2 顺序：播放细节（悬停预览/长按变速/倍速与模式菜单）/右键菜单/日志/config.json 迁移/openWith 真机验收/SPEC 与 README 状态/M5 全量验收。
