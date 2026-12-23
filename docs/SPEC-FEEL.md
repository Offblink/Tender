# Tender 内置媒体查看器 Feel（原生重写）SPEC

- 日期：2026-12-23
- 状态：设计定稿；M0 已通过（§6.4）；M1/M2 及任务 8 播放/OCR/资料库/UI 反馈（§5.8 全部 1–14 条）已在 2026-12-24 第六轮完成并部署（进度/验证见 `docs/HANDOFF-FEEL.md`）。（用户定：Feel 是独立窗口，对齐资源管理器，不是 PageWindow 页面）
- 范围：把独立 PySide6 应用 Feel 的全部功能迁入 Tender，成为 Tender 内置独立窗口与系统媒体入口。
- 非范围：图片编辑、视频剪辑、在线流媒体、字幕、HEIC、云 OCR、扫码/投屏；不恢复 Feel 历史上已删除的「撤销/重做」与「拖拽移入」。

## 1. 目标与硬约束

1. **功能全保留**：Feel 现有功能逐项对照 §5，不允许以「先做 MVP」为名砍功能；分期只是实施顺序，全部条目必须交付。
2. **原生**：C++20 + Qt 6.8.3 Quick/QML（现有 Tender 栈），**不引入 Python / PySide6 / qfluentwidgets**，不把 Feel 的 878MB dist 或 venv 带进 Tender。
3. **主题跟随系统**：页面只使用 Tender 的 `Expressive.*` token 与 `App.darkTheme`；不保留 Feel 自己的主题开关。Tender 主题设为 `system` 时随 Windows `AppsUseLightTheme` 实时切换（现有 5s 轮询 + `applyTheme` 路径）。
4. **启动/打开延迟**：Feel 作为 Tender 页面打开目标 **< 150ms**（不含 Tender 冷启动）；打开一个文件到首帧目标 < 300ms（大图/4K 视频允许显示 loading，但不能卡 UI）。不得把 Tender 的冷启动拉慢（新增服务全部惰性初始化）。
5. **零新增第三方依赖**：沿用系统 API 与已链接库（Media Foundation、WASAPI、OpenCV 4.10、Qt SQL）；如 M0 证明必须引入解码库，单独评审。
6. **数据兼容**：沿用 Feel 的 `feel.db` 表结构与语义（§4），支持从旧 `%APPDATA%\Feel\feel.db` 导入（只读源库，不改源库）。
7. **作为系统软件**：复用 Tender 现有「打开方式」链路（文件菜单 `openWith` → exe 选择器/历史 → `openWithExecutable` 传 `<路径>` 参数），**不新增注册表文件关联、不改 Windows 默认应用**。Tender 作为被选中的 exe 时，由单实例转发把路径送进运行中的 Tender 并打开 Feel 页面。

## 2. 总体架构

```
Tender.exe (C++20 / Qt Quick)
├─ FeelService (src/core/Feel*)          ← 新，暴露为 QML context property `Feel`
│   ├─ FeelStore (SQLite: feel.db)       收藏 / 书签 / 旋转 / OCR 缓存
│   ├─ FeelScanner                        目录扫描、自然序/时间排序、目录枚举
│   ├─ FeelQueue                          可见筛选 → 播放队列语义
│   ├─ FeelMediaEngine (M0 定案)          音视频播放、seek、倍速、音量、结束事件
│   ├─ FeelThumbProvider (QQuickImageProvider, 异步)  缩略图/封面
│   ├─ FeelFrameProvider                  视频悬停预览帧
│   ├─ FeelOcr                            复用 OcrService（WinRT OCR）+ 线程调度
│   └─ FeelActions                        快捷键表、改绑、冲突判定
├─ qml/FeelWindow.qml                     ← 新，独立顶层窗口（对齐 FileWindow）
│   ├─ 标题栏（拖动 WindowSnapDrag / 最小化 / 最大化 / 关闭）、8 向 resize、圆角 surface
│   ├─ 开/关/最小化渐隐渐显；最大化/还原/贴边/全屏复用 App.animateWindowGeometry（120ms + Expressive.curveMain）与 0.97→1 settle
│   ├─ snapWindow(direction)：Win+←/→/↑/↓、拖到屏幕边缘（WindowSnapDrag 预览 + SnapAssist）
│   └─ qml/pages/FeelPage.qml              ← 内容四区：播放 / 资料库 / 设置 / 帮助
└─ 复用：Expressive / PageHeader / Button / Toggle / SearchBox / Dialog / Settings
   资料库侧沿用资源管理器既有件：FileListModel 模型/选择模式、IconStore、FileTransferService、
   FileBreadcrumb、FileCard 样式与 GridView 列宽公式（映射见 §5.3.1）
```

- 服务在 `ShellController` 构造时创建，注册到 `main.cpp` 根 context：`Feel`。
- 窗口：`ShellController::openFeel(path)` 惰性创建并显示 `qml/FeelWindow.qml`（`objectName: "feelWindow"`，`Qt.Window | Qt.FramelessWindowHint`，DWM 角/边框处理与 `enableNativeSnapStyles` 同 FileWindow）；不放进 PageWindow。`openPage("feel")` / `openPageFromCover("feel", …)` 重定向到 `openFeel`。窗口标题栏拖动、贴边到半屏/四角/最大化、双击标题栏最大化、Win+方向键（`ShellController` 的 `windowSnapRequested` 识别 feelWindow 并调用其 `snapWindow`，左右贴边可选 SnapAssist）、8 向 resize。几何动画统一 `App.animateWindowGeometry`（与 FileWindow 同一 120ms curveMain 曲线 + surface scale settle）；`F` 全屏=窗口几何动画到当前屏幕可用区并隐藏标题栏/工具栏，`Esc` 依次退出全屏 → 关播放列表 → 关闭窗口。
- 导航：仅设置页「扩展工具 · 媒体查看器」入口（**不放开始屏卡片**）+ `App.openPage("feel")` → `openFeel("")`（打开独立窗口，隐藏开始屏/关闭当前 page）。
- 图标：媒体查看器使用独立图标（accent 圆角方块 + 播放三角：`makeFeelWindowIcon()` / `FileGlyph kind:"feel"` / taskbar `glyph:feel`），不复用资源管理器 Tender "T" 图标。`CMakeLists.txt` `QML_FILES` 添加 FeelWindow/FeelPage；`APP_SOURCES` 添加 FeelService。
- 文件入口：`Tender.exe --feel-open <path>` 以及 `Tender.exe <path>`（文件或目录，兼容现有 `openWith` 只传一个带引号路径的调用方式）。目录入口行为与 Feel CLI 一致：扫描并打开排序首项（空目录给出提示，不切换空播放页）。
- 复用现有「打开方式」：Tender 文件窗口右键「打开方式…」→ 在 exe 选择器里选 `Tender.exe`（记入 `fileManager.openWithHistory`）→ `FileManagerService::openWithExecutable` 以 `"<path>"` 启动 → 单实例已存在时走现有 `Tender.SingleInstance` `QLocalServer`，新增消息 `feel-open:<path>\n`（`handleSecondInstance` 分发到 `ShellController`）→ 打开 `FeelPage` 并加载该文件/目录。不新增注册表关联、不弹 Windows 默认应用对话框、不碰 `SetUserFta`。
- `Tender.exe` 被选作打开方式时可能无参数启动竞态：单实例探测 200ms 失败才 listen，转发失败按现有 `show` 回退路径处理；路径含空格/中文按现有 `openWithArguments` 引号规则。

## 3. 主题与视觉

- 所有控件用 Tender `Expressive` 色彩/形状/字号/动效 token；禁止引入 Fluent/QSS。
- 页间切换（播放/资料库/设置/帮助）：`sectionIndex/prevSectionIndex/sectionDir` + 淡入淡出 180ms/220ms `Expressive.curveMain` 水平滑入（旧页 -24、新页 dir*36），240ms 后隐藏旧页；`reducedMotion` 关闭。
- 按钮/工具栏：图片工具栏在独立 `playToolbar` strip（不叠在图片上）；资料库排序下拉在标题行右侧（像资源管理器），不放设置页；顶部栏只出现一次「打开文件夹」，刷新在顶栏（仅资料库）。**待办：效仿 Feel 图标设计，把文字按钮换成图标按钮**。
- 空态：播放与资料库共用 `StageEmptyState`（标题 + 可选副标题 + 主/次两按钮，无灰底边框，上下左右居中）；不放不可点击的信息卡。
- 主题来源唯一：`App.darkTheme`（`Settings.themeMode()`，默认 `system`）。「跟随系统」由 Tender 现有 `darkTheme()` 读注册表 + 5s 轮询实现，Feel 页面不另设主题开关、不缓存颜色值。
- 动效尊重 `App.reducedMotion`；页面切换沿用 `PageWindow` 现有 160ms 滑动；播放区内的浮层（音量 OSD、预览、书签框）用 `Expressive` 圆角与阴影，不使用 Feel 的径向主题过渡。
- 布局基线 1180×780 起，窗口缩放自适应；资料库网格列宽等分（见 §5.3）。

## 4. 数据、配置与日志

### 4.1 SQLite（`%APPDATA%\Tender\feel.db`，受 `TENDER_CONFIG_DIR` 影响）

与 Feel 完全同表同语义，便于导入：

```sql
ocr_cache(path TEXT PRIMARY KEY, mtime INTEGER, size INTEGER, text TEXT, updated_at INTEGER);
favorites(path TEXT PRIMARY KEY, created_at INTEGER);
bookmarks(id INTEGER PRIMARY KEY AUTOINCREMENT, path TEXT, pos_ms INTEGER,
          label TEXT DEFAULT '', created_at INTEGER, UNIQUE(path, pos_ms));
rotation(path TEXT PRIMARY KEY, degrees INTEGER);
```

- 打开时 WAL + busy_timeout；所有写操作在主线程（SQLite 很快）或独立连接，禁止跨线程共享连接。
- `rename_path(old, new)`：`UPDATE OR REPLACE` 迁移四张表（收藏、书签、旋转、OCR 缓存），处理目标冲突。
- `rotation` 归一到 0–359，值 0 删除行；`bookmarks` 按 `(path,pos_ms)` upsert label/created_at。
- 首次启动若 `%APPDATA%\Tender\feel.db` 不存在且 `%APPDATA%\Feel\feel.db` 存在：`ATTACH` 只读导入上述四表（不复制 thumbs/logs），源库不动；导入后记录一次性标记，避免覆盖用户后续数据。
- 缩略图缓存：`%APPDATA%\Tender\feel-thumbs/<sha1(path|mtime_ns|size|320x180)>.png`；内存 LRU 256。

### 4.2 配置（`config.ini`，`Settings` 新增分组 `feel.*`）

旧 Feel `config.json` 键在首次启动时做一次迁移（仅当 `feel.*` 尚未写入时）：

| Feel config | Tender 键 | 默认 |
|---|---|---|
| `Player/SeekStepSec` | `feel.seekStepSec` | 5（1–30） |
| `Player/VolumeStepPct` | `feel.volumeStepPct` | 5（1–25） |
| `Player/Volume` | `feel.volume` | 80（0–100） |
| `Player/PlayMode` | `feel.playMode` | `list`（`once/list/one/shuffle`） |
| `Player/Speed` | `feel.speed` | 1.0（0.5/0.75/1/1.25/1.5/2.0） |
| `Library/SortMode` | `feel.sortMode` | `name`（`name/time_desc/time_asc`） |
| `Library/OcrEnabled` | `feel.ocrEnabled` | true |
| `Files/DirectDelete` | `feel.directDelete` | false |
| `Shortcuts/Custom` | `feel.shortcuts`（`QStringList`，`id=sequence`） | 空 |
| 主题 | 不迁移；跟随 `theme.mode` | — |

### 4.3 日志

写入 Tender 日志系统或 `%APPDATA%\Tender\logs\feel.log`（1 MiB × 3 轮转）；记录打开文件/目录、播放失败、改名/删除/移入、OCR 生命周期、快捷键改绑。设置页「打开日志文件/日志目录」两个按钮保留。

## 5. 功能规格（逐项 parity）

### 5.1 支持格式

- 图片：`.jpg .jpeg .png .bmp .gif .webp .tif .tiff .ico .avif`
- 视频：`.mp4 .mkv .avi .mov .wmv .flv .webm .m4v .mpg .mpeg .ts`
- 音频：`.mp3 .wav .flac .aac .m4a .wma .ogg .opus .aiff`
- 分类函数 `mediaKind(path) → image/video/audio/none`；白名单大小写不敏感。
- 图片解码：Qt 图像插件 + WIC 兜底（AVIF 走系统 WIC 解码器，缺失时提示「不支持 AVIF」而非崩溃）；EXIF 方向自动应用；GIF 播放动画。
- 不支持：HEIC/HEIF、URL 流、字幕。与 Feel 一致。

### 5.2 播放页（全部保留）

- 顶部标题仅显示文件名（无文件显示「未打开文件」）；点击标题就地改名：Enter/失焦提交、Esc 取消、点标题外任意处提交；改当前媒体前先释放文件句柄，失败回滚重新打开。
- 顶部操作：收藏、全屏、删除、打开文件夹、抽屉开关（390px 右抽屉，滑入滑出 180ms）；标题/图标随状态（全屏按钮翻转图标）。全屏走窗口级平滑几何动画（见 §2/§8），不是仅隐藏栏。
- 舞台四态：空态、图片、视频、音频。图片工具组：旋转 ⟲/⟳、缩放 −/百分比/+、展开；音频隐藏工具组；图片/音频隐藏播放控制条（图片底部仅 ⏮/⏭ + `i / N`，音频保留控制条）；加载中显示环形 loading，且不得阻塞 UI。
- 旋转 ±90°（图片/视频），持久化到 `rotation`；视频旋转作用于渲染 item。
- 缩放 0.1–8.0（×1.1/步），滚轮与 `=`/`-`/`Ctrl+0`；图片/视频均支持拖拽平移（超过系统拖拽阈值才算拖；边界 clamp，图片边界内拖动必须重绘；手型光标 Open/Closed/Arrow）；换文件与 100% 重置平移。
  - **触控板事实（用户实测）**：本机触控板缩放对应 `-`/`=` 键（不是 Ctrl+滚轮）；`=` 放大、`-` 缩小必须保持可用（默认键位不要改），`play.zoomIn`/`play.zoomOut` 已在动作注册表默认绑定 `=`/`-`。
- 视频单击 = 播放/暂停，延迟一个双击间隔兑现；双击 = 全屏且**不**切换播放状态（吞掉第二次 release）；拖拽只平移不切换。
- 播放/暂停（Space）、上一/下一（视频 `Ctrl+←/→`；非视频 `←/→`；`←/→` 在视频态为快进退，见 §5.8）、进度条、时间显示（`mm:ss` / `h:mm:ss`）。
- 跳转步长 `seekStepSec`，`stepSeek(±N)` 钳制 [0, duration]。
- 长按 `←/→`（≥280ms）：临时 0.5× / 2×，松手恢复配置倍速且不 seek；短按松手时才 seek；过滤 Windows 自动重复的假 KeyRelease（`GetAsyncKeyState` 物理键判断 + `isAutoRepeat`）。
- 倍速菜单 0.5/0.75/1.0/1.25/1.5/2.0（`[`/`]` 与按钮菜单，点击按钮开/再点关，不遮挡按钮）；**2026-12-24：倍速/模式按钮点击改弹出列表选中，不再循环切换（见 §5.8-9）**；跨文件保留；`config` 持久化。
- 播放模式菜单 `once/list/one/shuffle`（`M` 切换）：
  - `once`：播完**回到 0:00 暂停并显示首帧**，不黑屏；手动 prev/next 顺序。
  - `list`：自动下一首、循环。
  - `one`：自动重播当前。
  - `shuffle`：自动/手动随机其他（绝不选当前）。
  - 图片不自动推进。
- 音量：0–100（`volume` 配置）、上下键 ±`volumeStepPct`、按钮悬停弹出竖向滑块（非抓取式 `Tool/StaysOnTop` 窗，可滚轮）、点击按钮静音（独立 mute，不写配置；任何调音量自动解除静音）、中心 OSD（图标 + 「音量 N%」/「静音」+ 条，120ms 淡入 / 750ms 保持 / 240ms 淡出，鼠标穿透）。
- 进度条：单圆点手柄（无悬停放大/外圈）；悬停只显示预览不移动进度；点击/拖动立即 seek；seek 后 600ms 内、距目标 250ms 内忽略旧 `positionChanged` 防回弹；书签刻度可点击跳转、命中半径 6px。
- 悬停预览：仅视频，70ms 防抖，浮层 180×132 含 160×90 画面帧 + 底部时间条；离开时必须停定时器并隐藏，换文件清理。
- 抽屉三 tab：
  - 播放列表：当前项 ▶ + 加粗，不依赖 selection 色；打开抽屉时滚到当前项；切换文件不打断滚动。
  - 书签：`时间 + 内容` 列表，点击跳转，右键/按钮删除。
  - 文件信息：两列表格（固定 44px 右对齐标题 + 可选中的值），含文件名/路径/大小/类型/时间/分辨率/时长（可得时）。**2026-12-24 反馈：一点就卡，需异步实现，见 §5.8-2。**
- 书签弹窗（`B`）：时间 + 内容输入，Save/Cancel/Esc；同位置 upsert；成功 InfoBar；按钮/快捷键是开关（再按关闭并丢弃输入）。
- 收藏：`E` 或 ♥ 切换并落 `favorites` + InfoBar「已收藏/已取消收藏」。
- 全屏：`F` 切换（独立 FeelWindow 的窗口级全屏：复用 `App.animateWindowGeometry` 120ms 曲线到屏幕可用区并隐藏窗口/页面 chrome；还原回 `normalGeometry`）；`Esc` 退出全屏（输入浮层打开时 Esc 优先关浮层；再按依次关闭抽屉/窗口）；**2026-12-24：退出不能只靠 Esc，需可见退出方式（见 §5.8-11）**；退出后按钮图标同步。
- 删除当前文件：确认弹窗（`directDelete` 时跳过）→ 回收站 → 选相邻文件或清空舞台。
- 播放结束复位：`once` 模式按 §5.2 回 0 停止并显示首帧；实现细节见 §6.3。
- 切换媒体时释放旧源；把视频 sink 只挂视频，音频/图片不建视频输出（省资源）。

### 5.3 资料库（shelf，全部保留）

- 顶栏：打开文件夹（`Ctrl+Shift+O`）、刷新 F5（重扫 + 强制 OCR）、选择模式开关。
- 地址栏行：返回/前进（`Alt+←/→`，历史 ≤50，失效路径跳过并告警）+ 可点击面包屑（过长从左侧截断为「…」，不可点；无目录显示「未打开文件夹」；宽度不能被内容撑开）。**2026-12-24 修订：箭头语义改为「上一页 / 下一页」页面历史（资料库与播放页两页都改），见 §5.8-4。**
- 筛选行：分类 chips `全部 / 图片 / 视频 / 音频 / 收藏`；扩展名下拉；排序下拉 `名称（自然序）/ 时间新→旧 / 时间旧→新`；搜索框（`Ctrl+F`，`ocrEnabled=false` 时整行隐藏且不跑 OCR；搜索 = OCR 文本 ∪ 文件名 ∪ 目录名，大小写不敏感）。
  - **当前状态（2026-12-23 晚更新）**：分类 chips / 搜索框 / 排序菜单（含扩展名）已实现；2026-12-24 用户调整：排序图标下移至筛选行右侧，扩展名并入排序菜单（见 §5.8）。
- 当前目录是资料库权威状态（D9）：只有显式导航入口（面包屑、文件夹卡、返回/前进、打开文件夹、CLI、打开文件跟随父目录）能改目录；播放队列变化不得把资料库拽回别的目录。
- 网格：文件夹卡恒在前（一级子目录，跳过隐藏属性 `0x2`，与媒体同排序规则），媒体卡在后；列数按视口宽度算，可用宽度按列均分（余数逐列 +1px），基准 184×168、间距 12；大目录走资源管理器同款路线（§5.3.1）：worker 线程扫描 → 主线程一次性灌入 `QAbstractListModel` → `GridView` 虚拟化只实例化可见 delegate（不做 60/批的逐卡构建），期间只显示 loading，不重叠、不产生顶层窗口；滚动区 `contentHeight` 按行数算。
- 卡片：缩略图（图片；视频首帧；音频固定音符图）；右上 ♥ 常驻（实心/描边）；悬停左上重命名/删除；悬停/选中描边；文件名省略；悬停提示含快捷键。
  - **当前状态（2026-12-23 工作区）**：GridView 卡片网格 + 图片异步缩略图（`modelData.url`、`sourceSize 320x180`、`cache:true`）、hover/当前描边、hover 右上 ✕ 删除已做；视频/音频仅 glyph 占位（首帧/缓存未做）；♥ 收藏、悬停重命名未做。
- 卡片交互：单击打开（进入播放页，队列 = 当前筛选结果，按排序；若打开文件不在筛选结果则退回全目录）；右键菜单（媒体：打开/移入/重命名/删除；文件夹：重命名/删除）；悬停重命名（内联输入，Enter/失焦提交，Esc 取消，校验重名）；♥ 切换收藏；删除走确认与回收站。
- 选择模式：顶部显示 `已选 N │ 全选/取消全选 │ 移入 │ 删除 │ 取消`；单击卡片切换选中（Ctrl+单击无选择模式时也可选）；涂抹多选：按下格为锚，已选起笔=取消笔否则加选笔，按一维顺序取区间，回拖自动缩回；选择模式下点文件夹卡立即导航；全选是开关；F2 重命名单个、Del 删除选中、Enter 打开选中；选择模式内的选中集合包含文件夹。
- 移入（`F7` / 右键）：目录选择框 → 移动文件/文件夹；同名自动 `name (2).ext`；同目录跳过；禁止移入自身/子孙目录；跨盘移动；迁移 Store 数据；不提供撤销（不要恢复）。
- 删除：回收站（`SHFileOperationW` + `FOF_ALLOWUNDO`），失败 InfoBar；删除当前播放媒体先释放句柄；删除后选相邻项或清空舞台。
  - **当前状态**：`FeelService::deleteFile/deleteCurrent` + `moveToRecycleBin` 已实现；删除确认弹层（`directDelete` 跳过）、播放页 Del/顶栏删除、资料库卡片 hover ✕ 已接；多选删除/选择模式未做。
- 改名：重名拒绝；成功迁移 `feel.db` 四表；当前播放媒体先释放句柄再改，失败回滚重开；播放队列与资料库按归属刷新（不要用改名后的路径错误改锚队列）。
- 打开文件夹：导航资料库（空目录也导航），不跳播放页、不自动播放、不设当前项；仅当目录有媒体时才加载播放队列。
- 空态四态：「未打开文件夹」提示 / 「此文件夹为空」/ 「此文件夹没有图片 / 音频 / 视频」/ 「没有匹配的项目」；有文件夹卡时不出空态。
- 筛选与排序改动不重载当前媒体、不改当前文件；排序重扫资料库并在播放目录相同时同步队列。

#### 5.3.1 沿用资源管理器的既有件（2026-12-23 定）

资料库不另起一套文件浏览框架，直接取 FileWindow/FileManagerService 已验证的部分：

| 现有件 | 取什么 | Feel 落点 | 不取什么 |
|---|---|---|---|
| `src/core/FileListModel.{h,cpp}` | `QAbstractListModel` + 选择集合放在 C++ 模型（按完整路径，不在 delegate）、`applyMarquee(rows, add)`、异步缩略图用 `setIconKeyForPath` 原地改单行（不整表重扫） | `FeelLibraryModel` 同构：角色加 kind/duration/favorite/rotation 等；QML delegate 用 `required property` 保持无状态；涂抹/选择模式直接沿用 replace/apply 语义 | recycle/lnk/cut 专用角色 |
| `qml/FileWindow.qml` GridView（`cols = floor((width+12)/(cardMinWidth+12))`、`cellWidth = floor(width/cols)`、`cellHeight = cardHeight+12`、`StopAtBounds`、`cacheBuffer: 300`） | 列宽/行高公式与虚拟化；扫描在 `QThreadPool` worker 完成、带 `requestId` 代次丢弃过期结果，主线程 `applyScanResult` 一次灌模型 | 资料库网格（184×168、间距 12；余数 +1px 按 §5.3 分摊）；F5/导航/改名后重扫同样丢弃旧请求 | 拖放 `DropArea`/`dragPaths`（Feel 不做拖拽移入） |
| `qml/components/FileCard.qml` | Expressive 卡片视觉与交互：selected/hover 底色与描边、按下 `0.975` 缩放、两行文件名 `Wrap + ElideRight`、内联重命名层 | 媒体卡/文件夹卡外观与内联改名；右上 ♥、悬停左上重命名/删除叠加在其上；文件夹用 `FileGlyph` | 快捷方式角标、切开/隐藏/回收站状态、拖拽开始 |
| `IconStore`（`IconProvider.*`，`image://icon/<key>`，128 MiB LRU）+ `FileManagerService::shellThumbnail(128)` + `applyVideoThumbnails`（worker + 单行更新） | 内存 LRU 图像 provider 与“扫描后逐项补缩略图”的异步模式；`IShellItemImageFactory` 取视频首帧可作快路径（零解码依赖） | `FeelThumbProvider`：图片/视频首帧 → 磁盘缓存 `feel-thumbs/`；系统 Shell 缩略图缺格式时回退 OpenCV/MF 首帧；音频用固定音符 glyph | 进程/应用图标缓存键、自定义 .ico |
| `qml/components/FileBreadcrumb.qml` | 面包屑段模型 + `Flickable` 溢出处理 | 改为从左侧截断为不可点「…」、宽度不被内容撑开（§5.3）；不保留路径就地编辑 | 点击空白进入路径编辑、拖放目标 |
| `FileManagerService` 历史/路径工具（`canBack/canForward`、`applyMovedPath/applyRemovedPath`、`pathIsUnder`、`rewritePathPrefix`、`normalizeInputPath`、`isValidNewName`） | 返回/前进栈、失效路径跳过、改名/移动后按前缀修正当前目录与历史、路径规范化与重名校验 | Feel 历史（≤50）、资料库/播放目录归属判定（§7）、改名校验 | 快速访问/侧栏/常用目录 |
| `src/core/FileTransferService.{h,cpp}` | `enqueueMove/enqueueDelete(sources,false)/enqueueRename`（`IFileOperation` + `FOF_ALLOWUNDO|FOFX_RECYCLEONDELETE`，跨盘移动、进度、失败原因）；纯函数 `duplicateName/keepBothName`（同名 `name (2).ext`）、`isDescendantOrSelf`、`classifyConflict`、`unlockHintFor` | 移入/删除/重命名直接走该服务，不自己写 `SHFileOperationW`：移入前用 `duplicateName` 预算目标名、同目录跳过、`isDescendantOrSelf` 禁止移入自身/子孙；重命名冲突在 UI 拒绝；任务完成信号里迁移 `feel.db` 四表并释放/重开当前媒体句柄 | 冲突/错误弹窗（Feel 按 §5.3 自动改名或拒绝）、传输窗 UI、撤销栈（Feel 不恢复撤销） |
| `FileWindow.qml` 涂抹选择（`rowIndexAt`/`nearestRowAt`/`rowsIntersectingMarquee` + 边缘自动滚动定时器） | 网格坐标 ↔ 行号换算、一维区间选择、滚动边缘自动推进 | 选择模式的涂抹多选（锚点已选=取消笔，否则加选笔，回拖缩回） | 矩形框选、Ctrl 涂抹 |
| `FileMenu.qml`/`ContextMenuHost` 样式 | Tender 右键菜单外观与定位 | 资料库卡片/空白处右键菜单（打开/移入/重命名/删除；文件夹：重命名/删除） | Shell 上下文菜单枚举（`FileContextMenuClient`） |

明确不取：Shell 图标提取与 `FileIconTheme` 类型图标、回收站视图、快速访问/侧栏、剪贴板/拖拽/新建文件夹/管理员运行、Ctrl+Z 撤销（Feel 已删）。

### 5.4 设置页（保留全部项，跟 Tender 风格）

播放：跳转步长（1–30）、音量步长（1–25）、默认播放模式。界面：不提供主题开关（跟随系统，显示只读状态即可）。资料库：图片搜索（OCR）开关。文件：直接删除开关。日志：打开日志文件 / 打开日志目录。

### 5.5 帮助页

- 分组快捷键表，从动作注册表动态渲染键帽（含鼠标操作说明、使用要点、已知限制）。
- 键帽可点击改绑：点键帽进入捕获 → 按新键提交；Esc/失焦/只按修饰键取消；冲突提示并保持捕获（两个都有状态互斥条件的动作不判冲突）；成功后更新 `feel.shortcuts`、全部 tooltip、帮助页；无「恢复默认」入口（重按默认键即恢复）。
- 已知限制如实写：由 §6/§11 最终结论决定（如硬件解码缺失、OCR 仅印刷体等）。

### 5.6 快捷键（全部保留，默认键位与 Feel 相同）

全局：`Ctrl+O` 打开文件、`Ctrl+Shift+O` 打开文件夹、`Ctrl+1/2/3/4` 播放/资料库/设置/帮助、`Ctrl+T` 不保留（主题跟随系统，见 §3）、`F` 全屏、`Esc` 退出全屏/关浮层。
播放：`Space` 播放/暂停、`←/→` 视频快退/进（非视频上/下一个）、`Ctrl+←/→` 上/下一个、`↑/↓` 音量、`M` 模式、`[`/`]` 倍速、`E` 收藏、`B` 书签、`I` 抽屉、`Del` 删除、`Ctrl+L/R` 旋转、`=`/`-` 缩放、`Ctrl+0` 重置缩放。
资料库：`F5` 刷新 + 强制 OCR、`Alt+←/→` 返回/前进、`F7` 移入、`Ctrl+F` 搜索、`Enter` 打开选中、`Ctrl+A` 全选、`F2` 改名、`Del` 删除、选择模式按钮。
- 动作注册表语义同 Feel：`enabled_when`（拦触发）与 `active_when`（禁 QShortcut，避免同键歧义）；长按 `←/→` 用独立 key handler；改绑冲突判定；`shortcuts()` 去重。
- QML 全局快捷键需要 `ShortcutOverride` 让位给输入框/浮层（Esc、F2 等）。

### 5.7 OCR

- 引擎：复用 `src/core/OcrService`（Windows.Media.Ocr，`zh-Hans-CN` → 用户语言 → `en-US`）；必须能在后台线程跑，不阻塞 UI。
- 调度：资料库目录/媒体集合变化去重签名；只处理图片；单 worker 串行，代次取消旧任务；F5 强制清缓存重跑；结果写 `ocr_cache(path, mtime_ns, size, text, updated_at)`，校验 mtime+size。
- 失败缓存空文本并记日志；OCR 关闭时不跑、搜索框隐藏、`Ctrl+F` 禁用。
- 若实测 WinRT OCR 中文识别质量不可接受（§11 风险）：保留 `OcrService` 接口可替换为 RapidOCR 子进程，但不得把 Python 带入 Tender 主进程；本 spec 默认 WinRT。

### 5.8 2026-12-24 用户反馈修订（下一轮必须完成，优先级高于 §3 其它缺口）

以下条目**覆盖前文冲突描述**，下一轮按序优先完成并逐个真机验收：

1. **列表循环切下一个视频卡死（最高优先）**：`list` 模式自动/手动切到下一条视频直接卡死；排查 `FeelMediaEngine` 关闭旧源/打开新源与 Media Foundation 事件队列/帧泵线程死锁、`openIndex` 同步等待、`Shutdown` 阻塞等；要求连续切换 10+ 视频（不同容器/分辨率）不卡。
2. **文件信息 tab 点击卡死**（IMG11）：抽屉「文件信息」目前未真正可用/同步阻塞；异步获取文件名/路径/大小/类型/时间/分辨率/时长，不得阻塞主线程；切换文件/关闭抽屉能取消请求。
3. **抽屉滚动事件穿透**（IMG24）：播放列表/书签/文件信息抽屉内滚轮必须被抽屉消费，不得滚动或缩放背后播放页/图片（`wheel.accepted=true` 或拦截层）。
4. **返回/前进箭头改为「上一页 / 下一页」**（IMG13/14；资料库与播放页都改）：箭头表示浏览页历史（上一页/下一页），不是上一级目录、不是目录访问历史；tooltip、`Alt+←/→`、按钮与 `playToolbar` 两箭头统一；两个页面共用一致的页面历史语义（切目录/打开文件/切页如何入栈需实现时定清并真机验证）。
5. **重命名溢出 + 点空白不退出**（IMG15）：超长文件名在卡片内联输入框与标题输入框内裁剪/横向滚动，不得越出圆角边框绘制；点击输入框外任意空白（网格空白、其他卡片、header 空白）必须取消重命名（需实测 overlay 命中与事件传播，当前用户反馈仍不返回）。
6. **卡片文件名溢出**（IMG17）：长文件名不得溢出卡片/圆角/边界（含 hover、选中态）；省略号或裁剪。
7. **悬停 tooltip 出界/溢出**（IMG18/21/22）：资料库返回/前进 tooltip、书签按钮悬停、底部媒体控制条整行 tooltip、图片工具栏返回/前进 tooltip 统一按窗口边界 clamp 或改上方显示，不裁切、不挡相邻控件。
8. **大目录返回加载慢**：参考旧 Feel 的优化（worker 扫描 + requestId 丢弃过期结果、GridView 虚拟化、一次性灌 model、缩略图/OCR 异步增量、不在 UI 线程做 IO/stat）；1200+ 项目录返回不得冻结/白屏。
9. **播放模式/倍速改上弹列表**（IMG19/20）：`单曲`/`1.0×` 点击不再循环切换，弹出列表选中（倍速不支持的档位禁用）；`M`/`[`/`]` 快捷键保留。
10. **音量图标滚轮直接调音量**（IMG23）：鼠标悬停音量图标时滚轮直接 ±`volumeStepPct` 并显示 OSD；调音量解除静音。
11. **全屏退出不只 Esc**（IMG12）：全屏下提供可见/可发现的退出方式（鼠标移入边缘显示退出按钮、双击、F 切换等，至少一种），Esc 保留。
12. **Toast 上移**（IMG16）：收藏等 toast 再上移一点，不与底部 `1 / 1259` 等文本重叠。
13. **Tender 待机（已完成，2026-12-23 晚）**：Windows 旧屏保 `scrnsave.scr`（180s 黑屏、鼠标不恢复）关闭并由 Tender `StandbyWindow` 接管：闲置 180s 自动进入（全屏/录屏/锁定/Away 跳过）、`Win+Shift+L` 或托盘「进入待机」手动进入、鼠标移动/点击/任意键/热键退出；详见 `docs/HANDOFF-FEEL.md` §1-A。
14. **临时测试入口**：打开 Feel 的临时全局热键改为 **`Win+F`**（原 `Win+Shift+F`；仅测试用，后续移除）。

## 6. 媒体后端（M0 必须先验证）

### 6.1 现状约束

- Qt 6.8.3 未安装 Qt6Multimedia；Tender 已链接 `mfplat mf mfuuid mfreadwrite mfmediaengine?`（需补 `mfmediaengine` 与 `mf` 运行时）、`avrt mmdevapi d3d11 dxgi dcomp opencv_world4100`。
- 无任何现成播放/渲染代码；`ScreenRecorder` 已有 MF SinkWriter 与 WASAPI capture 可参考；`FileManagerService` 已有 Shell 缩略图；`OcrService` 已有 WinRT OCR。

### 6.2 选定路线（M0 用探针验证后再动 UI）

- **音视频播放：Media Foundation Media Engine（`IMFMediaEngine` + `IMFMediaEngineEx`）**，采用 frame-server 模式（不创建内部 HWND）→ `TransferVideoFrame` 取帧到 D3D11/D3D9 表面或 CPU 位图 → 由 `QQuickItem`（`QQuickPaintedItem` 或 RHI 纹理）渲染；音频由 Media Engine 通过默认音频端点播放。
  - 需要能力：加载本地文件、play/pause、`SetCurrentTime` seek、`SetPlaybackRate`（0.5–2.0）、音量、静音、duration/currentTime、结束事件、buffering/stalled 状态。
  - 若 `SetPlaybackRate` 或 frame-server 模式不可用/不稳定：降级方案 B = `IMFSourceReader` 视频解码 + `QQuickItem` 渲染，音频 = `IMFSourceReader` 解码 PCM + WASAPI render（需自做音画同步与变速重采样，工期与风险显著更高，必须在 M0 评审后才可切换）。
  - 若 Media Engine 不可用：方案 C = OpenCV `cv::VideoCapture`（仅视频帧）+ WASAPI 解码音频（受限），只作为最后兜底。
- **图片**：`QImageReader`（Qt 插件）+ WIC 兜底 AVIF；动图用 QML `AnimatedImage`/GIF 解码；解码在 worker 线程，结果 QImage 回主线程。
- **缩略图**：图片用 QImageReader/WIC；视频首帧用 OpenCV `cv::VideoCapture`（MSMF/FFmpeg 后端探本地文件）或 MF SourceReader；音频用内置图标；全部在 worker 线程，缓存见 §4.1。
- **悬停预览帧**：OpenCV `cv::VideoCapture` 跳转到目标时间取帧（与 Feel `FrameGrabber` 语义一致），worker 线程 + 70ms 防抖 + 丢弃过期请求。
- **音频/视频文件句柄**：切源、删除、改名、移入前必须停止并释放 source（Windows 文件句柄占用会导致 rename/delete 失败）；释放后回滚重开路径按 §5.2。

### 6.3 播放语义对齐

- 单曲结束复位：不做 `seek(0)` 后立即 play；`once` 模式重载暂停在 0，并显示首帧快照，直到用户播放。视频首帧在暂停态要主动取一帧显示（不能用引擎默认黑帧）。
- seek 防回弹、click/dblclick 延迟、长按变速、结束事件分发由 `FeelMediaEngine` 统一发出信号（`positionChanged/durationChanged/stateChanged/ended/error`），QML 只绑定状态与命令，不在 QML 做计时器竞态逻辑。
- 视频输出只对 video 类型挂载；切到音频/图片释放视频输出。

### 6.4 M0 实测结论（2026-12-23，`--feel-probe`，本机 Win11 26300 / Qt 6.8.3）

样本：mp4（H.264+AAC 640×360/30fps）、mkv（H.264+AAC 25fps）、mp3、flac，各 6–8s；默认输出设备 `Speaker (Realtek(R) Audio)`。探针：`Tender.exe --feel-probe <out.json> <media...>`（`src/core/FeelProbe.cpp`），帧 PNG 落 `<out 同目录>/feel-probe-frames/`。

判定：**路线 A（IMFMediaEngine frame-server + `MF_MEDIA_ENGINE_DXGI_MANAGER` + D3D11 BGRA 纹理 + `TransferVideoFrame`）成立**，四类样本全项通过（`ok:true`），但引擎封装必须内置以下规则：

1. **必须泵帧**：frame-server 模式下不轮询 `OnVideoStreamTick` + `TransferVideoFrame`，视频文件的 `currentTime` 不前进（Play 后恒 0、ended 永不触发）。按 ~30fps 泵帧时 mp4 实测 29 帧/秒、mkv 24 帧/秒，时间正常推进。音频（mp3/flac）不依赖泵帧。封装需要自带帧时钟（QTimer/QQuickItem 帧循环）；只在视频类型挂载输出。
2. **首帧要等事件**：`MF_MEDIA_ENGINE_EVENT_FIRSTFRAMEREADY`(1009) 到达前 `TransferVideoFrame` 成功但返回黑帧；等该事件后再取，PNG 正确（方向正常、非黑）。换文件/`once` 复位用「`SetCurrentTime(0)` + 持续泵帧直到位置归零 + 取帧」。
3. **暂停态 seek 可能停滞**：暂停时 `SetCurrentTime` 在帧服务管线排空后可能要到 Play 才完成（实测等 2s 位置仍为旧值）；播放中 seek 稳定准确（目标 4.012 → 4.012，静置无漂移）。需要精确暂停 seek 时先 Play 再 seek，或 seek 后泵帧等待 `!IsSeeking() && |pos-target|<0.3`。
4. **倍速有 ~0.6–0.8s settle**：`SetPlaybackRate` 返回 S_OK、`GetPlaybackRate` 立即回报新值，但真正生效前会缓冲/停顿约 700ms（mp4/mkv/mp3 实测 settle 686–809ms；生效后 2.0x/0.5x 实测 1.998–2.009 / 0.499–0.508）。改倍速后立即测速会得到假值；UI 进度条/时间要接受这段过渡。`SetDefaultPlaybackRate` 一并设置（无副作用）。
5. **倍数支持按文件查询**：`IMFMediaEngineEx::IsPlaybackRateSupported(rate)`。FLAC 仅支持 0.5/0.75，**1.25/1.5/2.0 返回 FALSE**；此时 `SetPlaybackRate(2.0)` 仍返回 S_OK 且 `GetPlaybackRate()` 谎报 2.0，实际仍以 1.0x 播放。mp4/mkv/mp3 全档支持。⇒ 倍速菜单按 `IsPlaybackRateSupported` 禁用不支持的档位；**音频 >1x 全格式 parity 尚未闭合**（见 §10）。
6. **结束语义**：ENDED 触发时 `GetCurrentTime()==duration`，但 `IsPaused()` 仍为 false；封装需在 ended 分支主动 Pause，`once` 回 0、泵帧取首帧显示。
7. **音量/静音**：`SetVolume(0.3)` 读回 0.3、`SetMuted(true/false)` 读回一致，均有 VOLUMECHANGE 事件。音频输出设备存在；"能听到声音"需人工试听确认（探针只证明路由与状态）。
8. **句柄释放**：`Shutdown()` + 释放引擎后，四个样本的临时副本 `QFile::rename` 全部成功（删除/改名/移入前置条件满足）。
9. 未覆盖但按 §5.1 需补测的容器/编码：avi/mov/wmv/flv/webm/m4v/mpg/ts、无音轨视频、4K、中文/空格路径，以及 `IsPlaybackRateSupported` 在这些样本上的档位。若某容器依赖系统解码器缺失，OpenCV 首帧/缩略图仍可兜底但播放不可用，需在帮助页已知限制中列出。

预期缺口（需评审）：若必须让 FLAC 也支持 >1x，需要音频走 `IMFSourceReader` 解码 PCM + WASAPI 渲染/重采样（spec §6.2 方案 B 的音频半边），或接受音频 >1x 限制并在菜单中禁用。

## 7. 状态归属与不应复发的坑

- 资料库目录权威在 `FeelLibrary`（对应 Feel `ShelfPage._folder`）；播放队列变化不得改它。
- 目录刷新/排序/改名/删除/移入后的刷新按「归属」决定：资料库父目录命中 → 重扫资料库；播放目录命中 → 重同步队列；两者都不得触发双重建卡。
- 不做：撤销/重做（Feel 已删）、拖拽移入（Feel 三轮后已移除，不要再实现）。
- 卡片列表/模型更新必须避免临时顶层窗口与 QML 布局抖动（列表数据用 `ListModel`/`QVariantList` + 批量 begin/end 更新，虚拟化或分块构建）。
- 文本输入浮层（书名/书签/搜索）的 Esc 优先于页面回退/全屏退出；改绑捕获态吞掉所有快捷键。
- 不允许在主线程做同步大图解码、视频 seek、OCR、目录大扫描；全部 worker 线程 + 代次取消。

## 8. 实施分期与验收（全功能，不是削减版）

### M0 后端验证（1 个 spike，半天）
- 探针 `--feel-probe`：加载本机 mp4/mkv/mp3/flac，验证 Media Engine 播放、seek、倍速 0.5/2.0、音量/静音、结束事件、首帧暂停显示；取帧转 QImage/QQuickItem 显示。
- 验收：音频出声；视频画面正确（非黑屏/非倒置）；seek 后位置稳定；倍速可用；文件释放后 rename 成功；Tender 冷启动耗时无回退。
- 输出结论写入本 spec §6 或新增 `docs/HANDOFF-FEEL.md`。

### M1 页面骨架 + 图片
- `FeelPage` 四区导航、主题跟随、打开文件/目录、图片查看、缩放/平移/旋转/全屏、播放列表基础、快捷键框架（§5.6 全表，先接已实现动作）。

### M2 资料库 + 文件操作
- 扫描/排序/筛选/搜索（先文件名+目录名）、面包屑/历史、网格卡片、文件夹卡、收藏、选择模式、改名/删除/移入/回收站、空态、设置页与 `feel.*` 配置、`feel.db`。

### M3 音视频
- 接入 M0 媒体后端：播放控制、进度条/悬停预览、倍速/播放模式、音量 OSD/静音/滚轮、书签、抽屉三 tab、结束复位、长按变速、点击/双击/拖拽阈值。

### M4 OCR + 帮助/改绑 + 细节 parity
- OCR 调度与缓存、搜索并入 OCR 文本、F5 强制；帮助页、键帽改绑、冲突判定、全部 tooltip 刷新；日志；CLI/单实例 `feel-open:` 消息/现有打开方式接入；所有 §5 条目逐项勾完。

### M5 验收与切换
- 单测（scanner/queue/store/filemove/actions/快捷键冲突/设置持久化/OCR 缓存），CLI 探针，`--show-page feel` + `--grab-window feelWindow`/隔离配置截图验收；完整回归清单；README/帮助更新；不删 Feel 独立项目。现有「打开方式」选中 `Tender.exe` 打开媒体文件的链路作为验收项（无注册表改动）。
- 进度台账与下一步顺序：见 `docs/HANDOFF-FEEL.md`（§0 仓库状态 / §2 未做清单 / §5 验证顺序）。

## 9. 验收清单（必须全绿）

- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests`；`ctest --preset windows-msvc-release --output-on-failure` 2/2。
- 新增单测通过；UI 截图与交互探针通过（隔离 `TENDER_CONFIG_DIR` 与 `LOCALAPPDATA`，不写真实配置）。
- 旧 Feel 数据导入：构造 `feel.db` 样本，验证收藏/书签/旋转/OCR 四表导入、改名迁移、只读源库。
- 媒体矩阵：§5.1 每类至少 1 个样本（含中文路径、带空格路径、大图、GIF、AVIF、4K 视频、无音轨视频、纯音频），打开/切换/seek/倍速/结束/删除/改名无句柄错误。
- 性能：`openPage("feel")` <150ms；打开 1200 项目录不冻结 UI；图片首帧 <300ms（常规尺寸）；Tender 冷启动无可见回退。
- 全功能 parity 表（§5.1–§5.7 每条）逐项打勾；缺项不算完成。

## 10. 风险与待决

1. **Media Engine 能力**（最高风险）：frame-server 取帧、变速、seek 精度、MKV/FLV 支持依赖系统解码器（Windows 自带 H.264/AAC/MP3/FLAC 等，部分容器/编码需系统扩展）。M0 已用 mp4/mkv/mp3/flac 实测通过（§6.4）；剩余缺口 = FLAC 1.25/1.5/2.0 不被 `IsPlaybackRateSupported` 支持（需决定做音频重采样备选或禁用档位），以及 §6.4-9 列出的其它容器/4K/无音轨补测。
2. **AVIF**：依赖系统 WIC AVIF 扩展；没有时明确提示不支持（与 Feel 曾依赖 Pillow 的差异需写入帮助/已知限制）。
3. **OCR 质量**：WinRT OCR 中文精度可能低于 RapidOCR；若验收样本不达标，按 §5.7 的替换接口评估子进程方案，需单独确认，不把 Python 塞回主进程。
4. **打开方式接入**：不写注册表、不改 Windows 默认应用。`openWith` 传过来的位置参数与 `--feel-open` 共用同一解析入口（第一个存在的路径，跳过 `-*` 参数，去引号）；`Tender.exe` 作为 exe 被选中时避免与自身单实例握手竞态（探测连接 200ms 失败才 listen，转发 `feel-open:<path>\n`）。
5. **主题跟随**：Tender 现有 5s 轮询切系统主题；播放中主题切换若出现渲染刷新问题，按 Tender 现有 `applyTheme` 约束处理，不另建主题刷新路径。
6. **体验差异**：QML 不是 qfluentwidgets，交互布局用 Tender 设计系统重排；功能语义与快捷键保持一致即可，不追求像素级复制。
