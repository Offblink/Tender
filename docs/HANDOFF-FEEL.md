# Feel 原生重写 · HANDOFF（2026-12-23 会话收尾）

权威规格：`docs/SPEC-FEEL.md`。本文件只记录**当前真实状态、未提交改动、用户定下的 UI 规则、剩余工作与验证配方**。

## 0. 仓库状态（先读）

- 仓库：`C:/Users/37549/Desktop/Vibe Coding/useful/Tender`，`main` HEAD = `40ac1f4`（已推 origin，M1 独立窗口 + 图片查看 + 快捷键注册表 + README MDPad）。
- 工作区有**未提交改动**（本轮 UI 反馈迭代，尚未完成验证/部署/提交）：
  - `qml/StartScreen.qml`：已删除开始屏 Feel 卡片（用户要求：只留设置页入口）。
  - `src/core/Settings.cpp` + `tests/test_core.cpp`：开始卡片默认列表去掉 `feel`，测试断言同步回原样（4 个空位）。
  - `qml/components/FileGlyph.qml`：新增 `drawFeel`（accent 圆角方块 + 镂空播放三角），case `"feel"`。
  - `src/shell/ShellController.{h,cpp}`：新增 `makeFeelWindowIcon()`（播放三角圆角图标）；`ensureFeelWindow` / `applyTenderWindowIcons` 对 Feel 用独立图标；Feel 注册 tracker 用 `glyph:feel`；`findQmlWindow` 已能找 `feelWindow`（上一提交已含）。
  - `qml/FeelWindow.qml`：标题栏 glyph 改 `FileGlyph kind:"feel"`（不再与资源管理器 T 图标相同）。
  - `qml/pages/FeelPage.qml`：本轮大量改动（见 §1）。
  - `src/core/FeelService.{h,cpp}`：playlist 条目新增 `url`；新增 `deleteFile/deleteCurrent/moveToRecycleBin`（回收站）；`play.delete` 标 implemented=true。
- 最近一次构建（`cmake-windows-9`）在用户叫停时仍在运行；上一轮 `cmake-windows-8` 曾因 `shellapi.h` 缺 `windows.h` 失败，已修（见 §4），**必须先确认该构建结果并跑 ctest 再提交/部署**。
- 线上 `dist/Tender.exe` 仍是 `40ac1f4` 的部署（sha256 `CDB2A2CB…E6CF6789`），**不包含**本轮未提交改动。

## 1. 本轮未提交改动内容（FeelPage.qml 为主）

1. **资料库卡片网格 + 缩略图**（替换 M1 的平铺 ListView）：
   - `GridView` 列宽公式同 FileWindow：`cardMinWidth=184`、`gap=12`、`cardHeight=168`、`cols = floor((width+gap)/(cardMinWidth+gap))`、`cellWidth = floor(width/cols)`、`cellHeight = cardHeight+gap`、`cacheBuffer=300`、`StopAtBounds`。
   - 卡片：圆角 `surfaceContainerLow`，hover/当前选中高亮 + 描边，缩略图区 110 高（`Image source=modelData.url; asynchronous:true; cache:true; sourceSize 320x180; PreserveAspectCrop`），文件名两行 Wrap+ElideRight；hover 右上角 ✕ 快捷删除（占位：视频卡显示 ▶ 视频、音频卡显示 ♪ 音频，**视频首帧/音频封面缩略图未做**）。
   - 网格空态使用统一 `StageEmptyState`。
2. **统一空态组件 `StageEmptyState`**（播放与资料库共用）：标题 + 副标题 + 主(primary)/次(0) 两个按钮；无灰底边框、无卡片外框；播放空态「未打开文件 / 打开文件 / 打开文件夹」，资料库空态「未打开文件夹（或此文件夹没有媒体文件）/ 打开文件夹 / 打开文件」，在各自可用区上下左右居中。
3. **删除（用户点名"delete 没做"）**：
   - `FeelService::deleteFile(path)`：先清当前图片源（若删当前项）→ `SHFileOperationW(FO_DELETE, FOF_ALLOWUNDO|FOF_NOCONFIRMATION|FOF_SILENT|FOF_NOERRORUI)` 进回收站 → 从 playlist 移除并按相邻项重开；失败回滚当前项并 `setError("无法删除：…")`。
   - `FeelService::deleteCurrent()`；`play.delete` 动作 implemented=true（`Del`）。
   - UI：删除确认浮层（`pendingDeletePath/Name`；`directDelete` 为 true 时跳过确认）；顶部栏在有当前文件时显示「删除」按钮；资料库卡片 hover ✕；`Esc` 优先取消确认弹层。
   - 注意：资料库选择模式（多选/Del 删选中）尚未做；目前库内删除是单卡 hover ✕。
4. **资料库工具栏去重 + 排序下拉**（用户两轮反馈）：
   - 顶部栏按钮：`打开文件 / 打开文件夹 / 刷新(仅资料库) / 播放列表(仅播放) / 删除(有当前文件) / 全屏`。
   - 资料库标题行右侧仅保留「排序：名称（自然序）▾」下拉（选项 名称自然序 / 时间新→旧 / 时间旧→新，见 `FeelPage` 内 `sortMenu`），与资源管理器工具栏位置对齐；**设置页里的排序 chips 已删除**。
   - 设置页「资料库」只剩「图片搜索（OCR）」开关。
5. **设置页清理**：删除不可点击的「外观主题（跟随系统…）」信息卡（用户批：不可点击写来干嘛）；「直接删除」标签改为「直接删除（跳过确认）」。
6. **图片工具栏不再压图片**：旋转/缩放行移出 canvas 覆盖层，改为 playSection 顶部独立 `playToolbar`（高 46，`surfaceContainerLow` + 底部 hairline）；canvas 顶边 = `playToolbar.visible ? playToolbar.bottom : parent.top`。全屏模式隐藏。
7. **页间切换动效**（用户批"太生硬"）：
   - `section` 之外新增 `sectionIndex`（play=0, library=1, settings=2, help=3）、`prevSectionIndex`、`sectionDir`、`sectionSettleTimer`(240ms)。
   - `setSection(name)` 计算方向、记录旧 index、切换；四个 section 均以 `visible = current || prev`、`enabled/opacity` 绑定、`transform: Translate { x: 当前 0；离开 -dir*24；进入 dir*36 }`；`Behavior on x` 220ms `Expressive.curveMain` BezierSpline，`Behavior on opacity` 180ms OutCubic；reducedMotion 时禁用。Tab 胶囊颜色 160ms 过渡。
8. **独立窗口图标**：accent 圆角方块 + onAccent 播放三角（C++ `makeFeelWindowIcon` 用于 WM_SETICON/Alt+Tab/SnapAssist；QML `FileGlyph kind:"feel"` 用于标题栏；tracker `glyph:feel` 用于 Tender 任务栏）。**不再复用资源管理器的 Tender "T" 图标**。

## 2. 明确没做 / 用户点名缺口（下一会话按此继续）

用户 2026-12-23 明确点到的未做项：
- **重命名**：未做（播放页标题就地改名、资料库内联改名均未做；`feel.db` 迁移也未做）。
- **收藏**：未做（播放页 ♥、卡片 ♥、收藏筛选、`feel.db favorites` 均未做）。
- **按类型筛选**：未做（分类 chips `全部/图片/视频/音频/收藏`、扩展名下拉、搜索框 `Ctrl+F`、OCR 文本搜索全部未做；目前资料库只有排序下拉）。
- **按钮图标化（新要求）**：效仿 Feel 的图标设计，把「打开文件/打开文件夹/刷新/播放列表/删除/全屏/排序/空态按钮/旋转缩放」等文字按钮换成图标按钮（带 tooltip / 键帽提示可后续），不要纯文字按钮。
- **删除的完整度**：仅单文件删除（当前文件 / 卡片 hover ✕）；资料库多选 + Del 删选中未做；删除确认弹层是自绘（非 Dialog 组件），后续可统一到 Tender Dialog 风格。

其余 SPEC §5 尚未实现（M2–M4）：
- 文件夹卡（一级子目录、隐藏属性跳过、进入/返回/前进历史 ≤50）、面包屑、空态四态中的扩展名/无匹配态。
- 选择模式（顶部已选 N 条、全选开关、涂抹多选一维区间、F2/Del/Enter、移入 F7 + FileTransferService 复用、禁止移入子孙、同名自动 `name (2).ext`）。
- 收藏/书签/旋转持久化到 `feel.db`（含旧 `%APPDATA%\Feel\feel.db` 只读导入）、日志。
- 音频/视频播放（M0 已验 Media Foundation Media Engine；需封装 FeelMediaEngine 泵帧/首帧/倍速/FLAC 限制/结束语义）、进度条、悬停预览、倍速/播放模式、音量/静音/OSD、长按变速、点击/双击/拖拽阈值。
- 视频/音频缩略图：当前仅 glyph 占位；可用 `FileManagerService::shellThumbnail(path,128)`（`IShellItemImageFactory`）或 MF 首帧 + 磁盘缓存 `feel-thumbs/`；缩略图 provider/内存 LRU 也未做（现在靠 QML Image 内存缓存）。
- 搜索框（OCR∪文件名∪目录名）、OCR 调度与缓存（WinRT OcrService）、F5 强制 OCR。
- 帮助页键帽改绑 UI（后端 `rebindAction` 已有且单测覆盖；帮助页目前只展示，键帽不可点）。
- 打开方式链路验收（`openWithExecutable` → 第二实例 `feel-open:`；已实现代码路径，未做真机端到端）。
- 悬停预览帧、书签弹窗、收藏 InfoBar、全屏按钮图标翻转（目前文字按钮）、`--show-page feel` 验收脚本等。

## 3. 用户已拍板的 UI/架构规则（后续不要违反）

1. **独立窗口**：Feel 是独立 `FeelWindow`（对齐资源管理器 FileWindow），不是 PageWindow 页面；不放进开始屏卡片，**只保留设置页「扩展工具 · 媒体查看器 · Feel」一个入口**。
2. **窗口动作**：标题栏拖动（WindowSnapDrag）、8 向 resize、最小化/最大化/关闭、贴边吸附（拖到边缘 + Snap Assist 来源允许 Feel）、Win+方向键（ShellController `windowSnapRequested` → `snapWindow`）、最大化/还原/贴边的几何动画统一 `App.animateWindowGeometry(120ms, Expressive.curveMain)` + surface 0.97→1 settle；`F` 全屏同套动画到屏幕可用区并隐藏 chrome；`Esc` 退全屏 → 关抽屉/取消删除确认 → 关窗。
3. **图标**：媒体查看器使用自己的播放三角图标，不能与资源管理器共用 Tender T 图标；按钮应效仿 Feel 图标设计，**不要文字按钮**（待改）。
4. **页面结构与空态**：播放与资料库空态共用 `StageEmptyState`（居中、无灰底边框、一主一次两按钮）；不要放不可点击的信息卡（外观主题卡已删）。
5. **工具栏**：图片工具栏在独立 strip 里不遮图；资料库排序下拉在资料库标题行右侧（像资源管理器），不塞进设置页；顶部按钮不重复（打开文件夹只出现一次；刷新放顶栏）。
6. **页间切换**：切换动画已定：旧内容淡出+左移 24，新内容淡入+从方向侧 36 滑入，220ms curveMain，240ms 后隐藏旧页；reducedMotion 关闭动画。
7. **删除**：回收站（`FOF_ALLOWUNDO`），`directDelete` 仅跳过确认；删除当前媒体先释放 QML 图片来源再删。
8. **触控板缩放（用户实测结论）**：本机触控板缩放会发出 `-` / `=` 键（相当于 `-`/`=`），所以 Feel 的缩放必须响应 `=`/`-`；动作注册表已默认绑定（`play.zoomIn="="`、`play.zoomOut="-"`，均 implemented），不要改成 Ctrl+滚轮或移除；后续改绑 UI/冲突判定时保留默认。

## 4. 本轮踩坑 / 实现细节

- `FeelService.cpp` 用 `SHFileOperationW` 时：**必须先**（在 Qt 头之前）`#define NOMINMAX`、`#define WIN32_LEAN_AND_MEAN`，再 `#include <windows.h>` + `<shellapi.h>`；只 include shellapi.h 会 C3646/未声明错误（已修）。
- 删除当前文件时先 `setCurrentFile("")` 并 `emit currentChanged()` 让 QML Image 释放源，再 `SHFileOperationW`，失败则恢复 old index/file。
- 缩略图靠 `scanMediaDirectory` 输出 `url`（`QUrl::fromLocalFile` 字符串），QML `Image` 异步 + `sourceSize` + `cache:true`；不要给 GridView 全量预解码。
- 卡片 `MouseArea` 必须在 hover 删除按钮之前声明，删除按钮 z:5 才能拿到点击。
- 网格/卡片参数逻辑单位（QML 逻辑像素），窗口 150% DPI 下截图是 1.5 倍（1180×780 逻辑 → 1770×1170 物理）。
- QML `Window` 不能再用 `anchors.fill` 与 x 同时设置；FeelWindow 的 `surface` 用 anchors，内容 Loader 在 titleBar 下；`FeelPage` 用 `Window.window` 取宿主窗口（`import QtQuick.Window`）。
- `FeelPage` 快捷键宿主是 `Instantiator { model: Feel.shortcuts; delegate: QtObject { property var binding: Shortcut {...} } }`；窗口级 Shortcut 只在当前激活窗口生效；PageWindow 的 Esc Shortcut 已加 `App.page !== "feel"` 守卫。
- 构建目录 exe 运行需 `PATH="C:/Qt/6.8.3/msvc2022_64/bin;<repo>/dist;$PATH"`；`TENDER_CONFIG_DIR` 指 scratch 隔离；GUI 无控制台，QML 警告需 `QT_FORCE_STDERR_LOGGING=1` + 重定向。
- 测试：`ctest --preset windows-msvc-release --output-on-failure` 曾在本机同时跑 Tender 冒烟时出现 core 失败（132 passed 重跑通过），避免与 GUI 冒烟并行跑 ctest。
- 上次部署脚本：停所有 `Tender.exe` → 等 1.5s → 复制 build exe 到 dist → 恢复 Shell_TrayWnd（去 `WS_EX_LAYERED(0x80000)|WS_EX_TRANSPARENT(0x20)`、alpha 255、`ShowWindow(SW_SHOW)`、`SystemParametersInfo(0x2F, 0, [0,0,GetSystemMetrics(0),GetSystemMetrics(1)], 3)`）→ 清 `TENDER_CONFIG_DIR/WAG_CONFIG_DIR/QT_*` → `Start-Process dist\Tender.exe` → 核对 sha256 相等。PowerShell 用 `GetSystemMetrics`，不要依赖未加载的 `System.Windows.Forms`。

## 5. 恢复工作的验证顺序

1. 确认 `docs/HANDOFF-FEEL.md` 后工作区改动：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8`（若上次构建仍挂着先等完/重跑）。
2. `ctest --preset windows-msvc-release --output-on-failure`（2/2；不要与 GUI 冒烟并行）。
3. UI 冒烟（scratch 隔离配置）：`Tender.exe --allow-multiple --no-hook --feel-open <图片或目录>`：
   - 资料库 1261 文件目录：卡片网格 + 图片缩略图、滚动虚拟化、排序下拉三项、顶栏只有 打开文件/打开文件夹/刷新/全屏（+播放页的播放列表/删除）。
   - 删除：play 按 Del / 顶栏删除 → 确认框 → 确认后进回收站并自动切相邻；资料库卡片 hover ✕ 同上；`directDelete=true` 跳过确认。
   - 播放 `F` 全屏/Esc 还原；标题栏双击最大化/还原；贴边/Win+Arrow（桌面未锁屏时验收）。
4. 通过后按 `tender-shell-integration` 部署 dist，再 eval `commit` 提交推送（SSH 443）。
5. 之后按 §2 顺序：类型筛选（chips/扩展名/搜索）→ 收藏/重命名 → 按钮图标化 → 文件夹卡/历史/面包屑 → 选择模式/移入 → 视频音频缩略图 → feel.db/OCR/播放引擎。
