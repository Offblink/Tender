# Tender 文件管理器 / 资源管理器入口接管 · SPEC（修订版 2026-12-18）

- 状态：**按用户 2026-12-18 晚反馈重写的意图基线**（代码暂停，等本 spec 确认后再改）
- 范围：自绘 QML 卡片式文件窗口 + 入口重定向 + 窗口内右键菜单 + 框选 + 属性窗口接管
- 硬前提：**零 HKLM、零管理员、零注入、不改系统文件；更新不被刷**
- 风格：当前 M3 Expressive 深浅主题；**所有图标由 Tender 自绘，禁止复用任何 Windows / Shell 图标**。

---

## 0. 意图基线（用户原话整理，逐条不可偏离）

| # | 用户反馈 | 修订后的口径 |
|---|---|---|
| 1 | 「方角边框」 | 文件窗口必须是**真圆角 M3 窗口**：无方角外框、无 1px 方形描边；透明外角 + DWM 圆角偏好（`DWMWA_WINDOW_CORNER_PREFERENCE=ROUND`）或等效圆角裁切；最大化时方可方角。标题栏/内容面板沿用 `Expressive` 圆角 token。 |
| 2 | 「还在复用 Windows 的图标（都说了不允许有）」 | **文件窗口、侧栏、标题栏、回收站、桌面图标层一律不许出现 Shell/Win 图标**（包括 exe 图标、Windows 驱动器图标、Shell 文件类型图标）。所有图标由 Tender 自绘（`FileGlyph.qml` / 公共 glyph 组件，Canvas 矢量，M3 几何，主题色自适应）。 |
| 3 | 「文件和文件夹连图标的没有」 | 卡片视图里**每个文件/文件夹卡片必须有清晰的自绘图标**（文件夹 glyph、按类别的文件类型 glyph），不能丢图、不能白板（当前实现的 `FileIcon` 内联组件 `iconKey: iconKey` 自绑定导致空图标，重做时修复）。 |
| 4 | 「压缩去掉」 | 右键菜单与代码中**删除「压缩为 ZIP」**（及任何 tar 压缩实现），不是隐藏。 |
| 5 | 「菜单的渐显呢？」 | 右键菜单必须有 **M3 Expressive 入场渐显**（opacity 0→1 + 轻微 scale 0.96→1 / 位移 4–8px，150–200ms，自点击位置展开；关闭淡出；`reducedMotion` → 1ms）。 |
| 6 | 「回收站顶部特有的清空呢」 | 进入回收站视图时，**顶部工具栏常驻「清空回收站」按钮**（错误色风格，二次确认 `Dialog`），不藏在右键菜单里；回收站为空时禁用。 |
| 7 | 「原位置是什么鬼？」 | 回收站视图**不显示「原位置」列/字段**（数据层可留但不展示；卡片只显示名称，可附删除日期小字）。移除表头与详情中的原位置列。 |
| 8 | 「排序作为单独的下拉列表显示在顶部」 | 工具栏放**独立排序下拉**（当前项 + 菜单）：名称 / 类型 / 大小 / 修改时间 / 创建时间 + 升序/降序切换（或下拉内两个方向项）；持久化 `fileManager.sortKey` / `sortOrder`。**不做列头排序，不做表格列头**。 |
| 9 | 「真正在视图上，效仿启动页的应用卡片的」 | 主视图 = **卡片网格（Tile/Card Grid）**，视觉与交互对齐 `StartScreen.qml` 的应用卡片（可参考 Feel 资料库卡片墙但更简化）：自适应列宽网格、卡片圆角底色、自绘图标居中/上部、底部名称两行省略、悬停/按压/选中态、按 M3 Expressive 弹簧动效；**彻底废弃详细信息表格列**（不保留「名称/修改日期/创建时间/类型/大小」表头行）。排序只决定卡片顺序。 |
| 10 | 「接管属性窗口」 | 新增下一步任务：**Tender 自绘属性窗口**替代 Shell 属性对话框（详见 §4.6 / M-P）。 |
| 11 | 「窗口又没有渐显渐隐（资源管理器的）」 | FileWindow 的显示/隐藏必须有 **Tender 风格渐显渐隐**：打开淡入（+轻微 scale/位移，沿用 `Expressive` 弹簧/曲线），关闭先播退出动画再 hide（`ShellController::closeFileWindow` 不再瞬隐），`reducedMotion` → 1ms；与 StartScreen/PageWindow 过渡同一手感；Timing 见 §4.1。 |
| 12 | 「快捷键复制、粘贴、剪切和删除必须做」 | **`Ctrl+C` / `Ctrl+X` / `Ctrl+V` / `Delete`（+ `Shift+Delete` 永久删除）为必做项，提升到 R0 与视觉返工同批交付**，不得推迟/省略；卡片选中态、菜单、剪贴板（`CF_HDROP` + `Preferred DropEffect`）、`IFileOperation`、回收站语义、占用失败弹 Unlock 全部打通；重命名/地址栏编辑/菜单打开时不误触发。 |
| 13 | 「左边快速访问的排序（磁吸排序，老一套）」 | 侧栏**快速访问**支持按住拖动重排（磁吸让位/吸附，复用 Tender 任务栏·Start 卡片·托盘图标重排的同一套「老一套」动效与算法），顺序持久化到 `fileManager.quickAccess`，松手即写回并刷新；同步拖动中不触发点击；具体见 §4.1.1。 |
| 14 | 「原则：tender 风格，不要割裂」 | **全局风格一致性 = 硬约束**：文件窗口/卡片/图标/菜单/排序下拉/对话框/属性窗口/桌面层必须长在 Tender 既有设计系统上（`Expressive.qml` token、既有 `Button/Toggle/Dialog/InputField/ScrollBar/TenderGlyph` 组件、StartScreen/Taskbar 同一动效曲线与弹簧），禁止系统/Qt 默认皮肤、禁止 Explorer/Windows 观感、禁止一次性临时样式。验收做「与 StartScreen/任务栏并排截图」检查同一应用感。见 §1.3。 |

之前已拍板、继续有效的决定：

- 文件视图是**自绘 QML**（不是 `IExplorerBrowser` 宿主）；不注入 explorer。
- 接管边界 = **入口重定向**：Win+E + HKCU 文件夹动词 + `CabinetWClass` watcher → Tender FileWindow；explorer 后台继续跑。
- 原生 Explorer 不加新右键项；既有 Unlock 原生开关保持开启（不动）。
- **Unlock 常驻**：Tender 自绘右键菜单恒有「解锁文件…」（不读 `unlock.contextMenu`）；目标被占用/操作因占用失败（32/33/5 且确认占用）自动弹 `UnlockWindow`。
- **回收站纳入接管**：Tender 自己的回收站视图（内部地址 `shell:RecycleBinFolder`），watcher 遇到回收站窗口也重定向进来。
- Tender 更新：exe 固定路径原地覆盖 `%LOCALAPPDATA%\Programs\Tender\Tender.exe`，配置/备份在 `%APPDATA%\Tender`，启动 reconcile。
- 快捷方式：双击打开；慢双击重命名（单击图标 → 停顿 → 再单击底部名称）；拖放响应（移动/复制/拖入回收站）。
- 桌面图标层（D1–D4）见 `docs/SPEC-DESKTOP-ICONS.md`，同样**零 Windows 图标**。

---

## 1. 目标与非目标

### 1.1 目标

1. `Win+E` / 双击文件夹 / 其它程序打开文件夹 → 进 Tender FileWindow（`--open-folder`）。
2. 文件窗口：**卡片网格**展示当前目录的文件/文件夹；顶部导航（后退/前进/向上）、面包屑地址栏（`>` 分隔，每段可点、超宽左 `…`）、**排序下拉**、刷新、回收站清空按钮（仅回收站）；侧栏 快速访问 / 经常访问 / 此电脑+回收站；状态栏（项目数/选中数）。
3. **全套自绘图标**：文件夹、文件类型、驱动器、回收站、标题栏 Tender 标识、快速访问（桌面/下载/图片/视频 四个专属图标为后话，先要求全部自绘不借用系统图标）。
4. 窗口内右键菜单（自绘 M3，带渐显）+ 运行时枚举系统/第三方 `IContextMenu`（M2 helper 子进程）+ Tender 常驻项（Unlock、管理员运行、置顶启动页、固定任务栏、固定快速访问、打开文件所在位置、复制路径、属性、新建目录、在终端中打开；**无压缩**）。
5. 框选（marquee）、慢双击重命名、F2 重命名、删除/重命名/新建/复制/粘贴、拖放（OLE 拖出 + `IDropTarget` 拖入 + 文件夹卡片/侧栏/面包屑/回收站落点，移动/复制语义）。
6. **属性窗口接管（M-P）**：Tender 自绘属性窗口，作为文件/文件夹/快捷方式（后续驱动器/回收站项）属性入口，不调用系统属性对话框。
7. 更新免疫：零 HKLM/管理员/注入/系统文件改动；被重置自动修复；还原路径可靠。

### 1.3 设计纪律：Tender 风格一致性（用户原则，不可协商）

> 用户原话：「记住一点原则：tender 风格，不要给我割裂的感受」。

- **唯一设计系统**：颜色/圆角/字体/排版/间距全部取 `qml/Expressive.qml`（及 `Metro.qml` 仍在用的 token）与 `App.accentColor/onAccentColor/darkTheme/reducedMotion`；不允许在 FileWindow/PropertyWindow/DesktopLayer 里写死颜色/圆角/阴影/渐变。
- **复用组件**：按钮用 `components/Button.qml`、开关 `Toggle.qml`、对话框 `Dialog.qml`、输入 `InputField.qml`、搜索 `SearchBox.qml`、滚动条 `ScrollBar.qml`、图标 `TenderGlyph.qml`/`FileGlyph.qml`；新增 `FileMenu.qml`/`FileCard.qml`/`PropertyWindow.qml` 必须仿照 StartScreen/Taskbar/UnlockWindow 的结构、圆角、悬停/按压态和动效。
- **动效同一套**：时长/曲线/弹簧取 `Expressive`（`motionExpressiveFastEffects 150`、`FastSpatial 350`、`DefaultSpatial 500`、`OutBack overshoot 1.04` 等，`reducedMotion → 1ms`）；窗口渐显渐隐、菜单渐显、卡片按压/拖动重排、侧栏磁吸排序、目录切换动画全部沿用 StartScreen/Taskbar 已确立的同一手感，不各写一套。
- **反割裂**：不做「嵌在 Tender 里的 Windows Explorer」：不使用 Windows 图标、不模仿 Explorer 工具栏/表头/右键菜单、不弹系统属性/系统菜单默认皮肤；所有 Tender 自有窗口（FileWindow/PropertyWindow/Unlock/Start/Page）看起来是同一个产品或同一套组件库出来的。
- **验收**：关键界面与 StartScreen/Taskbar 并排截图对照；出现两套字体/圆角/动效/配色即判不通过。

### 1.2 非目标

- 替换 `explorer.exe` / Winlogon Shell / IFEO / 注入 explorer。
- 往原生 Explorer 菜单加项；不做稀疏 MSIX。
- 桌面图标层实现放 D1–D4（独立 spec），本 spec 只管文件窗口。
- 详细信息列表 / 双栏 / 标签页 / 预览窗格（卡片网格是唯一主视图；后续如要密集列表需用户另行批准）。
- 递归搜索（后续接 Everything）、自带压缩/解压（已明确去掉）。
- 接管所有系统文件对话框（文件打开/保存对话框沿用原生）。

---

## 2. 更新免疫契约（不变）

- 允许的持久状态仅：`HKCU\Software\Classes\Folder\shell\open\command`（仅在 `fileManager.folderHandler=true` 时，含 `DelegateExecute` 遮蔽，见 M4）、既有 `HKCU\...\Run` 自启、既有 Unlock 右键键（不动）。
- 配置/数据全在 `%APPDATA%\Tender`：`config.ini`、`folder-association.json`、窗口几何、quickAccess/frequent/sortKey/sortOrder。
- exe 固定路径原地覆盖更新；启动/设置变更/Windows build 变更/10 分钟只读校验触发 reconcile；`--restore-folder-association` 无条件还原。
- 崩溃/异常退路：`--open-folder` 失败回落 `explorer.exe /select`（退出码 3）；watcher 重定向失败 1s 内恢复 Explorer 窗口；关闭开关完全回到原生。
- 桌面图标层 D1–D4 的生命周期契约见 `docs/SPEC-DESKTOP-ICONS.md` §1。

---

## 3. 架构与落点

| 模块 | 职责 |
|---|---|
| `src/core/FileListModel.{h,cpp}` | 卡片网格数据模型（name/path/isDir/size/sizeText/modified/modifiedText/created/createdText/typeName/iconKind/iconKey/selected/hidden/extension）；选区存 path（不存 delegate）；排序与过滤在 C++。移除/不展示 `originalPath`（数据可保留但不暴露给 UI 列）。 |
| `src/core/FileManagerService.{h,cpp}` | 异步目录枚举（Shell 枚举只用于元数据，**不取 Shell 图标**）、五键排序、历史/面包屑、快速访问/经常访问、回收站视图（`FOLDERID_RecycleBinFolder`，枚举+删除日期，**不显示原位置**）、**SVG/矢量 iconKind 分类**（按扩展名/类型映射到 Tender 自绘 glyph）、上下文菜单项与动作（无压缩）、文件操作（M1）、属性数据采集（M-P） |
| `src/core/FileIconTheme.{h,cpp}` 或等价 | 文件类型 → 自绘 glyph `kind` 的映射表（extension/category → `doc/text/image/video/audio/archive/code/pdf/exe/lnk/generic` 等），纯逻辑可单测；不调用 `SHGetFileInfo`/`SHGetFileInfoW`/`IShellItemImageFactory` 取文件窗口图标。 |
| `qml/components/FileGlyph.qml` | Tender 自绘 glyph 库（Canvas 24×24 设计框、主题色、DPR 适配）：`folder`、`recycle`、`drive`、`tender`（标题栏标识）、文件类型族（`file`、`doc`、`text`、`image`、`video`、`audio`、`archive`、`code`、`pdf`、`exe`、`lnk`…）；后续 `desktop`、`downloads`、`pictures`、`videos` 四个快速访问专属图标。**任何图标不得来自 `image://icon` 的 exe/驱动/扩展名 Shell 提取**。 |
| `qml/FileWindow.qml` | 真圆角窗口框架 + 标题栏（自绘 `tender` 标识，不用 exe 图标）+ 工具栏（导航、面包屑、**排序下拉**、刷新、回收站「清空回收站」）+ 侧栏 + **卡片网格** + 状态栏 + 渐显右键菜单 + 内联重命名 + Dialog |
| `qml/components/FileCard.qml` | 卡片（效仿 StartScreen 应用卡片）：自适应尺寸、自绘图标、名称、悬停/按压/选中、慢双击名称点击区、拖拽/落点高亮；不复用系统控件皮肤 |
| `qml/components/FileSortMenu.qml` | 顶部排序下拉（名称/类型/大小/修改时间/创建时间 + 方向），M3 菜单渐显，与右键菜单共用菜单动效 |
| `qml/components/FileBreadcrumb.qml` | 面包屑 `>` 分隔、每段可点、Flickable 溢出左 `…`、Ctrl+L 编辑地址 |
| `qml/components/FileMenu.qml` | M3 右键菜单（渐显/淡出、分隔线、勾选/禁用、子菜单预留）；供 FileWindow 与桌面层复用 |
| `qml/PropertyWindow.qml` | **属性窗口接管（M-P）**：自绘 M3 属性窗（常规/详细信息/权限或快捷方式信息），替代 Shell 属性对话框 |
| `src/core/FilePropertyService.{h,cpp}` | M-P：采集属性（基础/时间/大小/递归目录大小/属性位/快捷方式目标/驱动器容量/回收站项删除时间等），`--property-probe` 供单测与探针 |
| `src/core/FileContextMenuClient.{h,cpp}` + `ContextMenuHost.cpp` | M2：`Tender.exe --context-menu-host` 子进程（STA COM，`IAutoComplete`… 不，`IContextMenu(2/3)` 枚举 JSON Lines + `TrackPopupMenuEx` 回退），父进程渲染为自绘菜单，崩溃隔离 |
| `src/core/FolderAssociation.{h,cpp}` | M4：HKCU 文件夹动词写入/备份/还原/reconcile + 合并视图校验（可注入 registry 单测） |
| `src/core/FileShellWatcher.{h,cpp}` | M4：`SetWinEventHook` + `CabinetWClass` 识别/路径解析/回收站 `::{645FF040-5081-101B-9F08-00AA002F954E}` 重定向/抑制表/1s 回滚/probe |
| `src/shell/HotkeyState/HotkeyHook` | 已有 Win+E（`KeyE=0x45`，纯 Win+E 才拦）保持 |
| `src/shell/ShellController.{h,cpp}` | 窗口生命周期、second-instance `open-folder:`、自带窗口登记进 WindowTracker、文件窗口隐藏/锁定/关机、Unlock 弹窗、属性窗口打开 |
| `src/core/AppRegistry.{h,cpp}` | 已有 `path:` 合成 appId 与 `launch`；保持，用于非开始菜单 exe/lnk 的置顶启动页/固定任务栏 |

### 3.1 图标系统（全新硬要求）

1. **零 Shell/Win 图标**：文件窗口相关代码不得调用 `SHGetFileInfo`/`SHGetFileInfoW`/`SIIGBF` 提取图标，不得把 exe/驱动器/文件扩展名图标写进 `IconStore` 供 FileWindow 使用；标题栏不再显示 `image://icon/file:tender`（exe 图标），改用 `FileGlyph kind:"tender"`（自绘几何标识）。
2. 自绘 glyph 设计语言：M3 Expressive / Tender 当前主题；Canvas 24×24 设计框居中缩放、DPR-aware、无位图模糊、无阴影/渐变（沿用 token）；双色调（accent + 透明/表面色）表达层级；线宽 1.6–2.0、圆角端头。
3. 必需 glyph 清单（本轮 R0 必须先有）：
   - `folder`（文件夹）、`recycle`（回收站）、`drive`（驱动器，**不得画 Windows 徽标**，用几何磁盘/盘符盒造型）。
   - `tender`（文件窗口标题栏标识）。
   - 文件类型族：`file`（通用）、`doc`（文档）、`text`（文本）、`image`（图片）、`video`（视频）、`audio`（音频）、`archive`（压缩包）、`code`（代码）、`pdf`、`exe`（可执行）、`lnk`（快捷方式）、`folder-link`/其它可按需扩充。
   - 四个快速访问专属图标（`desktop`/`downloads`/`pictures`/`videos`）为**下一步设计**（用户「后话」），在它们完成前快速访问项使用对应文件夹 glyph，但同样不得使用系统图标。
4. 映射：`FileIconTheme::kindFor(name, isDir, ext, isLnk)` 纯函数映射（单测覆盖）；FileCard 用 `FileGlyph { kind: iconKind }` 渲染。
5. **卡片图标必须真实显示**：修复当前 `FileIcon` 内联组件 `iconKey: iconKey` 自绑定导致文件/文件夹无图标的 bug；卡片上必须有图标。

---

## 4. 行为规格

### 4.1 窗口外观（R0）

- 真圆角：外窗口透明背景 + 圆角面板（`Expressive.shapeXl` 或 28px），并设置 DWM 窗口圆角偏好（`DWMWA_WINDOW_CORNER_PREFERENCE = 33, DWMWCP_ROUND = 2`）保证四角无方角白边/黑角；去掉 1px 方形边框（如需分隔用 tonal 背景差/内描边）。
- 标题栏：高 44，左侧 `FileGlyph kind:"tender"`（自绘，18–20px，不再用 exe 图标）+ 标题；拖动移动/双击最大化；最小/最大/关闭按钮自绘；不出现系统图标/方框。
- 顶部工具栏：后退/前进/向上、面包屑（`>`）、**排序下拉**、刷新、回收站视图独有的「清空回收站」按钮（错误色，禁用态当空）。
- 侧栏：快速访问 / 分隔线 / 经常访问 / 分隔线 / 此电脑（驱动器 custom `drive` 图标）+ 回收站（`recycle` glyph）；当前目录高亮 pill。
- 状态栏：`N 项` · `已选 M 项`。
- 外观硬线（用户已指出）：**不允许方角边框**；**不允许任何 Windows 图标**；**菜单必须有渐显**；**回收站顶部有清空**；**没有「原位置」、没有「压缩」**；视图是**启动页应用卡片式卡片网格**。
- 最大化时圆角可归零；`reducedMotion` 下所有动效 → 1ms。
- **窗口渐显渐隐（新增硬要求）**：
  - 打开（Win+E / `--open-folder` / 二级实例转发 / 点击侧栏唤起）：先设 `opacity 0`、`scale 0.97`（或 y+8px），visible 后 250–350ms `Emphasized/Expressive` 曲线到 `opacity 1`、`scale 1`；从托盘/隐藏恢复同样走该入场（可缩短到 ~200ms）。
  - 关闭（关闭按钮 / `Ctrl+W` / `ShellController::closeFileWindow` / 锁屏强制隐藏）：先播退出动画（`opacity 1→0`、`scale 1→0.97`，150–200ms）→ 动画结束才真正 `hide()`、保存几何、`unregisterOwnWindow`；期间忽略重复关闭；再次打开会取消未完成退场并从当前 opacity 反向淡入（Tender 页面过渡同款处理）。
  - 锁屏应用锁覆盖时直接隐藏（不播动画，避免遮挡延迟）；`reducedMotion` → 1ms 直显/直隐。
- **侧栏「快速访问」磁吸排序（新增硬要求，§4.1.1）**：与任务栏窗口按钮/托盘状态图标/Start 卡片使用**同一套**磁吸让位实现与参数，不另写一套。
- 侧栏列表/卡片网格的滚动条统一使用 `components/ScrollBar.qml`，不出现系统滚动条。

### 4.1.1 快速访问磁吸排序（老一套）

- 范围：侧栏「快速访问」区（`fileManager.quickAccess` 列表）；「经常访问」按访问次数自动排序不参与拖拽；拖动只改快速访问顺序，不移动文件。
- 交互（复刻 Tender 已踩定的重排语义，参考 `qml/StartScreen.qml` 顶部卡片拖动、`qml/Taskbar.qml` 托盘/窗口重排、`qml/components/ReorderTileGrid.qml`）：
  - 按下：记录锚点与当前顺序快照，**不立即**改序；位移超过 4–6px 阈值才进入 dragging（避免误触点击导航）；按下时卡片/行轻微抬升（`scale 1.04` 或 tonal 提亮，无阴影）。
  - 拖动：拖拽项跟随指针（或保持行 z 提升），邻位项按目标槽实时让位（`y` 位移动画 180–240ms `OutBack overshoot 1.04`，`reducedMotion` → 1ms）；磁吸目标槽（相邻行中线判定，等价任务栏/Start 的磁吸逻辑）。
  - 松手：吸附到最终槽，写回 `fileManager.quickAccess` 新顺序 → `FileManagerService` rebuild `sidebarModel` 并 emit `locationsChanged`；再次重开应用顺序保持。
  - 取消：Esc / 失焦 / 右键 → 动画回到按下前顺序，不写配置；拖动后松手不触发 `navigate` 点击。
  - 拖动中不重建 model/delegate：按稳定 id（path）更新位置属性，复用老一套的 `ListModel.move`/`displaced` 思路，避免卡顿与丢项。
- 验收：真实鼠标拖动（合成或注入）把第 1 项拖到第 3 项：中间帧采样可见让位动画、松手后 `config.ini` 顺序改变、重开窗口顺序保持；未拖动的单击仍导航；拖动中 Esc 回滚；与右键菜单/悬停不冲突。

### 4.2 卡片网格主视图（R0，替代原详细信息表格）

- **唯一主视图**：卡片网格（`GridLayout`/`ListView` 网格模式 + `Flow` 或自算自适应列数，参考 Feel 资料库 `columns = max(1, (usable + spacing) // (minCardW + spacing))` 并把余数摊到列宽；或 StartScreen 的 `ReorderTileGrid` 风格）。
- 卡片（效仿 StartScreen 应用卡片）：
  - 尺寸：自适应列宽（最小约 112–132 逻辑 px，高度约 132–152）；间距 12；页边距 24。
  - 内容：自绘图标居中（48–56px，`FileGlyph`）；底部名称 2 行内省略（12–14px，居中）；不再显示日期/类型/大小列。
  - 态：默认 `surfaceContainerLow`（或透明 + 悬停 tonal）；悬停 `surfaceContainerHigh`；按压 `scale 0.975`（M3 quick 167ms）；选中 accent 描边/底色 + `selected` 标记；焦点环；隐藏文件降透明度（如显示）。
  - 回收站卡片：名称 + 小字删除日期（`deletedText`）；**不显示原位置**。
- 排序：顶部**下拉列表**（名称/类型/大小/修改时间/创建时间 + 升序/降序方向切换）；选后即时重排并持久化；卡片顺序 = 目录优先（沿用现有规则，可按用户后续要求调整）→ 排序键 → 自然序名称兜底。
- 框选：空白处按住拖动矩形，与卡片矩形相交即选中；Ctrl/Shift 追加；自动/边界滚动；Esc 取消恢复快照；与卡片拖拽分流（卡片上按下=选中/点击/双击/慢双击/拖拽；空白=框选）。
- 键盘（**复制/剪切/粘贴/删除为必做，见下方快捷键表**）：方向键在网格内移动选中（列数由布局决定）、Enter 打开、Backspace/Alt+Up 上级、Alt+Left/Right 历史、F2 重命名、Ctrl+A 全选、Home/End/PgUp/PgDn、直接打字前缀跳转（P1）。

**必做快捷键表（用户点名必须做，不得省略/延后）**

| 快捷键 | 行为 | 说明 |
|---|---|---|
| `Ctrl+C` | 复制选中卡片到系统剪贴板 | `CF_HDROP` + `Preferred DropEffect=COPY`；选中为空时无操作 |
| `Ctrl+X` | 剪切选中卡片 | `CF_HDROP` + `Preferred DropEffect=MOVE`；被剪切项显示剪切态（半透明/标记），粘贴/取消后清除 |
| `Ctrl+V` | 粘贴到当前目录（或右键落点目录） | 读剪贴板 `CF_HDROP`；`IFileOperation::CopyItems/MoveItems`（系统进度/冲突 UI）；完成后刷新并选中新项；占用失败 → 弹 `UnlockWindow`（hint=move）；同盘剪切=移动、复制=复制；重名冲突由系统冲突 UI 处理 |
| `Delete` | 删除选中到回收站 | `IFileOperation::DeleteItems` + `FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE`；按 `fileManager.confirmDelete` 显示 Tender `Dialog` 确认；回收站视图内=永久删除（同样确认）；占用失败 → 弹 `UnlockWindow`（hint=delete） |
| `Shift+Delete` | 永久删除 | 不回收到站；Tender `Dialog` 二次确认（不可恢复提示）；占用失败 → 弹 `UnlockWindow`（hint=delete） |

- 所有快捷键在**地址栏编辑、内联重命名、右键菜单/排序下拉打开、删除确认 Dialog 打开**时不触发（输入法/文本编辑优先；Esc 先关菜单/取消编辑再清选区）。
- 右键菜单与快捷键共用同一套动作函数（`FileManagerService` 操作 API），不写两份逻辑。
- 删除/复制/剪切/粘贴后状态栏与选区正确刷新（粘贴后选新项、剪切后保留源选区直到操作完成、删除后清失效选区）。
- 单测：剪贴板读取/写入（`CF_HDROP` 解析）、快捷键守卫（编辑/菜单/Dialog 打开时禁用）、占用错误分类 → unlock 弹窗信号；真机测试：跨 Explorer 复制粘贴、剪切到另一目录、Delete 进回收站/还原、Shift+Delete、占用文件弹 UnlockWindow。

### 4.3 点击 / 双击 / 慢双击重命名

- **单击**：选中卡片（Ctrl 切换、Shift 连选、空白清空）。
- **双击**：`< QStyleHints::mouseDoubleClickInterval()` 的第二次点击 → 打开：文件夹卡片进入；文件卡片 `ShellExecuteExW` 用系统关联打开（多个选中逐个打开）；回收站卡片按回收站语义（M1/M2 走 shell 动词）。
- **慢双击重命名**（用户明确要求「单击图标——等一下——再单击底部名称」）：
  1. 第一次单击卡片（原未选中）→ 仅选中，记录 item 与时间。
  2. 停顿：间隔 `> mouseDoubleClickInterval()`（默认 ~500ms）且 `≤ 1500ms` 窗口。
  3. 第二次单击**同一卡片的名称文本区域**（不是图标/空白）→ 进入内联重命名：文本框覆盖名称，预选主文件名（不含扩展名），文件夹全名；Enter 提交、Esc 取消、失焦提交（可配置）。
  4. 间隔过短 = 双击打开；间隔 >1.5s 或点其它卡片/空白 = 重新选中；位移 >4px 取消并进入拖拽。
  5. F2 直接进入重命名。
  6. 提交 `IFileOperation::RenameItem`；非法字符/保留名拒绝；占用失败（32/33/5 且确认占用）自动弹 `UnlockWindow`（hint=rename）。
- 回收站卡片不支持重命名（禁用）。

### 4.4 文件操作与拖放（M1）

| 操作 | 口径 |
|---|---|
| 打开 | 文件夹进入；文件 `ShellExecuteExW`；多选逐个打开 |
| 复制/剪切/粘贴 | 系统剪贴板 `CF_HDROP` + `Preferred DropEffect`；`IFileOperation::CopyItems/MoveItems`；完成后刷新并选中落入项 |
| 删除 | `IFileOperation::DeleteItems` + `FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE`（回收站）；`Shift+Delete` 永久删除+确认；`Dialog` 确认；**占用失败自动弹 UnlockWindow(hint=delete)** |
| 重命名 | 慢双击或 F2 → 内联编辑 → `IFileOperation::RenameItem`；占用失败自动弹 UnlockWindow(hint=rename) |
| 新建目录 | `Ctrl+Shift+N` → 创建 `新建文件夹`/`新建文件夹 (2)`… → 选中并进入内联重命名 |
| 属性 | **打开 Tender 自绘 `PropertyWindow`（M-P）**，不调用 Shell 属性对话框 |
| 复制文件地址 | `Ctrl+Shift+C` → 剪贴板完整路径 |
| 解锁文件… | 恒在；点击弹 `UnlockWindow`（扫描并显示占用方） |
| 在资源管理器中显示 | 逃生舱；`explorer.exe /select`，M4 watcher 抑制 |
| 压缩 | **无**（用户要求删除压缩项） |
| 拖出 | 卡片上左键位移 > 4–6px → OLE `IDataObject`（`CF_HDROP` + `Preferred DropEffect`）+ `DoDragDrop`；同卷默认移动/跨卷复制由 Shell 处理 |
| 拖入 | 窗口 `RegisterDragDrop` 实现 `IDropTarget`；接收 `CF_HDROP`+`Preferred DropEffect`；落点：文件夹卡片（移入/复制到该目录）、侧栏 快速访问/经常访问/驱动器/回收站、面包屑路径段、空白=当前目录；同卷移动/跨卷复制；Ctrl 复制、Shift 移动；`IFileOperation` 系统进度/冲突 UI；禁止移进自身/子孙；占用失败弹 UnlockWindow(hint=move)；拖到回收站=回收站删除+确认 |
| 内部拖动 | 卡片拖到文件夹卡片/侧栏/面包屑/回收站；落点高亮（accent 描边）；空白不触发卡片拖动（框选） |

### 4.5 右键菜单（渐显 + 完整项）

- **动画**：打开：`opacity 0→1` + `scale 0.96→1`（`transformOrigin: TopLeft` 近点击点）+ 4–8px 位移，150–200ms `Emphasized` 曲线；关闭：opacity 1→0 100–120ms 后隐藏；嵌套子菜单同规则；`reducedMotion` → 1ms。
- **文件卡片菜单**（Tender 自绘顶项；M2 之后在分隔线后追加系统/第三方 `IContextMenu` 动词树）：
  - 打开
  - exe/lnk：**以管理员方式运行**（勾选，作为该文件的持久属性 `fileManager.adminRun`；勾选后双击/打开也走 runas）、**置顶到启动页**（`start.pinned`，支持 `path:` 合成 appId）、**固定到任务栏**（`taskbar.pinned`）、**设置应用锁**、**打开文件所在的位置**（进入父目录并选中该项）；单次管理员运行**不再放菜单项**，改为 **`Ctrl+Shift`+双击**卡片（`File.runAsAdminOnce`，仅 exe/lnk，不改持久属性；`Ctrl+Shift+Enter` 为键盘等价）
  - 文件夹：**固定到快速访问 / 取消固定**、在终端中打开
  - 通用：**更改图标**（弹系统选择文件窗口，过滤 `*.ico`；覆盖存 `fileManager.customIcons` 的 ico 路径，卡片用 `Image` 显示，失败回落 `FileGlyph`；有覆盖时出现「恢复默认图标」）、**隐藏文件**（勾选，切换 `FILE_ATTRIBUTE_HIDDEN`；隐藏项在设置页「显示隐藏文件」关闭时不列出、开启时半透明显示）、复制文件地址（`Ctrl+Shift+C`）、解锁文件…（常驻，不读 `unlock.contextMenu`）、在资源管理器中显示（逃生舱）；**「属性」菜单项与 `Alt+Enter` 已移除（用户取消 M-P）**
  - **不含压缩项**
  - 回收站卡片：还原、删除（永久）、解锁文件…（按需）、属性
- **空白背景菜单**：
  - 新建目录（`Ctrl+Shift+N`）、在终端中打开（`wt.exe -d`，回落 PowerShell）、刷新（`F5`）、解锁此文件夹…、用资源管理器打开
  - **回收站视图**：顶部按钮之外，背景菜单仍含「清空回收站」（二次确认，`SHEmptyRecycleBinW`）+ 刷新；另保留系统回收站背景动词（M2）
- **回收站顶部按钮**：工具栏在回收站视图显示「清空回收站」→ 确认 Dialog → `SHEmptyRecycleBinW` → 刷新（空时禁用）。
- 菜单键盘：↑↓ 导航、→/← 子菜单、Enter 执行、Esc 关闭；点击外部关闭（点击外部区域不穿透）。
- 规则：M2 后菜单内容运行时枚举 `IContextMenu`（helper 子进程，防第三方扩展带崩 Tender）；枚举失败/owner-draw 回退「更多选项（系统菜单）」。

### 4.6 属性窗口接管（M-P，新增下一步任务）

- **目标**：用户从 Tender 文件窗口「属性」/`Alt+Enter` 打开的是 **Tender 自绘 `PropertyWindow.qml`**，不再调用 `ShellExecuteExW(..., "properties", ...)`，界面与图标全部 M3 Expressive + 自绘 glyph（不出现 Windows 属性对话框/系统图标）。
- 入口：
  - FileWindow 右键菜单「属性」、`Alt+Enter`、工具栏/溢出菜单可选；
  - 桌面图标层（D3）右键「属性」同样打开此窗口；
  - 后续可扩展：点击原生属性窗口时重定向（spike 后再定，不阻塞首版）。
- 窗口形态：`PropertyWindow.qml`（objectName `propertyWindow`，Qt.Tool 无边框圆角置顶？或普通子窗口：与 FileWindow 同一视觉规范，M3 圆角、主题自适应、渐显打开）；Esc/关闭按钮关闭。
- 内容（首版）：
  - 头部：自绘 `FileGlyph`（按类型）+ 文件名（可复制/就地重命名? P1）+ 类型名。
  - 常规：位置路径（可复制）、大小（文件字节/人类可读；文件夹递归大小异步并显示进度/取消）、包含项目数（文件夹）。
  - 时间：创建时间、修改时间、访问时间（来自 Shell/文件系统属性，格式化显示）。
  - 属性：只读 / 隐藏 / 系统 / 存档 开关（可修改时用 `SetFileAttributesW` 或 `IFileOperation`；P1）。
  - 快捷方式（.lnk）：目标路径、参数、起始位置、快捷键（只读取显示，编辑 P1）。
  - 回收站项：删除日期（**不显示原位置**，与用户口径一致）。
  - 驱动器（后续）：卷标/文件系统/总容量/可用空间。
  - 命名操作按钮：重命名（联动内联/对话框）、关闭；其它动作放底部/溢出。
- 数据服务：`FilePropertyService` 提供同步/异步属性采集（`GetFileAttributesExW`、`SHGetFileInfo` 仅属性位不取图标、`GetFileInformationByHandleEx`/`FindFirstFile`、`IShellLinkW` 读 lnk、`GetDiskFreeSpaceExW` 驱动器、回收站删除时间）；**不取系统图标**。
- 验收/CLI：`--property-probe <path> <file.json>` 输出属性 JSON；`--show-property <path>` 打开属性窗；`--grab-window propertyWindow --grab-file <png>`；真实点击「属性」打开截图；快捷方式/文件夹/回收站项/隐藏只读属性覆盖；无系统 Shell 属性对话框弹出。

---

## 5. 配置（`%APPDATA%\Tender\config.ini`）

| key | 默认 | 说明 |
|---|---|---|
| `hotkey.explorer` | `win+e` | `win+e` / `off` |
| `fileManager.folderHandler` | `false` | HKCU 文件夹动词重定向（M4） |
| `fileManager.redirectWindows` | `false` | CabinetWClass watcher（M4） |
| `fileManager.selfHeal` | `true` | 启动/build 变化/定时 reconcile（M4） |
| `fileManager.assocStatus` | `disabled` | `ok`/`repaired`/`disabled`/`failed`/`fallback`（M4） |
| `fileManager.showHidden` | `false` | 显示隐藏文件 |
| `fileManager.sortKey` / `fileManager.sortOrder` | `name` / `asc` | 排序键 `name`/`type`/`size`/`modified`/`created`；`asc`/`desc`（顶部下拉使用） |
| `fileManager.quickAccess` | 桌面/下载/图片/视频 | 侧栏快速访问（真实配置已固定 4 项） |
| `fileManager.frequent` | 空 | 侧栏经常访问 `"<count>\t<path>"`，最多 6 条 |
| `fileManager.lastPath` | 空 | Win+E 打开目录 |
| `fileManager.windowGeometry` | 空 | `x,y,w,h` |
| `fileManager.confirmDelete` | `true` | 删除确认 |
| `fileManager.customIcons` | 空 | 自定义图标覆盖 `"<path>\t<glyphKind>"` |
| `fileManager.adminRun` | 空 | 勾选「以管理员方式运行」的文件路径列表（该文件属性） |
| `env.lastBuild` | 空 | Windows build 变更触发 reconcile |
| `property.showInFileWindow` 等 | — | M-P 先不做配置，默认开 |

（**移除** `fileManager.viewMode`/网格与详细信息切换：卡片网格是唯一视图。）

---

## 6. CLI 验收入口

| 选项 | 说明 |
|---|---|
| `--open-folder <path>` | 转发主实例/打开 FileWindow；无效路径回落 explorer `/select` 退出码 3 |
| `--show-file-window [--file-path <path>]` | 启动显示文件窗口（scratch 截图） |
| `--file-probe <file> [--file-path <path>]` | 目录/回收站枚举 JSON（含 `iconKind`、`created`、`deletedText` 等；不输出原位置给 UI） |
| `--property-probe <path> <file.json>` | M-P 属性 JSON |
| `--show-property <path>` | M-P 显示属性窗口 |
| `--grab-window fileWindow|propertyWindow|unlockWindow ...` | 截图验收 |
| M2/M4 选项 | `--file-context-probe`、`--folder-association-probe`、`--apply/restore-folder-association`、`--redirect-probe`、`--no-folder-redirect`、`--context-menu-host` |

---

## 7. 里程碑（修订顺序；当前代码需先完成 R0 返工）

> 当前已部署代码停在「旧表格版」实现（commit `e588e5c`），只作为可复用底座（枚举/排序/侧栏/回收站/热键/窗口管理/watcher 待做）；UI/图标/菜单必须按本 spec 重做，不做渐进修补。

### R0 · 视觉与交互返工（下一个开发起点，最高优先）
- 落盘：
  - `FileGlyph.qml` 扩充全套 glyph（`folder/recycle/drive/tender/file/doc/text/image/video/audio/archive/code/pdf/exe/lnk`…），全部自绘、主题/DPR 适配；
  - 删除 Titlebar exe 图标、驱动器 Shell 图标、扩展名 Shell 图标路径；`FileIconTheme` 映射（纯函数+单测）；修复文件/文件夹卡片无图标 bug；
  - `FileWindow.qml` 重写为**真圆角窗口** + **卡片网格**（`FileCard`）+ 顶部工具栏**排序下拉**（五键+方向，渐显）+ 面包屑 + 刷新 + 回收站顶部「清空回收站」；去掉表头/列宽/列头排序、去掉「原位置」展示；
  - **FileWindow 打开/关闭渐显渐隐**（Tender 动效；`closeFileWindow` 先播退出动画再 hide/保存几何/注销窗口登记；锁屏直隐；reducedMotion 1ms）；
  - **侧栏快速访问磁吸排序**（复用任务栏/Start 卡片重排语义与参数；持久化 `fileManager.quickAccess` 顺序）；
  - **必做快捷键 `Ctrl+C`/`Ctrl+X`/`Ctrl+V`/`Delete`/`Shift+Delete`**：系统剪贴板 `CF_HDROP`+`Preferred DropEffect` + `IFileOperation` 复制/移动/删除（回收站/永久）+ 确认 Dialog + 占用失败弹 `UnlockWindow` + 编辑/菜单打开时禁用守卫（与 §4.2 快捷键表一致）；
  - 右键菜单去掉「压缩为 ZIP」，加 **渐显/淡出动画**（复用给排序下拉/子菜单）；「属性」入口改为打开 `PropertyWindow` 占位仅限 M-P 未完成前暂不调用 Shell 对话框——R0 阶段可先保留 Tender 内部提示「属性窗口开发中」或直接等待 M-P，**不得调用 Shell 属性**；
  - 保留既有菜单项：exe/lnk 管理员运行/置顶启动页/固定任务栏/打开文件所在位置；文件夹固定快速访问/终端；复制路径；解锁文件常驻；属性；空白新建目录/终端/刷新/解锁/用资源管理器打开。
  - 风格纪律：全部使用 `Expressive.qml` token 与既有组件/动效，不与 StartScreen/Taskbar 割裂。
- 验收：`ctest`（图标映射/排序/模型/剪贴板解析/快捷键守卫/quickAccess 顺序单测）；scratch `--show-file-window --file-path` 截图：圆角无方角边框、全自定义图标（无 Windows 图标）、文件与文件夹都有图标、卡片网格自适应、排序下拉可用、**窗口开/关渐显渐隐（帧采样或时长验证）**、**侧栏快速访问拖动磁吸排序后 config 顺序持久化**、**Ctrl+C/X/V/Delete/Shift+Delete 真机通过（含跨 Explorer 剪贴板、占用文件弹 UnlockWindow）**、菜单渐显、回收站顶部清空按钮、无「原位置」「压缩」；真实配置快速访问 桌面/下载/图片/视频 正确显示且顺序可拖拽保持。

### M1 · 文件操作 + 慢双击重命名 + 拖放 + Unlock 联动
- 落盘：系统剪贴板复制/剪切/粘贴与删除（**R0 已必做**，M1 补右键菜单/拖放入口复用同一动作）、`IFileOperation` 重命名/新建（含内联编辑）、慢双击重命名状态机（单击图标→停顿→单击底部名称）、F2、拖出/拖入 OLE + 卡片/侧栏/面包屑/回收站落点、自身子孙守卫、占用失败自动弹 `UnlockWindow`（delete/rename/move）、回收站还原/永久删除、`ReadDirectoryChangesW` 自动刷新、隐藏文件。
- 验收：见 §4.3/§4.4 全部矩阵（慢双击时间矩阵、拖放移动/复制、占用弹窗、回收站操作）。

### M-P · 属性窗口接管（用户指定的下一步任务）
- 落盘：`FilePropertyService.{h,cpp}`、`qml/PropertyWindow.qml`、菜单/`Alt+Enter` 接线、`--property-probe`/`--show-property`/`--grab-window propertyWindow`；删除「属性」走 Shell 的路径。
- 行为：§4.6 全量字段；文件/文件夹（递归大小异步）/快捷方式/回收站项/隐藏只读属性；不弹系统属性对话框；全部自绘图标与 M3 圆角。
- 验收：上述四类对象属性窗截图；`--property-probe` JSON 断言；快捷方式目标/参数正确；文件夹大小异步可取消；无 Shell 属性窗口出现。

### M2 · 系统/第三方右键菜单（helper 子进程）（已实现 2026-12-19，见 §19）
- 落盘：`ContextMenuHost.cpp`（`--context-menu-host`，STA COM，`IContextMenu(2/3)` 枚举 JSON Lines + `TrackPopupMenuEx` 回退）、`FileContextMenuClient`、`FileMenu.qml` 子菜单/渐显统一；`--file-context-probe`。
- 行为：Tender 顶项之后追加运行时枚举的 Shell 动词树（单/多选/背景；回收站条目还原/删除）；helper 崩溃/超时只关菜单回退原生；菜单动作后刷新。
- 验收：`--file-context-probe` 四组；点击系统动词（属性除外——属性走 M-P）；helper 崩溃不拖垮 Tender；菜单渐显/子菜单截图。

### M3 · 框选（marquee）
- 落盘：卡片网格框选状态机（空白起手、4px 阈值、与卡片矩形相交命中、Ctrl/Shift 追加、自动滚动（若网格滚动）、Esc 恢复快照、与卡片拖动分流）；选区在 model path（已有方法）。
- 验收：单测（矩形相交/快照）+ scratch 真机拖拽（空白拖选、滚出/滚动、Ctrl/Shift、Esc、卡片上起手不框选）。

### M4 · 入口重定向（HKCU 文件夹动词 + watcher + 自愈 UI）
- 前置 spike S1：`HKCR\Folder\shell\open\command` 现有 `DelegateExecute={11dbb47c-a525-400b-9e80-a54615a090c0}`；实测 HKCU 空串遮蔽或 `Directory\shell\open\command`；不可行则 watcher 主路径 + 设置说明（不碰 HKLM）。
- 落盘：`FolderAssociation`（HKCU 写入/备份/还原/reconcile/合并视图校验，可注入 registry 单测）、`FileShellWatcher`（`SetWinEventHook`，`CabinetWClass`，`IShellWindows/IShellBrowser/IFolderView`，回收站 `::{645FF040-5081-101B-9F08-00AA002F954E}` → Tender 回收站视图），Settings 区块（开关/状态/重新应用/恢复），CLI（`--apply-folder-association`/`--restore-folder-association`/`--folder-association-probe`/`--redirect-probe`/`--no-folder-redirect`）。
- 验收：五种入口进 Tender；watcher 重定向（含回收站窗口）无残留/无闪烁、1s 回滚；「用资源管理器打开」不被拦；关闭开关立即恢复原生；还原后注册表==快照。

### M5 · 更新免疫验收 + 收尾
- 安装/更新脚本（固定路径 `%LOCALAPPDATA%\Programs\Tender`，退出→替换→启动）、§2 更新矩阵全跑并留证据（注册表快照、`whoami /groups` 非提权）；`ctest` 全绿；README 更新；scratch 清理。

### 之后：桌面图标层 D1–D4
见 `docs/SPEC-DESKTOP-ICONS.md`（同步遵守**零 Windows 图标**：桌面图标/回收站/系统项全部 `FileGlyph` 自绘；卡片动效对齐 StartScreen；属性入口接 M-P 的 `PropertyWindow`）。

---

## 8. 当前实现差距清单（旧代码 → 本 spec）

| 项 | 旧实现（`e588e5c`） | 本 spec 要求 |
|---|---|---|
| 主视图 | 详细信息表格列 + 表头 | **卡片网格**（StartScreen 应用卡片风格），无表头 |
| 排序 | 列头点击排序 | 顶部独立**排序下拉**（五键+方向） |
| 图标 | 标题栏 exe 图标、驱动器/扩展名用 Shell 图标、列表行图标丢失 | **全部自绘 glyph**；文件与文件夹卡片必须显示图标 |
| 窗口 | 方角外框/1px 边框 | 真圆角窗口、无方角边框 |
| 菜单 | 含「压缩为 ZIP」；瞬时出现 | **删压缩**；**渐显/淡出 + scale/位移**；拆成可复用 `FileMenu.qml` |
| 回收站 | 有「原位置」列；清空藏在右键菜单 | **无原位置**；顶部工具栏「清空回收站」按钮 + 确认；回收站卡片仅名称（+删除日期小字） |
| 属性 | `ShellExecuteExW verb=properties` | **Tender `PropertyWindow`**（M-P） |
| 慢双击重命名/拖放 | 未实现 | M1 实现（单击图标→停顿→单击底部名称；OLE 拖入拖出移动/复制） |
| 框选/系统菜单/HKCU watcher | 未实现 | M3/M2/M4 |

---

## 9. 风险与待验证

| ID | 风险 | 应对/判据 |
|---|---|---|
| S1 | 26H2 `Folder\shell\open` 的 `DelegateExecute` 无法用 HKCU 遮蔽 | M4 前先 spike；不可行则 watcher 主路径，不碰 HKLM |
| S2 | Explorer 复用已有窗口/标签页导致 create 事件不出现 | 监听 `EVENT_OBJECT_NAMECHANGE` + 前台事件；26H2 实测 |
| S3 | 第三方 Shell 扩展在 helper 中慢/崩溃/owner-draw | 子进程隔离 + 800ms 超时 + 原生菜单回退 |
| S4 | Windows 原生 Shell 属性窗口是否也要接管 | 首版只替换 Tender 内「属性」入口；原生窗口拦截作为后续 spike，不影响 M-P 交付 |
| S5 | 卡片网格大量条目性能 | 虚拟化（ListView/GridView）+ 固定卡片尺寸/自适应列数；只重绘可见 delegate；图标 glyph 向量缓存 |
| S6 | DWM 圆角/透明窗口在无边框 Qt 窗口上的表现 | `DWMWA_WINDOW_CORNER_PREFERENCE` + 透明外角实机截图验证 100%/150% DPI；最大化方角 |
| S7 | 慢双击/双击/拖动/框选共用左键冲突 | 统一状态机：按下点（卡片 vs 空白）、4px 阈值、`mouseDoubleClickInterval()` 与 1.5s 重命名窗口；单测时间矩阵 |

---

## 10. 完成定义（DoD）

- 窗口真圆角无方角边框；主视图为 StartScreen 风格卡片网格；顶部独立排序下拉；**窗口开/关渐显渐隐**；**侧栏快速访问磁吸排序持久化**；回收站顶部清空按钮；无「原位置」、无「压缩」；菜单渐显；**`Ctrl+C/X/V/Delete/Shift+Delete` 全部可用**；整体与 Tender 既有 StartScreen/Taskbar 风格一致无割裂。
- 文件/文件夹/驱动器/回收站/标题栏全部 Tender 自绘图标，零 Shell/Win 图标，卡片均有图标。
- 双击打开、慢双击重命名、框选、拖放（移动/复制/回收站）、Unlock 常驻与占用自动弹窗、M2 系统菜单、M4 入口重定向、**M-P 属性窗口接管**全部按各里程碑验收通过。
- `ctest` 全绿；更新免疫矩阵通过（零 HKLM/管理员/注入/系统文件改动）；README/spec 同步；无临时文件残留。

---

## 11. 第二轮用户反馈（2026-12-18 晚，R0.1 已实现；覆盖前文冲突项）

| # | 用户原话/问题 | 修订后的口径（本表优先于 §4.5 等旧描述） |
|---|---|---|
| 1 | 「那玩意别叫解锁文件，就叫unlock」 | Tender 右键菜单不再写「解锁文件…」/「解锁此文件夹…」，菜单项/Flyout 标题统一叫 **`Unlock`**（英文，无省略号；常量化以免再漂）。Unlock 仍恒常驻，不读 `unlock.contextMenu`。 |
| 2 | 「我现在点击去怎么就是删除，原来的不是有子菜单的吗」 | `Unlock` 必须是**子菜单**，不复刻当前「点父项 → hint="" 直接打开 UnlockWindow（窗口默认删除动作）」。子项对齐原生 HKCU Unlock 菜单（`UnlockService.cpp` 注册项）：**强制移动到…**（hint=`move`）、**强制删除**（hint=`delete`）、**强制重命名…**（hint=`rename`）；子菜单用 `FileMenu.qml` 渐显/子级展开/键盘可达；点击子项打开 `UnlockWindow` 并带对应 hint；背景空白/文件夹的 `Unlock` 同样走该子菜单（作用于当前目录/选中项）。原生命令 `Unlock(&U)` 的三项是唯一来源，不另加「解锁/扫描」裸项（若后续要裸项需用户点名）。 |
| 3 | 「给exe/lnk补一个设置应用锁（类似于启动页面的应用卡片菜单）」 | exe / lnk 的 Tender 右键菜单补一项 **「设置应用锁」**（与 `qml/TrayMenu.qml` 启动页应用卡片菜单同名同语义）：`action=lockApp` → `App.lockApp(appIdForPath(path))`（`path:` 合成 appId），打开锁定设置页/加入规则；仅 exe/lnk 显示，放在管理员运行/置顶/固定同组。 |
| 4 | 「打开文件位置这个我测了怎么不会跳转？」 | Bug：现 `invokeContextMenu("openLocation")` → `navigate(path)`，而 `navigate()` 依赖 `QFileInfo::exists()/isFile()`；本机 Qt 对 **`.lnk` 的 `QFileInfo::exists()` 实测恒 false**（R0 已踩：`.lnk` 右键菜单曾只剩刷新；contextMenu 已改 `GetFileAttributesW`，`navigate()` 还没改）→ `.lnk` 被当「不存在/非文件」不跳转（exe 走 `isFile` 理论可跳，但需同时验证并选中）。修复：`navigate()/openLocation` 判存在/文件/目录一律用 Win32 `GetFileAttributesW`（或 Shell item 属性），不依赖 `QFileInfo`；exe 与 lnk 都跳转到父目录并**选中该项 + 滚动入视野**；若当前在回收站视图或特殊 shell 路径，走既有 `openInExplorer`/对应逻辑；验收：右键 exe 与 lnk →「打开文件所在的位置」→ 进入父目录且目标卡片高亮可见。 |
| 5 | 「还有窗口的长宽调整那个，你也补一下」 | FileWindow 是无边框窗口，补上**拖拽缩放**：8 个边缘/角落热区（左/右/上/下/四角）调用 `win.startSystemResize(Qt.LeftEdge|RightEdge|TopEdge|BottomEdge|*Corner)`，光标随方向（SizeHorCursor/SizeVerCursor/SizeFDiagCursor/SizeBDiagCursor）；最小尺寸 760×480（已有 minimumWidth/Height）；最大化时禁用边缘缩放、标题栏双击最大/还原保持；热区层级不得遮挡标题栏按钮、排序按钮、滚动条、卡片点击/右键；缩放后圆角/DWM/渐显动画/关闭存几何不变；双屏/高 DPI 下最小尺寸与边缘命中正常。验收：注入或真机拖右/下/右下角改尺寸、最小尺寸钳制、最大化切换、几何写入 `fileManager.windowGeometry`。 |

**顺序**：这 5 项作为 R0.1 修正先于 M-P 属性窗口合入（都属 R0 验收闭环/同批菜单与窗口打磨）；实现时同步补单测/菜单项断言（含 Unlock 子菜单结构、exe/lnk 含 `lockApp`、lnk openLocation、resize 热区）。

**R0.1 实现状态（2026-12-18 晚，已落地）**：
- `Unlock` 顶层项恒常驻、label 固定 `Unlock`，子菜单（`FileSubMenu.qml`）三项 `unlockMove`/`unlockDelete`/`unlockRename` → `unlockRequested(path, move|delete|rename)`；父项无直接动作；键盘 ↑↓/→/←/Enter/Esc 可用；子菜单超出窗口时自动向左/向上翻转（`FileMenu.qml::openSubmenuAt`）；子菜单单独文件实现（QML 禁止组件递归实例化自身）。
- exe/lnk 菜单新增 `lockApp`「设置应用锁」→ `FileManagerService::lockAppRequested(path)` → `ShellController::lockApp(AppRegistry::appIdForPath(path))`。
- `navigate()` / `openLocation` / `openInExplorer` 全部改 Win32 `GetFileAttributesW`；`openLocation` 跳父目录并选中（`FileListModel::selectPaths` 追加按路径 basename 匹配，兼容 Shell 显示名隐藏 `.lnk` 扩展名）+ 滚动入视野（`revealRequested(row)` → `GridView.positionViewAtCenter`）。
- FileWindow 8 向 `ResizeHandle` 热区（`startSystemResize`、对应光标、最大化禁用、条带 6px/角 8px 不压标题栏按钮/排序/滚动条）；最小 760×480；保存几何下限同步。
- 补齐追加需求：Win+E / 唤起已存在文件窗口时恢复最小化并置前（`forceForeground` 对 `IsIconic` 走 `SW_RESTORE`）；任务栏文件窗口按钮图标改为自绘 `FileGlyph kind:"tender"`（`WindowTracker` iconKey `glyph:tender`，Taskbar/Switcher 识别 `glyph:` 前缀渲染 FileGlyph，删除 `file:tender` 的 exe 图标提取）；文件窗口最小化/恢复渐隐渐显（`playMinimize` 160ms 淡出缩放 → `showMinimized`；`onVisibilityChanged` 从 Minimized 恢复时 `playOpen(true)` 200ms 淡入；标题栏最小化按钮与 Tender 任务栏按钮均走 `playMinimize`，原生最小化也补 0 不透明度起点）。

**R0.1 上线后反馈修复（2026-12-18 晚第二批，已落地）**：
- **打开文件所在的位置真跳转**：`.lnk` 按 Explorer 语义解析快捷方式目标（新增 `winutil::resolveShortcutTarget`，IShellLinkW），跳到**目标文件所在目录**并选中目标；exe 跳自身父目录并选中；`FileManagerService::openLocation` 解析目标为目录时直接 `navigate(target)`；选中用 `FileListModel::selectPaths`（显示名/basename/全路径）。
- **设置应用锁真加规则**：`AppRegistry::lockTarget` 支持 `path:<absolute>` 合成 appId（文件窗口/置顶 path 项）：exe 直接取自身；.lnk 解析目标 exe；返回 `{kind:"exe", match:<native exe>, name:<base>}`，`ShellController::lockApp` 随后 `LockService::addRule` 并打开锁定页。
- **Unlock 确定成功即收起并刷新**：`UnlockWindow.qml` 在 `executing && !Unlock.busy && Unlock.lastOk` 时 `App.closeUnlockWindow()` 并 `File.refresh()`（当前目录重扫显示变化）；失败仍停留在窗口显示错误。
- **FileMenu 子菜单命中重构**：`FileMenu` 根项铺满遮罩父项（`width/height: parent`），可见卡片与 `FileSubMenu` 作为根项内子节点按根坐标定位（`cardX/cardY`、`openSubmenuAt(index)`），修复子菜单超出父项边界收不到鼠标/悬停事件的问题；子菜单右侧/底部溢出仍自动翻转；`subMenu` 改为单实例根层节点，`hoverOwner`/`subCloseTimer`/`submenuPointerInside` 协同 hover 与键盘。
- **启动页应用卡片「打开文件位置」自动收起启动页**：`ShellController::openAppLocation` 在 `AppRegistry::openLocation` 成功后对可见 `m_startWindow` 调 `hideStart()`（走收起动画）。
- **启动页提醒 `+` 点进/返回动效**：`StartScreen.qml` 提醒编辑层 `routineEditor` 加 `routineEditorEnterAnim`/`routineEditorExitAnim`：背景遮罩 opacity 0→1（200ms curveMain）+ 卡片 scale 0.94→1（220ms OutBack 1.02）+ 上移 10→0；关闭/取消/Esc/保存后 150ms 淡出缩放退场再隐藏（`routineEditorClosing` 守卫防重复）；`reducedMotion` 直显直隐。
- 单测新增：`winUtilShortcutTarget`（真实 .lnk 写入/解析）、`appRegistryLockTargetPath`（path exe / path lnk → exe target）、服务测试真实 .lnk openLocation 跳目标目录并选中 `app.exe`；`ctest` 2/2 绿。

---

## 12. 追加反馈：经常「锁 Win / 锁 Ctrl」（2026-12-18，已按 C 节实现）

用户原话：「经常会锁win，锁ctrl，请你也inspect一下」。只读代码 inspect（未注入真实键盘以免干扰当前会话）：

**A. Win 卡住（注入的 `KeyLWin` down 没有匹配 up）剩余可能路径（`src/shell/HotkeyHook.cpp` / `HotkeyState.cpp`）**

1. **钩子回调里做 SendInput / flush → 可能触发 `LowLevelHooksTimeout`，Windows 跳过/摘钩**：`keyboardProc` 在回调内直接 `flushPendingReleases()`（每个非注入键）和 `applyInjections()`（每次带 inject 的键）。若回调慢/被系统判超时，物理 Win-up 再也进不了我们钩子 → `m_winInjected` 留下的 `KeyLWin down` 永远没有 up = Win 锁死。`logProbe` 每次按键还开文件（probe 模式），进一步放大。
2. **失败的 key-up 重试绑定在主线程 500ms `QTimer`**：UIPI（前台提权窗口）下 `SendInput` 会一直失败；主线程忙/休眠/退出时 pending queue 可能没清掉；`uninstall()` 只 flush 一次就退出，若当时仍失败则进程退出后注入的 Win down 永久遗留。失败队列只按 vk 去重，不区分批次（旧的 Win-up 可能在新组合按下后才 flush，造成错序）。
3. **`sendKey` 不区分扩展键**：`KeyLWin` / 箭头 / Ins / Del / Home / End 等用 `wVk + wScan=MapVirtualKey(vk,MAPVK_VK_TO_VSC)` 且未带 `KEYEVENTF_EXTENDEDKEY`；Win/扩展键应带扩展扫描码（scancode 0x5B + EXTENDEDKEY）更稳，否则部分前台/游戏/IME 可能把注入吃错。
4. 状态机仍有的 desync 点：`reset()` 清了 Win/Alt/forwarded 但 **没清 `m_shiftDown`/`m_ctrlDown`**；若 Win-up 丢失后下一次 Win-down 因 `m_winDown` 仍为 true 被当自动重复忽略，没有自愈；`keyboardProc` 读 `s_instance`/`m_hook` 未加锁。
5. **`m_winInjected` 只靠物理 Win-up 路径释放**；若钩子没收到 Win-up（超时/被卸载/进程异常退出）没有任何 watchdog 兜底。

**B. Ctrl 卡住**

- 代码事实：`HotkeyState::onKey` 对 Ctrl（`VK_CONTROL`/`VK_LCONTROL`/`VK_RCONTROL`）在数组最前直接 `m_ctrlDown = down; return r;`（`swallow=false`），**从不吞 Ctrl、从不注入 Ctrl**；`m_swallowUps`/`m_forwardedKeys` 只放 Tab/C/E/S/R/N/T 或 Win/Alt 组合下的普通键，不会放入 Ctrl。Tender 全仓只有 `HotkeyHook` 一个键盘钩子（另有一个 `WH_MOUSE_LL` 只处理点击外关面板），无其它键盘注入点。
- 因此**代码路径上不存在 Tender 直接锁 OS Ctrl 的路径**。Ctrl 假性「锁住」的候选：
  1. 用户实际遇到的是 **Win 卡住**（表现为所有按键被 Win 组合吃掉，看起来像修饰键锁住），或 **Alt 注入泄漏**（AltGr = Ctrl+Alt，可能被感知成 Ctrl 异常）；
  2. 同一钩子回调超时/被摘后，键事件路径异常或 `SendInput` 失败/遗留；
  3. 其它软件/键盘驱动/Sticky Keys，或 Tender 的 QML `Shortcut`（仅在窗口聚焦时吃特定 Ctrl+键，不锁 OS 键）。
- 需要用 `--hook-probe` 日志（记录 Ctrl down/up `swallow=0`、inject 列表）与卡键时现场对照，才能区分「钩子超时/漏发」vs「其它来源」；不能先入为主改 Ctrl 逻辑。

**C. 建议修法（下轮实现）**

- 钩子回调里**不做 SendInput / 文件 IO**：只更新状态并 `PostThreadMessage` 给独立注入线程/消息循环，回调 1ms 内返回；`flushPendingReleases` 也移出回调。
- 注入统一走 scancode（扩展键 `KEYEVENTF_SCANCODE|KEYEVENTF_EXTENDEDKEY`）；失败 key-down 也记录/回滚；pending 用 generation 防止旧 up 释放新 down；重试脱离主线程（专用线程或 hook 线程定时），前台切回/解锁/退出时强制 flush（退出带有限等待）。
- 增加 **watchdog 自愈**：定时/前台变化/钩子重建时，若 `m_winInjected && !m_winDown` 或 pending 非空超时，强制补发 up 并 reset；`reset()` 同时清 `m_shiftDown/m_ctrlDown`；检测钩子失效可重装；`keyboardProc` 快照 `m_hook`。
- 在 `--hook-probe` 中增加 Ctrl/Win/Alt 状态与 pending 记录（必要时 `GetAsyncKeyState` 仅作对账参考）；补单测：Ctrl 在 Win/Alt 任意状态下 `swallow=false`、`reset` 清全部锁存、pending 重试/退出 flush。
- 验收：脚本 SendInput 压测（Win 自动重复、Win+X/箭头/Alt+Tab、Ctrl+Win+键、UIPI 提权前景、快速连按/退出）后 `GetAsyncKeyState` 无残留按下；真机观察不再出现锁 Win/Ctrl。

**实现状态（2026-12-18 晚，已落地；真实键盘注入压测待用户现场验证）**：
- `keyboardProc` 只做：锁内 `HotkeyState::onKey` 状态转移 → 推入 hook 线程队列 → `PostThreadMessage(kMsgProcess)` → 返回 swallow；**不做 SendInput / 文件 IO / 信号发射**。注入、probe 日志、动作分发全部在 hook 线程消息循环 `drainPosted()` 中执行。
- `sendKey` 统一 scancode 注入（`KEYEVENTF_SCANCODE` + 扩展键 `KEYEVENTF_EXTENDEDKEY`，`HotkeyState::isExtendedKey` + `MapVirtualKey(MAPVK_VK_TO_VSC_EX)` 高字节 `E0`）。
- 失败 key-down / key-up 都进 `m_pendingReleases`；每键 generation（256 槽数组）防止旧 up 释放新 down / 旧 down 延迟落地；成功 down/up 会清掉该键旧 pending；hook 线程 100ms `SetTimer` 重试（脱离主线程），`uninstall()` 带 ~500ms 有限重试 flush；`m_shuttingDown` 阻止退出期间 drain 再注入。
- watchdog（每 100ms）自愈：`winInjected && !winDown`、5s 无物理按键活动且有 Win/Alt 按住（丢 up）、pending 超 3s 且状态机仍有锁存 → `reset()` + 补发释放 + probe 写 `watchdog=<原因>`。
- `HotkeyState::reset()` 清 `shiftDown/ctrlDown`（以及全部 latch）；`keyboardProc` 用 `std::atomic` 快照 `s_instance`/`s_hook`；probe 每行追加 `mods=W/A/C/S/i`、`pending=N`（watchdog 行含原因）。
- 单测新增：`hotkeyCtrlAlwaysPassThrough`、`hotkeyResetClearsAllLatches`、`hotkeyExtendedKeyClassification`；菜单/信号单测覆盖 Unlock 子菜单、lockApp、unlock hints、lnk/exe openLocation 跳转选中。ctest 2/2 绿；scratch 实机截图验证右键菜单（exe：设置应用锁 / Unlock 子菜单三项、子菜单左翻转不溢出）。

---

## 13. 菜单追加：更改图标 / 隐藏文件 / 管理员方式运行勾选 / 单次管理员运行（2026-12-19，当晚修订）

- **更改图标**：文件/文件夹右键菜单 `changeIcon`「更改图标」→ `FileManagerService::chooseCustomIcon(path)` 弹 **系统选择文件窗口**（`QFileDialog::getOpenFileName`，过滤 `图标文件 (*.ico)`）；选中后 `setCustomIcon(path, icoPath)` 写入 `fileManager.customIcons`（`"<path>\t<icoPath>"`；兼容旧 glyph kind 值）。`FileEntry.iconFile` + `FileListModel::IconFileRole`（`fileUrl`）→ `FileCard` 用 `Image` 显示（52×52 PreserveAspectFit，加载失败回落 `FileGlyph`）；有覆盖时菜单出现 `resetIcon`「恢复默认图标」→ 清覆盖。原内置 `IconPickerDialog.qml` 已删除。
- **隐藏文件**：文件/文件夹右键菜单 `hideFile`「隐藏文件」为勾选项（`checked = FILE_ATTRIBUTE_HIDDEN`）；点击 `SetFileAttributesW` 切换隐藏位并刷新。
- **显示隐藏文件（设置页）**：设置页新增「文件管理器」区与「显示隐藏文件」开关（`App.fileManagerShowHidden` / `App.setFileManagerShowHidden`），写 `fileManager.showHidden`，默认 `false`；`FileManagerService::loadDirectory` 按该开关传 `showHidden` 给扫描任务，开启时隐藏项以半透明卡片显示（`FileCard.hidden`），切换后立即刷新文件窗口。
- **以管理员方式运行改为勾选属性**：`runAsAdmin` 菜单项变为勾选（`checked = isAdminRun(path)`，持久化在 `fileManager.adminRun`）；点击切换（`toggleAdminRun`），勾选后 `openItem`（双击/打开/菜单打开）使用 `runas` 动词。
- **单次管理员运行（重新设计）**：菜单不再有「以管理员身份运行一次」项；改为 **`Ctrl+Shift` 按住 + 双击卡片** → `File.runAsAdminOnce(path)`（仅 exe/lnk，非目录；执行一次 `ShellExecuteExW(runas)`，不改持久属性）；`Ctrl+Shift+Enter` 保留为键盘等价。
- **属性移除**：`properties` 菜单项（文件/文件夹/回收站）与 `Alt+Enter` 快捷键删除；`propertyRequested` 信号 / `showProperties` / 占位 Dialog 一并删除（用户已取消 M-P）。
- 验收：`ctest` 新增 `fileManagerHiddenIconAndAdminRun`（菜单项/ico 覆盖与恢复/`adminRun` 勾选持久化/隐藏位切换与按开关过滤+hidden 角色/默认设置/菜单无 properties 与 runAsAdminOnce）；`settingsDefaultsAndPersistence` 新增三个 key 的默认值与持久化断言。

## 14. 公共文件对话框 / 文件传输窗口接管清单（2026-12-19 汇总；详细规格见 `docs/SPEC-FILE-DIALOGS.md`）

> **用户 2026-12-19 补充口径**：
> - 重点补 **选择器、传输、冲突**；
> - 冲突若属于**移动 / 删除 / 重命名**，直接打开 **Unlock 对应窗口**（hint=`move`/`delete`/`rename`），不弹通用冲突框；
> - 「打开方式」简化成**文件菜单的一个选项**，点开后是 **exe 选择器**；
> - 完整设计/里程碑（F1 选择器、F2 传输队列、F3 冲突、F4 打开方式）见 `docs/SPEC-FILE-DIALOGS.md`。

| 类 | 当前实现 / 入口 | 现状 | 接管方向 |
|---|---|---|---|
| 打开文件（选 exe） | `LockService::pickExecutable()`（`QFileDialog::getOpenFileName`，filter exe/all；QML 当前未挂接，LockPage 用「从运行中选择」） | 系统原生 Win 文件对话框 | Tender 自绘选择器，仅 exe/lnk 可执行筛选 |
| 打开文件（Unlock） | `UnlockService::pickFile()`（QFileDialog；QML 未挂接） | 系统原生 | 同一选择器组件 |
| 选择文件夹（Unlock 强制移动目标） | `UnlockService::pickFolder()` ← `UnlockWindow.qml:102`（`QFileDialog::getExistingDirectory`） | 系统原生 | Tender 文件夹选择器（复用 FileWindow 卡片网格/侧栏/面包屑） |
| 打开图片（Dyn 壁纸） | `WallpaperService::pickGif()` ← `DynSettingsPage.qml:358`（QFileDialog；gif/png/jpg/bmp/tiff） | 系统原生 | Tender 图片选择器（预览缩略图 + 过滤） |
| 打开 .ico（更改图标） | `FileManagerService::chooseCustomIcon()` ← 文件/文件夹右键菜单（本轮新增） | 系统原生（filter `*.ico`） | 同一文件选择器组件（ico 过滤） |
| 复制 / 移动（剪贴板粘贴、Ctrl+C/X/V） | `FileManagerService::performFileOp`（`IFileOperation::PerformOperations`，未加 `FOF_SILENT`/`FOF_NO_UI`） | 系统 Shell 传输进度窗/冲突/覆盖/跳过/权限弹窗 | Tender 传输队列/进度窗 + 冲突 Dialog（保留两者/替换/跳过/全部应用）+ 取消/速度/剩余时间；`IFileOperation` 加 `FOF_SILENT`/`FOF_NO_UI` 或自管 worker，**移动/删除/重命名冲突直接开 `UnlockWindow` 对应 hint** |
| 删除（回收站/永久） | `FileManagerService::deleteSelection` → `IFileOperation::DeleteItems` | Tender 自绘确认 Dialog，但 Shell 权限/回收站冲突仍会弹系统框 | 同上；删除并入传输队列；占用/权限冲突 → `UnlockWindow(hint=delete)` |
| 拖放（OLE 拖出/拖入，M1） | 计划中（`IDataObject`/`IDropTarget` + `IFileOperation`） | 未来会触发 Shell 进度/冲突窗 | 复用同一传输队列与冲突 Dialog；拖入回收站=回收站删除确认 |
| 回收站还原/清空、重命名/新建（M1） | 计划中 | Shell 动词/操作 UI | 归入传输队列或轻量 Tender 进度；重命名占用冲突 → `UnlockWindow(hint=rename)` |
| Shell 上下文菜单（系统/第三方动词） | M2 `ContextMenuHost` helper + 自绘 `FileMenu` 子菜单 | 系统菜单（当前未接） | 已定方案：子进程枚举 `IContextMenu(2/3)` → 自绘菜单，失败回退系统菜单 |
| 「打开方式」/关联程序选择 | 双击/`openItem` 的 `ShellExecuteExW("open")` | 未关联类型时弹 Windows 打开方式选择器 | **文件菜单加「打开方式…」→ Tender exe 选择器 → 用选中 exe 打开该文件（不改注册表/不弹系统打开方式窗）**（§5） |
| 属性表 | 原 `Alt+Enter`/菜单属性 → Shell 属性（已禁） | 用户取消 M-P；菜单与快捷键已删 | 不接管（保持零 Shell 属性调用） |
| UAC 提权 / SmartScreen | `ShellExecuteExW("runas")` / 未知 exe 首次运行 | 系统安全桌面 / SmartScreen | **不可接管**（系统安全边界），仅做菜单勾选/管理员运行分支 |
| 用资源管理器打开 / 在资源管理器中显示 | `FileManagerService::openInExplorer`（`explorer.exe /select`） | Explorer 窗口（逃生舱） | 保留逃生舱；主流程 `openLocation` 走 Tender 文件窗口 |

> 排期：先 F1 选择器（+F4 打开方式），再 F2 传输队列 → F3 冲突（Unlock 直连）→ F5 接 M1/D3；M4 watcher 仍保留 Explorer 逃生舱。

---

## 15. 已知问题（2026-12-19 用户截图上报，未排查/未修复）

> **已修复（2026-12-19 夜续）**：左上角露出物根因 = FileWindow 设 `DWMWA_WINDOW_CORNER_PREFERENCE=ROUND` 后 DWM 自绘 8px 圆角/边框，QML surface 28px 圆角的透明区把原生标题栏小图标（"T"）露出来。改为与 picker/transfer 一致的 `DWMWCP_DONOTROUND(1)` + `DWMWA_BORDER_COLOR=DWMWA_COLOR_NONE`，真桌面截图确认无露出物且圆角正常。以下保留原记录。
- **文件窗口左上角不明露出物**：标题 `Desktop — Tender` 的文件窗口（打开桌面目录）最左上角、Tender 自绘图标左侧露出一块约 20–30px 的不明小图形（灰白斜面/深色小方块 + 黑色小三角，形似残留控件/原生边框/圆角外露/占位图标）。根因未定位；待下次开发优先复现排查（可能涉及无边框窗口 DWM 圆角/透明角、ResizeHandle 或标题栏左侧布局/残留原生窗口图标）。用户原话：「Bug：不知道这里露出了什么，记进去」。
- **新窗口圆角未生效（2026-12-19 深夜，用户桌面截图，未修）**：打开方式 / 选择文件（`pickerWindow`）与传输（`transferWindow`）三个窗口在桌面上仍是方角。`a320343` 把 flags 从 `Qt.Tool` 改成 `Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint` 并设 `DWMWA_WINDOW_CORNER_PREFERENCE=ROUND` 后无效；`QQuickWindow::grabWindow()` 截图带 alpha 会误导为“已圆角”。用户原话：「圆角？我问你这叫圆角吗？三个都不圆」。详见 `docs/SPEC-FILE-DIALOGS.md` §8.1。
- **传输窗口高度固定（2026-12-19 深夜，用户反馈，未改）**：`TransferWindow.qml` / `ShellController::showTransferWindow()` 固定 620×460；用户要求高度随任务数量动态（有一个任务就高一个任务的高度）。详见 `docs/SPEC-FILE-DIALOGS.md` §8.2。
- **开发暂停**：用户 2026-12-19 深夜明确「记进Handoff和spec，暂时不开发了」。

## 16. 2026-12-19 凌晨第二轮修复（详见 `SPEC-FILE-DIALOGS.md` §9）

- Alt 透传（仅 Alt+Tab 拦截）；拖放 Ctrl=Copy / Alt=Link（`FileCard` supportedActions 含 LinkAction，`dropPaths("link")` 建 `.lnk`）。
- 行内重命名修正：隐藏卡片名称、预填原名称；回收站还原/永久删除改为枚举真实 recycle `IShellItem`；回收站卡片可拖出还原到目标文件夹；快速访问 DropArea；面包屑落点悬停高亮；Ctrl+X 再加一次取消剪切；失败/取消任务不留传输窗口；FileWindow 最大化/还原几何动画。
- 问题 1（左上角不明物）用户暂缓待测。

## 17. 2026-12-19 凌晨第三轮修复

- 拖拽提示浮标（原生风格 `＋ 复制到 X` / `→ 移动到 X` / `↗ 快捷方式到 X`），`FileCard.dragStarting` 先于阻塞式 OLE 拖放发信号；ShellController 提供 `fileWindowCursorPos`/`dragActionModifier`。
- FileWindow 最大化/还原改为快照 + 顶层透明覆盖窗 GPU 缩放动画（140ms OutCubic），不再逐帧改窗口几何。
- 传输窗口 1.2s 延时弹出对 `waitingUnlock/waitingConflict/waitingError` 与 `kind=rename` 抑制，冲突全部由 UnlockWindow 接管（详见 `SPEC-FILE-DIALOGS.md` §10）。
- 用户暂缓/自测项：左上角不明物、唤起 T 窗口不在顶层。

## 18. 2026-12-19 凌晨第四轮用户反馈（仅记录，未改代码）

- 拖拽：Qt 自带拖拽光标（带 +/快捷方式角标）仍与自绘提示浮标并存，需去掉原光标只留浮标（未改）。
- 最大化/还原：快照覆盖层方案仍卡，需去掉 grabToImage 读回/临时窗口重做（未改）。
- 用户自测：左上角不明物、唤起 T 窗口不在顶层。HEAD 保持 `ba8c5cf`。

## 19. 2026-12-19 第五轮修复 + M2 系统右键菜单（已实现、已部署）

- **拖拽原光标去掉**（⚠️ 第五轮反馈：连带把鼠标指针整个隐藏了，见 §20 待修）：`FileCard` 不再用 QML `Drag.Automatic`（无法设置自定义光标），改为 6px 阈值发 `dragRequested()` → `ShellController::startFileDrag(paths)` 用 C++ `QDrag`（`QMimeData::setUrls` → Windows CF_HDROP）。用 1×1 透明 pixmap 同时设 `setPixmap`（启用 `QWindowsDrag::createCursors` 的 IgnoreAction 槽）与 `setDragCursor(blank, Copy/Move/Link/Ignore)`，整个拖拽期间（含无效落点）只显示自绘 `＋复制到/→移动到/↗快捷方式到` 浮标；`exec` 返回后 `SetCursor(IDC_ARROW)` 恢复系统指针。落点仍走 `DropArea`（`drop.urls` → `File.localPathFromUrl`）。
- **最大化/还原动画返工**：删除 `grabToImage` 快照、`fileSnapWindow` 顶层透明覆盖窗与 `snapAnim`；`toggleMaximize()` 先一次到位设置 `x/y/width/height`（`applyMaxGeometry`，保存 `normalGeometry`），再用 120ms `OutCubic` 纯 scene-graph `surface.scale`（0.97→1 最大化 / 1.03→1 还原）+ `surface.opacity` 0.9→1 收敛；`reducedMotion` 直切；`cancelMaxAnimation` 停动画并复位 scale/opacity。
- **M2 系统/第三方右键菜单（helper 子进程隔离）**：
  - `src/core/ContextMenuHost.{h,cpp}`：`Tender.exe --context-menu-host`（在 `QApplication` 创建前分流）从 stdin 读请求，STA COM 查询 `IContextMenu(2/3)`（`SHBindToParent`/`GetUIObjectOf`/`CreateViewObject`，回收站项按 `$R` 枚举真实 `IShellItem`）；枚举输出 JSON Lines（`item` 行 + `done` 行，含子菜单树、enabled/checked、`verb:`/`cmd:` id）；过滤系统「属性」动词；`WM_INITMENUPOPUP` 调 `HandleMenuMsg2/HandleMenuMsg`；`invoke` 模式用 `CMINVOKECOMMANDINFOEX` 执行；`popup` 模式建隐藏 owner 窗口转发 `WM_INITMENUPOPUP/WM_DRAWITEM/WM_MEASUREITEM` + `TrackPopupMenuEx` 回退原生菜单。
  - `src/core/FileContextMenuClient.{h,cpp}`：右击用异步 `enumerateAsync`（3s 超时）避免阻塞 UI；输出规范化为一级子菜单（更深层折叠成 `Parent › Child`）、去首尾/连续分隔线、过滤属性、leaf id 加 `shell:` 前缀；`invokeCommand`/`popupNative` 异步执行，进程结束（含崩溃/超时/启动失败）后发 `finished` 供刷新；`TENDER_CONTEXT_HOST_PROGRAM` 可覆盖 helper 程序（测试/验收用）。
  - `FileManagerService`：`requestShellContextItems(path, backdrop)` / `invokeShellContext(itemId, path, backdrop)` / `isPathSelected(path)`；`resolveShellMenuContext` 处理单选/多选/背景/回收站视图；枚举失败、owner-draw 或空结果追加「更多选项（系统菜单）」（`shellMore` → 原生 `TrackPopupMenuEx`）；shell 动作完成后 80ms refresh。
  - `FileWindow.qml`：右击先显示 Tender 顶项 + `加载系统菜单…` 占位，异步结果到达后替换/追加（requestId 防串台）；多选时右击已选中卡片保持选区（`isPathSelected`）；子菜单/渐显复用既有 `FileMenu`/`FileSubMenu`。
  - 测试：新增 `fileContextMenuClientParsingAndFallback`（JSON Lines 规范化/子菜单折叠/属性过滤/分隔线清理/请求形状/helper 失败回退）；core **66 passed** + tokens 绿。
  - 真机/CLI 验收：`--file-context-probe` 四组全 ok（single 30 项 / multi 27 项 / background 8 项 / recycle：还原、剪切、删除；elapsed 0.2–1.8s，异步不阻塞 UI；properties 均不出现）；`TENDER_CONTEXT_HOST_PROGRAM=where.exe` 时 ok=false fallback=true 且 Tender 正常退出 0 逻辑/不崩溃；`fileWindow` QML 冒烟无报错。
- 已部署 `dist\Tender.exe`：SHA256 `E394DFA41578343D73CDC5E8DD1DB78590E5717900F8C55D9B4E59BDA96EEEBD`，pid `19028`，Responding，`Shell_TrayWnd` exstyle `0x800A8`。
- 待用户真机自测：拖拽只留浮标（含外部拖入/拖出）、最大化/还原流畅度、右键菜单 Shell 动词/子菜单/更多选项与动作后刷新、回收站菜单；左上角不明物与唤起 T 不在顶层仍由用户自测。

## 20. 2026-12-19 第六轮用户反馈（仅记录，未改代码、未构建/部署）

- **【待修 · P0】拖拽时鼠标指针完全消失**：用户原话「你隐藏了原生图标没错（拖放那个），但是我鼠标去哪了？」。第五轮把 `setDragCursor` 设成 1×1 透明 pixmap（Copy/Move/Link/Ignore 全部）并 `setPixmap(blank)`，同时摸掉了系统指针本身；拖拽期间只剩偏移 +18px 的自绘动作浮标，用户找不到鼠标热点（无法精确判断落点）。
  - 根因：`QWindowsOleDropSource::GiveFeedback` 对每个 effect 调 `SetCursor(e.cursor->handle())`，我们给所有动作传的 cursor pixmap 全透明 → 没有任何可见指针。
  - 待办方向（下一轮）：保留「无角标」但指针必须可见——`QDrag::setDragCursor` 改为传入可见的自定义指针 pixmap（例如无 +/快捷方式角标的系统箭头形状，或用 `GetCursorInfo`/`LoadCursor(IDC_ARROW)` 拷成 pixmap 后 `QPixmap::fromWinHICON`；热点设箭头尖端），仅由自绘浮标表达 Copy/Move/Link 动作；或在拖拽期间用 40ms 轮询 `SetCursor` 一个可见自绘指针（不如 `setDragCursor` 稳，慎用）。若不做自定义形状，至少恢复系统默认箭头（但会带回动作角标——用户已明确不要角标）。`setPixmap` 透明 pixmap 可保留用于启用 IgnoreAction 槽；若要彻底去掉角标且指针可见，四个动作都应给自定义可见 cursor。结束时 `SetCursor(IDC_ARROW)` 保持。
  - 验收：真实拖拽（文件卡片 → 文件夹卡片/侧栏/面包屑/空白/无效区）全程能看到清晰指针 + 自绘动作浮标，落点精确；Esc 取消/松手后指针恢复正常箭头；外部拖入/拖出 Tender 不受影响。
- **本轮其他进展**：最大化/还原返工与 M2 右键菜单用户尚在真机验收中（无新反馈）；第六轮按要求只写 handoff/spec，未改代码、未构建、未部署，`main` = `origin/main`。
- **当前剩余 backlog（未做，按 SPEC §7 顺序）**：
  1. 修上述拖拽指针消失（唯一 P0 回归）。
  2. D1–D4 桌面图标层 + D3 桌面层拖放（`docs/SPEC-DESKTOP-ICONS.md`；D3 依赖 D1/D2）。
  3. M3 框选 marquee。
  4. M4 入口重定向（HKCU 文件夹动词 + `SetWinEventHook`/`IShellWindows` watcher + 自愈 UI）。
  5. M5 更新免疫验收 + 收尾（固定路径安装/更新脚本、`ctest` 全绿、README）。
  6. M-T 托盘（`docs/SPEC-TRAY.md`）。
  7. 用户真机复测项：最大化/还原流畅度（录屏帧率）、M2 Shell 菜单动词/子菜单/「更多选项（系统菜单）」/回收站菜单与动作后刷新、拖拽外部拖入/拖出、左上角不明物（用户已测）、唤起 T 窗口不在顶层（用户自测，`forceForeground` 未改）。
  8. M-P 属性窗口已取消，明确不做；旧 SPEC 中「复制/粘贴用 IFileOperation 系统进度/冲突 UI」措辞已被 F2/F3 取代。

## 21. 2026-12-19 下轮追加需求 + 顺序调整（仅记录，未改代码）

- **【待改 · 菜单去重】管理员运行文案**：M2 的 Shell 动词树里又出现「以管理员方式运行」，与 Tender 顶项重复。最小改动方案（用户建议）：把 Tender 自己的 `runAsAdmin` 菜单文案从「以管理员方式运行」改为「**保持管理员方式运行**」，与下方 Shell 的原生动词区分；Shell 动词本身不额外过滤。落点：`FileManagerService::contextMenuItems` 的 `runAsAdmin` 项。
- **【M3 增强】Ctrl + 拖动 = 涂抹多选**：按住 Ctrl 起手拖动框选时，从传统矩形框选切换为**涂抹多选模式**（经过的卡片即选中/切换），参考 Feel（`C:/Users/37549/Desktop/Vibe Coding/useful/Feel`，shelf 涂抹选择）的实现；不按 Ctrl 仍为矩形框选；M3 其余要求（4px 阈值、相交命中、追加/快照/Esc、与卡片拖动分流）不变。
- **【顺序调整】M5 移到 M-T 之后**：剩余未做顺序改为  
  `P0 拖拽指针修复 → M3 → M4 → D1 → D2 → D3 → D4 → M-T（T1→T2→T3）→ M5`。  
  （M-T 仍需先确认 Route A/B 范围；D3 依赖 D1/D2，并复用 M2 helper + M1 文件操作。）
- **【复测口径】真机复测已完成**：用户已复测完毕；后续 handoff/回复**不再统计或列出「待用户真机复测」清单**。
- 本轮只写 handoff/spec，未改代码、未构建、未部署。

## 22. 2026-12-19 第七轮（P0 拖拽指针 + 文案 + M3 + M4 + Win+方向键 + 文件关联应用图标）

- **【P0】拖拽指针恢复可见**：`ShellController::startFileDrag` 不再把 1×1 透明 pixmap 传给 `QDrag::setDragCursor`。新增 `visibleArrowDragCursor()`：用 `LoadImageW(IDC_ARROW)` + `winutil::imageFromHIcon` 取系统箭头（无 Qt 的 +/快捷方式角标），失败时自绘经典箭头；四个动作（Copy/Move/Link/Ignore）均设置该可见指针，热点 (0,0)；`setPixmap(blank)` 保留用于启用 IgnoreAction 槽。动作语义仍由自绘 `＋复制到/→移动到/↗快捷方式到` 浮标表达；`exec` 后 `SetCursor(IDC_ARROW)`。
- **【文案】菜单去重**：`FileManagerService::contextMenuItems` 的 `runAsAdmin` 顶项文案改为「**保持管理员方式运行**」（与 M2 Shell 动词「以管理员方式运行」区分），Shell 动词不过滤。
- **【M3】框选 marquee + Ctrl+拖动涂抹多选**：
  - `FileWindow.qml` 空白处左键拖动：4px 阈值后进入框选，显示 accent 半透明选框（`marqueeLayer`）；与卡片矩形相交即选中；Shift 追加；Esc 取消并恢复拖动前快照（`File.setSelectedPaths` 写回选区）；松手未拖动 = 原空白单击清选；卡片上的按下仍穿透给 `FileCard`（选中/双击/重命名/卡片拖动），与框选分流。
  - **Ctrl+拖动 = 涂抹多选**（参考 Feel shelf 涂抹语义）：起手锚点卡片决定整笔方向（锚点已选 = 取消笔，否则 = 加选笔）；拖动覆盖行按网格行序区间应用 `base ∪ range` / `base − range`，回拖收缩撤销本笔；实时更新选区。
  - 自动滚动：指针靠近网格上/下边缘（34px）时 `marqueeScrollTimer` 每 30ms 滚动 16px 并重算选框/涂抹。
  - `FileManagerService` 新增 `setSelectedPaths(QStringList)`（按路径整组替换选区，过滤已不存在项）。
- **【M4】入口重定向（HKCU 文件夹动词 + watcher + 自愈 UI）**：
  - `FolderAssociation.{h,cpp}`：仅写 `HKCU\Software\Classes\Folder\shell\open\command`（默认值 `"<exe>" --open-folder "%1"` + `DelegateExecute=""` 遮蔽 HKLM 的 `{11dbb47c-...}`）；首次应用前把原 HKCU 状态快照到 `%APPDATA%\Tender\folder-association.json`；`apply/reconcile(repair)/probe/restore`；还原按快照精确恢复（原来无键则删除，原有自定义值原样写回）；`readMergedString` 读 HKCR 合并视图校验；`SHChangeNotify(SHCNE_ASSOCCHANGED)`；`FolderRegistry` 可注入后端（单测用 fake）。**前置 spike S1 已在本机实测**：HKCU 覆盖 default + 空串 `DelegateExecute` 后 HKCR 合并视图显示我们的命令，ShellExecute 打开文件夹确实走自定义命令。
  - `FileShellWatcher.{h,cpp}`：`SetWinEventHook(EVENT_OBJECT_CREATE..SHOW)` 监听新顶层 `CabinetWClass`/`ExploreWClass` 窗口；启动时记录已有窗口不处理；事件触发先 `ShowWindow(SW_HIDE)` 防止闪烁，经 `IShellWindows → IServiceProvider(SID_STopLevelBrowser) → IShellBrowser → IShellView → IFolderView::GetFolder(IPersistFolder2) → GetCurFolder` 解析路径；回收站 `::{645FF040-...}` 映射为 `shell:RecycleBinFolder`；解析失败重试 10×80ms 后恢复显示并发出 `redirectFailed`（1s 内回滚）；成功则通过回调让 Tender 打开文件窗后 `PostMessage(WM_CLOSE)` 关闭被隐藏的 Explorer 窗口；路径抑制表（`suppressPath`，默认 8s）保证「用资源管理器打开/在资源管理器中显示」不被拦截。
  - `FileManagerService::openInExplorer` 发 `explorerLaunched(dir)` 信号 → `ShellController` 写入 watcher 抑制表。
  - `Settings` 新增 `fileManager.folderHandler`（默认 false）、`fileManager.redirectWindows`（默认 false）、`fileManager.selfHeal`（默认 true）、`fileManager.assocStatus`（默认 disabled）、`env.lastBuild`。`ShellController::start()`：folderHandler 开启时启动 reconcile（selfHeal 决定是否修复）、记录 build、10 分钟定时 reconcile；redirectWindows 开启时启动 watcher；`shutdown()` 停止定时器与 watcher。
  - 设置页「文件管理器」新区块：三开关（接管文件夹打开 / 重定向资源管理器窗口 / 自动修复入口关联）+ 状态卡（ok/repaired/failed/fallback/disabled）+「重新应用」「恢复原生」按钮。
  - CLI：`--folder-association-probe <file>`、`--apply-folder-association`、`--restore-folder-association`、`--redirect-probe <file>`（打开 `--file-path` 指定的 Explorer 窗口，验证 watcher 重定向到 Tender 并写 JSON）、`--no-folder-redirect`；`--redirect-probe` 自动启用 `--no-folder-redirect` 防误改注册表，但显式启动 watcher 做探针。
  - 说明：按 §5 默认两个接管开关为 **false**（需在设置页或 CLI 开启）；`--no-folder-redirect` 下不写注册表也不装 watcher。
- **【追加】Win+方向键**：`HotkeyState` 新增 `KeyLeft/Up/Right/Down` 与 `setWindowSnapEnabled`（仅文件窗口可见且激活时开启）；文件窗激活时 Win+←/→/↑/↓ 不再注入给 OS，而是发出 `winSnapLeft/Right/Up/Down` 动作（防连发重复触发、key-up 吞掉），经 `HotkeyHook::windowSnapRequested` → `ShellController` → `FileWindow.snapWindow(direction)`：
  - Win+←/→：贴当前屏可用区域左/右半屏（保留 `normalGeometry` 供还原）；
  - Win+↑：最大化（从贴靠最大化时保留贴靠前 `normalGeometry`）；
  - Win+↓：最大化→还原；贴靠→恢复 `normalGeometry`；普通→最小化；
  - 文件窗未激活时 Win+方向键仍走原通用转发（注入 Win+方向键给系统，不破坏其他应用的原生贴靠）。
- **【追加·覆盖 §3.1 扩展名图标禁令】文件卡片显示「打开它的应用」图标**：用户 2026-12-19 新要求（截图：多个文件全显示通用文档 glyph）。`FileManagerService::applyShellFileIcons(IconStore*, entries)` 为每个非目录、无自定义图标/缩略图的文件按扩展名取 Shell 文件类型图标（`SHGetFileInfoW("x.<ext>", FILE_ATTRIBUTE_NORMAL, SHGFI_ICON|SHGFI_LARGEICON|SHGFI_USEFILEATTRIBUTES)`，即关联应用的图标），缓存进 `IconStore`（键 `fext:<hex>`）；`.exe`/`.lnk` 用真实路径取自身图标（键 `fic:<path-md5>`）；失败回落 `FileGlyph`。`FileListModel` 已暴露 `iconKey` 角色；`FileCard` 渲染优先级：自定义 `.ico`/图片缩略图（`iconFile`）> `image://icon/<iconKey>` 应用图标 > `FileGlyph`；`FileWindow`/`FilePickerWindow` delegate 绑定 `iconKey`；`FilePickerService` 也接收 `IconStore` 并应用；自定义 glyph 覆盖（`customIcon` 标记）不应用图标。文件夹/驱动器/回收站/标题栏仍为自绘 `FileGlyph`。
- **验证（2026-12-19）**：
  - `ctest --preset windows-msvc-release` 全绿：core **69 passed**（新增 `folderAssociationApplyReconcileRestore`、`fileShellWatcherHelpersAndSuppression`、`hotkeyWinArrowSnapForFileWindow`、选区 `setSelectedPaths`、`保持管理员方式运行` 文案、Shell 应用图标与可见拖拽指针断言）+ tokens 绿。
  - `--redirect-probe` 实测（dist-smoke + scratch config）：普通目录 `ok=true`、`redirectedPath=C:\tmp\scratch\m4\redirect-target`、`fileWindowPath` 同步、`fileWindowVisible=true`、`explorerWindowClosed=true`（elapsed 2480ms）；回收站 `shell:RecycleBinFolder` 同样 `ok=true`、`explorerWindowClosed=true`、`fileWindowPath=shell:RecycleBinFolder`（3304ms）。修复点：Win11 `IShellBrowser::GetWindow()` 返回的是 tab 内容子窗口，需 `GetAncestor(..., GA_ROOT)` 匹配顶层 `CabinetWClass`。
  - `--apply-folder-association` → `HKCR\Folder\shell\open\command` 合并视图变为 `"<exe>" --open-folder "%1"` + 空 `DelegateExecute`；`--folder-association-probe` `ok=true/applied=true/backupPresent=true/settingFolderHandler=true`；`--restore-folder-association` 后 HKCR 回到 `%SystemRoot%\Explorer.exe` + `{11dbb47c-...}`、HKCU 键删除、probe `disabled`、备份文件移除（与 apply 前快照一致）。
  - `fileWindow` QML 冒烟（dist-smoke，`--no-folder-redirect`）：stderr 无 QML 错误/警告；截图确认文件卡片显示关联应用图标（txt=Notepad、docx=Word、pdf=PDF 应用、xlsx=Excel、md 关联应用），文件夹仍为自绘 glyph。
  - 已部署 `dist\Tender.exe`（SHA256 `4DF40DBC49CD8BFB13449872CFDCEB1393D0A25B530E1E0201AF8694A76AA19B`，pid 18692，Responding；metro 任务栏模式，`Shell_TrayWnd` exstyle `0x800A0`）。

## 23. 2026-12-19 下轮追加需求（用户列表，仅记录，未改代码/未构建/未部署）

> 用户本轮明确要求：以上内容记进 handoff 并修改 spec（不在此轮实现）。

1. **【右键菜单去重】屏蔽 Shell 传回的、Tender 已实现的对应项**：如果 Tender 右键菜单已经提供了对应选项，就过滤掉（屏蔽）系统菜单传回的同名/同义项，避免上下重复。截图证据：文件菜单里系统项的「打开」「打开方式」被勾掉（Tender 顶项已有「打开」「打开方式…」）；背景菜单里系统的「新建 ▸」被勾掉（Tender 已有「新建目录」）。保留 Tender 未实现的第三方动词（Notepad++/DevEco/IntelliJ IDEA/PyCharm/Unlock/安全扫描等）与其余系统项。落点预计 `ContextMenuHost` 枚举层或 `FileContextMenuClient::parseHostLines` 规范化过滤（按 verb/命令/canonical 标签匹配，注意不要误杀「使用 XX 打开」「Open with XX」类动词；「新建」子菜单需要整棵过滤或按需求只过滤对应项）。
2. **【右键菜单限高+可滚动】**：右键菜单（及子菜单）限制最大高度，超出时可在菜单内滚动；沿用 Tender `FileMenu`/`FileSubMenu` 渐显/键盘可达样式，不能切成系统菜单皮肤。
3. **【Ctrl+Z 撤销】未实现**：用户指出「你没做 Ctrl+Z」。需要补文件操作撤销（至少覆盖重命名/移动/复制/删除到回收站/新建目录/回收站还原等，具体覆盖范围与栈深度待确认）；快捷键需遵守现有编辑/菜单/Dialog 守卫。
4. **【视频首帧缩略图替代图标】**：用户问「视频能否取首帧缩略图替代图标？」——视频文件卡片优先显示首帧缩略图，取帧失败再回落关联应用图标/FileGlyph。技术路线待选（Windows Shell 缩略图 / `IShellItemImageFactory` / Media Foundation / ffmpeg；缓存策略与异步加载需评估）。
5. **【左侧栏右键取消固定 + 左下大小/右下路径】**：给左侧栏（快速访问 / 经常访问各项）加右键菜单「取消固定」（经常访问项的对应动作是「从经常访问移除」还是「取消固定」待确认）；并加左下角「大小」与右下角「路径」（用户原话「和视图的目录同逻辑」；当前文件窗口状态栏已有左下 `statusLeft`=项数/已选数/选中大小、右下 `statusRight`=唯一选中项全路径，需下一轮确认落点是侧栏底部还是调整现有状态栏为当前视图目录逻辑）。
6. **【再次点击取消选择】**：再次点击已选中的文件或目录的**非名称区域**（图标/卡片空白）→ 取消选择该卡片；名称区域保留慢双击重命名语义；空白点击清选逻辑不变。
7. **【涂抹模式从文件卡片起手 + 屏蔽复制拖放】**：当前 Ctrl+涂抹多选只能从空白处起手，在文件卡片上按下会走 `FileCard` 拖动/复制拖放。改为：涂抹模式（Ctrl+按下拖动）下屏蔽卡片拖放/复制拖放，从文件卡片上起手也直接进入涂抹多选（参考 Feel 选择模式覆盖在卡片上的涂抹）；普通拖动仍为文件拖拽。

## 24. 2026-12-19 M-T 范围确认 + 顺序调整

- **用户确认（回复「A」）**：`docs/SPEC-TRAY.md` §4 两问已关闭 —— ① M-T 采用 **Route A**（Tender 自绘溢出面板承载第三方托盘项 + UIA Invoke/坐标点击 + 原生右键/回退）；② 第三方托盘图标**允许占位自绘 glyph / 进程图标映射**，不要求抓原生图标位图。
- **顺序调整**：用户质疑「D 和 M-T 为什么 D 在前」，M-T  blocker 清除后调整为：
  `SPEC §23 七项 → M-T（T1→T2→T3）→ D1 → D2 → D3 → D4 → M5`
  （M5 收尾仍最后；D 与 M-T 无技术依赖，D3 仍依赖 D1/D2 并复用 M2 helper + M1 文件操作。）

## 25. 2026-12-19 第八轮（SPEC §23 七项 + 返回动效 + M-T 托盘接管 T1–T3）

### 25.1 §23 追加需求（已实现）

1. **右键菜单去重**：`FileContextMenuClient::isDuplicateShellItem / filterDuplicateShellItems`（`FileContextMenuClient.cpp`），在 `enumerateAsync` 解析后按上下文过滤（`--file-context-probe` 现在同时输出 `rawItems` 与过滤后 `items`）。
   - 文件/文件夹项：去掉 verb `open`/`openas`/`rename`/`copyaspath` 或规范化标签精确等于「打开」「打开方式」「重命名」「复制文件地址」（`Open` / `Open with` / `Rename` / `Copy as path`，去尾部 `…`/`...`）；保留「使用 XX 打开」「Open with XX」「以 Notepad++ 编辑」等第三方动词（仅精确标签或 verb 命中）。
   - 背景：去掉 verb `new`/`refresh` 或标签「新建」「刷新」「在终端中打开」「Open in Terminal」；「新建」整棵子菜单一并移除。
   - 过滤后重新 `trimSeparators`。
2. **右键菜单限高 + 可滚动**：`qml/components/FileMenu.qml` 新增 `maxHeight: 420`，`viewportMax = min(maxHeight, parent.height-16)`，列表放入 `Flickable`（`interactive: contentHeight > height`）+ `ScrollBar`；键盘 ↑↓ 通过 `ensureVisible(index)` 滚动；`openSubmenuAt` 位置减去 `flick.contentY` 并按子菜单限高计算。`FileSubMenu.qml` 同规则（`maxHeight: 400`、`Flickable` + `ScrollBar`、`onHighlightIndexChanged` 自动滚入）。
3. **Ctrl+Z 撤销**：
   - `FileTransferService` 新信号 `taskCompleted(taskId, ok, kind, sources, destDir, newName, permanent, producedNames, producedPaths, undoOrigin)`；worker 收集 `producedPaths`（restore 始终解析 `recycleOriginalPathFor` 并记录恢复后的绝对路径；其它操作在 `onWorkerFinished` 按 kind 推导）；新增 `enqueueUndo(...)`（任务标记 `undoOrigin=true`，不会再被记录为新撤销项）。
   - `FileManagerService`：撤销栈（上限 30，`canUndo` / `undoLastAction()` / 纯函数 `buildUndoPlan(entry)` / `recordUndoFromTask(...)`，信号 `undoChanged`、`undoActionRequested`）。覆盖：`rename`（改回原名）、`newFolder`/`copy`/`restore`（把产生的项移入回收站）、`move`（按原父目录分组移回）、`delete`（非永久：扫描回收站按 `originalPath`/名称匹配后还原）。**永久删除不可撤销**（不记录）。
   - `ShellController` 接线：`taskCompleted(ok && !undoOrigin)` → `m_file->recordUndoFromTask`；`undoActionRequested` → `m_transfer->enqueueUndo`。
   - `FileWindow.qml` 新增 `Ctrl+Z` Shortcut（`!shortcutsBlocked && File.canUndo`；重命名/地址栏编辑/菜单/Dialog/框选涂抹时屏蔽）。
4. **视频首帧缩略图**：`FileManagerService::isVideoExtension / videoThumbnailKey / shellThumbnail / applyVideoThumbnails / finishVideoThumbnail`。视频扩展名（mp4/mkv/avi/mov/wmv/webm/m4v/flv/mpg/mpeg/ts/3gp/mts/m2ts/rmvb）在 `applyCustomIcons` 里经 `IShellItemImageFactory::GetImage(SIIGBF_THUMBNAILONLY|SIIGBF_BIGGERSIZEOK, 96)` 后台线程池取首帧，存 `IconStore`（键 `vthumb:<md5(path|mtime|size)>`），完成后刷新当前目录；失败记入 `m_failedVideoThumbs` 并回落应用图标/FileGlyph。图片缩略图、用户 `.ico` 优先级不变。
5. **左侧栏右键 + 状态栏大小/路径**：
   - 快速访问右键「取消固定」→ `File.toggleQuickAccessPin(path)`；经常访问右键「从经常访问中移除」→ `File.removeFrequent(path)`（新增 Q_INVOKABLE，重写 `fileManager.frequent` 并重建侧栏）。`SideRow` 新增 `rightClicked(x,y)`；`FileWindow.qml` 新增 `sideMenu` 覆盖层（`FileMenu`，z:880）。
   - 状态栏：左下 `File.statusText()` 无选中时追加 `· 大小 <目录总大小>`（文件直接求和，目录用 `selectionPathSize` 在工作线程递归，`applyTotalSizeResult` 回填；有选中时仍显示选中大小）；右下 `File.viewPathText`（当前视图路径 /「回收站」）。左下大小与右下路径在同一状态栏展示。
6. **再次点击非名称区域取消选择**：`FileCard.qml` 的 `clicked(ctrl, shift, onName)` 用 `nameText` 命中判定；`FileWindow` 在 `!ctrl && !shift && !onName && File.isPathSelected(path)` 时调用 `File.deselectRow(row)`（新增 Q_INVOKABLE）；名称区域保留慢双击重命名。
7. **Ctrl 涂抹从卡片起手 + 屏蔽拖放**：`FileWindow.qml` 的 `gridRightClick.onPressed`：`Ctrl` + 左键在任何位置（含卡片）→ `beginMarqueePress(mouse)` 并 `accepted=true`，`FileCard` 收不到按下事件；`FileCard` 另加 `ctrlPressed` 防拖拽守卫与 `dragEnabled` 排除 marquee 状态；未拖动松手时若起手在卡片上则 `File.selectRow(row, true, false)` 切换该卡片（保持 Ctrl+单击语义），空白 Ctrl+单击仍清选。
8. **附带（用户追加）：设置页/任务管理器返回动效**：`PageWindow.qml` 新增 `playExit()` + `exitAnim`（前端 Loader `x` 向右移 `12%` 宽、`opacity→0`，150ms `bellEase`；`reducedMotion` 直接 `App.finishPageBack()`）；`ShellController` 新增 `beginPageExit(showStartAfter)` / `finishPageBack()` / `m_pageBackPending/m_pageBackShowStart`，`pageBack()` 在栈空（热键直达页面）与 `target=="start"`（非封面返回）两条原瞬时隐藏路径上播退场后再 `closePage()`/`showStart()`；封面返回（fromCover）动画不变。

### 25.2 M-T 托盘接管（Route A，T1–T3 已实现）

- `src/core/TrayProbe.{h,cpp}`（新）：
  - 只读 UIA（`CLSID_CUIAutomation` + ControlViewWalker）：常驻区 `Shell_TrayWnd` 下 `AutomationId=SystemTrayIcon`/class `SystemTray.*`；溢出岛 `TopLevelWindowForOverflowXamlIsland` 下 `NotifyItemIcon`。每项输出 `name/label/automationId/className/controlType/x/y/w/h/invokable/enabled/offscreen/resident`。
  - `collectOverflowItems()`：通过 UIA `InvokePattern` 调常驻区箭头（树序第一个 `SystemTrayIcon`、可 Invoke、宽 0<w<72）打开原生溢出岛；轮询到可见并等 XAML 项 bounds 全部有效后读取，用同箭头 Invoke 关闭（兜底 `ShowWindow(SW_HIDE)`）。`--tray-probe <file.json>` 输出 `capability/resident/overflow/signature/windowsBuild/...`。
  - 纯函数（可单测）：`dedupeItems`（按 name+automationId+className+坐标去重/跳过空名）、`displayLabel`（取多行 Name 第一行 trim）、`capabilityFor`（无项 `native-fallback` / 有项但无可调用 `degraded` / 有可调用 `ok`）、`signature`（含 Tender 版本 + Windows build + 排序后的常驻 UIA 形状 md5）。
  - 动作：`invokeOverflowItem`（重新打开岛 → 按 name/label 找元素 → `InvokePattern::Invoke`，必要时关闭岛）；`leftClickOverflowItem`（坐标左键，`SendInput` 绝对移动 + LEFTDOWN/UP）；`contextOverflowItem`（打开岛 → 等元素 bounds 有效 → `SendInput` 右键中心，原生上下文菜单保留）；`toggleNativeOverflow`。
- `qml/TrayOverflowPanel.qml`（新，`objectName: trayOverflowWindow`）：288px 自绘面板（M3 surfaceContainerHigh + 圆角 + 150ms 渐显/120ms 淡出），逐项首字符占位圆 glyph + 单行名称（不抓原生图标位图，符合 Route A 用户确认）；左键 `App.activateTrayOverflowItem(name)`、右键 `App.contextTrayOverflowItem(name)`、底部「更多选项（原生托盘）」`App.openNativeTrayOverflow()`；Esc/失焦/点击外部关闭。
- `ShellController`：`toggleTrayOverflow()` 改为收集溢出项成功则展示自绘面板，失败/空则回落 `TrayProbe::toggleNativeOverflow()`（永不阻断任务栏）；新增属性 `trayOverflowItems/trayOverflowCapability/trayOverflowClosing`、invokables `closeTrayOverflow/finishTrayOverflowClose/activateTrayOverflowItem/contextTrayOverflowItem/openNativeTrayOverflow`；全局鼠标 hook 点击外部关闭、锁屏/关屏/全屏抑制/shutdown 隐藏；`start()` 开启 hook 时 `refreshTrayCapability(false)` 缓存能力（不打开岛），缓存键写入 `Settings` 新键 `tray.capability` / `tray.capabilitySignature`（版本/build/UIA 形状变化即刷新；每次打开面板都重新收集，顺序按 UIA 顺序；Taskbar 自有状态图标仍按 `trayOrder`）。
- `main.cpp`：新 CLI `--tray-probe <file.json>`、`--tray-action-probe <invoke|left|context> <name> <out.json>`；加载 `TrayOverflowPanel`；`--show-tray-overflow` 改走新 `toggleTrayOverflow()`。

### 25.3 验证（2026-12-19）

- `ctest --preset windows-msvc-release --output-on-failure`：core **74 passed, 0 failed**（新增 `fileContextMenuDuplicateFilter`、`fileManagerStatusSidebarAndVideo`、`fileManagerUndoStackAndPlan`、`fileTransferUndoCompletion`、`trayProbeHelpers`；`-V` 显示 `Totals: 74 passed`）+ tokens 通过。
- `--file-context-probe` 真机（dist-smoke）：
  - single `a.txt`：raw 26 → filtered 23；移除「打开」「打开方式」「复制文件地址」；保留 转换为PDF格式 / 以 Notepad++ 编辑 / Edit with DevEco Studio / Edit with IntelliJ IDEA / Edit with PyCharm / Unlock / 使用 Microsoft Defender扫描 / 剪切/复制/删除 等。
  - background `smoke-files`：raw 8 → filtered 6；移除「新建」；保留「使用 Visual Studio 打开」「Open Git Bash here」「Open Folder as IntelliJ IDEA Project」等。
- `--tray-probe` 真机（dist-smoke）：`capability=ok`，resident 8–10（显示隐藏的图标/输入指示/网络/音量/电源/时钟/显示桌面等），overflow 7 项全部 `w=60,h=60`（Tender、Clash Verge 2.6.0、Everything、微信、QQ: 3754901636、OneDrive - 个人、Windows 安全中心），`windowsBuild=26300.10251`，`signature=187891d3…`（缓存写入 scratch `config.ini` 的 `tray.capabilitySignature` / `tray.capability=ok`），耗时约 1.6–2.1s，探测结束原生溢出岛已关闭。
- `--tray-action-probe` 真机（对运行中的 Tender 托盘项验证动作，探针后 Esc 收尾）：
  - `invoke Tender`：运行中的 Tender 可见窗口数 1→2（StartScreen 打开）→ `InvokePattern` 生效；`invoke` 结束时原生溢出岛自动关闭。
  - `left Tender`（坐标点击）：StartScreen 显隐切换成功（1→2→1）。
  - `context Tender`：`ok=true`，`foregroundClass=Qt683QWindowPopupSaveBits`（Tender 托盘原生上下文菜单弹出），探针 Esc 后关闭。
- `--show-tray-overflow`（dist-smoke + scratch config）QML 冒烟：面板截图 288×414（DPR 1.5 → 432×621），7 项首字符 glyph + 名称 + 「更多选项（原生托盘）」，stderr 无 QML 错误/警告。
- 文件窗口 QML 冒烟（dist-smoke）：截图确认左下「3 项 · 大小 6 B」、右下 `C:\tmp\scratch\tender-r8\smoke-files`；视频目录 `sample.mp4`（154 KB）截图确认卡片显示首帧缩略图且状态栏大小正确；stderr 无 QML 错误/警告。
- 已部署 `dist\Tender.exe`（SHA256 `8A86E1DCC6E2835F213EEEA3D5738330B87E324C2E09B0364335A0E60AED5228`，与 build 一致；pid 5932，Responding）。

## 26. 2026-12-19 第九轮（卡死修复 + C:/回收站路径与大小 + 托盘恢复原生）

### 26.1 「正在加载…」卡死修复

- 根因（三处叠加）：
  1. 第八轮把目录总大小与选中项大小的递归扫描 `selectionPathSize` 放进了共享的 `m_pool`（`maxThreadCount=2`，同一池还跑 `FileScanTask`）。进入 `C:\`、Windows、大目录或选中大文件夹时递归扫描长时间占住线程；后续导航的扫描排队 → `loading=true` 一直停在「正在加载…」。
  2. 视频缩略图完成时 `finishVideoThumbnail` 调用 `refresh()` 整目录重扫；一次目录有几个视频就触发几次重扫 + 每次新总大小任务，进一步灌满池。
  3. 选中大目录时 `updateSelectionSize` 同样递归无上限。
- 修复：
  - 三个独立线程池：`m_pool`（仅目录枚举，2 线程）、`m_sizePool`（大小扫描，1 线程）、`m_thumbPool`（视频首帧，1 线程）→ 大小/缩略图任务永远不能饿死目录加载。
  - 大小扫描改为迭代有界可取消：`boundedPathsSize(paths, cancel, budgetMs, maxEntries)`（总大小 450ms/20000 项；选中大小 500ms/30000 项；跳过 reparse point；超过预算截断并在数字后加 `+`）；`m_sizeCancel`/`m_totalSizeCancel` 共享取消令牌，换目录/新请求/析构时置真并 `waitForDone` 三池。
  - 盘符根目录（`C:\`/`C:/`/`C:`，`isDriveRootPath`）不再递归整盘：`GetDiskFreeSpaceExW` 取已用/总量，立即显示 `大小 <已用> / <总量>`。
  - 视频缩略图：`finishVideoThumbnail` 不再 `refresh()`，改调 `FileListModel::setIconKeyForPath(path, key)` 原地更新该行 `iconKey`（`dataChanged` 只更新该卡片）；`m_thumbGeneration` 换目录时递增并清空 `m_queuedVideoThumbs`，后台任务逐项检查 generation 提前退出。
  - 新增 API：`FileManagerService::isDriveRootPath`、`boundedDirectorySize`（单测用）、`FileListModel::setIconKeyForPath`。

### 26.2 C: 与回收站的路径、大小显示

- 左下状态栏：`C:\` 显示 `N 项 · 大小 <已用> / <总量>`（如 `51 项 · 大小 369.8 GB / 475.4 GB`）；回收站与普通目录同样显示 `N 项 · 大小 X`（有界扫描）。
- 右下状态栏：`viewPathText()` 对回收站返回 `shell:RecycleBinFolder`（普通目录仍为原生路径，如 `C:\`）。

### 26.3 托盘恢复原生（用户 2026-12-19 指示「托盘还是恢复原生的吧」）

- 删除自绘托盘溢出面板：`qml/TrayOverflowPanel.qml`（CMake QML_FILES、main `loadFromModule` 同步移除）；`ShellController` 移除 `trayOverflow*` 属性/invokables/信号/窗口指针/点击外部/锁屏/抑制/shutdown 分支与启动能力缓存；`Settings` 移除 `tray.capability` / `tray.capabilitySignature`；删除 ShellController 内已废弃的 `invokeTrayChevron`/`bstrText` 与 `<UIAutomation.h>`。
- `ShellController::toggleTrayOverflow()` 改为调用 `TrayProbe::toggleNativeOverflow()`：原生溢出岛已可见 → `ShowWindow(SW_HIDE)`；否则用 UIA Invoke 常驻区箭头打开原生 `TopLevelWindowForOverflowXamlIsland`（失败时对已存在的隐藏窗口 `ShowWindow(SW_SHOW)` 兜底）。点击 Tender 任务栏托盘箭头重新弹出 Windows 原生溢出菜单。
- `TrayProbe` 模块与 CLI（`--tray-probe`、`--tray-action-probe`）保留为只读诊断/探针入口，不再参与托盘界面渲染。

### 26.4 验证（2026-12-19）

- `ctest --preset windows-msvc-release --output-on-failure`：core **74 passed** + tokens 通过（最终代码重新构建后复跑通过；`fileManagerStatusSidebarAndVideo` 增加 `setIconKeyForPath`、`isDriveRootPath`、`boundedDirectorySize` 精确值/截断断言）。
- 卡死修复真机冒烟（dist-smoke，`TENDER_CONFIG_DIR=scratch`，stderr grep 无 QML 错误/警告）：
  - `--show-file-window --file-path C:/`：正常加载 51 项，3s 截图显示卡片网格，左下 `51 项 · 大小 369.8 GB / 475.4 GB`，右下 `C:\`，无「正在加载…」。
  - `--file-path shell:RecycleBinFolder`：正常加载（测试时回收站为空 → 居中「回收站为空」），左下 `0 项 · 大小 0 B`，右下 `shell:RecycleBinFolder`。
  - 视频目录（`sample.mp4` 154 KB）：3.5s 截图卡片显示首帧缩略图（原地更新路径生效），左下 `1 项 · 大小 154 KB`，右下目录路径。
- 托盘原生恢复真机：`--show-tray-overflow`（dist-smoke）期间 EnumWindows 轮询到 `TopLevelWindowForOverflowXamlIsland` 可见（t≈3.7s），进程退出后隐藏；`--tray-probe` 仍 `capability=ok`、resident 9、overflow 7（诊断入口未受影响）。
- 已部署 `dist\Tender.exe`（SHA256 `72A46950C8765B6B8130DAFB14C6500E3677175B3939D76BD58E83B059FA9C4F`，与 build 一致；pid 25728，Responding）。

## 27. 2026-12-19 下轮追加灵感（仅记录，不改代码/不构建/不部署）

1. **【右键菜单 dyn 入口】「在右键菜单设置 dyn 选项，点击跳转页面」**：
   - 入口：Tender 任务栏「开始」按钮右键菜单（`TrayMenu` kind `start`，现有「设置」项）新增「动态壁纸」（dyn）项；点击后走现有 `App.openPage("dyn")` 跳到 `PageWindow` 的 `DynSettingsPage`（`qml/pages/DynSettingsPage.qml`；设置页现有入口 `SettingsPage.qml:598` 的 `App.openPage("dyn")`）。
   - 可选同步：应用托盘右键原生 QMenu（`ShellController::createTray` 现有「打开开始屏幕 / 设置 / 退出」）也可加同项；是否两处都加、以及项名文案（「动态壁纸」/「Dyn」）待确认。落点优先任务栏开始右键菜单。
   - 约束：仅新增菜单项与跳转，不改 `openPage`/dyn 页逻辑；右键菜单（`TrayMenu.qml`/`ShellController::showContextMenu` 高度计算按项数 `items`）需同步高度。
2. **【托盘收回动效】「现在托盘弹出有动效，收回没有；如果收回能有动效，遗憾会少一点」**：
   - 现状（2026-12-19 第九轮已恢复原生托盘）：`ShellController::toggleTrayOverflow()` → `TrayProbe::toggleNativeOverflow()` 打开/隐藏 Windows 原生溢出岛 `TopLevelWindowForOverflowXamlIsland`；弹出由系统动画，**收回（再点箭头/点外部/Esc/失焦/锁屏）是 `ShowWindow(SW_HIDE)` 瞬时隐藏，无动效**。
   - 技术事实：原生溢出岛由 explorer 绘制，Tender 无 API 给它的隐藏过程加动画（窗口句柄隐藏即消失）。
   - 方案 A（若必须收回动效，推荐）：恢复/重建 Tender 自绘溢出面板（第八轮 commit `a0386f6` 的 `qml/TrayOverflowPanel.qml` + `ShellController` 面板接线可回溯；`TrayProbe` 已实测 UIA 读项、Invoke、坐标左键、原生右键均可用），弹出/收回都做 M3 Expressive 动画（弹出 opacity 0→1 + y 10→0 + scale 0.96→1，约 150ms；收回反向 opacity 1→0 + y 0→10，120–150ms；`reducedMotion` → 1ms），保留「更多选项（原生托盘）」与失败回退原生岛。取舍：用户刚要求「托盘还是恢复原生的吧」，且自绘项只能用首字符占位 glyph（或无原生图标位图），需用户拍板是否接受。
   - 方案 B（保持原生）：接受原生托盘收回无动效，不做修改。
   - 方案 C（不推荐）：关闭时抓原生岛画面在 Tender 侧做淡出覆盖——依赖抓屏时序、易闪、不跟手，不建议。
   - 结论：需求仅记录；落地前需用户在 A/B 间确认（若选 A 即重新引入自绘面板的双向动画）。

> 本轮用户明确「以上两个，都不涉及代码编写」：仅更新 SPEC/Handoff，未改源码、未构建、未部署。

## 28. 2026-12-19 晚 用户反馈同步（仅记录，不改代码/不构建/不部署）

- **托盘收回动效决定：接受方案 B** —— 保持原生托盘（`toggleTrayOverflow()` → `TrayProbe::toggleNativeOverflow()`），不给原生溢出岛加收回动画；§27.2 关闭，不再实现自绘面板收回动效。
- **待修 Bug 1 · Ctrl+Z 撤销（实测）**：按 Ctrl+Z 撤销回收站删除时，窗口中央显示红字「无法撤销：回收站中找不到已删除的项目」，且该红字**不会消失**（一直停留在窗口中央）。
  - 初步定位线索（待修，未改代码）：① 回收站项的 `System.Recycle.DeletedFrom` 返回原**目录**路径而非完整文件路径，`FileManagerService::undoLastAction()` 的 `byName` 索引只在 `originalPath` 为空时才填充 → 按完整路径查 `byOriginal` 失败且 `byName` 为空，导致找不到回收站项；应同时用 `originalPath + 文件名` 组合键与 `byName` 匹配。② `setError()` 设置的 `File.error` 只在下次 `loadDirectory` 时清空，错误红字因此常驻；撤销失败等操作错误应为瞬时提示（自动消失）或不应遮挡窗口中央。
- **待改文案 · 设置页 Win+T 项**：去掉截图中的括号说明「（Ctrl+Shift+Esc 留给系统）」（`qml/pages/SettingsPage.qml` 当前 label：`Win+T 打开 Tender 任务管理器（Ctrl+Shift+Esc 留给系统）` → 改为 `Win+T 打开 Tender 任务管理器`）。
- **待修 Bug 2 · 右下角路径显示**：既选择文件又选择目录时（一般是用户进入某目录选择某文件），右下角显示文件路径而非目录路径。
  - 备注（待核实现场/构建）：当前源码 `qml/FileWindow.qml` 的 `statusRight` 已绑定 `File.viewPathText`（返回当前视图目录 `m_path` / 回收站 `shell:RecycleBinFolder`），旧绑定 `File.selectedFullName` 已在 `a0386f6` 移除；仍需按用户现场复核（是否旧实例/旧构建，或特定选择/导航路径下 `viewPathText` 不对）。

> 以上为用户本轮「请同步文档」的原文同步，仅写入 SPEC/Handoff，未改源码、未构建、未部署。

## 29. 2026-12-19 第十轮（§27.1 dyn 入口 + §28 修复 + D1–D4 桌面图标层）

> 用户本轮额外指示：任务管理器括号文案不改（§28 文案项取消）；删除确认弹窗补 Esc/Enter；桌面层要保留已设置的壁纸；托盘弹出卡顿按 inspect 任务处理（结论见 Handoff，不改代码）。

### 29.1 §27.1 右键菜单 dyn 入口

- `qml/TrayMenu.qml`：`buildItems("start")` 增加「动态壁纸」项；`run()` 处理 `action === "dyn"` → `App.openPage("dyn")`（跳转 `DynSettingsPage`）。ShellController 高度按 start 两项 `16 + 2*44` 计算（原本已按 2 项）。
- 应用托盘右键原生 QMenu 未改（落点按 §27.1 优先任务栏开始右键菜单）。

### 29.2 §28 待修 Bug 1 · Ctrl+Z 撤销回收站匹配 + 错误红字瞬时

- `FileManagerService::undoLastAction()`（delete 分支）：回收站项 `System.Recycle.DeletedFrom` 是原目录 → 新增 `byFull`（`originalPath + "\" + e.name`，小写）优先匹配，其次 `byOriginal`，再 `byName`；`byName` 始终填充。
- `FileManagerService::setError()`：新增 4s 单次 `m_errorTimer`，任何非空错误 4s 后自动清空（`loadDirectory` 仍立即清空）；红字不再常驻。
- `qml/components/Dialog.qml`：删除确认等所有确认框补快捷键 Esc（取消，仅 `hasCancel`）/ Enter（确认）；`focus: open` + `Keys.onPressed`，`onOpenChanged`/`show()` 取焦点。

### 29.3 §28 待修 Bug 2 · 右下角路径

- 复核：`qml/FileWindow.qml` 的 `statusRight` 自 `a0386f6` 起已绑定 `File.viewPathText`（当前视图目录）；新增测试在选中文件时断言 `viewPathText` 仍为目录路径（含选中/取消选中后），源码无需改动。

### 29.4 D1–D4 桌面图标层（`docs/SPEC-DESKTOP-ICONS.md`）

- 新增 `src/core/DesktopShellHost.{h,cpp}`：`findDefView()`（Progman 子窗口优先，回退 WorkerW/Progman/顶层）；`hideDefView/restoreDefView/isDefViewHidden/probeJson`；`activate()` 隐藏 DefView；`setLayerWindow()` 将层窗口 `GWLP_HWNDPARENT` 设为 Progman 并 `HWND_BOTTOM`（owned 窗口恒在 owner 之上 → 恰在壁纸之上、所有普通窗口之下）；1s guard：DefView 被重新显示（explorer 重启/Win+D）即重隐藏，层窗口失拥/最小化/不贴底即重挂重显。`--restore-desktop` 无条件恢复并退出；启动时未启用且发现 DefView 隐藏（上次崩溃）先恢复。
- 新增 `src/core/DesktopIconService.{h,cpp}`：枚举用户桌面 + 公共桌面（`FOLDERID_Desktop`/`FOLDERID_PublicDesktop`，复用 `FileManagerService::scanDirectoryEntries` 跳过隐藏/系统项；公共为底、用户同名覆盖）；「回收站」特殊项（可隐藏）；图标全走 `FileIconTheme` → `FileGlyph`（`recycle`/`folder`/`exe`/`lnk`/文档类，零 Shell 图标）；`desktop-icons.json`（`Settings::configDir()`；`{version, grid:{cols,cellW:96,cellH:108,padding:24}, items:{path:{col,row}}, hidden:[]}`）；`computeLayout`：保留合法已存槽位（重复/越界忽略），新项按序填首个空槽，`autoArrange=true` 紧密行优先；`commitLayout` 写盘 + `layoutChanged`（不重建 delegate）；`QFileSystemWatcher` 监听桌面（150ms 防抖，重命名时 `setWatching(false)` 暂停）；`contextMenuItems`/`invokeContextMenu`（与文件管理器对齐：打开/打开方式…/重命名/保持管理员方式运行/置顶到启动页/固定到任务栏/设置应用锁/打开文件所在的位置/固定到快速访问/复制文件地址/Unlock 子菜单/在资源管理器中显示；回收站 打开/清空回收站…；背景 新建目录/自动排列/隐藏回收站/刷新/隐藏桌面图标（恢复 Windows 桌面）/显示设置/桌面背景/在资源管理器中打开桌面文件夹）+ `FileContextMenuClient` 异步系统菜单合并（过滤重复的固定到快速访问）；选择（单选/Ctrl/Shift 区间/全选/清空/框选）；`requestRename`（.lnk 自动补扩展名；`UnlockService::validateName`）；`deleteSelection`（走 FileTransferService）；`dropPaths`（空白=桌面目录移动/复制、文件夹图标=移入、回收站=删除、过滤自身/子孙/同目录）；`activate`（文件夹→FileWindow；回收站→FileWindow 回收站；文件→ShellExecuteExW）；`onTaskCompleted` 改名迁移位置键；`probeToFile` 只读探针（不写 json）。
- 新增 `qml/DesktopLayer.qml` + `qml/components/DesktopIconCard.qml`：全屏 `Qt.Tool | Frameless` 透明窗口（`objectName desktopLayer`；实测 exstyle `0x80080` = LAYERED|TOOLWINDOW、owner=Progman、全屏），96×108 槽、48px `FileGlyph`、两行名称、选中/悬停/拖动描边；位置来自 `Desktop.positions`（坐标变更不重建 delegate）；D2 拖动：5px 阈值、源卡 1.04 抬升 z=20 跟手、让位 180ms `OutBack 1.04`、空槽只移位不挤动、占用槽按行优先链式让位、松手 `commitLayout` 并 `settlePath` 回弹；拖出窗口边界 → `App.startDesktopFileDrag(paths)`（QDrag CF_HDROP，供 Explorer/其它程序）；`autoArrange` 下禁用重排；D3：框选（空白拖矩形，Ctrl 增量）、慢双击名称（`doubleClickInterval`~1500ms）/F2/菜单重命名内联输入（预选主文件名；lnk 用显示名、普通文件用含扩展名文件名；Enter/失焦提交、Esc 取消）、Esc 取消拖动/菜单/框选/选择、方向键按网格移动、Enter 打开、Delete/Shift+Delete、Ctrl+A、Ctrl+Shift+C、F5；右键菜单 `FileMenu` + 系统菜单异步合并；DropArea 空白/文件夹卡/回收站；`Dialog` 删除/永久删除/移入回收站确认（Esc/Enter）。
- Settings：`desktopIcons.enabled`（默认 false）、`desktopIcons.autoArrange`（false）、`desktopIcons.showRecycleBin`（true）、`desktopIcons.status`（disabled/ok/unsupported）；设置页新增「桌面图标」区：接管开关、自动排列、状态行、「恢复为 Windows 桌面」+ 二次确认。
- ShellController：`setDesktopIconsEnabled/AutoArrange/ShowRecycleBin`、`restoreNativeDesktop`、`startDesktopFileDrag`、`showDesktopForCli`；启动按设置启用（找不到 DefView/隐藏失败 → 设置关闭 + status=unsupported + 保留原生）；shutdown 恢复 DefView/停 watcher/隐藏层；`QScreen::geometryChanged/availableGeometryChanged` 重设窗口几何/重排网格；CLI `--no-desktop-layer`、`--show-desktop`、`--desktop-probe`、`--restore-desktop`。
- **壁纸兼容**：不触碰 WallpaperService/系统壁纸。桌面层为逐像素透明分层窗口（grabWindow PNG 背景 alpha=0），隐藏 DefView 后静态壁纸像素不变；Dyn 激活（scratch 复制真实配置 `dyn.active=true`）时 `TenderWallpaperHost` 仍为 Progman 子窗口（DefView 之下、WorkerW 之上）可见，透明桌面层在其上方，图标显示正常。
- 验证（2026-12-19 第十轮）：
  - `ctest --preset windows-msvc-release --output-on-failure`：core 76 passed + tokens（新增 `fileManagerUndoRecycleDelete`、`desktopIconLayoutAndPersistence`；`fileManagerStatusSidebarAndVideo` 追加选中文件时 `viewPathText` 仍为目录、错误 4s 自动清空断言）。
  - `--desktop-probe`（scratch）：defView `{found:true,parentClass:Progman,visible:true}`、24 项（回收站+23）、15 列；`desktopIcons.autoArrange=true`+`showRecycleBin=false` → 23 项紧密行优先；探针不写 json。
  - QML 冒烟（scratch，`--show-desktop`，stderr 无 QML 错误/警告）：`--grab-window desktopLayer` 截图 24 个自绘图标；拖动 Big3-A-Review 到空槽 (4,2) 仅自身移动并写盘；拖 Code 到占用槽 (0,0) → Code(0,0)、回收站(2,0) 链式让位；右键回收站/Code 文件夹菜单正常（后者合并系统菜单项）；右键空白背景菜单正常；框选拖拽矩形与命中高亮正常。
  - 运行期 Win32：DefView 隐藏、层窗口 owner=Progman、全屏 2240×1400；外部 `ShowWindow(DefView, SW_SHOW)` 后 guard 206ms 内重新隐藏；退出恢复 DefView 可见；`--restore-desktop` 对隐藏 DefView 生效。
  - 未做真机交互（不抢用户桌面焦点）：键盘快捷键（需窗口激活）、真实鼠标双击启动/慢双击重命名、拖出到 Explorer/拖入文件、新建目录自动重命名、explorer 重启/Win+D/DPI 变化（guard 与信号路径已接；DefView 重隐藏路径已实测）。
- 托盘弹出卡顿（inspect，仅分析未改）：实测单击 Tender 任务栏托盘箭头时 UI 线程同步阻塞约 250–330ms（UIA 建对象 + 遍历 Shell_TrayWnd + Invoke + 30ms 轮询 + 140ms settle）；关闭路径用裸 `ShowWindow(SW_HIDE)` 与打开路径（UIA chevron Invoke）不对称，会与 explorer 的 flyout 状态失步，也导致快速连点/排队点击时出现「先弹未完成又弹/收起」。建议（下轮）：把 toggle 放工作线程/异步、加 in-flight 去重、去掉 toggle 里的 140ms settle、关闭也走 chevron Invoke（保留 ShowWindow 兜底）、缓存 chevron UIA 元素或矩形。

## 30. 2026-12-19 晚 第十一轮用户反馈（仅记录，不改代码/不构建/不部署）

> 代码基线仍 `1085318`，dist 未动；以下全部为待开发/待确认项。

1. **§27.1 落点更正：dyn 入口是图片/文件右键菜单，不是任务栏开始按钮右键菜单**
   - 用户原话：「我什么时候说开始右键菜单了？我说图片文件右键菜单」。
   - 第十轮误加的 `TrayMenu` start 菜单「动态壁纸」项不是用户本来要的东西（待用户决定移除；不要默认保留为已完成需求）。
   - 真正需求：**图片（文件）右键菜单**加 dyn 相关项，点击跳转页面（对图片文件：在文件窗口右键菜单与桌面图标右键菜单中出现；是否仅图片扩展名/是否直接应用为壁纸还是跳 `DynSettingsPage`，以及菜单文案，待确认）。
2. **Win11 式「显示更多选项」简化右键菜单**：用户原话「我也想要像 win11 那样来一个显示更多选项来简化右键菜单——终于明白开发人员的痛了（现在太乱了）」。
   - 文件窗口 + 桌面图标层的右键顶层菜单需要瘦身（只保留常用 Tender 项），其余（含 Shell 异步项 / 第三方动词 / 冷门 Tender 项）收进「显示更多选项」（可打开二三级菜单或直接弹原生系统菜单）；具体保留项清单待确认。
3. **文件窗口悬停缺失**：用户指出资源管理器（文件窗口）未做悬停（文件和目录卡片上都没有），而桌面做了悬停。
4. **悬停样式改为有色透明**：用户原话「桌面做了悬停，却用的是白色效果」「我想要使用有色透明来表征悬停」。
   - 现状：`DesktopIconCard` hover 用 `surfaceContainerHigh`（浅色主题近白）+ 细描边；`FileCard` 也有 `surfaceContainerHigh` 但用户感知不到悬停。
   - 目标：桌面层与文件窗口统一使用有色透明（如 accent 色低透明度填充/描边，随主题与 accent 变化）；具体 alpha/描边宽度待确认。
5. **桌面图标层悬停显示文件名全名 + 大小**：用户原话「加一个在桌面图标层：悬停文件显示文件全名、大小（因为这里没有资源管理器底部）」。
   - 悬停桌面图标时显示浮层/提示：完整文件名（不省略、不被两行截断）+ 文件大小；目录是否显示大小/项数待确认；显示延迟/位置/是否跟随指针待定。
6. **桌面快捷方式显示真实图标（推翻 §29/SPEC-DESKTOP-ICONS §0 的「全部自绘 FileGlyph」）**：用户原话「现在桌面的快捷方式怎么还是无图标（宿主图标）？」。
   - 现状：桌面层按旧规约全部用自绘 `FileGlyph`（.lnk/.exe 只画统一的 `lnk`/`exe` 占位 glyph，被用户视为无图标/宿主图标）。
   - 需求：桌面快捷方式（.lnk，及 exe/应用）显示真实应用图标（与文件窗口一致：关联应用/目标应用的 Shell 图标；是否对图片/视频缩略图也用缩略图待确认）；文件夹/回收站/驱动器/普通文档仍保持 FileGlyph。需更新 `docs/SPEC-DESKTOP-ICONS.md` 的图标硬规则与验收口径。

## 31. 2026-12-19 第十二轮规格（待用户确认；仅更新 SPEC，未改代码/未构建/未部署）

> 范围：第十一轮 6 项反馈 + 托盘弹出卡顿修复 + 桌面图标拖动改造（Alt=排序 / 默认=移入文件夹 / 动效对齐启动页应用卡片）+ 桌面图标名称白色。本轮按用户指示**不做 M5**。标注「待确认」的条目在动手前与用户对齐。

### 31.1 dyn 入口更正（§27.1 / §30.1）

- **移除误加项**：`qml/TrayMenu.qml` `buildItems("start")` 删除「动态壁纸」项与 `run()` 的 `dyn` 分支；`ShellController::showContextMenu` 的 start 菜单高度恢复 1 项（`16 + 1*44 = 60`）。
- **真正入口 = 图片文件右键菜单**（文件窗口 + 桌面图标层）：
  - 位置：图片文件的右键菜单，文案「动态壁纸…」。
  - 触发条件：按扩展名判定图片：`.gif`（主场景，Dyn 即 GIF 壁纸）、`.png`、`.jpg`、`.jpeg`、`.bmp`、`.webp`、`.avif`、`.tif`、`.tiff`；非图片不出现。
  - 行为（用户已确认「预选该图」）：点击 `App.openPage("dyn")` 跳转 `DynSettingsPage`，并把该图片**预选为当前候选**（`selectedPath = 该图片`，自动 `inspectGif` 显示尺寸/帧数，不自动应用；用户仍点「应用」）。
    - 实现建议：`WallpaperService` 增加会话级 `presetPath`（`Q_PROPERTY`/`Q_INVOKABLE setPresetPath`，不改 `gifPath` 持久配置与 active 状态）；点击时 `Wallpaper.setPresetPath(path)` + `App.openPage("dyn")`；`DynSettingsPage` 初始化/显示时若 `Wallpaper.presetPath` 非空则取为主题 `selectedPath`，并清空 preset（一次性消费）。
  - 落点：`FileManagerService::contextMenuItems` 与 `DesktopIconService::contextMenuItems` 增加该菜单项；`FileWindow` / `DesktopLayer` 菜单动作分发处理 `dyn`（`App.openPage("dyn")` + 预选）；图片判定两处共用同一扩展名表（避免漂移）。

### 31.2 Win11 式「显示更多选项」简化右键菜单（§30.2）

- 文件窗口 + 桌面图标层共用同一套收敛规则：**顶层只留常用 Tender 项，其余（Shell/第三方/冷门项）收进顶层末尾的「显示更多选项」**。
- 顶层保留清单（已确认按以下默认）：
  - 文件/目录顶层：打开、打开方式…（文件）、重命名（F2）、复制文件地址（Ctrl+Shift+C）；图片文件另加「动态壁纸…」；exe/lnk 另加「打开文件所在的位置」。回收站项与回收站视图：打开、还原（回收站视图内）、永久删除、刷新。
  - 收进「显示更多选项」：置顶到启动页、固定到任务栏、设置应用锁、保持管理员方式运行、固定/取消固定快速访问、在终端中打开、更改图标/恢复默认图标、隐藏文件、「Unlock」子菜单、在资源管理器中显示/用资源管理器打开，以及 Shell 异步枚举出的全部系统/第三方动词。
  - 空白背景顶层（文件窗口）：新建目录、刷新；桌面背景顶层：新建目录、刷新；其余（自动排列图标、显示/隐藏回收站、隐藏桌面图标、显示设置、桌面背景、在终端中打开、Unlock、在资源管理器中打开、Shell 新建/查看/排序等）进「显示更多选项」。
- 结构（已确认「Tender 二级子菜单」）：顶层最后一项「显示更多选项 ▸」用 `FileMenu` 现有 `submenu` 二级菜单承载（Tender 冷门项 + 分隔线 + 异步 Shell 项；Shell 加载中占位，枚举失败/超时在子菜单底部给「系统菜单…」→ 现有 `shellMore` → `FileContextMenuClient::popupNative`）。
- 数据流：`FileManagerService` / `DesktopIconService` 的 `contextMenuItems` 返回仅顶层项 + 「显示更多选项」容器；`shellContextItemsReady` 的 Shell 项合并进该容器子菜单，不再平铺顶层；`FileMenu` 子菜单渲染/键盘 Right/Left 沿用既有实现。

### 31.3 文件窗口悬停缺失（§30.3）

- 复核结论：`qml/components/FileCard.qml` 已挂 `HoverHandler`（`hover.hovered`）并绑定底色/描边，但 hover 色 `surfaceContainerHigh`（浅色 `#ECE6F0`）与常态 `surfaceContainerLow`（`#F7F2FA`）几近同色近白，用户感知不到；`FileWindow` 的 `gridRightClick`（z=5, hoverEnabled）不吞 `HoverHandler`，无需改事件层。
- 修复：与桌面统一改为有色透明悬停（见 §31.4），文件卡片（文件与目录）悬停可见。

### 31.4 悬停样式统一为有色透明（§30.4 + 用户追加：桌面图标名称白色）

- `DesktopIconCard` 与 `FileCard` 统一（**已确认**）：
  - 悬停填充：`Expressive.withAlpha(App.accentColor, 0.12)`；悬停描边：1px `Expressive.withAlpha(App.accentColor, 0.50)`。
  - 选中：保持填充 `accent 22%` + 2px `accent` 描边；拖动落点高亮：`accent 20%` 填充 + 2px `accent` 描边。
  - 过渡：`Expressive.motionExpressiveFastEffects`；`App.reducedMotion` 时 1ms。
  - 颜色不再使用 `surfaceContainerHigh` 近白做 hover；文件窗口常态底色 `surfaceContainerLow` 保持不变，悬停在其上叠 accent 色。
- **桌面图标名称白色（用户 2026-12-19 追加，已确认加轻微暗色阴影）**：`DesktopIconCard` 名称文字 `color: "#FFFFFF"`（不随深浅主题变 content 深色）；选中/悬停保持白色；文字加轻微暗色阴影（QML `Text` 设置 `style: Text.Shadow` + `styleColor: Qt.rgba(0,0,0,0.5)` / `color` 白色，确保 QML 渲染无警告）提升壁纸可读性。文件窗口卡片名称不变（仍随主题 `Expressive.content`）。

### 31.5 桌面图标悬停浮层：全名 + 大小（§30.5）

- 悬停桌面图标约 300ms 后显示 Tender 风格浮层（非系统 `QToolTip`，沿用 `Expressive` 圆角玻璃/表面样式，z 高于卡片）：
  - 文件：完整名称（`Text.Wrap`，不省略、不再受两行截断）+ 格式化大小（B/KB/MB/GB/TB，如 `1.4 MB`）。
  - 目录（用户已确认：显示大小和名称）：完整名称 + 大小。目录大小可能很慢，规格：
    - 浮层先立即显示完整名称 + 「计算中…」；后台单 worker（与缩略图/视频缩略图分池或复用 1 线程）调用有界扫描（复用 `FileManagerService::boundedDirectorySize(path, budgetMs≈80–120ms, maxEntries≈5000–20000, &truncated)` 语义；reparse point 不跟随），完成回主线程刷新浮层。
    - `truncated=true` 时显示前缀 `≥`（如「≥ 120 MB（部分）」）；驱动器根用 `GetDiskFreeSpaceExW`（已用/总量或 `FileManagerService` 现有语义，待确认显示形态）。
    - 结果按 `path` 缓存（TTL ~30s，或桌面 refresh/FS watcher 事件失效）；悬停离开可取消/丢弃回填但保留缓存；同一时间只跑 1 个目录大小任务，鼠标移到别的目录取消旧任务（共享 atomic cancel）。
    - 悬停期间不阻塞 UI；超过预算就显示已扫描部分。
  - 回收站：不显示浮层（或仅名称，待确认；建议不显示）。
- 位置（用户已确认「跟随鼠标位置」）：浮层跟随鼠标（偏移如 +16/+20px，不遮指针与图标），靠近屏幕边缘自动翻转/夹紧在屏幕内；离开悬停/起拖/右键/重命名/菜单打开立即隐藏。
- 数据：`DesktopIconService::Item` 增加 `qint64 size`（取 `FileEntry.size`，枚举时零额外 IO）；items/probe JSON 增加 `size` 字段；目录大小结果通过 `DesktopIconService` 的独立 map 属性（如 `dirSizes` / `Q_INVOKABLE requestDirSize(path)` + `dirSizeReady(path, bytes, truncated)` 信号）下发，**不重建 `items` 模型/Repeater delegate**。格式化函数统一（`formatSize`）。

### 31.6 桌面快捷方式真实图标（§30.6，推翻 §29 全 FileGlyph 规约）

- 新图标规则（用户已确认全做，详见 `docs/SPEC-DESKTOP-ICONS.md` §11.2）：
  - `.lnk` / `.exe` / `.url`：显示真实应用 Shell 图标（复用 `IconStore` + `shellFileTypeIcon` / `fic:<md5(lower(path))>` 同文件窗口；异步/缓存；取不到时回退 `FileGlyph`）。`.url` 的 Shell 图标走同一 per-file 路径（若取到空则回退）。
  - 图片（png/jpg/jpeg/bmp/webp/gif/avif/tif/tiff/heic/ico 等）与视频（复用 `FileManagerService::isVideoExtension` 表）：显示缩略图（Shell `IShellItemImageFactory` `SIIGBF_THUMBNAILONLY` 或 `FileManagerService::shellThumbnail(path, 96)`；图片也可 `QImageReader` 缩放兜底），异步 1 线程 + 缓存 key（如 `dthumb:<md5(path+modified+size)>`）；取不到缩略图回退 `FileGlyph` 类型图标。
  - 文件夹 / 回收站 / 驱动器 / 普通文档（txt、pdf、zip、文档类等）：保持自绘 `FileGlyph`。
- 落点：`DesktopIconService` 构造函数注入 `IconStore*`（`ShellController` 已有 `m_icons`）；`Item`/items/probe 增加 `iconKey`；`DesktopIconCard` 增加 `Image { source: "image://icon/" + iconKey }`（48×48，sourceSize 96，异步缓存），可见且无错误时替代 `FileGlyph`。
- 异步回填不重建 delegate：`items` 模型数组变化会重建 Repeater delegate（丢拖动/悬停状态），因此图标 key 用 `DesktopIconService` 的独立属性 `iconKeys`（`QVariantMap path→key`，`NOTIFY iconsChanged`）下发（或 `Q_INVOKABLE iconKeyFor(path)` + 信号），delegate 绑定 `Desktop.iconKeys[itemPath] || ""`；缩略图完成后按路径更新单条 map；probe JSON `items[].iconKey` 同步输出（探针可等待同步或跳过缩略图，待实现）。

### 31.7 托盘弹出卡顿修复（第十轮 inspect 结论落地）

- 现状（实测）：单击 Tender 任务栏托盘箭头后原生溢出岛可见延迟 187–343ms（5 次 fresh 进程）；期间 Tender taskbar UI 线程被 `SendMessageTimeout` 判定阻塞约 250–330ms（建 UIA + 遍历 `Shell_TrayWnd` UIA 树 `findChevron` + Invoke + 30ms 轮询 + `QThread::msleep(140)` settle）；`--tray-probe` 全程 650–690ms。关闭路径 `ShowWindow(SW_HIDE)`（~11–14ms）与打开路径 UIA Invoke 不对称 → explorer flyout 状态易失步；快速连点/排队点击会「先开→被 hide→再开」双弹。
- 修改规格（`src/core/TrayProbe.{h,cpp}`、`src/shell/ShellController.{h,cpp}`）：
  1. **in-flight 去重**：`ShellController` 增加 `m_trayToggleBusy`；toggle 进行中忽略重复点击（不排队、不反向），完成后清标志。
  2. **移出 GUI 线程**：UIA 查找 + Invoke 在常驻工作线程/线程池执行（该线程自行 `CoInitializeEx`，结果用 `QMetaObject::invokeMethod` 回 GUI 线程清 busy/记错误）；GUI 线程不再被 `SendMessageTimeout` 阻塞（目标 UI 线程阻塞 < 50ms）。
  3. **去掉 toggle 路径 140ms settle**：`openOverflowIsland` 把 settle 参数化，交互 toggle 不等 140ms（仅 `--tray-probe`/需要读 bounds 的路径保留 settle）。
  4. **关闭对称**：已可见时也走 `hideOverflowIsland(uia, true)`（chevron Invoke 切换 + 轮询后 `ShowWindow(SW_HIDE)` 兜底），保持 explorer flyout 状态与可见性同步。
  5. **缓存 chevron 定位**：缓存 chevron 的 UIA 元素或其窗口/矩形（以 Shell_TrayWnd/explorer 进程有效性校验；失效重找），减少每次打开遍历 UIA 树的开销（目标 toggle 开销 ≲50ms）。
  6. **CLI/探针兼容**：`--show-tray-overflow` 仍同步等待一次 toggle 完成（CLI 主路径可保留同步包装）；`--tray-probe` / `--tray-action-probe` 行为与输出不变。
- 验收：5 次新进程测 island 可见延迟与 UI 线程最大阻塞；连点 5 次无双弹/无残留；开关后 explorer 状态一致；`--tray-probe` 无回归。

### 31.8 桌面图标拖动改造（Alt=排序；默认=移入；动效对齐启动页）

> **补充（2026-12-19 第十三轮 §32.8 / SPEC-DESKTOP-ICONS §13.5）**：**Alt+拖动=排序保持不变**（不冲突，不改 Shift）；新增「修饰键按按下时机分流」：**先 Ctrl+拖动=涂抹多选；拖动开始后再按 Ctrl=复制；拖动开始后再按 Alt=创建快捷方式**。详见 §32.8。

详见 `docs/SPEC-DESKTOP-ICONS.md` §11.4。要点：

- **Alt 修饰键分流**（`qml/DesktopLayer.qml` / `DesktopIconCard.qml`）：
  - 位移越过 5px 阈值的瞬间读取 `event.modifiers & Qt.AltModifier` 锁存本次拖动模式，途中不切换。
  - **Alt + 拖动 = 现有网格重排**：空槽只动自身、占用槽链式让位、`commitLayout` 写 `desktop-icons.json`；`autoArrange=true` 时禁用重排（同现状）。
  - **默认（无 Alt）拖动 = 文件操作，不重排**：
    - 拖动对象：按下项已选中且多选 → 全部选中项；否则仅按下项（详见 §31.8.1 多选批量拖动）。
    - 源卡跟指针 1:1，不挤动其它图标、不显示网格预览。
    - 指针在**文件夹图标**（`isDir`）上 → 高亮该文件夹；松手 → `Desktop.dropPaths(paths, folderPath, ctrl ? "copy" : "move")`（默认 move，Ctrl=copy；复用 `IFileOperation`/`FileTransferService`）。
    - **底部垃圾桶区域**（用户已确认：移除桌面回收站图标，改为 Android launcher 风格底部居中垃圾桶滑出区）：非 Alt 拖动开始时滑出，指针进入高亮并显示「移入回收站（N 项）」；**松手直接移入回收站、无确认框**（回收站本身是逻辑删除，安全性足够）→ `Desktop.dropPaths(paths, "shell:RecycleBinFolder", "move")`；Alt 重排不显示；外部 OLE 拖入桌面时垃圾桶同样作为底部 DropArea（落入同样直接移入回收站）；`desktopIcons.showRecycleBin` 设置废弃/忽略，旧 json/配置里的回收站条目不显示；文件窗口回收站视图保留。
    - 指针拖出桌面层窗口边界 → `App.startDesktopFileDrag(paths)`（现有 QDrag CF_HDROP）；松手在空白桌面 → 无操作（不重排）。
    - 外部拖入（Explorer/文件窗口 → 文件夹/底部垃圾桶/空白）DropArea 逻辑：文件夹/空白不变，底部垃圾桶为新增落点。
    - 拖动中浮层提示「移到 <名称>」/「移入回收站」（已确认：显示，跟随鼠标；多选时显示「N 个项目 → 移到 X」）。
- **重排动效对齐启动页应用卡片**（`ReorderTileGrid.qml` / `StartScreen.startCards`）：
  - 问题定位（当前桌面层）：① `cardReleased` 先 `endDrag()` 清 `previewMap` 再 `commitLayout()`，同帧被拖卡先回旧槽再被动画到新槽 → 抖动/二次位移；② `settlePath` + 260ms timer 给被拖卡播放 180ms `OutBack` 「从松手点吸到终点」收尾动效（冗余）；③ `dragPath` 按下即置位，未过阈值兄弟卡 Behavior 已启用。
  - 目标：
    - **删除 `settlePath` / `settleTimer`**；松手后不播放收尾吸附动画，被拖卡直接落在最终槽。
    - 提交顺序保证无中间旧槽帧：先 `commitLayout` 更新 positions，再清 `previewMap`/`dragPath`（或同帧把被拖卡坐标直接固定到最终槽）。
    - `Behavior on x/y` 仅给非被拖卡、且仅在越过阈值进入拖动后启用；让位参数对齐 `ReorderTileGrid`：180ms `OutBack` overshoot 1.04（`reducedMotion` 1ms）；只在目标槽变化时更新预览，避免同值反复触发；松手后兄弟卡不再二次弹跳。
    - 源卡拖动中 `scale` 对齐启动页 `Tile`（用户已确认）：拖动中 `1.0`、按下 `0.96`、悬停 `1.025`（取消当前 1.04 放大/0.95 按下；z 抬升保留）。
    - 让位语义保留桌面空格特性（空槽只动自身、占用槽链式让位；多选批量见 §31.8.1）。
- **§31.8.1 多选批量拖动（用户 2026-12-19 补充 Bug）**：
  - 现象：桌面框选选中多个图标后拖动其中一个，只拖动/移动了那一个，而不是整批。
  - 根因（现状代码）：`DesktopLayer.qml` `cardPressed` 只记 `dragPath = path` 单个；重排 `previewMap` 也只移动该单卡；`captureDragPaths()` 的选中集合逻辑只在「拖出窗口 → QDrag」分支用到，页内拖动完全没走它；框选后松手结束，按下选中项拖动未锁存批量。
  - 规格：
    - 拖动集合：在越过 5px 阈值的瞬间判定——若按下项在 `Desktop.selectedPaths` 中且选中数 ≥2 → 集合 = 全部选中项（排除回收站特殊项；若集合为空则不拖）；否则集合 = {按下项}（并把选中态切换为该项，保持 Explorer 语义）。
    - **非 Alt 文件拖动（批量）**：整批 `paths` 随拖动；浮层显示「N 个项目 → 移到 X」；落文件夹/回收站/拖出窗口 → `Desktop.dropPaths(paths,...)` / `App.startDesktopFileDrag(paths)`；落空白无操作。`Desktop.dropPaths` 已支持多源（含过滤源自身/子目录/同目录）。
    - **Alt 网格重排（批量）**：整批作为原子块移动，保持各选中项相对位移（用户已确认「允许推开/交换」）：
      - 锚点 = 按下项；`delta = 目标槽 - 锚点原槽`（同一页）；每个选中项目标槽 = 原槽 + delta。
      - 合法性：所有目标槽必须在网格内且互不重复；若目标槽被非选中项占用 → **推开/交换**（详见 SPEC-DESKTOP-ICONS §11.4.1 算法：占用者优先填进选中组腾出的源槽，多余者沿拖动方向推进到后续空槽；容量恒够，放不下则不提交/停最后合法偏移）。
      - 预览：选中组整体按 delta 平移（跟手），被推开的非选中项实时让位（180ms OutBack 1.04，与单卡让位参数一致）；松手 `commitLayout` 写入全部选中项与被推项新槽（含 page 字段，见 §31.10/SPEC-DESKTOP-ICONS §12），无 settle 收尾动画，选中态保留。
      - 非 Alt 块移动不挤动其它图标（文件操作模式无网格让位）。
    - 框选后的点按语义：单击未拖动仍是单选/清空（保持现状），拖动才触发整批（与 Explorer 一致）。
    - 验收：框选 3 项后拖动（Alt 与非 Alt）→ 3 项一起移动/目标文件夹收到 3 项；只按一项未选中拖动 → 只拖该项且选中切换为该项；Ctrl 加选后再拖仍整批。
- 验收：PostMessage/真实拖动逐帧/坐标断言：拖动中兄弟卡 180ms 到位；松手后一帧内被拖卡处于目标槽且无后续动画；无旧槽跳变；Alt 拖动写盘、无 Alt 拖动移入文件夹/回收站确认/空白无效、多选批量、`autoArrange` 与 Esc 取消行为；`ctest` 保持全绿。

### 31.9 已确认 / 剩余待确认

**已确认（用户 2026-12-19）**：dyn 预选该图；Tender 二级子菜单；悬停 12% 填充 / 50% 描边 + 轻微暗色阴影；桌面名称白色；目录悬停显示名称+大小；浮层延迟 300ms 跟随鼠标；`.url` + 图片/视频缩略图都做；显示「移到 X」浮层；重排源卡拖动中 scale 1.0；桌面框选后拖动应为整批（§31.8.1）且允许推开/交换；`Win+数字` 仅桌面激活时拦截；不显示「＋ 新建空白页」按钮（跨页拖动自动建页、空页自动删）；页指示改为**瞬态圆点胶囊**（翻页时出现、~1.5s 淡出、可点击跳页，见 SPEC-DESKTOP-ICONS §12.3；**不设底部居中 hover 唤起热区**，避免任务栏冲突）；`Win+滚轮` 仅桌面激活/露出区域；关闭翻页开关保留 page 数据 + 单页展开；新文件当前页优先；跨页拖边缘停留 600ms；当前页记忆；首页向左跨页拖动自动 prepend 新页；目录大小截断显示「≥ xx（部分）」、驱动器根沿用「已用/总量」；**桌面移除回收站图标（旧配置/旧 json 也不显示），拖动时底部居中滑出垃圾桶区域（Android launcher 风格，拖入松手直接移入回收站、无确认框，含外部 OLE 拖入）**；空页（含原第 0 页）无文件/目录自动删除，全空保留 1 页。

**剩余待确认**：无（第十二轮规格全部定稿，可进入开发）。

### 31.10 桌面翻页（实验性，扩展设计）

桌面多页的完整设计（数据模型 v2、连续翻页动效、边界翻页按钮、Win+数字/Win+PgUp/PgDn/Win+滚轮、跨页拖动、与多选/外部拖放的交互、风险与待确认）见 `docs/SPEC-DESKTOP-ICONS.md` §12。桌面布局写盘需同时支持 `page` 字段（§31.8 的 `commitLayout` 兼容）。

## 32. 2026-12-19 第十三轮用户反馈（仅记录，未改代码/未构建/未部署；待实现）

> 来源：用户 2026-12-19 15:30 前后实测反馈 + 5 张截图（`屏幕截图 2026-12-19 153012.png` 等）。
> 本轮**只记录进 spec 与 handoff**；不写代码、不构建、不部署。按此清单实现后再按硬规矩自动部署。
> 桌面专属细节（图标源、浮层宽度、排序模式网格吸附、桌面层 z-order）同步见 `docs/SPEC-DESKTOP-ICONS.md` §13。

### 32.1 资源管理器（文件窗口）悬停仍未生效（Bug）

- 用户原话：「你没做资源管理器的悬停啊」。
- 现状/证据：第十二轮已把 `qml/components/FileCard.qml` 的 hover 改为 accent 12% 填充 + 1px accent 50% 描边（`hover.hovered`），但真机上文件窗口卡片悬停仍无可见反馈。
- 根因待查（高嫌疑）：`qml/FileWindow.qml` 的 `gridHost` 内有一个全区域 `MouseArea id: gridRightClick z: 5 anchors.fill: parent hoverEnabled: true` 叠在 `GridView`（delegate 默认 z=0）之上，可能截获/阻断 `FileCard` 内 `HoverHandler` 的 hover 流或让 `hovered` 始终为 false；也可能是文件窗口里 `HoverHandler` 的 hover 事件链与 z 顺序问题。实现时先复现 + 实测 `FileCard.hovered` 是否变化再改，不要只改颜色。
- 规格：
  - 文件窗口（文件与目录卡片）真实鼠标悬停必须可见：填充 `Expressive.withAlpha(App.accentColor, 0.12)` + 1px `withAlpha(accent, 0.50)` 描边；选中仍 22%+2px accent；过渡 `motionExpressiveFastEffects`（reducedMotion 1ms）。
  - 不得被 `gridRightClick` 的 MouseArea 吞掉 hover：可把右键/空白框选 MouseArea 放到卡片之下（或关掉它的 hoverEnabled / 用不遮挡 HoverHandler 的方案）；左键拖选、Ctrl 涂抹、右键菜单、卡片点击/拖动/慢双击重命名保持现有行为。
  - 桌面层 hover 同样复测（第十二轮桌面 HoverHandler + 浮层）。
- 验收：真鼠标移到文件窗口文件卡片、文件夹卡片上 → 出现 accent 12% 填充 + 1px 50% 描边，移出消失，无闪烁；右键菜单与框选仍正常。

### 32.2 桌面普通文件图标应显示「打开它的应用」图标（`To-Do List.md` 截图）

- 用户原话：「一个md文件，应该用打开他的应用显示」。截图 `屏幕截图 2026-12-19 153012.png`：`To-Do List.md` 目前显示通用纸质 `FileGlyph`。
- 现状：`DesktopIconService::iconKeyForItem()` 仅对 `.lnk/.exe/.url`（`fic:`）与图片/视频（`dthumb:`）给 key；其它扩展名返回空 → 回退 `FileGlyph`。
- 规格：
  - 与 `FileManagerService::applyShellFileIcons` 的「打开它的应用」规则对齐，桌面非目录图标：
    - `.exe/.lnk/.url`：per-file Shell 图标 `fic:<md5(lower(path))>`（已有）。
    - 图片/视频：缩略图 `dthumb:...` 优先；缩略图失败时回退「关联应用/类型图标」（`fext:`），再回退 `FileGlyph`。
    - 其余普通文件（md/txt/pdf/zip/doc/…）：按扩展名取关联应用图标 `fext:<hex(ext)>`（`shellFileTypeIcon(path, ext, true)` / 高清新源，见 §32.9）；与文件窗口共享同一 `IconStore` 缓存 key；无图标时回退 `FileGlyph`。
    - 文件夹/驱动器/回收站：保持 `FileGlyph`。
  - `--desktop-probe` 的 `items[].iconKey` 同步输出对应 `fext:` key。
- 验收：桌面 `To-Do List.md` 显示其打开应用（如编辑器）图标；`.txt/.pdf/.zip` 等同理；`--desktop-probe` 可见 `fext:` key；文件窗口与桌面图标一致。

### 32.3 文件夹快捷方式（`.lnk` 宿主=原生 Explorer）应按 Tender 资源管理器打开

- 用户原话：「另一个文件夹快捷方式，宿主是原生资源管理器，但是我期望改成我们的资源管理器」。截图 `屏幕截图 2026-12-19 153012.png`：`屏幕截图` 文件夹快捷方式双击后由 Windows Explorer 打开。
- 现状：`DesktopIconService::activate()`（`src/core/DesktopIconService.cpp:1074`）对非目录一律 `ShellExecuteExW(lpVerb=open, lpFile=lnk)` → Windows 解析 `.lnk` 后交给原生 explorer；`FileManagerService::openItem()` 同样直接 `ShellExecuteExW`。
- 规格：
  - 激活 `.lnk` 前用 `winutil::resolveShortcutTarget(path)` 解析目标：
    - 目标为目录（`GetFileAttributesW` 含 `FILE_ATTRIBUTE_DIRECTORY`）→ 走 Tender 文件窗口：桌面层 `emit openFolderRequested(target)`；文件窗口内 `navigate(target)`/打开目录；不得调 `ShellExecute` 唤起原生 Explorer。
    - 目标为文件/exe/脚本等 → 保持现有 ShellExecute / 应用打开行为（含管理员运行规则）。
    - 目标不存在/解析失败 → 按现有错误提示/回落原行为，不崩溃。
  - `.url`/本地 shell 文件夹快捷方式若解析为本机目录同样按目录处理；`.lnk` 自身图标仍保持真实 Shell 文件夹快捷方式图标（§11.2 / §32.9）。
  - 文件窗口内双击文件夹 `.lnk` 与桌面层保持一致；「打开文件所在的位置」仍按 §32.6 定位目标（目录则定位到父目录并选中该目录）。
- 验收：双击桌面 `屏幕截图` 文件夹快捷方式 → Tender 文件窗口打开目标目录，不弹原生资源管理器；.exe 快捷方式仍正常启动应用；文件窗口内双击目录快捷方式同样进 Tender。

### 32.4 悬停浮层宽度自适应（QQ 截图 918×200 过长）

- 用户原话：「这个那么长你做给谁看？宽度要自适应好吧」。截图 `屏幕截图 2026-12-19 152622.png`：`QQ` / `1 KB` 浮层固定 280 逻辑宽，右侧大片空白。
- 现状：`qml/DesktopLayer.qml` `hoverTip.width: 280` 写死。
- 规格：
  - 宽度按内容自适应：`width = clamp(max(titleText 宽度, sizeText 宽度) + 左右内边距, minW, maxW)`；建议 minW≈96–120，maxW≈300–320；短内容（QQ / 1 KB）浮层紧凑，长文件名在 maxW 处换行（`Text.Wrap`），大小行不换行/可省略。用 `TextMetrics` 或预计算宽度避免 QML 绑定循环；高度仍由 Column implicitHeight 决定。
  - 跟随鼠标偏移 +16/+20、贴边翻转/夹紧、300ms 延迟、目录「计算中… / ≥ xx（部分）」逻辑不变。
  - 桌面与任何使用该浮层的场景一致；无 QML 警告。
- 验收：`QQ` 文件浮层宽度贴近内容（无右侧空白）；长文件名在 maxW 处换行；贴右/下边缘翻转仍正常。

### 32.5 文件窗口重命名文字不居中（截图 216×226）

- 用户原话：「资源管理器的重命名文字不居中」。截图 `屏幕截图 2026-12-19 135146.png`：新建文件夹重命名框内文字左对齐（选中高亮靠左）。
- 现状：`qml/FileWindow.qml:1836` `renameInput`（`TextInput`）只设了 `verticalAlignment: TextInput.AlignVCenter`，缺 `horizontalAlignment: TextInput.AlignHCenter`；桌面卡片 `DesktopIconCard.qml` 的重命名输入已居中。
- 规格：文件窗口内联重命名输入框 `horizontalAlignment: TextInput.AlignHCenter`（与桌面一致），文字与选区高亮水平垂直居中；保留左右边距与超长文本可滚动；`F2` / 慢双击 / 新建文件夹自动进入重命名三种入口一致。
- 验收：文件窗口 F2/新建文件夹重命名时文字居中（截图对比桌面卡片行为一致）。

### 32.6 「打开文件所在的位置」应使用滚动条 + 选择定位文件/目录

- 用户原话：「打开文件所在位置后，应该使用滚动条+选择定位文件/目录」。截图 `屏幕截图 2026-12-19 145427.png`：Tender 文件窗口停在 `...\JetBrains\IntelliJ IDEA 2026.1\bin`，列表有 25 项但无选中高亮、无定位滚动。
- 现状/根因线索：
  - `ShellController::openFileWindow(const QString &path, const QString &select)`（`src/shell/ShellController.cpp:1761`）里 `Q_UNUSED(select)` —— `select` 参数根本没实现；`DesktopIconService::revealRequested` 连接只传 path，`openFileWindow(path)`；对文件路径靠 `FileManagerService::navigate` 转父目录 + select fileName 间接选中。
  - `FileManagerService::loadDirectory` 在更新模型后同步 `emit revealRequested(revealRow)`；`FileWindow.qml:2222` `onRevealRequested` 里 `if (row >= 0 && row < grid.count)` 可能因 GridView 尚未更新 count 而丢弃定位；且只设 `grid.currentIndex` + `positionViewAtIndex`，未确保 `File.selectRow/selected` 选中高亮可见、滚动条跟随。
  - 桌面 `openLocation` 对目录目标直接 `openFolderRequested(target)` 打开目标目录，而不是打开其父目录并选中该目录（用户要求文件/目录都支持定位选择）。
- 规格：
  - `openFileWindow(path, select)` 实现 `select`：`path` 为文件 → 导航父目录并选中文件名；`path` 为目录且 `select` 非空 → 导航该目录并选中 `select`；`path` 为目录且无 select → 正常打开目录。
  - 所有「打开文件所在的位置 / reveal」入口统一走「父目录（或目标目录）+ 选中目标 + 定位滚动」：
    - 桌面菜单（exe/lnk/普通文件；文件夹快捷方式目标为目录时定位父目录并选中目录本身，区别于普通激活进入目录）；
    - 文件窗口右键 `openLocation`（exe/lnk 解析目标后定位；目标可为文件或目录）；
    - 其他触发 `revealRequested` 的地方。
  - 选中生效：模型 `selectedPaths` 包含目标；卡片显示选中态（22%+2px accent）；状态栏选中信息更新。
  - 定位滚动：`GridView` 等列表 count 就绪后再定位（例如 QML 保存 `pendingRevealRow`，在 `countChanged`/`Qt.callLater` 时执行 `positionViewAtIndex(row, PositionAtCenter 或 EnsureVisible)`），确保目标行滚入可视区、右侧滚动条滚动到对应位置；目标不在当前视图或排序变化也能定位；不存在时安全无操作。
  - `ShellController` 桌面 `revealRequested` 连接改为传父目录 + 文件名（或重载 reveal 信号带 select），不要只传目标路径让 navigate 猜。
- 验收：桌面右键 IntelliJ IDEA 快捷方式「打开文件所在的位置」→ 文件窗口打开 `...\IntelliJ IDEA 2026.1\bin`，滚动到并高亮选中对应 exe（或目标文件）；多页/长列表（25+ 项）可见滚动条滚动且选中高亮；目录目标同理。

### 32.7 拖放互通：桌面 ↔ 资源管理器 ↔ 外部（窗口内浮层不出窗）

- 用户原话：「资源管理器不响应现在的桌面图标拖入，脱出也只限于资源管理器内显示浮层（移动、复制那个），出了资源管理器就啥都没了」。截图 `屏幕截图 2026-12-19 095558.png`：文件窗口内「→ 移动」动作浮层。
- 现状/根因线索：
  - **桌面 → 文件窗口**：桌面层是 `DesktopLayer` 全屏 `Window`；默认文件拖动是 QML `MouseArea` 内部拖（`dragMode==="files"`），只在指针移出桌面层窗口边界（`gx<0 || ... || gx>win.width`，全屏很难触发）时才 `App.startDesktopFileDrag(paths)` 启动原生 `QDrag`/CF_HDROP。指针移到 Tender 文件窗口（在桌面层之上）时仍未出桌面层边界 → 不会启动原生 OLE 拖放，文件窗口的 `DropArea`（文件夹卡片、面包屑、快速访问、当前目录背景）收不到 drop。
  - **文件窗口 → 外部**：`FileWindow` 的 `FileCard` 拖动触发 `App.startFileDrag`（原生 `QDrag`）但同时 `ShellController::startFileDragFrom` 用 1×1 透明 pixmap + 自定义指针，且「→ 移动/复制」`dragOverlay` 只是 `FileWindow` 内部的 QML 元素（`dragOverlay z: 3000`）；指针离开文件窗口后窗口内浮层不可见 → 出窗无任何动效/提示；同时需要排查出窗后原生 `QDrag` 投放到桌面层 `DropArea`/外部应用为何无效果（DesktopLayer 底部/外部 DropArea 是否作为 OLE drop target 生效、`DropArea.acceptProposedAction` / 文件 URL 解析 / 源窗口遮挡）。
  - 外部资源管理器 → 桌面/文件窗口：也需保持/补齐 DropArea（桌面文件夹、空白=移到桌面、底部垃圾桶=回收站；文件窗口文件夹卡片/面包屑/当前目录/快速访问）。
- 规格：
  - **桌面 → 资源管理器**：默认文件拖动期间实时判断指针下的窗口（`WindowFromPoint` / `App.fileWindowContainsPoint`）或指针离开桌面图标可交互层：一旦位于 Tender 文件窗口或其它外部窗口，立即结束 QML 跟随并启动原生 `App.startDesktopFileDrag(paths)`（CF_HDROP），把拖放交给系统 OLE；桌面卡片后续不拦截。文件窗口的 DropArea 必须接受该拖放（含多选整批，Ctrl=copy，默认 move，文件夹卡片/背景/面包屑/快速访问）；目标高亮 + 文本提示；drop 走现有 `File.dropPaths`。
  - **资源管理器 → 桌面/外部**：文件窗口拖拽出窗后：
    - 拖放必须可投放到桌面层：文件夹卡片/底部垃圾桶/空白桌面（按既有 `Desktop.dropPaths` 语义：空白桌面=移到桌面目录；垃圾桶=回收站；文件夹=移到/复制进入）；
    - 可投放到外部应用/Explorer（标准 CF_HDROP；不要用 1×1 透明 pixmap 把系统拖放反馈全抹掉，或保留自定义指针同时在出窗时提供始终可见的拖放指示——如独立的置顶跟随小窗/光标提示，禁止只在文件窗口内部可见）；
    - 拖出窗口时源窗口的 `dragOverlay` 不得留在窗口内错误位置；拖放结束/取消/Esc 清理浮层与状态；
    - 出窗时若指针在桌面图标之上的底部垃圾桶/文件夹，应显示对应高亮/提示（可由桌面层 DropArea 接管）。
  - **外部 → 桌面/资源管理器**：Explorer/文件窗口拖入桌面层文件夹/垃圾桶/空白与拖入文件窗口 DropArea 均可用（含 `drop.urls` 解析、`proposedAction` copy/move/link 映射、复制/移动语义正确）。
  - 测试约束：不得移动/删除真实桌面文件；验证用临时目录/临时桌面配置文件或只验证 hover 高亮不落盘，必要时用 scratch 中的副本。
- 验收矩阵：
  1. 桌面拖 1 个/多个图标到 Tender 文件窗口文件夹卡片/目录背景 → 文件实际移入（Ctrl 复制），原桌面图标消失/保留按 move/copy。
  2. 文件窗口拖文件到桌面空白处 → 文件出现在桌面（移到桌面目录）；拖到桌面文件夹图标 → 移入该文件夹；拖到底部垃圾桶 → 进回收站；拖到外部 Explorer/应用 → 成功放入且出窗有可见拖放反馈。
  3. 外部 Explorer 拖文件到桌面文件夹/垃圾桶/空白、拖到文件窗口文件夹/当前目录 → 正确 copy/move。

### 32.8 桌面图层修饰键分时语义 + 排序模式（Alt 保持；任意位置 + 网格吸附）

- 用户原话（2026-12-19 追加修订，覆盖前一轮误改的 Alt→Shift）：
  - 「不对！先ctrl+拖放是涂抹多选（桌面层你没做），先拖放+ctrl是复制（桌面层你也没做）」
  - 「先alt+拖放是排序其实不冲突（所以不用改了），而先拖放+alt是创建快捷方式（桌面层你也没做）请补上」
- **结论**：排序仍为 **Alt+拖动**（不改 Shift，`§31.8`/`§11.4` 原 Alt 描述恢复有效）；关键不是"哪个修饰键"，而是**修饰键按下时机**（按下前 vs 拖动开始后）。桌面层目前只做了 Alt-先按=排序与文件拖动，以下四种桌面层交互需补齐：先 Ctrl+拖动=涂抹多选、先 Alt+拖动=排序（已有，继续完善任意位置+吸附）、拖动开始后 Ctrl=复制、拖动开始后 Alt=创建快捷方式。

#### 32.8.1 修饰键分时语义（桌面层，先按 vs 拖动开始后）

| 操作顺序 | 手势 | 桌面层语义 | 说明 / 实现要点 |
|---|---|---|---|
| **先按 Ctrl 再拖** | 鼠标按下时/越过 5px 阈值前已按住 Ctrl | **涂抹多选（smudge selection）** | 与文件窗口 `FileWindow.qml:809-900` 的 Ctrl+拖动涂抹语义一致（Feel shelf）：按住 Ctrl 在图标/背景上拖动，沿路径/扫过的图标涂抹选择；锚点项已选中时反向擦除、未选中时添加；实时 `Desktop.setSelectedPaths`。**不启动文件拖动、不排序、不复制**；结束后不触发慢双击/单击改名。桌面现有空白框选：普通拖=框选（清空）、Shift+拖=追加框选（与文件窗口一致）；Ctrl+拖=涂抹，不再用 Ctrl 当追加框选。 |
| **先按 Alt 再拖** | 鼠标按下时/阈值前已按住 Alt | **排序/网格重排** | 保持第十二轮 Alt 排序（`computePreview` / `computeBlockPreview`），并加上 §32.8.2 任意位置+吸附；`autoArrange=true` 时禁用重排；不显示垃圾桶。 |
| 无修饰键拖动 | 默认 | **文件移动** | 移动无需快捷键；落文件夹=移到该目录（`move`）；落底部垃圾桶=回收站；拖出=原生 QDrag；落空白=无操作（见 §32.7）。 |
| **先拖放，再按 Ctrl** | 越过阈值进入文件拖动后（或松手瞬间）按 Ctrl | **复制（copy）** | 拖动模式保持 `files`（不回排序/不改涂抹）；动作实时切换为 copy：目标文件夹高亮/提示显示「复制 / 复制到 X」；落文件夹 `dropPaths(paths, folder, "copy")`；落空白桌面按 copy 复制到桌面目录（`dropPaths(paths, "", "copy")`；默认 move 落空白仍无操作）；落垃圾桶仍回收站（忽略 Ctrl）；拖出到外部时为原生 QDrag 提议 `CopyAction`（`startDesktopFileDrag` 需支持动作参数或按当前按键状态）。 |
| **先拖放，再按 Alt** | 越过阈值进入文件拖动后（或松手瞬间）按 Alt | **创建快捷方式（link / .lnk）** | 动作实时切换为 link：提示/指示符显示「创建快捷方式 / 在 X 创建快捷方式」；落文件夹→在目标目录为每个源创建 `.lnk` 快捷方式（指向源；重名用 `FileTransferService::duplicateName` 避让）；落空白桌面→在桌面目录创建快捷方式；落垃圾桶仍回收站（忽略 Alt，或按用户确认语义：回收站始终移入回收站）；拖出外部提议 `LinkAction`；不移动/删除源。 |

- **同时按住 Ctrl+Alt / 按下顺序边界**：未单独定义；建议按下前同时 Ctrl+Alt 时 Ctrl（涂抹）优先，拖动开始后同时 Ctrl+Alt 时 Ctrl（复制）优先（或与文件窗口 `dragActionModifier()` 口径统一，实现时在 spec 注明并自测）。修饰键在越过 5px 阈值时锁存**模式**（smudge/reorder/files），拖动开始后只允许改变**动作**（move/copy/link），不允许中途切模式。
- **动作实时检测**：桌面层拖动中不能只依赖松手 `event.modifiers`；需在每次 `cardMoved` 读取 `event.modifiers`，并兼容「鼠标不动、只按/松 Ctrl 或 Alt」的情况（可复用 / 对齐 `ShellController::dragActionModifier()` 的 `GetAsyncKeyState` 轮询，或拖动期间短定时器/按键事件更新），使提示与目标高亮即时切换（与文件窗口 `dragOverlay` 行为一致）。
- **C++ 落地**：
  - `DesktopIconService::dropPaths(paths, targetPath, action)` 增加 `"link"` 分支：将 `FileManagerService.cpp:185-223` 匿名命名空间的 `createShellShortcut` 提取为共享 helper（例如 `FileTransferService::createShellShortcut` 或 `Win32Util`），在目标目录为每个源创建 `.lnk`（重复名避让）；`action` 现支持 `move`/`copy`/`link`（回收站目标仍 delete）。
  - `ShellController::startDesktopFileDrag(paths)` 增加可选 action/当前修饰键参数（或 QDrag 内根据 Ctrl/Alt 选择 `Qt::LinkAction`/`Qt::CopyAction` + `drag.exec` 允许集合），出窗外部拖放同样支持复制/快捷方式；拖放完成刷新桌面。
  - 桌面层文件拖动 dropPaths 处理与文件窗口共享（文件窗口已实现 `dropPaths` link/copy/move 与 `dragActionModifier`，行为对齐）。
- 验收：
  - Ctrl 先按住拖过 3 个图标 → 3 个被涂抹选中（再次拖过已选项则擦除），无文件移动/复制、无排序；鼠标松开选中保留。
  - Alt 先按住拖动 → 排序/重排（见 §32.8.2）；不创建快捷方式。
  - 拖起图标后再按 Ctrl 拖到文件夹松手 → 目标文件夹得到副本、源保留；提示/高亮显示复制；拖到空白桌面松手=复制到桌面。
  - 拖起图标后再按 Alt 拖到文件夹/空白桌面松手 → 目标处生成 `.lnk` 快捷方式（指向源），源保留；提示显示创建快捷方式；外部拖出按 LinkAction。
  - 拖动中按/松 Ctrl/Alt（鼠标不移动）提示即时切换；松开修饰键恢复移动；Alt 先按与拖动后按互不串模式。

#### 32.8.2 排序模式（Alt）任意位置 + 网格吸附（原 §32.8 内容，Alt 不变）

- 用户原话：「桌面图标层，无论何种模式现在都不支持任意位置+网格吸附，请你在排序模式完善」。
- 现状：Alt 排序模式已有 `computePreview`（单卡链式让位）与 `computeBlockPreview`（多选块），拖卡跟指针 1:1（`baseSlot*cell + dragDx/dragDy`）无吸附动画/无吸附指示；目标槽用指针中心 `floor((cx-pad)/cell)` 计算，存在空槽/任意行列放置能力但未按"任意位置 + 网格吸附"做完整交互（且受 `cols`/夹紧、让位语义影响）。
- 规格（在 **Alt** 排序模式完善；默认文件拖动模式仍是文件操作，不改变；`event.modifiers & Qt.AltModifier` 在越过阈值瞬间锁存，途中不切换）：
  - **任意位置**：图标可拖到桌面网格任意空格（任意列 `0..cols-1`、任意行 `row>=0`，允许留空/不连续，不强制紧凑排列；`autoArrange=true` 时仍禁用自由重排）。跨行跨列、跳格、多选块任意 delta 均支持；页边界不越界（`col` 夹紧 0..cols-1、`row>=0`，并限制在可见桌面/工作区内避免拖出可视区；若未来翻页按每页约束）。
  - **网格吸附**：拖动过程中源卡/多选块按最近槽位（或磁吸阈值）吸附到目标网格槽，显示吸附预览/目标槽高亮（磁吸落点以卡片中心/指针最近槽中心计算，松手落最终吸附槽），不要只存在于松手后的 commit；松手写盘 `desktop-icons.json` 对应 `(col,row)`（翻页后含 page）。保留 180ms OutBack 1.04 让位动效、无 settle 收尾、先 commitLayout 后清状态。
  - **占用/让位**：落空槽 → 图标吸附到该槽并允许旧槽留空；落占用槽 → 保留现有同页让位/交换逻辑（单卡链式/多选块区分，多选允许推开/交换、超出容量停最后合法偏移）；空槽语义与 `autoArrange` 行为保持。
  - 右键「自动排列图标」仍可一键紧凑；关闭自动排列后保留用户散落布局并在重启后恢复。
  - `DesktopLayer.qml` 需清理「拖卡始终 1:1 不吸附」的旧行为（默认文件拖动保持 1:1 跟手、不吸附；仅 Alt 排序吸附）。
- 验收：Alt 拖 1 个图标到任意空格（含第 5 列第 3 行等远距离空槽）→ 拖动中吸附指示可见、松手写盘该槽，重启保持；拖到占用槽让位/交换正确；框选多选块拖到任意 delta 保持相对槽位；autoArrange=true 禁止重排；默认拖动仍为文件移动（无需修饰键）；Alt+拖动=排序；拖动后再按 Alt=快捷方式（§32.8.1）不混淆。

### 32.9 高清图标源替换（桌面 + 全系统图标）

- 用户原话：「我看现在的图标好糊啊，你有无别的办法得到清晰的？有的话，也将本系统其他涉及图标的地方替换源」。
- 根因（已定位）：
  - `FileManagerService::shellFileTypeIcon`（`src/core/FileManagerService.cpp:710`）使用 `SHGFI_ICON | SHGFI_LARGEICON`（32×32）后放大到 96（`imageFromHIcon`），桌面 `DesktopIconCard` 48 逻辑（DPR 1.5 需 72+ 物理）/文件窗口 52 逻辑都被 32px 放大 → 糊。
  - `Win32Util::exeIcon`（`src/core/Win32Util.cpp:112`）同样 `SHGFI_LARGEICON` 32px（用于 pinned/start/taskbar 路径应用等）。
  - `AppRegistry::shellIconForItem`（`src/core/AppRegistry.cpp:28`）虽用 `IShellItemImageFactory` 但传 `size=32`（`AppRegistry.cpp:234`）。
  - 缩略图：`FileManagerService::shellThumbnail(path, 96)` / `applyVideoThumbnails` 96、桌面 `shellThumbnail(path, 96)`；QML `FileCard` `sourceSize: 104`、`DesktopIconCard` `sourceSize: 96`，未按 DPR 取图 → 高 DPI 糊。
  - 相关调用点/缓存 key：`IconStore`（`src/core/IconProvider.cpp`）内存缓存 key `fic:` / `fext:` / `dthumb:` / `vthumb:` / AppRegistry `i1...`、`fp%1` 等；旧低清图会按旧 key 复用，换源需同步升级 key 版本/清理缓存。
- 规格：
  - 统一高清取图 helper（建议放 `Win32Util`/`FileIconTheme` 共享）：
    - 文件/类型图标：优先 `IShellItemImageFactory::GetImage(SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK)` 请求 256×256（或 192/128 按 DPI），支持 `SHIL_JUMBO`（256）作为 Shell 图标列表 fallback；扩展名无实际文件时用 `SHGetFileInfoW(SHGFI_SYSICONINDEX|SHGFI_USEFILEATTRIBUTES)` + `SHGetImageList(SHIL_JUMBO/SHIL_EXTRALARGE)` 取系统图标列表（256/48）；仅在拿不到大图时才用 32px，但不得把 32 放大冒充高清（QImage 只允许向下缩放，使用 `ScaledSize`/`FastTransformation`? 用 Smooth 下采样）。
    - `.exe/.lnk/.url` 用 per-file Shell 高清图标；`.md` 等普通文件用关联应用/类型图标高清源（见 §32.2）。
    - 缩略图：Shell `IShellItemImageFactory` 请求 256（至少 2×逻辑尺寸）；`QImageReader` 图片兜底按 DPR 目标尺寸（96*ceil(DPR) 或 192/256）缩放；`IconStore` 存 256 级图像，QML `Image.sourceSize` 按 `Screen.devicePixelRatio * 逻辑尺寸` 请求（如 48×1.5=72/96×DPR 或直接 256 让 provider 下采样）；避免放大。
    - 缓存 key 版本升级（如 `fic2:`/`fext2:`/`dthumb2:`/`vthumb2:`/AppRegistry icon key 版本）确保旧糊图不复用；IconStore/各调用点一致。
  - 全系统替换范围（逐项审计并换源）：
    - 文件窗口 `FileCard`（应用图标 `iconKey`、自定义 .ico/缩略图 `iconFile`）、文件选择器 `FilePickerService`/`FilePickerWindow`（复用 `applyShellFileIcons`）；
    - 桌面图标层 `DesktopIconService`（`fic:`/`fext:`/`dthumb:`）；
    - 应用列表/启动屏/任务栏固定应用：`AppRegistry`（`shellIconForItem` 32→256）、`Win32Util::exeIcon`（pinned/start/taskbar path apps）、`ShellController::pinnedAppInfo` 的 `fp%1` 缓存与 32px `exeIcon`；
    - 其它 `IconStore`/`sourceSize` 硬编码（104/96/32/48 等）逐处核查；不涉及自绘矢量图标（FileGlyph/TenderGlyph）。
  - 性能：256px 取图放异步线程（复用现有 icon worker pool），缓存命中避免重复；内存与加载耗时在验收中记录。
- 验收：150% DPI 下桌面/文件窗口/启动屏/任务栏图标明显锐利（截图裁切对比无 32→96 模糊）；缩略图清晰；`--desktop-probe` iconKey 显示新版本前缀；文件窗口与桌面同文件图标一致；无 QML 警告；缓存版本升级后旧 key 不再命中。

### 32.10 桌面图标层 z-order 不变量（P0：严格壁纸之上、所有窗口之下，永不在顶层）

- 用户原话：「桌面图标层，现在我点击他会短暂位于顶层——这是无论何时都不可容忍的！事实上，桌面图标层什么时候都是严格位于壁纸之上，紧贴壁纸层，并在所有窗口之下的一层」。
- 现状/根因线索：
  - `DesktopShellHost::reapplyLayer`（`src/core/DesktopShellHost.cpp:182`）设 `owner=Progman` + `HWND_BOTTOM`（`SetWindowPos`），并靠 1s `m_guardTimer`（`guardTick`）复位；但点击桌面层会激活该 Qt `Window`，激活/前景切换会让窗口暂时被系统或 Qt 提到 z-order 上层，直到下一次 guard（最长 ~1s）才被压回，期间可见闪到顶层。
  - `DesktopLayer.qml` 中 `Window.active`、`rootItem.forceActiveFocus()`、菜单/拖动/重命名等都可能导致激活；`enableDesktopLayer` 里 `show()` + `activate()` 也要满足不变量。
- 规格（硬不变量，任何时刻成立）：
  - 桌面图标层始终**严格位于壁纸层之上**（壁纸层：静态桌面/Progman/DefView 隐藏层及 Dyn `TenderWallpaperHost`，紧贴壁纸层）且**严格位于所有普通窗口之下**（包括 Tender 自己的 PageWindow/StartScreen/FileWindow/Taskbar/Flyout/菜单/通知与其它进程窗口）；禁止任何瞬时置顶（点击、双击、框选、右键菜单、重命名、拖动、键盘快捷键、切换焦点、显示/隐藏窗口、DWM/explorer 重启、Win+D、DPI/分辨率变化）。
  - 技术方向（实现时选稳妥组合并验证）：
    1. 消除激活引起的抬升：给桌面层 HWND 设 `WS_EX_NOACTIVATE`（或拦截 `WM_MOUSEACTIVATE` 返回 `MA_NOACTIVATE` / `WM_ACTIVATE` 立即处理），并保留点击后键盘快捷键可用（需验证焦点/输入；必要时在 mousePress 时用受控方式获取键盘焦点而不改变 z-order，或把桌面快捷键通过全局钩子路由）；
    2. 即时压回：在桌面层 HWND 的原生事件里（`WM_WINDOWPOSCHANGING`/`WM_WINDOWPOSCHANGED`/`WM_ACTIVATE`/`WM_NCACTIVATE`）或 `QQuickWindow::activeChanged` 信号中同步 `SetWindowPos(hwnd, HWND_BOTTOM, ..., SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE)`，不要等 1s `guardTick`；若 Windows 不允许某事件里改 z，则用 `SetWinEventHook`（EVENT_SYSTEM_FOREGROUND / EVENT_OBJECT_REORDER 等）即时纠正 + 缩短/增强 guard；
    3. 保证相对壁纸的紧贴：按当前 z 链把层插在壁纸 host（`TenderWallpaperHost`/隐藏 DefView/Progman）之后、所有普通窗口之前，而不是笼统 `HWND_BOTTOM` 后仍被激活窗抬升；Dyn 开启/关闭、壁纸切换、DefView 隐藏/恢复时重新计算；
    4. 任何 UI 操作（菜单/重命名/拖动）不得调用 `show()`/`raise()`/`requestActivate()` 把层置顶；如菜单由独立 `Popup`/窗口渲染，也必须遵守同一 z 顺序或保持在层窗口内（不置顶）。
  - 验收工具：写探针（native `EnumWindows`/`GetWindow` z 链采样 + `SetWinEventHook`/定时 ≤16ms 采样），在有普通窗口覆盖桌面区域时，对桌面层执行点击图标/双击/右键菜单/拖动/重命名/键盘快捷键，全程验证：`DesktopLayer` 始终在普通窗口之下且紧贴壁纸层之上，0 帧在上层；键盘快捷键仍有效；Dyn 壁纸仍显示在层下方；重启 explorer/Win+D 后不变量保持。
- 备注：此条优先级最高（P0），修复前不再以「点击桌面图标」作为通过标准。

### 32.11 本轮实现顺序与默认口径

建议顺序：1) §32.10 z-order 不变量（P0）；2) §32.1 文件窗口 hover + §32.5 重命名居中 + §32.4 浮层自适应（小改）；3) §32.2/§32.3 图标关联与文件夹快捷方式 host + §32.9 高清图标全系统；4) §32.6 打开位置定位滚动；5) §32.7 双向拖放互通；6) §32.8 修饰键分时语义 + 排序模式任意位置+网格吸附；7) §32.12 桌面快捷键对齐。
默认口径：未特别说明处沿用既有行为与用户已确认规格；本轮所有改动完成后按硬规矩构建 + ctest + 部署 dist，并补手测/探针记录。

### 32.12 桌面图标层快捷键对齐资源管理器（桌面层缺失补齐）

- 用户原话：「桌面图标层你连快捷键都没做？大姐啊，资源管理器有什么，桌面上能借鉴则借鉴好吧？」
  含义：以 Tender 文件窗口（用户称资源管理器）的快捷键为基准，桌面层能用的全部补齐并保持行为一致；不能照搬的（地址栏/前进后退/关闭窗口）在 spec 注明不适用。
- 现状（已核对代码）：
  - `DesktopLayer.qml::handleKey` 现有：Esc（关菜单/取消框选/取消拖动/取消重命名/清选）、F2（仅单选）、Delete / Shift+Delete（调 `requestDelete`，确认行为沿用设置）、Return/Enter（`openSelected` 打开全部选中）、Ctrl+A（`Desktop.selectAll`）、Ctrl+Shift+C（`Desktop.copyPath("")` 复制首个选中项路径）、F5（`Desktop.refresh`）、方向键 `moveSelection`（在已有图标中按几何方向跳选）。
  - 已有：慢双击名称重命名（`handleNameClick` + 1500ms/双击间隔）、框选、Ctrl+拖涂抹（§32.8 待补）、F2 重命名（单选）。
  - **缺失（相对 `FileWindow.qml` 快捷键）：** `Ctrl+C`（`FileWindow.qml:2329` → `File.copySelection`）、`Ctrl+X`（`:2334` → `File.cutSelection`）、`Ctrl+V`（`:2339` → `File.paste`）、`Ctrl+Z`（`:2354` → `File.undoLastAction`）、`Ctrl+Shift+N`（`:2322` → 新建目录并自动进入重命名）、`Ctrl+Shift+Return`（`:2317` → 以管理员身份运行一次，仅 exe/lnk）、以及统一的 `shortcutsBlocked` 守卫（菜单/确认框/重命名/框选/拖动中不触发）。
  - 不适用于桌面层（资源管理器专属）：`Ctrl+W`（关闭文件窗口）、`Ctrl+L`（地址栏编辑）、`Alt+Left/Right/Up` 与 `Backspace`（目录历史/上一级）；桌面无地址栏/历史栈，勿绑定。
- 规格：桌面层快捷键以 `FileWindow.qml` 为准逐项对齐（行为/修饰键/启用条件一致），并共享剪贴板与撤销通道：
  | 快捷键 | 桌面层行为（对齐资源管理器） | 实现要点/证据 |
  |---|---|---|
  | `Ctrl+C` | 复制选中图标路径到系统剪贴板（`CF_HDROP` + Preferred DropEffect copy），清除已有 cut 态 | 复用 `FileManagerService::writeClipboardPaths(paths, false)`；选中为空则无操作；桌面图标保持选中/可继续粘贴 |
  | `Ctrl+X` | 剪切选中图标（写剪贴板 cut + 桌面卡片 cut 态：`opacity`/半透明），再次按同一批可取消（与 `FileManagerService::cutSelection` 的切换语义一致） | 桌面卡片支持 `cut` 状态视觉；与文件窗口共享剪贴板，可跨窗口剪切/粘贴 |
  | `Ctrl+V` | 粘贴剪贴板文件到桌面：若选中项是单个目录则粘贴进该目录，否则粘贴到桌面目录（当前用户桌面）；cut=move、否则 copy；保留重名避让；完成后刷新 | 复用 `FileManagerService::readClipboardPaths` + `FileTransferService`；与文件窗口互相粘贴；空剪贴板/无效源安全无操作；粘贴成功清 cut 态 |
  | `Ctrl+Shift+N` | 在桌面新建目录并立即进入内联重命名（与菜单「新建目录」同路径） | 复用现有 `DesktopIconService` pendingNewFolder 机制（`invokeContextMenu("newFolder", "")` / 菜单项快捷键标签已有 Ctrl+Shift+N，但 `handleKey` 没实现） |
  | `Ctrl+Shift+Return` | 对单选 exe/lnk 以管理员身份运行一次（不改持久设置） | 复用 `DesktopIconService::runAsAdminOnce(path)`；非 exe/lnk 或多选/无选不触发；与 `FileWindow.qml:2317` 一致 |
  | `Ctrl+Z` | 撤销最近一次桌面文件操作（回收站删除还原、重命名、新建目录、粘贴/剪切移动、拖放移动/复制等，按现有撤销栈能力） | 桌面层需接入撤销栈（`DesktopIconService` 增加 `canUndo/undoLastAction` 或共享 `FileManagerService` 撤销栈/`buildUndoPlan`）；`ShellController` 已有 `undoActionRequested` 路径可复用；无历史时无操作；快捷键仅在可撤销时 enabled |
  | `Ctrl+Shift+C` | 复制选中项路径（已有；保持与资源管理器一致：有选中时复制首项/当前选中路径，空选安全） | `Desktop.copyPath("")` 已实现；确认多选语义与文件窗口一致 |
  | `F2` | 重命名单选图标（已有；多选时与资源管理器一致不触发或明确仅首项） | 保持 `selectedPaths.length===1`；重命名框居中（§32.5） |
  | `Delete` / `Shift+Delete` | 移入回收站 / 永久删除（已有；确认遵循设置，`Shift+Delete` 永久+确认） | 已有 `requestDelete(modifiers & Shift)`；确认框打开时其他快捷键禁用 |
  | `Return/Enter` | 打开选中项（已有；多选逐个打开） | `openSelected`；空选无操作；文件夹快捷方式按 §32.3 进 Tender |
  | `Ctrl+A` | 全选桌面图标（已有） | `Desktop.selectAll`；重命名/菜单/框选/拖动中阻止 |
  | `F5` | 刷新桌面（已有） | `Desktop.refresh`；重命名中不触发（避免编辑丢焦点） |
  | `Esc` | 依次：关菜单 → 取消框选/涂抹 → 取消拖动 → 取消重命名 → 清空选择（已有；补 smudge/marquee 状态） | 与 `FileWindow.qml:2290` 顺序对齐；确认框打开时由 Dialog 处理 |
  | 方向键/慢双击/F2 | 方向键移动选中（已有，可保留几何最近）；慢双击/F2 重命名（已有） | 与文件窗口行为对齐；方向键在菜单/重命名/拖动时不接管 |
  | `Ctrl+W`/`Ctrl+L`/`Alt+Left/Right/Up`/`Backspace` | **不适用，不绑定** | 桌面无地址栏/历史/关闭文件窗口 |
- 统一守卫与焦点：
  - `shortcutsBlocked = menuOpen || confirmDialog.open || renamePath.length > 0 || marqueePressed || marqueeActive || dragMoved || dragPath.length > 0`；除 Esc/确认框自身交互外，上述快捷键均要求 `!shortcutsBlocked`（与 `FileWindow.qml` 的 `win.shortcutsBlocked` 对齐）。
  - 桌面层 keyboard focus 需与 §32.10/§13.1 z-order 不变量共存：点击桌面后快捷键生效但桌面层不得因此抬升到其它窗口之上（可能需要无激活焦点/全局路由方案，见 §32.10）。
  - 快捷键应同时支持 `DesktopLayer.qml` `handleKey` 或 `Shortcut` 任一实现方式，但修饰键冲突要处理：Ctrl+C/X/V/Z/Shift+N/Shift+Return/Shift+C 与 Alt 排序、Ctrl 涂抹不冲突；`Ctrl+Shift+C` 优先于 `Ctrl+C`（handleKey 需先判断带 Shift）。
  - 右键菜单 `shortcut` 标签同步（新建目录 Ctrl+Shift+N、重命名 F2、复制文件地址 Ctrl+Shift+C 等已有；如补其它带快捷键项同步显示）。
- 验收（逐项真机/自动化）：
  - 桌面选中 2 项 Ctrl+C → 在文件窗口 Ctrl+V 得到 2 份副本；文件窗口 Ctrl+C → 桌面 Ctrl+V 到桌面目录出现副本；Ctrl+X 后粘贴为移动且 desktop 卡片出现 cut 淡显/可取消；跨窗口往返内容正确。
  - 桌面 Ctrl+Shift+N → 桌面出现「新建文件夹」并自动选中进入重命名，回车保存；Esc 取消重命名但目录保留（与文件窗口新建目录行为一致）。
  - Ctrl+Z：桌面删除到回收站后 Ctrl+Z 还原；重命名后 Ctrl+Z 改回；粘贴/移动后 Ctrl+Z 按现有 undo 语义还原；无历史时快捷键无效。
  - 单选 exe/lnk 按 Ctrl+Shift+Return 触发一次管理员运行（用测试 exe/探针验证，不实际提权可断言调用路径）；多选/普通文件不触发。
  - 菜单/重命名/确认框/拖动/涂抹期间按 Ctrl+C/X/V/Z/N/A/F5/F2/Return 均不误触发；Esc 逐层取消；方向键/F2/Delete/Return 原有行为不回归。
  - 桌面层 z-order 不变量仍满足（快捷键操作不使层置顶）。
- 实现顺序：并入 §32.11 第 6/7 项之后；完成后再统一 ctest + 冒烟 + 自动部署。

## 33. 2026-12-19 用户追加待办：内嵌终端（ConPTY）与「唤起即置顶」（仅记录，未实现）

> 触发：用户指出 cmd 与资源管理器的 Z 坐标难以管理，问 ConPTY 方案是否可行，可行则收入待办；目标「唤起哪个窗口，哪个窗口就在顶层」（老问题尚未解决）。

- **决策（可行，收入待办，不并入第十三轮）**：
  1. **内嵌终端 / cmd 呈现 → 走 ConPTY（CreatePseudoConsole）**：伪控制台只给管道，不弹 conhost；Tender 自建 QML 终端视图解析 VT 序列、键盘/粘贴写回伪控制台（Windows Terminal 同路线）。适配 Win10 1809+ / 本机 Win11 26300。需新建终端页面与 PTY 会话管理；属于独立大功能，待排期。
  2. **「把现有原生窗口搬进自己窗口」（SetParent / DWM 缩略图 / 注入子类化）→ 不采用为产品方案**：conhost/Explorer 有独立输入队列、焦点、DPI、生命周期与 Windows Terminal 委托问题，容易白窗/焦点丢失；只可做探测态。Explorer 窗口（WinUI/XAML shell 宿主）尤其不可靠。
  3. **「唤起哪个窗口，哪个窗口就在顶层」= 独立窗口激活/前台管理需求，和 ConPTY 解耦**：ConPTY 解决 Tender 内部 cmd（无需外部窗口）；但 Explorer 仍是外部窗口，需要 Tender 在启动/唤起时可靠置前（ShellExecute 返回、AllowSetForegroundWindow、AttachThreadInput/SetForegroundWindow、若最小化先 ShowWindow(SW_RESTORE)、必要时用任务栏/窗口激活路径），并排查 Windows 前台锁导致「唤起窗口不在顶层」的老问题。此条独立列入待办，用户点名后排期。
- 未改任何代码/未构建/未部署（本轮继续完成第十三轮实现时仅记录）。

## 34. 2026-12-19 已确认待实现：Alt 排序磁吸顺滑化（仅记录，不实现）

> 用户反馈：现有 Alt 排序网格吸附「不太顺滑，没有中间态」；确认方案后指示**只写文档、不要实现**。

- 现状问题：Alt 排序时拖卡 `x/y` 直接绑定离散目标槽中心，跨格瞬间跳变、无连续中间位置；被让位卡已有 180ms OutBack 1.04。
- 方案（**逻辑槽位离散 + 视觉位置连续**）：
  1. **连续跟手底 + 磁吸混合**：保留 1:1 跟手基准 `raw = 起点槽 + 指针位移`；目标槽取卡中心最近槽但加滞回（卡中心越过格界 55–60% 或停留 40ms 才切换，防格边抖动）；按卡中心到目标槽中心距离做磁吸权重（靠近槽中心 ≈25% 格内权重 1，向外 `smoothstep` 衰减到 0），视觉位置 = `lerp(raw, 目标槽中心, weight)`，全程有连续中间态不瞬移。
  2. **弹簧/阻尼跟随**：视觉坐标用 `SpringAnimation`（或 60fps 阻尼跟随，刚度 ≈260、阻尼 ≈28）追混合位置；跨格约 120–160ms 滑过去带轻微惯性；目标槽高亮框淡入/缩放 120ms；被让位卡保留 180ms OutBack 1.04（可调 160ms OutCubic 更顺）。
  3. **多选块**：只平滑锚点卡坐标，块内其他选中卡跟随同一平滑位移增量，保持相对槽位；预览仍用 `computeBlockPreview` 的离散槽位。
  4. **松手收尾**：`commitLayout` 立刻写目标槽（防旧槽闪回）；同时保留视觉偏移，用 90–130ms OutCubic/OutBack 1.02 落到槽中心后清除临时偏移/浮层。
  5. **范围**：仅 Alt 排序启用磁吸；默认文件拖动仍 1:1 跟手不吸附；`autoArrange=true` 禁用；边界夹紧不变；`reducedMotion` 时动画 1ms。
  6. **验收**：帧级采样 `dragVisualX/Y` + `previewMap`：跨格单帧位移不超阈值、无瞬移帧；松手落点与 `desktop-icons.json` 一致；让位动画/多选/边界/autoArrange 回归通过。

## 35. 2026-12-19 用户追加待办：拖入拖出复制/快捷方式浮层（仅记录，未实现）

- 用户原话：「图标拖入拖出，你还没做复制、快捷方式的浮层呢」。
- 缺口：
  1. 桌面图标拖出桌面层/进入文件窗口触发原生 OLE 拖放后，桌面层 `dragHint` 浮层消失，只剩系统 OLE 光标；无 Tender 风格「复制到 X / 在 X 创建快捷方式 / 移到 X」跟随浮层，拖后 Ctrl/Alt 动作切换在出窗后不可见。
  2. 文件窗口拖出窗口后 `dragOverlay`（窗口内 QML z:3000）不可见；出窗投放到桌面/外部应用缺持续可见的复制/快捷方式提示。
  3. 外部文件拖入桌面层/文件窗口 DropArea 缺统一「复制/移动/创建快捷方式」落点 hint 浮层（目前仅 DropArea 高亮）。
- 待实现方向：OLE 拖放期间用独立置顶无激活跟随小窗（Tool + NOACTIVATE，随光标、显示 Tender 动作 pill，按 `GetAsyncKeyState` 实时切换 copy/link/move）或保留原生 cursor + 自建 drag image；结束/Esc/取消清理、不抢焦点；`reducedMotion` 简化。用户点名后排期。

## 36. 2026-12-19 第十四轮实现记录（ConPTY 窗口终端、置顶激活、拖放浮层、Alt 排序顺滑化）

> 已实现、ctest 78 passed + tokens、部署 dist（SHA256 `aab351ad7a0d65332602557e7be37385791a9abba1eabc632fe96d94cdb02eb4`）。

- **内嵌窗口式终端（ConPTY，采用独立窗口，不是全屏页面）**
  - `TerminalEmulator`（VT 解析：CSI 光标/擦除/SGR 16/256/truecolor/宽字符/DEC 模式/OSC 标题/DSR；scrollback）与 `TerminalService`（`CreatePseudoConsole` + 管道线程 + 尺寸同步 + 输入/粘贴 + 重启/关闭 + `--terminal-probe` JSON 探针），`TerminalImageProvider` 输出帧。
  - `TerminalWindow.qml`：窗口式（objectName `terminalWindow`，可拖动、8 向 `ResizeHandle` 缩放、最小化/最大化/关闭、双击标题栏最大化、`snapWindow(direction)` 接 Win+方向键（左右贴半屏、上最大化、下还原）；最大化/还原/贴半边带缩放过渡动画与圆角/不透明切换（`reducedMotion` 尊重）；标题显示命令与 cols×rows；`App.openTerminal`/`closeTerminal`，RunWindow 输入 `cmd`/`powershell` 直接打开；文件窗口/桌面「在终端中打开」也进入该窗口。旧全屏 `TerminalPage.qml` 已删除/不再使用。
- **唤起即置顶（`WindowRaise`）**
  - `winraise::launchAndRaise(launcher)`：启动前快照可见应用窗口，`AllowSetForegroundWindow(ASFW_ANY)` 后调用 `ShellExecuteExW`（取 PID）；2.8 秒内每 35ms 扫新窗口或同 PID 窗口并 `raiseWindow`（SW_RESTORE、AttachThreadInput、SetForegroundWindow、失败时 TOPMOST/NOTOPMOST 往返兜底、SwitchToThisWindow）。接入 `AppRegistry::launch`（含 UWP + shell 回退）、`AppRegistry::openLocation`、`DesktopIconService::activate/openInExplorer/runAsAdminOnce`、`FileManagerService::openWithExecutable/openInExplorer`、`main.cpp` 的启动/打开路径。
- **全局拖放动作浮层（`DragOverlay`）**
  - `DragOverlay.qml`（objectName `dragOverlayWindow`，Frameless + StaysOnTop + Tool + WindowDoesNotAcceptFocus + TransparentForInput；胶囊显示 `→ 移到 X` / `＋ 复制到 X` / `↗ 在 X 创建快捷方式` / `🗑`），`ShellController` 16ms 跟随光标并保持置顶、不抢焦点；桌面/文件窗口自身拖动与外部 OLE 拖放进入 Tender 时统一通过 `App.beginExternalDragHint/updateExternalDragHint/endExternalDragHint` 驱动；`FileWindow`/`DesktopLayer` 的 DropArea 与卡片路径更新提示、离开后延迟收尾，结束/取消清理状态。删除了旧窗口内 `dragOverlay` 元素。
- **Alt 排序磁吸顺滑化（SPEC-FILE-MANAGER §34 / SPEC-DESKTOP-ICONS §13.10 已落地）**
  - `DesktopLayer.qml`：连续跟手底 `reorderRawX/Y` + 滞回目标槽（40ms dwell）+ 磁吸 `smoothstep` 混合 `reorderBlendX/Y` + 弹簧阻尼 `reorderVisX/Y`（40ms 计时器）+ 松手 120ms 收尾动画；多选块跟随同一视觉位移增量；`autoArrange` 禁用；`reducedMotion` 无动画。文件拖动仍 1:1 跟手。
- **修复/收尾**
  - `WindowTracker` 缓存进程路径、`RunService` 终端命令拦截、`WindowRaise` 相关调用方补齐头文件与 pid 输出（UWP pid 用 `quint32` 中转）。
  - 探针实测：`--terminal-probe` 收到 `TENDER_PTY_OK` 且输入 `echo TENDER_INPUT_OK` 正常回显；窗口 `term3.png` 视觉验收为窗口式终端；`ctest`：core 78 passed + tokens。
  - 未实现项：§34 已并入本轮落地；剩余待办为桌面翻页（§12，默认关）、旧 §4 中「外部 Explorer 窗口本身置前」持续审计；用户曾问「能否继承当前终端外观（omp TUI）」后暂决定「别急着砍掉，先试试」，因此终端保持为实验性窗口功能。


## 37. 2026-12-19 用户追加待办：cmd 接管 powershell / 控制台 / 终端 / WSL（至少 Win+R omp）（仅记录，未实现）

> 用户原话：「使用cmd接管当前的powershell、控制台、终端和wsl（或者至少实现在winr输入omp打开的是我们这个）」。本轮只写文档，不改代码、不构建、不部署。

- **目标分层**：
  1. **最小必达**：Win+R 输入 `omp`（含 `omp --help` 等参数/路径）由 Tender 接管，打开 Tender 的窗口式 ConPTY 终端 `TerminalWindow` 并运行 `omp`，不弹外部 Windows Terminal / conhost；解析 `omp` 来源走 PATH / `where.exe` / 常见安装位置（含 `.cmd` shim），透传参数与起始目录，失败给出明确错误（找不到命令/启动失败）而不静默无反应。
  2. **扩展接管**：Tender 自身入口的 `cmd`、`powershell`、`pwsh`、`wsl`/`wsl.exe`（含 `-d <distro>` 等参数）统一进入 `TerminalWindow`：文件管理器/桌面「在终端中打开」、`RunWindow` 输入命令、Win+R 命令路由；`TerminalService` 支持可配置 shell/argv（默认 `cmd.exe`/`powershell.exe`，新增 `wsl.exe` 等）、起始目录与环境变量，ConPTY 交互、resize、退出/重启行为与现有一致。
  3. **边界**：不改系统默认终端/终端委托（不写注册表 `HKCU\Console\%%Startup`），不劫持系统 Explorer/开始菜单启动的外部 conhost/Windows Terminal；仅 Tender 自己的入口与 Win+R 路由接管，避免影响系统其它应用。
- **实现落点（建议）**：`RunService` 命令解析与 `RunWindow` 拦截（现仅 `cmd`/`powershell`，`ShellController::openTerminal`/`RunService` runCommand）；`ShellController` Win+R 拦截路径与 `HotkeyHook::runTapped`；`TerminalService::start` 接受完整命令行/argv + startDir（ConPTY 已具备）；`main.cpp` CLI 探针（`--terminal-command` 已可指定命令，验证用 `omp --help` / `wsl -l -q`）。
- **验收**：
  - Win+R 输入 `omp` 回车 → 出现 Tender `TerminalWindow`，其中正在运行 omp；任务栏/Alt+Tab 不出现外部 Windows Terminal/conhost；带参数（如 `omp --version`）与起始目录生效。
  - `RunWindow` 输入 `cmd` / `powershell` / `pwsh` / `wsl` 分别进入窗口终端；wsl 提示符可交互、exit 后窗口行为一致；WSL 不可用时提示错误不崩溃。
  - `TerminalService` 重启/关闭/8 向缩放/Win+方向键不回归；`ctest` 加新命令解析单测；系统默认终端注册表未被修改。
  - 注：**不继承 omp TUI 外观**，见 §36 开放问题；「继承当前终端外观」属另一项设计。

### 37.1 2026-12-19 用户补充确认：需要接管 PS / WSL / 终端 / 控制台

- 用户原话：「需要接管 PS / WSL / 终端 / 控制台」（接在上一条「另外，你没有接管 ps、wsl、终端和控制台吧？」之后）。**确认这是要做的任务，不再只是可选待办**；目前仍未实现（现状见 §39.5）。
- 范围建议（实现前与用户确认细节，但默认按「全量接管」设计）：
  1. **Tender 入口全接管**：Win+R `RunWindow`/`ShellController::runRawInput` 解析 `cmd`、`powershell`、`pwsh`、`wsl`/`wsl.exe`（含 `-d <distro>`、`-e` 等参数）、`omp`（含参数/路径、`.cmd` shim 解析）及 `wt` 等终端类命令，全部打开 Tender 内嵌 ConPTY `TerminalWindow` 并透传 argv/cwd；不弹外部 Windows Terminal/conhost；找不到命令给出错误提示不静默。
  2. **Tender 文件管理器/桌面入口**：右键/工具栏/文件窗口「在终端中打开」支持选择默认 shell（cmd/powershell/pwsh/wsl）并在 `TerminalWindow` 启动；`TerminalService` 扩展可配置 shell/argv/startDir/env，`wsl` 作为可执行入口（`wsl.exe` + 参数），退出/重启/缩放/复制粘贴/Win+方向键保持。
  3. **Windows 控制台默认终端接管（关键/难度最高，需评估实现）**：利用 Windows 11 的「默认终端应用」机制（per-user `HKCU\Console\%%Startup` 的 `DelegationConsole`/`DelegationTerminal` + 实现 COM `ITerminalHandoff`/`ITerminalHandoff2` 握手），让其它程序新开的控制台进程交给 Tender 的终端窗口承载；**不写 HKLM、不需要管理员、不注入 explorer/其它进程**；需在 Tender 退出/崩溃时恢复原默认终端，并保留「恢复原生终端」设置/CLI，build 变化失败自动回退原生。该机制未文档化/随 Windows build 变化，需先做可行性探针与更新免疫评估；不把 Windows Terminal 应用本体替换掉（`wt.exe` 仍可被 Tender 入口改走），只接管控制台宿主默认目标与 Tender 入口。
  4. **边界**：不做 DLL 注入/杀改第三方进程；不删除/破坏系统 PowerShell/WSL/Windows Terminal；所有改动可在设置页一键关闭并恢复。
- 验收（待实现）：从 Explorer/快捷方式/其它程序新开的 cmd/PS/WSL 控制台进入 Tender 终端（若默认终端方案落地）；Win+R 输入 `cmd`/`powershell`/`pwsh`/`wsl`/`omp` 及其参数均进 Tender 窗口终端；退出 Tender 后默认终端恢复；`ctest` 命令解析单测 + `--terminal-command` 探针；零 HKLM/零管理员/零注入、无系统文件改动。

## 38. 2026-12-19 用户追加待办：桌面移动浮层 + Alt 排序去预选框/提速（仅记录，未实现）

> 用户原话：「桌面目前还缺少移动的浮层，小补一下」「Alt 排序：不要预选框（即吸附位置），且移动速度加快（我指的是被拖动的图标）」。本轮只写文档，不改代码、不构建、不部署。

### 38.1 桌面自身文件拖动的顶层跟随浮层

- **现状**：桌面默认（`files`）拖动的提示只在 `DesktopLayer.qml` 内部 `dragHint`（z:850，`DesktopLayer.qml:1810`）显示，且 `dragHintFor()` 在空白桌面上对 `move` 返回空字符串（只有悬停文件夹/垃圾桶、或 copy/link 才有文字）；`DesktopLayer` 位于桌面层底部（z-order 不变量），浮层可能被普通窗口遮挡。第十四轮的顶层无激活 `DragOverlay` 目前只被外部 OLE 拖入与文件窗口拖出等路径使用，桌面自身拖动没有统一走顶层浮层。
- **要求**：桌面自身 `files` 拖动（move / copy / link / 垃圾桶、多选）统一显示顶层置顶无激活跟随 pill（复用 `qml/DragOverlay.qml` + `ShellController` 的跟随/定时清理机制，不抢焦点、不改焦点）：至少有动作与目标文案，例如「移动」「移动（N 项）」「移到 X」「复制到 X」「在 X 创建快捷方式」「移入回收站」；目标为空时也显示「移动 / 移动 N 项」；拖动开始、目标变化（按 Ctrl/Alt）、垃圾桶高亮、松手/取消/出窗/窗口失焦均同步更新与清理；避免与窗口内旧 `dragHint` 重复（移除/隐藏旧内层提示；外部 OLE 拖入行为不回归）；`reducedMotion` 可简化动画；多显示器 DPR 与光标偏移沿用现有原则。
- **验收**：桌面拖动任意图标（空白处/文件夹/垃圾桶、move/copy/link、单选/多选）时顶层 pill 持续跟随光标且不被其它窗口遮挡；进入/离开文件夹或垃圾桶、按/松 Ctrl/Alt 文案实时切换；松手/取消/Esc/拖出桌面层后 pill 立即消失；文件窗口与外部拖入既有浮层不回归。

### 38.2 Alt 排序：去掉吸附目标预选框 + 加快被拖动图标移动

- **去掉预选框**：删除 `DesktopLayer.qml` 的 `reorderIndicator` 吸附目标槽高亮框（`qml/DesktopLayer.qml:1523-1543`，绑定 `previewMap[dragPath]` 的圆角矩形/描边），Alt 排序过程中不再绘制任何「吸附位置」预览框；网格目标槽计算、`previewMap` 让位/交换与松手落盘保持。
- **加快被拖动图标**：当前 `reorderTimer` 弹簧参数 `k = 260, c = 28`（`qml/DesktopLayer.qml:1284-1320`），视觉跟随/跨格响应约 120–160ms，用户反馈被拖动图标偏慢；提高跟随速度（如 `k ≈ 520–650`、`c ≈ 34–42`，或降低阻尼/提高步长，令跨格视觉到位约 60–90ms 且无明显过冲）；多选块保持同一视觉位移增量同步提速；松手收尾 `reorderSettleAnim` 115ms 可缩短至约 80–100ms（OutCubic/OutBack 1.02）；`reducedMotion` 仍立即到位；仅 Alt 排序生效，普通文件拖动维持 1:1 跟手；滞回 40ms dwell 与 smoothstep 磁吸仍保留，仅调整响应速度与移除预选框。
- **验收**：Alt 拖动全程无目标槽矩形/描边/预选框；被拖动图标跟手明显更紧、跨格响应 ≤约 90ms、无瞬移/抖动/松手回弹；松手落点与 `desktop-icons.json` 一致；多选块、占用让位、边界夹紧、`autoArrange` / `reducedMotion` 回归通过。

## 39. 2026-12-19 第十九轮用户反馈与下一步大任务（仅记录，不实现；待办）

> 用户本轮要求「请回答我的问题，并将以上内容记入待办和spec，别实现」。本轮只写文档，不改代码、不构建、不部署、不提交。仓库基线 `083dbcf`（dist SHA256 `9dd8a125993b4ced976273a7d6876da3e87ab4d03f5f84dfcf92d2d0d1f650e5`）。

### 39.1 已知 bug 与 UI 调整（待实现）

1. **Win+滚轮后松开 Win 弹出启动屏**：根因与修复方向见 `SPEC-DESKTOP-ICONS.md` §18.1（`DesktopLayer.qml` 的 `pageWheel` 消费滚轮未置 `HotkeyState::m_winCombo`，Win-up 走 `start` action）。位置：`qml/DesktopLayer.qml` `pageWheel`、`src/shell/HotkeyState.cpp:139-168`、`src/shell/HotkeyHook.cpp`。
2. **文件窗口右下角路径不随选中文件变化（应为文件优先）**：
   - 现象（截图 `屏幕截图 2026-12-19 210422.png`）：顶部面包屑已进入目录 `...\Big3-A-Review\信息系统`，选中了其中某文件，但右下角仍显示目录路径 `C:\Users\37549\Desktop\Big3-A-Review\信息系统`。
   - 根因：`qml/FileWindow.qml:2041-2048` `statusRight.text` 绑定 `File.viewPathText`；`FileManagerService::viewPathText()`（`FileManagerService.cpp:1569-1575`）恒返回当前目录 `m_path`，通知仅 `pathChanged`；单选中完整路径已有 `FileManagerService::selectedFullName()`（`FileManagerService.cpp:1591`，`Q_PROPERTY` NOTIFY `selectionChanged`，`FileManagerService.h:45`）但未使用。
   - 规格：右下角路径显示优先级 = **单选中的文件/目录完整路径（selectedFullName） > 当前目录路径（viewPathText）**；多选时可显示首个选中项或保持目录路径（实现时定并一致）；绑定需同时响应 `selectionChanged` 与 `pathChanged`（如新增 `statusPathText` 属性或 QML 绑定 `selectedFullName` 非空时优先）。底部左侧 `statusText`（项数/已选/大小）不变。
3. **开始按钮（Win 徽标）重设计为「T / 竹蜻蜓」并自设计动效**：
   - 范围：`qml/Taskbar.qml:318-380` 左下角开始按钮（当前四个圆角方块）；重设计为字母 **T** 造型、意象类似竹蜻蜓（旋翼/柄），并设计悬停/按下/激活/launch 动效（M3 Expressive、`reducedMotion` 退化；保留现有无障碍名称/命中区/悬停胶囊与激活态）。
   - 用户原话：「重新设计为T，类似于竹蜻蜓，你自己设计动效（左下角win徽标）」。
4. **设置页文案清理（用户截图 IMG6–IMG12）**：删除/简化下列展示文本（功能不改）：
   - `qml/pages/SettingsPage.qml:537`：`实验性：桌面翻页（Win+PgUp/PgDn、Win+1..9、Win+滚轮、边缘按钮与跨页拖动）` → 去掉「实验性：」并简化（不再括号罗列快捷键/功能）。
   - `qml/pages/SettingsPage.qml:581`：删除整段长说明（`桌面快捷方式/程序显示真实图标，图片与视频显示缩略图，其余保持自绘 FileGlyph；拖动默认移动文件（Alt+拖动为排序），拖到底部垃圾桶直接移入回收站；悬停显示名称与大小，右键菜单收进「显示更多选项」。退出 Tender 或用 --restore-desktop 会恢复原生桌面。不改 HKLM、不需要管理员、不注入任何进程。`）。
   - `qml/pages/SettingsPage.qml:266`：`开机自启（写入 HKCU Run）` → 去掉 `（写入 HKCU Run）`。
   - `qml/pages/SettingsPage.qml:347`：`Win+T 打开 Tender 任务管理器（Ctrl+Shift+Esc 留给系统）` → 去掉括号（保留 `Win+T 打开 Tender 任务管理器`）。
   - `qml/pages/SettingsPage.qml:397`：`使用替代任务栏（隐藏 Windows 原生任务栏）` → 去掉括号（或按用户「去掉」只留前句）。
   - `qml/pages/SettingsPage.qml:435`：`接管文件夹打开（HKCU 文件夹动词）` → 去掉括号；相关说明 `qml/pages/SettingsPage.qml:508` 也一并精简（删除或缩短 HKCU/重定向说明；实现时确认对应用户截图）。
   - 实施时统一检查其它设置页长说明与括号注解，避免同类文案残留；保留必要风险/状态文字。

### 39.2 下一步大任务 1：屏蔽原生窗口贴靠浮层并自行接管（评估：Tender 自窗口可行；全局不可行/不做）

- **用户需求**：拖动窗口到屏幕**上/左/右**边缘时，屏蔽 Windows 11 出现的贴靠布局/Snap Assist 浮层（截图 IMG13/IMG14），由 Tender 自己实现并接管贴靠布局与预览。
- **现状与触发机制**：
  - `qml/FileWindow.qml:1128`、`qml/TerminalWindow.qml:431` 标题栏拖动调用 `win.startSystemMove()`（Qt 进入系统移动循环，由 Windows shell/DefWindowProc 负责边缘吸附、最大化预览和 Snap Layouts/Snap Assist 浮层）。已有 `applySnapGeometry()`/`snapWindow(direction)` 与 `ShellController` Win+方向键路由（`HotkeyState.cpp:333-348`），可复用几何逻辑。
  - 原生贴靠 UI 在 explorer/DWM/shell 侧，不提供公开拦截 API；Tender 原则禁止注入 explorer/系统进程、禁止改系统文件/HKLM。
- **可行性结论**：
  1. **Tender 自己的窗口（FileWindow/TerminalWindow/任何自绘标题栏窗口）→ 可行**：去掉 `startSystemMove()` 系统移动循环，改为自实现标题栏拖动（鼠标捕获 + `setPosition/setGeometry`，处理 DPI/多屏/最大化还原比例）；因为不进入 OS 移动循环，Windows 不再触发边缘 Snap Layouts 浮层。Tender 自绘贴靠：边缘热区判定（上=最大化/网格、左/右=半屏、角=1/4）、顶层无激活非抢焦点预览浮层（复用 `DragOverlay` 模式，`WindowStaysOnTopHint|Tool|WindowDoesNotAcceptFocus|TransparentForInput`）、多种布局模板（2/3 列、1/2+1/2、1/4 等）、松手动画落到目标几何；与现有 `snapWindow()`/Win+方向键/最大化状态/多显示器/DPI/`reducedMotion` 统一。
  2. **其它进程窗口（Explorer/第三方应用）→ 不可行（在零注入、零系统改动前提下）**：无法阻止其原生边缘吸附/浮层；只能靠全局策略（`SystemParametersInfo`/注册表关闭 Snap）影响全系统，违反更新免疫与用户原则，不做。结论：只接管 Tender 窗口；若未来用户要「全系统屏蔽」需重新评估并明确例外。
- **风险/验收要点**：自绘拖动需保证跟手无抖动、窗口最大化/还原/贴靠状态机一致、多显示器与 DPI、不遮挡输入法/菜单、TerminalWindow 8 向缩放不回归；真机验证拖动到上/左/右边缘不出现原生浮层、仅出现 Tender 预览并正确落位；外部应用仍使用系统原生贴靠（不干预）。
- **工作量**：中等（主要在自绘窗口拖动抽象 + 贴靠服务/预览浮层 + 各窗口接线）；待用户点名排期。

### 39.3 下一步大任务 2：铜雀主 PIN 与应用 PIN 增加人脸识别（OpenCV 特征提取；评估：技术可行，作为便捷解锁、PIN 兜底）

- **现状（代码事实）**：`src/core/LockService.h` 已有全局主 PIN `m_pin`（`LockPinRecord`，PBKDF2 哈希）与每条应用规则的 `LockRule::pin`（`std::optional<LockPinRecord>`，`setRulePin/verifyRulePin`），锁定时 `LockOverlay.qml` 输入 PIN 后解锁；`LockService` 不包含人脸/摄像头逻辑。
- **可行性结论**：**可行**，但定位应为「**便捷解锁因子**」，不能替代 PIN 的安全语义（PIN/密保/恢复码保留；失败或不可用时回退 PIN；守卫/锁定计数沿用 `PinGuard`）。
  - **特征提取方案**：
    - 推荐：OpenCV `FaceDetectorYN`（YuNet ONNX，轻量人脸检测对齐）+ `cv::FaceRecognizerSF`（SFace 128 维 embedding，余弦相似度，阈值可调；OpenCV ≥4.5.4 的 objdetect/face 模块，需附带 ONNX 模型文件）。
    - 轻量备选：OpenCV contrib `cv::face::LBPHFaceRecognizer`（无需大模型、CPU 快），但对光照/姿态/遮挡脆弱、抗照片欺骗弱，仅建议实验/低安全档。
    - 不建议用 ORB/SIFT 关键点对整脸做「特征提取」匹配（人脸非刚体、纹理弱，稳定性差）。
  - **工程依赖与成本**：当前 `CMakeLists.txt` 未链接 OpenCV 与 Qt Multimedia；需引入 C++ OpenCV（core/imgproc/objdetect/face 或 dnn）与摄像头采集（Qt6 Multimedia 或 Media Foundation），并把模型/运行库打入 dist（体积/打包/许可要评估）；或独立子进程（增加进程与 IPC，不优先）。摄像头 640×480@10–15fps 下 YuNet+SFace CPU 实时足够（本机 13 代 i5/新机均可行）。
  - **存储与安全**：只保存加密的人脸模板（embedding）而非原图：使用 DPAPI（`CryptProtectData`）或与 `lock.json` 同级的本地加密字段，绑定当前 Windows 用户；`lock.json` 结构扩展需版本兼容与迁移；主 PIN 模板与每规则应用 PIN 模板分别对应（可配置规则继承主模板或独立录入）；录入需多角度多帧样本取平均/多模板；阈值需控制 FAR/FRR；**照片/屏幕欺骗**无法仅靠 LBPH/SFace 防住，可选活体检测（眨眼/轻微转头/纹理反光）或明确告知安全等级低于 Windows Hello；绝不上传、不存原图、无摄像头时隐藏/禁用入口。
  - **UX 集成**：`LockOverlay` 锁定主 PIN/应用 PIN 时先尝试人脸（显示摄像头预览/检测状态，匹配成功自动走现有解锁路径并清 guard；失败 N 次/超时/无摄像头回退 PIN 输入）；`LockPage` 设置页增加人脸录入/删除/开关与状态；锁屏/全屏/暂停规则保持现状；相机资源在解锁/隐藏时立即释放（指示灯熄灭）。
  - **验收**：主 PIN 与人脸解锁/应用规则人脸解锁分别通过；无摄像头/拒绝/模糊/错误人脸回退 PIN 且不绕过 guard；模板加密不落明文原图；`lock.json` 旧版本兼容；`ctest` 新增特征匹配/阈值/记录序列化单测；部署后 dist 摄像头工作。
- **待确认（实现前）**：人脸是「替代 PIN（OR）」还是「PIN 后二次验证（AND）」；每应用规则独立模板还是共享主模板；是否做活体检测与可接受误识率；是否允许引入 OpenCV 依赖体积。

#### 39.3.1 2026-12-19 用户追加问题答复：歪脸 / 轻度侧脸 / 遮一半

- **歪脸（平面内旋转/roll）→ 可以较好克服**：检测到人脸后用 5 点关键点（双眼/鼻尖/嘴角）做相似变换对齐（旋转/缩放/平移）到标准正脸裁剪，再提取 embedding；一般 ±30–45° roll 可归一化。录入时也包含少量歪头样本更稳。
- **不太严重的侧脸（yaw）→ 有条件可以**：SFace 等模型对轻度 yaw 有一定容忍，但正面检测器（YuNet/Haar）在 yaw 超过约 20–30° 时容易丢失关键点或检测失败。措施：多角度录入（正脸 + 左右约 15–25° 各 2–3 张）形成多模板取最大相似度；检测阈值放宽/使用更强检测器（SCRFD/RetinaFace ONNX，OpenCV DNN 可跑）改善大角度检测；对齐后再提取。**不保证**大角度（>35–45°）或只露半侧脸的识别；不达标时提示转正/重试或回退 PIN。
- **遮一半（脸部大面积遮挡）→ 不保证，默认不依赖**：普通 OpenCV 人脸识别（SFace/LBPH/Haar/YuNet）在眼/鼻/嘴被遮住约半脸时，检测可能直接失败或 embedding 严重漂移；阈值放宽会显著提高误识（把别人认成本人）。建议做质量/遮挡判定（关键点置信度、可见区域比例、embedding 质量）→ 判定不可用并回退 PIN；如确实需要口罩/半脸识别需专用遮挡鲁棒模型或局部可见区域匹配，属于额外研究项，不作为首版承诺/安全依据。
- **实现口径**：人脸识别是便捷因子（OR，匹配成功即解锁；PIN/密保/恢复码始终保底）；录入多角度多帧模板、阈值按本机 FAR/FRR 校准；低质量/遮挡/大角度直接判失败不硬凑；可选活体检测（眨眼/轻微转头）降低照片/屏幕欺骗。

#### 39.3.2 2026-12-19 用户确认交互：锁屏触发后立即自动人脸识别并直接解锁

- **用户原话/需求**：「具体的设计我想是触发锁屏界面后立刻人脸识别，通过直接解锁」。
- **设计规格（待实现）**：
  1. **触发即识别**：主 PIN 锁屏（`LockOverlay` / 铜雀主锁）或应用规则锁屏（`LockService` 命中规则显示锁屏）触发并显示后，**立即**启动人脸采集与识别循环（不等用户点按钮）：显示轻量状态/预览（如「正在识别人脸…」/小预览窗，不遮挡 PIN 键盘），后台 10–15fps 检测+对齐+embedding 匹配；匹配成功（连续 2–3 帧稳定高于阈值且通过活体/质量检查）**直接走现有解锁成功路径**（主 PIN：解锁/关闭遮罩；应用规则：记录该规则解锁会话并隐藏遮罩），无需再按 PIN/回车。
  2. **失败/回退**：无人脸、摄像头不存在/被占用、超时（如 3–5s）、低质量/遮挡/多人/陌生脸时保持锁屏并正常显示 PIN/密保入口；人脸失败可给简短提示并允许重试，但不能绕过 `PinGuard`/锁定规则；多次失败或「切换到 PIN」后暂停人脸直到下次锁定/重新触发，避免反复弹相机。
  3. **隐私/资源**：相机仅在锁屏遮罩可见且人脸开关开启时打开，解锁成功/取消/关闭/隐藏时立即停止并释放（系统相机指示灯熄灭）；不保存原图/视频，只存加密 embedding；无摄像头时设置页禁用入口并回退 PIN；锁屏触发前不常驻预览（若为了「立刻」延迟可评估仅预热的方案，默认不预热）。
  4. **主 PIN 与应用 PIN 独立**：主 PIN 锁屏用主人脸模板；应用规则锁屏优先使用该规则 `LockRule::pin` 对应的人脸模板，未单独录制的规则可按设置决定是否继承主模板或禁用（实现前确认）；两个入口都支持自动人脸直接解锁。
  5. **验收**：触发锁屏后无需点击即可自动识别并解锁（正确人脸）；歪脸可解锁；轻度侧脸多模板下可解锁；遮挡半脸/陌生人/无摄像头不误放行并回退 PIN；解锁后相机指示灯立即灭；`ctest` 覆盖匹配阈值/模板迁移/状态机，真机验证主 PIN 与应用规则两类锁屏。

### 39.4 启动屏帮助卡片（最后做）

- 在 StartScreen 增加「帮助」卡片 = 本系统使用说明书，**简洁、面向小白**（Tender 是什么、常用 Win 键/翻页/任务栏/开始屏/文件窗口/桌面/锁屏/托盘/设置等最短上手路径，配图或键帽；不写开发内幕）。
- 用户明确：**放在所有任务完成之后最后开启/实现**（避免功能变动后说明书过期）。

### 39.5 当前 PS / WSL / 终端 / 控制台接管状态（回答用户）

- **没有系统级接管**：未修改系统默认终端/终端委托（无 `HKCU\Console\%%Startup`）、未劫持外部 Windows Terminal/conhost/PowerShell/WSL，未注入或替换外部终端进程；其它应用及 Explorer 启动的 PS/WSL/终端/控制台保持原样。
- **已有的仅 Tender 自身入口**：
  - Win+R（Tender 自己的 `RunWindow` / `ShellController::runRawInput`）输入单独 `cmd`/`cmd.exe`/`powershell`/`powershell.exe`/`pwsh`/`pwsh.exe`（非管理员）→ 打开 Tender 内嵌 ConPTY `TerminalWindow`（`ShellController.cpp:2892-2910`）；带参数/`wsl`/`omp` 目前不走该分支（未拦截）。
  - 文件管理器/桌面「在终端中打开」→ Tender `TerminalWindow`；`--terminal-command` 可跑指定命令。
  - `SPEC-FILE-MANAGER.md` §37 的「Win+R omp / wsl / pwsh 等扩展接管」仍是**未实现待办**（只记录）。
- 结论：用户问「没有接管 ps、wsl、终端和控制台吧？」→ **对，目前没有接管系统级 PS/WSL/终端/控制台**；只做了 Tender 自己 RunWindow 的 cmd/powershell/pwsh 到内嵌终端。**用户随后确认「需要接管 PS / WSL / 终端 / 控制台」**，已按 §37.1 记录为待实现任务（含 Tender 入口全接管 + Windows 默认终端 handoff 评估，零注入/零 HKLM/可恢复；当前仍未实现）。

### 39.6 QQ 来信悬停时左上角闪现窗口随后正常显示（诊断，待复现取证）

- **现象（截图 IMG15）**：QQ 来信后鼠标悬停 QQ 图标（任务栏/托盘溢出区域），屏幕左上角一闪出现一个窗口，随后在正确位置显示 QQ 浮层/预览。
- **可能根因（按代码证据排序，需真机取证确认）**：
  1. **Tender 辅助窗口先 `visible=true` 后定位**：`qml/Taskbar.qml:1346-1365` 的 `tipWindow` 是独立顶层 `Window`（`Qt.Tool | StaysOnTop | DoesNotAcceptFocus | TransparentForInput`），`visible: win.tipVisible && displayTipText.length>0`，`x/y` 依赖 `win.tipCenterX/tipTopY`；`showTip()` 里 `item.mapToGlobal(...)` 计算坐标。QQ 来信触发窗口列表/注意态刷新（`Taskbar.qml` `syncWindows`/Repeater 重建）时若 `mapToGlobal` 在 delegate 未布局/重建瞬间返回接近 (0,0)，或 `tipVisible` 先置真而绑定坐标未更新，窗口会先出现在左上角一帧，随后移动/重算到正确位置。`NotificationToast.qml` 若在设置 geometry 前先 show 也有同样风险（需查其 show 流程）。
  2. **QQ/原生托盘溢出自身窗口**：如果闪现在左上角的 HWND 属于 `QQ.exe` 或 Windows 原生溢出岛/QQ 浮层（Tender 通过 `TrayProbe` 打开原生托盘溢出岛，QQ 悬停浮层由 QQ 自己创建），则是第三方窗口先显示后定位，与 Tender 无关。
- **诊断/复现步骤（实现前先做）**：写 scratch 探针用 `SetWinEventHook(EVENT_OBJECT_SHOW)` 或 16ms `EnumWindows` 记录闪现窗口的 `pid/类名/标题/rect/visible`，在 QQ 来信后悬停复现：若 HWND 属于 Tender 且类为 `Qt683QWindowToolSaveBits`/tipWindow → 按 1 修；若属于 QQ/explorer → 确认是第三方/原生行为并记录（不改系统）。
  - 若为 1：所有顶层辅助窗口在 `visible=true` 前先设置最终 `x/y`（或 `setPosition` 后再 `show`），`tipWindow` 增加 hover 项有效性/已布局守卫（`width>0` 且 item 可见时才显示），仓库窗口列表重建时 `hideTip()` 并取消 `tipTimer`，hover 移动时同步更新坐标；`NotificationToast` 同理预定位。验收：重复 QQ 来信悬停 20 次截图/录屏无左上角闪现，正常位置提示不受影响。
- 归类：UI 闪烁 bug（P1，待真机取证后修）；不影响桌面/文件窗口功能。

### 39.7 本轮明确不做

- 本轮只更新 spec/handoff/待办，**不实现**上述任何代码改动；不构建、不部署、不提交。

## 40. 2026-12-19 第二十轮实现记录（小修、开始按钮、Snap 接管、QQ 闪窗、终端接管）

- **§39.1 小修与 UI**：
  - Win+滚轮：`HotkeyState::markWinCombo()` + `HotkeyHook::markWinComboConsumed()` + `ShellController::markWinComboConsumed()`；`DesktopLayer.qml` `pageWheel` 在消费 Win+滚轮时调用 `App.markWinComboConsumed()`（边界/动画中同样标记），Win-up 走 combo 不再弹启动屏；普通 Win 单击仍弹启动。
  - 文件窗口右下角路径：`FileWindow.qml` `statusRight` 优先显示 `File.selectedFullName`（单选文件/目录完整路径），否则回退 `File.viewPathText`。
  - 开始按钮：`TenderGlyph.qml` `drawWin` 重设计为「T + 竹蜻蜓」旋翼（静止为 T 字横杆 + 竖柄；悬停/启动时双叶绕轴摆动、光环/阴影上浮；激活态轴心强调色；`reducedMotion` 直接静帧）；`Taskbar.qml` 保留悬停胶囊与命中区并补 `Accessible.name/role/description`。
  - 设置页文案清理：`SettingsPage.qml` 去掉「实验性：」与快捷键长括号、删除桌面长说明段、去掉「写入 HKCU Run / 保留系统 / 隐藏原生任务栏 / HKCU 文件夹动词」等括号与长说明，并精简通知/隐藏文件/终端/Unlock 说明。
- **§39.2 Snap 接管**：新增 `qml/components/WindowSnapDrag.qml` 与 `qml/SnapPreview.qml`；`FileWindow`/`TerminalWindow` 标题栏去掉 `startSystemMove()` 改自绘拖动（最大化/贴靠态按指针比例还原、阈值 4px、双击切换最大化）；拖到屏幕边缘显示顶层无激活、输入透明、先定位后显示的 Tender 贴靠预览（左/右半屏、上最大化、左上/右上 1/4、下 1/2），松手调用现有 `applySnapGeometry` / `toggleMaximize`；`ShellController::showSnapPreview/hideSnapPreview` 通过 `setGeometry` 设置逻辑尺寸（不再用 Win32 `SetWindowPos` 传逻辑像素，避免高 DPI 下预览缩小），仅 TOPMOST 提升用 `SWP_NOMOVE|SWP_NOSIZE`。
- **§39.6 QQ 悬停左上角闪窗（代码侧诊断 + 修复）**：`Taskbar.qml` `tipWindow` 原为 `visible` 绑定 + 声明式 `x/y`（首次显示/列表重建瞬间可能先以旧坐标显示一帧）；改为 `visible:false` 初始 `x/y=-10000`，所有显示经 `ShellController::showTooltipAt()` 先 `setGeometry` 再 `show()`；`showTip/showStatusTip` 增加 `item.visible && width>0` 与全局坐标落在任务栏附近的校验；`syncWindows` 结构性变化（增删/重排）先 `hideTip()`，非结构性变化后 `Qt.callLater(refreshTip)` 重锚并更新标题文本；hover 移动实时 `updateTipAnchor`；`NotificationToast.qml` 初始位置也移出屏外。按用户要求未对 QQ 真机自测。
- **§37.1 终端接管**：
  - 新增 `src/core/TerminalCommand.{h,cpp}`：纯解析 `cmd`/`powershell`/`pwsh`/`wsl`/`omp`/`wt`（含参数、`.cmd/.bat` shim 经 `cmd /d /s /c`、PATH+PATHEXT+常见安装目录解析、`wt -d/-p/new-tab` 映射），缺失命令返回明确中文错误；`RunService::executeLine` 在非管理员路径先经 `setTerminalLauncher` 路由到 Tender `TerminalWindow`（Win+R 回车与候选 Tab 均生效）；删除 `runRawInput` 旧特判。
  - `TerminalService`：`startWithEnv(directory, command, env)`（合并环境块 `CREATE_UNICODE_ENVIRONMENT`）、`restart()` 记忆上次启动参数、`fail(message)`、`launchName` 属性；`TerminalWindow` 重启改调 `Terminal.restart()` 并在标题回退显示 launchName；设置页新增终端默认 shell（cmd/PowerShell/pwsh/WSL）选择（`terminal.shell`），文件管理器/桌面「在终端中打开」按配置 shell 启动。
  - **Windows 11 默认终端 handoff（已实现并实测）**：新增 `src/core/DefaultTerminal.{h,cpp}`：定位已安装 Windows Terminal 包内 `OpenConsoleProxy.dll` 并复制到配置目录；写 HKCU `Console\%%Startup`（`DelegationConsole={2EACA947-...}` WT OpenConsole，`DelegationTerminal={D6E1F8E2-...}` Tender）及 HKCU 类/接口代理注册（`LocalServer32 = "<exe>" --defterm-handoff`）；进程内注册 COM 类工厂实现 `ITerminalHandoff3::EstablishPtyHandoff`（创建双向重叠命名管道，返回 client 端句柄，保留 server 端；复制 signal/reference/server/client 句柄并 queued 投递到 GUI 线程）；`TerminalService::attachHandoff` 接入已有 ConPTY（OVERLAPPED 读、输入写同一双向管道、resize 写 `(8, cols, rows)` 信号包、watcher 等 client 进程退出、关闭时先关闭 signal/ref 让 OpenConsole 发 CTRL_CLOSE，超时才终止 client）；设置页新增「接管系统默认终端」开关与状态文本；`--defterm-restore` CLI；启用前备份原值到 `defterm-backup.json`，正常退出/关闭开关恢复原值，崩溃残留由下次启动 `recoverStale()` 恢复；Tender 已有终端会话运行时拒绝 handoff（返回 E_FAIL，回退原生控制台）。
  - 实测（scratch `dist-smoke` + `TENDER_CONFIG_DIR`）：`--terminal-probe --terminal-command "wt -d C:/tmp cmd /c echo TENDER_WT_OK"` 与 `"omp --version"` 输出正确；`--show-terminal --terminal-command "omp --version"` 截图确认窗口式终端显示 `omp/19.8.4`；启用默认终端后新开 `cmd /c echo DEFFTERM2_OK` 被 Tender `TerminalWindow` 接管显示输出，退出后 `HKCU\Console\%%Startup` 恢复为 `{00000000-...}`、备份文件删除。
- **验证**：`ctest --preset windows-msvc-release` 全绿（core + tokens，新增 `terminalCommandResolution`、`hotkeyWinComboConsumedByWheel`）；scratch PostMessage 拖动 `fileWindow` 到左边缘：拖动中 `snapPreviewWindow` 与目标左半屏矩形一致，松手后 `fileWindow` 落位 `(0,0,746,885)`（左半屏）。

### 40.1 修正：Win+R 终端路由独立开关

- 用户反馈取消「接管系统默认终端」后 Win+R 输入 `omp` 仍由 Tender 终端打开。根因：`RunService::executeLine` 的终端路由之前无条件启用，不受系统默认终端开关控制。
- 修复：新增 `Settings::terminalRunTakeoverEnabled()`（键 `terminal.runTakeover`，新配置默认 true；旧配置若显式写有 `terminal.defaultTerminalEnabled` 且无新键则迁移为该值；用户当前 false 配置迁移为 false）；`RunService::setTerminalTakeoverEnabled(bool)` 控制是否走终端路由，关闭后终端类命令回退原生 ShellExecute；设置页新增「Win+R / 运行框终端命令由 Tender 运行」开关；单测 `terminalRunTakeoverSettingMigration`。文件管理器「在终端中打开」仍按配置 shell 打开 Tender 终端（显式操作）。

### 40.2 2026-12-19 用户要求：整体移除终端功能

- 用户原话：「我真的好想去掉一整个终端，你来做吧」。**已整体移除**内嵌 ConPTY 终端及所有接管路径：
  - 删除 `src/core/TerminalEmulator.{h,cpp}`、`TerminalService.{h,cpp}`、`TerminalCommand.{h,cpp}`、`DefaultTerminal.{h,cpp}`、`qml/TerminalWindow.qml` 及对应单测/CMake 源项。
  - `main.cpp` 移除 `--show-terminal`、`--terminal-command`、`--terminal-input`、`--terminal-probe`、`--defterm-handoff`、`--defterm-restore` 与 `terminal` image provider / `Terminal` QML context 属性；不再加载 `TerminalWindow.qml`。
  - `RunService` 移除终端路由（Win+R `cmd/powershell/pwsh/wsl/omp/wt` 恢复系统原生 ShellExecute，由系统默认终端/Windows Terminal/conhost 承载）。
  - `ShellController` 移除终端窗口、终端服务、终端设置与默认终端 handoff 相关成员/属性/方法/接线（含任务栏最小化、锁定时隐藏、shutdown 清理）。
  - `FileManagerService` 移除「在终端中打开」菜单项、`openTerminalAt`、`terminalRequested` 信号；`FileContextMenuClient` 不再过滤系统 Shell 的「Open in Terminal」项（恢复显示外部终端入口）；更新菜单单测。
  - `Settings` 移除 `terminalShell` / `terminalDefaultEnabled` / `terminalRunTakeoverEnabled` 及键写入；`SettingsPage.qml` 移除整个「终端」设置段。
  - 默认终端注册表已确认恢复为 `{00000000-...}` 且 Tender COM 类键不存在；用户配置中的旧 `terminal.*` 键与 `defterm/` 目录清理（不影响功能）。

## 41. 2026-12-20 第二十一轮（README 参考项目 voidtools/ES、铜雀人脸识别、开始屏帮助卡片）

### 41.1 README 参考项目

- 参考项目表新增 `[voidtools/ES](https://github.com/voidtools/ES)`（Everything 命令行接口参考）。
- 同步更新 README：功能（铜雀人脸识别、开始屏帮助卡片）、构建前置（OpenCV 4.10 + `TENDER_OPENCV_ROOT`）、`--show-page …|help`、`--face-probe-image …`、已知限制（人脸为便捷因子、不防照片/屏幕欺骗）与许可（OpenCV Apache-2.0、YuNet MIT、SFace Apache-2.0，许可证文本在 `assets/models/`）。

### 41.2 铜雀人脸识别（便捷解锁因子，PIN 兜底）

- **核心文件**：
  - `src/core/FaceTemplates.{h,cpp}`：L2 归一化 128 维 SFace 模板、余弦相似度、阈值 `0.48`、连续稳定匹配 `3` 帧；二进制序列化（`TENF` magic/version/count/dim/float32）；DPAPI `CryptProtectData`（当前 Windows 用户，entropy `Tender.FaceTemplate.v1`）加解密，写入 `lock.json` 的只有密文 base64，不保存照片/视频。
  - `src/core/FaceEngine.{h,cpp}`：专用 worker 线程；OpenCV 4.10 `cv::FaceDetectorYN`（YuNet `face_detection_yunet_2023mar.onnx`）+ `cv::FaceRecognizerSF`（SFace `face_recognition_sface_2021dec.onnx`）；`cv::VideoCapture` 优先生 `CAP_DSHOW`、失败回退 `CAP_MSMF`（640×480）；以 5 点关键点 `alignCrop` 后提取特征；验证模式连续 3 帧余弦 ≥ 0.48 直接通过，无人脸 8s 超时或有人脸不匹配约 3s（36 帧）回退 PIN；录入模式分 3 阶段（正面 / 稍向左 / 稍向右），每阶段取 3 帧稳定样本（相邻余弦 ≥ 0.70、框 IoU ≥ 0.55）求平均归一化生成 1 个模板；摄像头预览缩放 240×180 并圆角合成；`FaceEngine::cameraPresent()` 用 Media Foundation `MFEnumDeviceSources` 枚举设备，不点亮摄像头。
  - `src/core/FaceService.{h,cpp}`：GUI 线程 facade；惰性创建 worker 线程；停止即释放摄像头（指示灭）。
  - 模型随 `assets/models/` 提交（YuNet 232,589 B，SFace 38,696,353 B），CMake `qt_add_resources(Tender "face_models" PREFIX "/face" BASE "assets/models" ...)` 内嵌 exe；因 `FaceRecognizerSF` 只接受路径，首次使用时把模型从资源解到 `<configDir>/face-models/`（按大小复用）。
- **LockService 集成**：
  - `LockRule::face`（每规则独立模板）与顶层 `face` 配置（`enabled`、`inherit`、`blob`）；旧 `lock.json` 无字段时兼容默认（`enabled=true`、`inherit=true`）；规则未单独录入且 `inherit` 时使用主人脸。
  - 新属性：`faceCameraAvailable / faceEnabled / faceInheritMain / faceMainEnrolled / faceMainUsable / overlayFaceUsable / faceState / faceStatusText / faceVerifyActive / faceFrameTick / faceEnrollStage / faceEnrollTarget / faceEnrollCaptured`；新方法：`beginFaceVerify(targetId)`、`retryFaceVerify()`、`cancelFaceVerify()`、`clearFaceGrant()`、`beginFaceEnroll(targetId)`、`cancelFaceEnroll()`、`deleteFace(targetId)`、`setFaceEnabled(bool)`、`setFaceInheritMain(bool)`、`setFaceTemplates(targetId, templates)`；信号 `faceChanged / facePreviewChanged / faceGranted`。
  - 锁屏触发（`showOverlay`）即自动启动人脸验证；匹配成功重置该规则 `PinGuard`、走 `beginUnlocked` 并隐藏遮罩；用户开始输入 PIN 即 `cancelFaceVerify()` 释放相机，遮罩显示「重试人脸」；`hideOverlay` 释放相机。
  - 主 PIN 验证弹窗（`askPin` → `verifyPin`）打开时若主人脸可用即自动验证；`onFaceVerified` 设置 15s 一次性 `m_mainFaceGrant` 并发 `faceGranted`；`verifyPin("")` 在授权有效期内通过并立即消费授权；操作后 `clearFaceGrant()` 兜底清除。
  - 录入/删除人脸都需先通过主 PIN 验证（LockPage `askPin`）。
- **QML**：
  - `qml/components/TenderGlyph.qml` 新增 `kind: "face"`（线描圆圈笑脸 + 扫描圆弧 + 眨眼，参考手机锁屏人脸图标）与 `kind: "help"`（圆圈问号）。
  - `qml/components/FacePreview.qml`：圆角摄像头预览（`image://face/preview?t=`）或笑脸占位 + 右下角小笑脸徽标；`faceFrameTick=0` 时不请求图片。
  - `qml/LockOverlay.qml`：锁定卡片在标题与 PIN 点之间加入人脸行（预览/笑脸 + 状态 + 副提示 + 「重试人脸」），自动识别并在无脸/不匹配/错误后回退 PIN。
  - `qml/pages/LockPage.qml`：安全卡片新增「人脸识别」区块（状态徽标、预览/笑脸、录入/重新录入/删除、启用开关、继承主人脸开关）；每个规则卡增加「录入人脸 / 删除人脸」与当前人脸来源状态；PIN 验证弹窗显示人脸预览/状态/重试；录入弹窗含大预览、三阶段进度（正面 / 稍向左转 / 稍向右转）、状态与重试；关闭页面/弹窗取消并释放相机。
  - `src/main.cpp`：注册 `image://face` provider（`FacePreviewProvider`）；CLI `--face-probe-image <path> [--face-probe-image2 <path>] [--face-probe-out <file>]` 离线检测/提取/比对并输出 JSON。
- **构建/打包**：CMake 默认 `TENDER_OPENCV_ROOT=C:/Users/37549/Tools/opencv-4.10.0/opencv/build`，链接 `opencv_world4100.lib`、`crypt32`、`mfplat`、`mf`、`mfuuid`；TenderTests 同样链接并设置 PATH；`tools/package.ps1` 复制 `opencv_world4100.dll` 与 `opencv_videoio_msmf4100_64.dll` 到 `dist/`。

### 41.3 开始屏帮助卡片（面向小白的上手指南）

- `qml/StartScreen.qml`：新增第 7 张默认卡片 `help`（primaryContainer 配色、`TenderGlyph kind:"help"`、四枚键帽速查 Win / Win+C / Win+R / Win+S、底部「打开上手指南」）；支持拖动排序（`startCards` 同一套 beginDrag/updateDrag/endDrag）；点击 `App.openPageFromCover("help", …)`。
- `qml/pages/HelpPage.qml`：标题「上手指南」；Hero（Tender 是什么）+ 7 个 InfoCard：快捷键速查、开始屏幕、任务栏与托盘、文件管理器与桌面、铜雀应用锁、提醒/状态/天气/凤辣子、设置与恢复原生。不写开发内幕。
- `qml/PageWindow.qml`：`pageSource("help") → "pages/HelpPage.qml"`；`--show-page` 帮助文本加入 `help`。
- `src/core/Settings.cpp`：`normalizeStartCardOrder` / `normalizeStartCardLayout` 白名单加入 `help`；`tests/test_core.cpp` 更新 7 项期望（含 help）。

### 41.4 验证（2026-12-20）

- `ctest --preset windows-msvc-release`：2/2 通过；core **78 passed**（新增 `faceTemplatesAndLockPersistence`：归一化/余弦/多模板/阈值、序列化/损坏拒绝、DPAPI 加解密与篡改拒绝、`lock.json` 不落明文模板、LockService 持久化与继承/删除回读、`verifyPin("")` 无授权拒绝）。
- 离线人脸探针（C++ OpenCV 4.10 管线）：`messi5.jpg` 检出 score `0.9153`、box `(225.8,93.3,30.9,39.8)`；与调暗图相似度 `0.9545`、与旋转 12° 图相似度 `0.8394`（阈值 `0.48`）。
- Scratch（`TENDER_CONFIG_DIR` 隔离、`dist` 副本 + 新 exe + OpenCV DLL）：
  - `--show-page help` 截图正常；开始屏 7 卡排布正常（帮助卡第二行）；PostMessage 点击帮助卡 → 新 `pageWindow` 打开 HelpPage。
  - `--show-page lock`（预置 DPAPI 模板的 scratch `lock.json`）：人脸区块布局正常（修复了 Toggle 行在 Column 内重叠的问题），状态徽标「已启用」，规则显示「人脸：使用主人脸自动解锁」。
  - `--lock-preview --lock-preview-name 记事本`（继承主人脸）：遮罩出现即自动打开摄像头，显示实时预览 + 笑脸徽标 +「正在识别人脸…」；约 8s 后转「未检测到人脸，请输入 PIN 或重试」+「重试人脸」，摄像头释放；stderr 无 QML 警告。
  - PostMessage 点击「重新录入」：PIN 验证弹窗显示人脸预览/「正在识别人脸…」；PostMessage 输入 PIN `123456` + 确定后进入录入弹窗，实时摄像头预览正常（三阶段进度：正面高亮，稍向左转/稍向右转）；另以未录入配置验证首次录入路径同样正常。
  - 真实人脸录入与自动解锁未在本轮机器上以真人完成（需用户本人面对摄像头）；离线探针与真机摄像头循环分别覆盖了特征提取/比对与采集状态机。
- 部署：`dist/Tender.exe` = `build/release/Release/Tender.exe` SHA256 `D377848477FFA93D2E282774B7046C057C6931672E0B8065FF0D95F174A103EA`，已在 `dist/` 放入 `opencv_world4100.dll` 与 `opencv_videoio_msmf4100_64.dll`；启动后 pid 24316 Responding=True。

## 42. 2026-12-20 第二十二轮追加需求（仅记录，未实现；用户要求先记入 spec / handoff）

> 用户原话：「来你现在别做M5，跟我走，记进handoff和spec」。
> 本轮只完成并记录了人脸识别「不显示摄像头预览」的移除（`FacePreview.qml` 仅保留笑脸图标/状态环，`image://face/preview` 预览管线已删除）；以下界面修改与窗口动画需求尚未实现，等用户点名。

### 42.1 人脸识别与解锁界面简化（修改 §39.3 / §41 的界面口径）

- **不显示摄像头画面**（延续 §3.9）：解锁遮罩、PIN 验证弹窗、铜雀 LockPage、录入弹窗都不显示实时摄像头预览——后台采集与识别保持不变。当前已落地的只有预览移除（`FacePreview.qml` 不再加载任何摄像头帧）；其余布局调整见下。
- **解锁界面（`qml/LockOverlay.qml`）**：
  - 笑脸图标放到**原先锁图标的位置**（`\uE72E` 所在处、标题「xxx 已被锁定」上方），不再在标题下方单独放人脸预览块。
  - **识别失败时笑脸摇头**（左右摆动动画，可参考 LockPage 卡片图标 shake / 现有 LockCard `lockIconShake`）。
  - **点击摇头图标重试**人脸识别（等价 `Lock.retryFaceVerify()`）。
  - **不必显示现在右侧的文字与按钮**：删除人脸行右侧的「正在识别人脸…」「正对摄像头…」「重试人脸」等文字与按钮，只保留图标状态（扫描光环 / 摇头）。
  - **去掉底部的「只遮挡屏幕，不会让程序停止运行」一句**。
- **铜雀（`qml/pages/LockPage.qml`）**：截图（2026-12-20 00:53）圈出的**人脸识别整个区块直接去掉**——安全卡片内的：笑脸预览块、`人脸识别` 标题与 `已启用` 徽标、说明文字、`重新录入` / `删除人脸` 按钮、`锁定后自动识别人脸` 开关、`未单独录入人脸的应用使用主人脸` 开关。铜雀界面不再展示该人脸设置块（人脸录入/管理入口后续另行设计；规则卡片上的 `录入人脸` / `删除人脸` 按钮与 PIN 验证弹窗的显示口径按用户后续点名处理）。
  - **⚠️ 2026-12-20 用户纠正（覆盖上文）**：用户只要求去掉该区块里的**笑脸预览方块**（`FacePreview`），不是删除整块；整块其余内容必须保留。详见 §44.1。
- **其他弹窗**：PIN 验证弹窗、人脸录入弹窗同样不显示摄像头画面，仅保留笑脸图标与文字/阶段进度引导。

### 42.2 Tender 窗口统一平滑几何调整动画（新增需求）

- **现象（用户 2026-12-20）**：Tender 窗口响应 Win+方向键时不能平滑切换长宽（瞬间跳变）。
- **需求**：写一个**通用方法**，统一用于 Snap（拖到边缘 / 四分之一 / 半屏）、Win+方向键（左/右/上/下）、最大化/还原（含双击标题栏），让窗口 `x/y/width/height` 平滑过渡；不要每个入口各写一套。
- **现状（代码事实，供实现参考）**：
  - `qml/FileWindow.qml`：`applySnapGeometry(target)` 一步写 `win.x/y/width/height`（无动画）；`snapWindow(direction)` 左/右调 `applySnapGeometry`（瞬间），上走 `toggleMaximize()`，下直接恢复 `normalGeometry` 或最小化；`toggleMaximize()` / `applyMaxGeometry()` 只做几何一步到位 + 120ms `surface.scale/opacity` 场景图 settle（`maxAnim`，窗口实际长宽没有动画）；`WindowSnapDrag.qml` 松手调用 `applySnapGeometry(target)` 也是瞬间。
  - `src/shell/HotkeyState.cpp` / `HotkeyHook.cpp` 拦截 Win+方向键并发出 `windowSnapRequested(direction)`；`ShellController.cpp` 仅对当前激活的 `fileWindow` 调 `snapWindow(direction)`；拖动边缘贴靠由 `WindowSnapDrag` + `ShellController::showSnapPreview()` 预览，松手后一步落位。
  - 文件窗口缩放手柄仍走 `startSystemResize()`（用户手拖，无需接管）。
- **设计方向（待实现）**：
  - 提供统一动画入口（如 C++ `ShellController::animateWindowGeometry(QQuickWindow *win, const QRect &target, int durationMs = 200, QEasingCurve::Type curve = QEasingCurve::OutCubic)` 或 QML 共享组件/函数 `animateGeometryTo(rect)`）：内部用约 60fps 定时器/动画器对窗口顶层几何逐帧插值（`setGeometry`），`App.reducedMotion` 时 1ms 直达；
  - 支持**中断/重入**：新目标到来时从当前实时几何继续过渡到新目标（连续按 Win+Left/Right、Win+Up/Down 不跳回起点）；状态（`maximized`/`snapped`/`normalGeometry`、圆角 0↔shapeXl）在动画开始前确定，避免动画过程中尺寸与圆角错位；
  - 所有入口只计算目标 `rect` 与窗口状态，统一交给该方法：`WindowSnapDrag` 松手落位、`applySnapGeometry`、`snapWindow` 四方向、`toggleMaximize` / 双击标题栏最大化还原、窗口从最大化/贴靠拖出（恢复按指针比例还原时也应平滑或按现有语义接续）；
  - 统一适用于所有 Tender 自有窗口（FileWindow，后续 FilePickerWindow / TransferWindow / UnlockWindow 等可复用）；注意 DPI 缩放与多显示器坐标（目标 rect 统一用 QWindow 逻辑坐标，与 `showSnapPreview` 的 `setGeometry` 一致）、最小尺寸钳制；最大化后窗口矩形可能与屏可用区域一致时 `maximized` 标记与圆角切换需与动画结束点一致。
- **验收方向**：Win+Left/Right/Up/Down、拖到屏幕边缘贴靠、拖出最大化、双击标题栏最大化/还原，窗口长宽连续变化（非一帧跳变）；快速连按可平滑接续不卡死；`reducedMotion` 立即到位；scratch 抓帧/几何采样验证中间帧。

### 42.3 M5 状态

- 用户 2026-12-20 明确「现在别做 M5」：**M5（更新免疫验收 + 收尾）暂停**，不再排期直到用户点名。
- 已起步的未完成改动已按暂停处理：`tools/install.ps1` 撤下未提交；`main.cpp` 的 `--restore-banners` 辅助保留（仅从备份恢复系统通知横幅、不改 `notify.takeover`）。
- 2026-12-20 本轮用户点名「所有，除了真人录入与解锁验收」：§42.1 / §42.2 已实现，M5 已恢复并完成；另修复 Dyn 壁纸占用原图问题。完整记录见 §43。

## 43. 2026-12-20 第二十三轮实现记录（人脸界面简化 + 对勾、统一窗口几何动画、Dyn 壁纸副本、M5 验收）

### 43.1 人脸界面简化与成功对勾

- `qml/LockOverlay.qml`：`overlayFaceUsable` 时用 `TenderGlyph kind:"face"` 占据原锁图标（`\uE72E`）位置（不可用时保留锁图标）；删除标题下方的人脸预览/状态文字/「重试人脸」行与底部「只遮挡屏幕，不会停止程序运行」；`faceState` 进入 `mismatch/timeout/error` 时笑脸左右摇头（`faceShakeAnim`，`reducedMotion` 跳过）；点击图标调用 `Lock.retryFaceVerify()`；识别成功时图标换成 `TenderGlyph kind:"check"`。
- `qml/pages/LockPage.qml`：删除安全卡片里整个「人脸识别」区块（预览、标题/徽标、说明、`重新录入`/`删除人脸`、`锁定后自动识别人脸`、`未单独录入人脸的应用使用主人脸`）；规则卡片上的 `录入人脸`/`删除人脸`/人脸状态、PIN 验证弹窗与录入弹窗保持不变（预览移除后仅笑脸/对勾 + 文字/阶段进度）。**⚠️ 用户纠正：理解错了——只应去掉左侧笑脸预览方块，整个区块需恢复，见 §44.1；已于第二十四轮恢复，记录见 §45.1。**
- `qml/components/TenderGlyph.qml`：新增 `kind:"check"`（圆圈 + 对勾，24×24 线描）。`qml/components/FacePreview.qml` 在 `Lock.faceState === "matched" || "done"` 时显示对勾替代笑脸，边框/图标用强调色。
- `src/core/LockService.{h,cpp}`：`onFaceVerified` 不再立即解锁/发 `faceGranted`，而是保留 `matched` 状态 650ms（`m_faceSuccessTimer` / `finishFaceSuccess()`）：遮罩在 `overlayFaceUsable` 下显示对勾后解锁，主 PIN 弹窗显示对勾后发 `faceGranted` 并关闭；`startFaceVerify`/`cancelFaceVerify`/`hideOverlay` 清理挂起定时器；遮罩在挂起期间被隐藏或规则切换则忽略；录入完成 `done` 状态持续显示对勾。真人录入与解锁验收按用户要求不做。
- 验证（scratch，`TENDER_CONFIG_DIR` 隔离，预置含 DPAPI 假模板与 PIN 的 `lock.json`）：`--show-page lock --grab-window pageWindow` 截图确认安全卡片只剩 修改 PIN / 修改密保问题 / 生成恢复码 与文字，无人脸区块；规则卡片仍显示「录入人脸/删除人脸」与人脸来源；`--lock-preview --lock-preview-name 记事本 --grab-window lockOverlayWindow` 截图确认笑脸位于原锁图标位置、无摄像头画面/状态文字/重试按钮/底部一句。

### 43.2 统一平滑窗口几何调整动画

- `src/shell/ShellController.{h,cpp}` 新增通用入口 `animateWindowGeometry(QObject *window, x, y, w, h, durationMs = 200)`、`cancelWindowGeometryAnimation(QObject *)` 与信号 `windowGeometryAnimationFinished(QObject *)`：`QVariantAnimation` 以窗口为父对象逐帧 `QWindow::setGeometry`；缓动 `cubic-bezier(0.2, 0, 0, 1)`（`Expressive.curveMain`）；最小尺寸钳制；新目标到达时停止旧动画并从当前实时几何继续；`reducedMotion()` 或 `durationMs <= 1` 立即到位并同步发完成信号。
- `qml/FileWindow.qml`：所有入口统一走 `animateGeometryTo(target, settleKind)`（`applySnapGeometry`、`snapWindow` 四方向、`toggleMaximize`、标题栏双击、窗口按钮最大化/还原、`WindowSnapDrag` 松手落位）；`maximized/snapped/normalGeometry` 在动画前确定；移除 `maxAnimating` 早退，支持连续按键打断；`Connections` 监听完成信号复位 `maxAnimating`；`cancelMaxAnimation` 同时取消 C++ 几何动画。
- `qml/components/WindowSnapDrag.qml`：拖动开始先取消在途几何动画；`supportsSnap` 守卫贴靠恢复；双击不再被 `maxAnimating` 拒绝。
- `qml/FilePickerWindow.qml`：补齐 `maximized/snapped/normalGeometry/maxAnimating` 与同一套几何函数；标题栏改为 `WindowSnapDrag`；最大化时圆角 0（180ms 过渡）；`ResizeHandle` 在动画/最大化时禁用；`ShellController` 在文件选择窗口激活时启用 Win+方向键并将其作为目标；打开/隐藏时重置状态并取消动画。
- `qml/TransferWindow.qml`：标题栏改为 `WindowSnapDrag { supportsSnap: false }`（自绘移动、不进系统 Snap，保留自动高度）；`TransferConflictDialog` / `TransferErrorDialog` 仍为小型瞬态窗口，保留 `startSystemMove()`（评估结论：不纳入贴靠）。
- 验证（scratch，`TENDER_CONFIG_DIR` 隔离，`--show-file-window`，采样 `GetWindowRect`）：Win+Left 1120×720 → 760×893，约 189ms 内 9 个不同几何（宽 1120→1087→970→861→807→777→764→760；最小宽 760 钳制，半屏 746）；Win+Right x 连续 0→733（采样尾段 600→733）；Win+Up 宽 760→1493 约 205ms/9 几何；Win+Down 还原到 (186,106,1120×720) 6 个几何；Win+Left 后 80ms 再 Win+Right 中断重入：14 个不同几何，从 (111,63,976×789) 不间断过渡到 (733,0,760×893)；`motion.reduced=true` 时仅 2 个几何（立即跳变）。

### 43.3 Dyn 壁纸改用 Tender 自有副本（用户新反馈 2026-12-20）

- 根因：`WallpaperService::Impl::loadGif` 用 `Gdiplus::Bitmap::FromFile(原图)` 持有文件句柄直到停止/切换壁纸，导致资源管理器移动/删除/重命名触发占用并弹 Unlock。
- 修复：`src/core/WallpaperService.cpp` 新增 `ownedWallpaperDir()` / `ownedWallpaperPath()`：`apply()` 把用户选择的图片复制到 `<configDir>/dyn-wallpaper/wallpaper.<ext>`（`.tmp` 写入后改名；清理其它 `wallpaper.*` 旧副本），由副本 `loadGif` 渲染，并把 `dyn.path` 写为副本路径；已在副本目录内的路径直接复用；`startFromSettings()` 对旧配置（`dyn.path` 指向原图）启动自动调用 `apply()` 迁移为副本；`qml/pages/DynSettingsPage.qml` 应用成功后把 `selectedPath`/预览切到 `Wallpaper.gifPath`（副本），避免页面 `Image` 继续持有原图。
- 验证（scratch，`TENDER_CONFIG_DIR` 隔离）：`--dyn-apply` 动画 GIF 运行期间原图可独占打开（share=0 成功）、可原地重命名并删除，进程继续运行；`--dyn-probe` 输出 `gifPath=<cfg>/dyn-wallpaper/wallpaper.gif`，副本 SHA256 与原图一致，配置 `dyn.path` 指向副本；旧配置迁移用例（`dyn.active=true`、`dyn.path` 指向原 PNG）启动后副本生成、配置改写、原图可重命名/删除，副本哈希一致。
- 说明：真实用户配置当前 `dyn.active=false`、`dyn.path` 指向已不在桌面的 `Tender图标设计.png`（用户已自行移动），本轮未手工改真实配置；重新应用壁纸即走副本。

### 43.4 M5 · 更新免疫验收 + 收尾

- `tools/install.ps1`：默认固定安装路径 `%LOCALAPPDATA%\Programs\Tender`（当前用户目录，无需管理员/HKLM）；参数 `-Source`、`-Target`、`-NoStart`、`-Check`、`-AppArgs`；流程：只停止从目标路径运行的 Tender → 复制 `dist/` 内容（失败重试 10 次）→ 校验 `Tender.exe` SHA256 → 启动；不读写 `%APPDATA%\Tender`。
- 验收证据（scratch 目标，隔离配置，`evidence.json`）：安装/首次启动/运行中更新 → 替换 → 启动全流程 rc=0；`-Check` 与安装后哈希一致 `F46BCF678A3689B118113922C6CCA6AF4404F1AE49989C904458D43BDFF3747F`；更新时旧 pid `10508` 被停止、新 pid `15992` 启动并退出；运行前后注册表快照完全一致（`HKCU\Run`、`HKCU\Software\Classes\Folder\shell\open`、`HKCU\Console\%%Startup`、`HKLM\Run`）；真实 `%APPDATA%\Tender\config.ini` 哈希不变；`whoami /groups` 显示 `Mandatory Label\Medium Mandatory Level`（S-1-16-8192）且 `BUILTIN\Administrators`（S-1-5-32-544）仅用于拒绝（Deny-only，未提权）。
- `ctest --preset windows-msvc-release`：2/2 通过；core **78 passed**（23541ms）+ tokens 通过；README 已补安装/更新、文件窗口平滑贴靠、人脸界面口径与 Dyn 副本说明。

### 43.5 观察点

- **QQ 闪窗**：用户后来说「QQ算了」，不再做真机 QQ；此前已用 live Tender 任务栏 + 合成探测窗口做 tooltip 探针：tipWindow 可见时位于任务栏上方（(8,853,94×32)、(155,853,383×32)、(456,853,152×32)），全程无左上角闪烁；关闭探测窗口触发窗口列表结构变化后 tip 隐藏（`structural_hidden_after=true`），无左上角可见窗口。真实 QQ 主窗口当时均为隐藏（`IsWindowVisible=false`），任务栏无 QQ 按钮。
- **开始按钮**：live Tender 任务栏 PrintWindow 采样：悬停 12 帧 / 7 个不同像素差异（max 47.96，T→斜旋翼+强调色轴心+胶囊）；点击开始 14 帧 / 10 个不同差异（max 62.13，轴心高亮 + 对齐状态）；放大裁剪目检确认；Esc 关闭开始屏并恢复正常前台。
- **多显示器**：本机只有 `DISPLAY1` 1493×933（工作区 1493×893）；多屏 Snap 预览未在本机硬件验证（几何目标使用窗口中心所在屏的 `screenAvailableGeometry` 逻辑坐标）。

### 43.6 构建与部署

- `TenderTests` 构建 + `ctest` 全绿；`Tender` 构建成功（QML 全量 qmlcachegen 后增量 60s）。
- 最终部署：`dist/Tender.exe` = `build/release/Release/Tender.exe`，SHA256 `F46BCF678A3689B118113922C6CCA6AF4404F1AE49989C904458D43BDFF3747F`；部署后 dist Tender 运行中（pid `3204`，Responding=True）。

## 44. 2026-12-20 用户纠正与新增待办（**已于第二十四轮实现，见 §45**；以下保留当时的查证记录）

> 用户原话（依次）：「你在做什么，我让你去掉这个笑脸就好，你把全部去掉干嘛」；「我发现现在退出系统后打开文件夹就会自动唤起tender，这绝对是一个Bug！我认为，最小的改动是你关闭系统前将接管文件夹的注册表抹掉，打开系统再注册」；「对于目录的快捷方式，你应该允许文件直接拖入」。用户随后指示「别实现，写进handoff里」「spec也要改呀」。以下为当时已查证的代码落点；第二十四轮已按下方要求实现并验证，记录见 §45。

### 44.1 LockPage 人脸识别：只去掉笑脸预览，恢复整个设置区块

- **截图**：`C:\Users\37549\Pictures\Screenshots\屏幕截图 2026-12-20 005358.png`。
- **现状（`20da2a9` 错误实现）**：`qml/pages/LockPage.qml` 安全卡片里的整个「人脸识别」区块被删（分隔线、标题「人脸识别」+「已启用」徽标、说明文字、`重新录入`/`删除人脸` 按钮、`锁定后自动识别人脸` 开关、`未单独录入人脸的应用使用主人脸` 开关全部消失）。
- **用户要求**：只去掉区块左侧的**笑脸预览方块**（`FacePreview` 64×50，即截图中青框圈出的笑脸）；恢复分隔线与其余全部内容（标题/徽标/说明/按钮/两个开关），布局上去掉 `Row` 左侧预览后让原 `Column` 占满整行。
- **参考恢复来源**：`git show 7d14488:qml/pages/LockPage.qml` 的 Security section（原 `Row { FacePreview; Column { ... } }` ⇒ 去掉 `FacePreview`，保留 `Column` 内容）。规则卡片上的 `录入人脸`/`删除人脸`/人脸来源、PIN 验证弹窗、人脸录入弹窗保持现状不变。

### 44.2 退出系统后打开文件夹自动唤起 Tender（文件夹接管注册表残留）

- **现象**：Windows 注销/关机后，Tender 未运行（或登录后尚未启动）时打开文件夹，系统按残留的 HKCU 文件夹动词自动拉起 Tender。
- **用户建议的最小改动**：「关闭系统前将接管文件夹的注册表抹掉，打开系统再注册」。
- **现状/根因（已查证）**：
  - `FolderAssociation::apply()` 写 `HKCU\Software\Classes\Folder\shell\open\command` 默认值为 `"<exe>" --open-folder "%1"` + 空 `DelegateExecute`，并把原状态快照到 `%APPDATA%\Tender\folder-association.json`；`FolderAssociation::restore()` 按快照精确还原（原无键则删除 HKCU 覆盖）并删除快照文件。
  - `ShellController::shutdown()` 目前只停 `m_assocTimer` 与 watcher，**没有**调用 `m_folderAssoc->restore()`；系统关机/注销也没有专门的 `WM_QUERYENDSESSION`/`WM_ENDSESSION`/`QGuiApplication::commitDataRequest` 清理处理。
  - `ShellController::start()` 对 `folderHandler=true` 走 `reconcileFolderAssociation()`，其 `reconcile(m_settings->selfHeal())` 只有在 `selfHeal=true` 时才在未应用状态下 `apply()`；若退出时已 restore，需要启动时无条件重新 `apply()`/`reapplyFolderAssociation()`（保持 `fileManager.folderHandler=true` 设置，不改用户开关）。
- **要求**：
  1. 关闭系统/注销前（`WM_QUERYENDSESSION` / `WM_ENDSESSION` 或 `QGuiApplication::commitDataRequest`，以及正常退出 `shutdown()`）若本进程确实应用了文件夹接管，则 `FolderAssociation::restore()` 抹掉接管注册表（保留原快照语义；`--no-folder-redirect` 或未应用状态不得误删；注意 `shutdown()` 可能被探测 CLI/多次调用，需幂等）。
  2. Tender 下次启动（用户登录后启动/自启）时若 `fileManager.folderHandler=true` 无条件重新注册（写回接管 + 新快照），恢复预期接管状态。
  3. 正常从托盘退出 Tender 后，未运行 Tender 时打开文件夹应走原生 Explorer，不应自动唤起 Tender（启动时再注册）。
  4. 验收：在隔离配置下开启 `folderHandler` 运行 scratch Tender（接管写入）→ 退出/模拟 session end → 检查 HKCU 注册表恢复为运行前快照；下次启动 → 接管重新写入；`--restore-folder-association` 语义不回归；ctest 既有 FolderAssociation 单测保持全绿。

### 44.3 桌面目录快捷方式应接受文件直接拖入

- **截图**：`C:\Users\37549\Pictures\Screenshots\屏幕截图 2026-12-20 012324.png`（把 `wallPaper.jpg` 拖向桌面带快捷方式角标的紫色文件夹「屏幕截图」，浮层显示「→ 移动」）。
- **要求**：桌面上的目录快捷方式（`.lnk` 目标为目录，`isDirShortcut=true`）作为拖放落点，把文件拖到它上面直接移入/复制/创建快捷方式到该快捷方式指向的目标目录，交互与真实文件夹一致（高亮、`→ 移到 <名称>` 提示、松手动作、Ctrl=复制、Alt=链接、自身/子孙守卫）。
- **现状（已查证）**：
  - `src/core/FileManagerService.cpp` 扫描时已判定 `entry.isDirShortcut`（解析 `.lnk` 目标属性含 `FILE_ATTRIBUTE_DIRECTORY`），`DesktopIconService::refresh()` 里 `it.isDirShortcut = e.isDirShortcut`；但 `DesktopIconService` 输出给 QML 的 `m_itemsList` 与 `desktop-probe` JSON 只暴露 `isDir/isLnk/isRecycle/...`，**未暴露 `isDirShortcut` 或解析后的目标目录**。
  - `qml/components/DesktopIconCard.qml` 的 `DropArea` 是 `enabled: root.isDir` → 目录快捷方式 `isDir=false` 不接收 drop。
  - `qml/DesktopLayer.qml::findFolderTarget()` 只遍历 `it.isDir` → 文件拖动经过目录快捷方式不会高亮/命中；`dropHighlight` 也只按 `fileDropTarget` 判定。
  - `DesktopIconService::dropPaths()` 落点解析：`if (const Item *it = findItem(target)) dest = it->isRecycle ? QString() : (it->isDir ? it->key : it->dirPath);` → 对目录快捷方式会落到 `dirPath`（桌面本身）而不是 `.lnk` 目标目录。
- **实现方向（待用户点名）**：把 `isDirShortcut`（可选同时暴露解析后的目标目录）加入 `m_itemsList` / QML delegate 属性；`DesktopIconCard` DropArea 对 `isDir || isDirShortcut` 启用；`DesktopLayer.findFolderTarget` 与拖拽提示把目录快捷方式当文件夹；`DesktopIconService::dropPaths` 对 `isDirShortcut` 用 `winutil::resolveShortcutTarget(it->key)` 解析并校验目标目录作为 `dest`（保持原有 copy/link/move 语义与自身/子孙守卫；`.lnk` 目标为文件时仍不作为目录落点）。涉及文件：`src/core/DesktopIconService.cpp/.h`、`qml/DesktopLayer.qml`、`qml/components/DesktopIconCard.qml`；详见 `docs/SPEC-DESKTOP-ICONS.md` §20。

## 45. 2026-12-20 第二十四轮实现记录（§44 三项）

### 45.1 LockPage 人脸区块恢复（只去笑脸预览）

- `qml/pages/LockPage.qml` 安全卡片恢复分隔线与完整「人脸识别」区块（标题 + 状态徽标、说明文字、`重新录入`/`删除人脸` 按钮、`锁定后自动识别人脸` 与 `未单独录入人脸的应用使用主人脸` 两个开关），**不含** `FacePreview` 笑脸预览方块；原 `Row { FacePreview; Column }` 改为 `Column` 直接占满整行。
- 规则卡片上的 `录入人脸`/`删除人脸`/人脸来源、PIN 验证弹窗与录入弹窗保持上一轮现状不变。
- 验证（scratch、隔离配置、复制真实 `lock.json` 只读）：`--show-page lock --grab-window pageWindow` 截图确认安全卡片依次为 修改 PIN / 修改密保问题 / 生成恢复码 / 密保问题与恢复码状态 / 分隔线 / 人脸识别（已启用徽标 + 说明 + 重新录入 + 删除人脸 + 两个开关），布局无左侧笑脸预览、无重叠；stderr 无 QML 警告。

### 45.2 退出/关机前还原文件夹接管，启动时重新注册（§44.2）

- `src/shell/ShellController.{h,cpp}`：新增 `m_folderAssocApplied` 记录**本进程**是否确实应用了文件夹接管（`setFolderHandlerEnabled(true)`、`reapplyFolderAssociation()`、`reconcileFolderAssociation()` repair 成功时置 true；用户关闭/还原时置 false）；新增幂等 `restoreFolderAssociationForExit()`：仅当 `!m_noFolderRedirect && m_folderAssocApplied` 时调用 `FolderAssociation::restore()`，成功后 `assocStatus=disabled`，**保持 `fileManager.folderHandler=true`** 供下次启动重新应用；`shutdown()` 开头调用它（`shutdown()` 本身仍有 `m_shutdown` 幂等守卫）。
- `src/main.cpp`：连接 Qt 6 的 `QGuiApplication::commitDataRequest` / `saveStateRequest`（Qt 6 信号在 `QGuiApplication` 上，非 `QSessionManager`；`Qt::DirectConnection`）直接调用 `restoreFolderAssociationForExit()`，处理 Windows 注销/关机的 `WM_QUERYENDSESSION` / `WM_ENDSESSION`；另连 `QCoreApplication::aboutToQuit → controller.shutdown()` 兜底。
- `ShellController::start()`：`folderHandler=true` 时由原来的 `reconcileFolderAssociation()`（依赖 `selfHeal` 才 repair）改为无条件 `reapplyFolderAssociation()`（`apply()` 写回接管并新建快照），再按 `selfHeal` 启动 10 分钟定时器。
- 验证：
  - ctest 新增/扩展 `folderAssociationApplyReconcileRestore`：apply → restore（退出）→ 再 apply（下次启动）→ restore，快照重建与 HKCU 清理均正确。
  - scratch（`TENDER_CONFIG_DIR` 隔离、`fileManager.folderHandler=true`，HKCU 初始无键）：启动后 HKCU 命令=`"<dist-smoke>\Tender.exe" --open-folder "%1"` + 空 `DelegateExecute`，scratch `folder-association.json` 生成；`--quit-after` 正常退出后 HKCU 键整树删除、backup 删除、`config.ini` 仍 `fileManager.folderHandler=true`。
  - 部署后真实 Tender（pid 15072）：向可见 `QWindow` `PostMessage(WM_QUERYENDSESSION)` 模拟会话结束 → HKCU 键整树删除、真实 `folder-association.json` 删除、`config.ini` 仍 `folderHandler=true`、`assocStatus=disabled`，进程仍 Responding；随后重启 Tender 启动无条件重新注册（接管写回 + 重新生成干净快照）。
  - `--restore-folder-association` CLI 未改动。

### 45.3 桌面目录快捷方式接受文件拖入（§44.3）

- `src/core/DesktopIconService.{h,cpp}`：
  - 新增 `Item::shortcutTargetDir`；`refresh()` 对 `isDirShortcut` 项调用新增静态 `resolvedDirShortcutTarget()`（解析 `.lnk/.url` 目标并校验 `FILE_ATTRIBUTE_DIRECTORY`）；目标缺失/非目录时清除 `isDirShortcut`。
  - `m_itemsList`（QML）与 `--desktop-probe` JSON 暴露 `isDirShortcut`、`shortcutTargetDir`；`signature` 纳入这两个字段以触发 `itemsChanged`。
  - `dropPaths()`：落点为 `isDirShortcut` 时动态解析并校验目标目录作为 `dest`（目标消失时直接忽略，不回退到桌面目录）；保持 move/copy/link 语义与 `isDescendantOrSelf` / 同父目录守卫。
  - 构造函数新增可选 `desktopDirsOverride`（默认空 = 真实桌面目录），供单测注入 scratch 桌面而不触碰真实桌面。
- `qml/components/DesktopIconCard.qml`：新增 `isDirShortcut` 属性，`DropArea.enabled: root.isDir || root.isDirShortcut`（外部拖入高亮/提示/drop 与真实文件夹一致）。
- `qml/DesktopLayer.qml`：`findFolderTarget()` 接受 `isDir || isDirShortcut`（内部文件拖动高亮、浮层「移到/复制到/在…创建快捷方式」提示与松手落点）；delegate 传入 `isDirShortcut`。
- 验证：
  - `--desktop-probe`（scratch 配置，只读扫描）：真实桌面 `屏幕截图.lnk` 输出 `isDirShortcut=true`、`shortcutTargetDir=C:\Users\37549\Pictures\Screenshots`、`iconKind=folder`；普通程序快捷方式 `isDirShortcut=false`、`shortcutTargetDir=""`。
  - 新增单测 `desktopDirShortcutDropTarget`：目录快捷方式解析到目标目录、文件快捷方式/缺失/空输入返回空；`DesktopIconService` 注入 scratch 桌面后 item 暴露 `isDirShortcut/shortcutTargetDir`；`dropPaths` move/copy 目标均为快捷方式目标目录，Alt=link 在目标目录创建快捷方式，同目录与子孙守卫阻止无效 drop（不进入 transfer 队列）；目标目录消失后 drop 被忽略且刷新后 `isDirShortcut=false`。
  - `ctest --preset windows-msvc-release`：2/2 通过，core **79 passed**（18414ms）+ tokens 通过。

### 45.4 构建与部署

- `TenderTests` 构建 + ctest 全绿；`Tender` 构建成功（QML 增量 qmlcachegen）。
- 部署：`dist/Tender.exe` = `build/release/Release/Tender.exe`，SHA256 `8f84f3f45dadf69d2998f7e50234b318c9df8044fa693cd15eddfc5a30fcff6a`；部署后 dist Tender 运行中（pid `22704`，Responding=True），HKCU 接管已写回（指向 dist 路径）、干净快照 `%APPDATA%\Tender\folder-association.json` 已生成、`fileManager.folderHandler=true` / `assocStatus=ok`。

## 46. 2026-12-20 第二十五轮实现记录（用户 4 项反馈）

> 本轮覆盖 §4.5 / §385 等旧口径中的「Unlock 右键常驻」与「200ms 几何动画」。

### 46.1 去掉右键菜单中的 Unlock

- 原因：占用冲突（`FileTransferService::unlockRequested`）已自动弹出 `UnlockWindow`，无需手动右键入口。
- Tender 自绘菜单：`DesktopIconService::contextMenuItems` 移除 `unlock` 子菜单；`FileManagerService::contextMenuItems` 对文件/文件夹项与空白背景都移除 `unlock` 子菜单；两处 `unlockMove/unlockDelete/unlockRename` 死分支与 `unlockRequested` 信号移除（`FileTransferService::unlockRequested` 自动弹窗保留）。
- 系统菜单兜底：`FileContextMenuClient::isDuplicateShellItem` 过滤 `Unlock` 标签 / `verb:Unlock`（去掉旧版残留或第三方注册时的重复项）。
- 资源管理器右键集成退役：`UnlockService` 移除 `contextMenuEnabled` / `setContextMenuEnabled` / `contextMenuError`；构造时调用 `removeLegacyUnlockContextMenu()` 清理 HKCU `*\shell\Unlock`、`Directory\shell\Unlock`、`lnkfile\shell\Unlock`、`Unlock.Menu`（带 `SHChangeNotify`）并移除安装代码；`Settings` 删除 `unlock.contextMenu*` API；`SettingsPage.qml` 删除「文件解锁（资源管理器右键菜单）」开关与说明。旧 `config.ini` 中残留的 `unlock.contextMenu` 键不再被读取。
- 验证：单测断言文件/文件夹/背景/更多选项均无 `unlock`；`fileContextMenuDuplicateFilter` 增加 `Unlock(&U)` 过滤断言；部署后真实 HKCU 三个 Unlock 键查询均「找不到指定的注册表项或值」。

### 46.2 测试通知补铃声

- `ShellController::showTestNotification()` 在 `injectTestNotification()` 后调用 `MessageBeep(MB_ICONASTERISK)`，与 `RoutineService::reminderTriggered` 的提醒到点提示音一致（系统通知接管仍由 Windows 播放原生提示音，不重复）。

### 46.3 Win+D 显示桌面 / 再按还原

- 根因：Tender 自绘窗口大多是 `Tool | WindowStaysOnTopHint`，Windows 原生 Show Desktop 不最小化 tool 窗口，因此按 Win+D 后 Tender 窗口仍盖在桌面上。
- `HotkeyState`：新增 `KeyD=0x44` 分支，Win+D（无 Alt/Ctrl/Shift）不再转发给系统，产生 `showDesktop` action；`m_showDesktopKeyDown` 防自动重复与 Win 先松开泄漏，Win 抬起不开开始屏。
- `HotkeyHook`：新增 `showDesktopTapped()` 信号并分发 `showDesktop` action。
- `ShellController::onHotkeyShowDesktop()`（`enterShowDesktop` / `leaveShowDesktop`）：
  - 锁定遮罩激活时忽略；
  - 进入：保存前景与焦点窗口；关闭/隐藏瞬态界面（Start、Charms、Switcher、Flyout、TrayMenu、NotificationCenter、Run）；保存并隐藏应用型 Tender 窗口（Page 记录页面名后 `closePage()`；Picker、Transfer、Unlock 记录后隐藏）；对 `WindowTracker` 中所有未最小化窗口（第三方应用 + 注册进 tracker 的 FileWindow）调用 `WindowTracker::minimizeWindow()` 并记录；`m_showDesktopActive=true`；
  - 再次 Win+D：恢复被最小化的窗口（`SW_RESTORE`）、重新打开之前保存的 Page/Picker/Transfer/Unlock，并恢复到之前焦点/前景窗口；若显示桌面期间用户又打开了窗口，则先恢复旧快照再按当前状态重新隐藏（保证后续还原）。
- 验证（真实部署实例 pid 26236，`SendInput` 模拟物理 Win 组合键）：
  - Win+E 打开 FileWindow（1083×775）→ Win+D：FileWindow 最小化（158×26，iconic=true），WinForms 独立窗口与终端/Edge 窗口也最小化；仅 taskbar 与 desktop layer 可见；
  - 再 Win+D：FileWindow 恢复 1083×775、iconic=false 且回到前景；WinForms 窗口与终端也恢复；
  - Win+S 打开设置页（PageWindow 1493×933）→ Win+D：PageWindow 隐藏；再 Win+D：同一 PageWindow 重新显示并回到前景；Esc 关闭后前景恢复终端；
  - 锁定遮罩/桌面层/taskbar 不在隐藏范围内；桌面层 z-order 不变量不受影响。
- 单测：新增 `hotkeyShowDesktop`（action、inject 为空、重复/抬起/松开顺序与再次触发）。

### 46.4 窗口长宽调整动画加速

- `qml/FileWindow.qml`、`qml/FilePickerWindow.qml`：`animateGeometryTo()` 调用的几何动画时长 `200 → 120ms`；场景图 settle（scale/opacity）`120 → 90ms`；`ShellController::animateWindowGeometry` 默认时长同步 `200 → 120ms`（`reducedMotion` 仍立即到位）。
- 验证：真实部署实例 Win+E 打开 FileWindow → Win+Right 采样 `GetWindowRect`（`timeBeginPeriod(1)`）：8 个不同几何，从首个变化到终态约 102ms（目标 120ms，采样步长 ~1ms；旧版 200ms 实测约 189ms/9 几何）。

### 46.5 构建与部署

- `TenderTests` 构建 + `ctest --preset windows-msvc-release`：2/2 通过，core **80 passed** + tokens。
- `Tender` 构建成功；部署 `dist/Tender.exe` = `build/release/Release/Tender.exe`，SHA256 `42b906eca0afdd48c7bd173c6a8c7da408ff9d53b6ddb725b638667b56b5cae8`；运行中 pid `27228`，Responding=True。
- 测试副作用清理：测试 Win+E/贴靠曾改动真实 `fileManager.windowGeometry`，已恢复为原值 `"338,61,1083,775"` 并重启 Tender；`%APPDATA%\Tender` 其余配置未手工改。

## 47. 2026-12-20 第二十六轮（桌面图标重命名修复 + 传输窗口取消反馈与回滚）

### 47.1 桌面图标层慢双击重命名（用户反馈：回车/点空白无反应、回车会把文件或目录打开、刷新仍旧名；资源管理器正常）

- 根因：
  - `qml/components/DesktopIconCard.qml` 的 `TextInput` 只用 `onAccepted` 提交，未消费回车事件；提交后 `renamePath` 已清空，同一次回车冒泡到 `DesktopLayer.qml` 的 `rootItem.Keys.onPressed → handleKey`（此时 `renamePath.length === 0`）→ 命中 Enter 分支 `openSelected()`，把选中项打开。
  - `DesktopLayer.qml` 的 `bgMouse.onPressed` 在重命名中调用 `win.cancelRename()`（取消）而不是提交；`cardPressed` / `cardRightClicked` 直接忽略点击。
  - `commitRename` / `cancelRename` 在按键处理内同步 `rootItem.forceActiveFocus()`，在事件处理中途切换焦点。
- 修复：
  - `DesktopIconCard.qml`：`TextInput` 改 `Keys.onReturnPressed` / `Keys.onEnterPressed: root.renameCommitted(root.editText)`（与 `FileWindow.qml` 一致），保留 `Keys.onEscapePressed` 与失焦提交。
  - `DesktopLayer.qml`：空白按下、任意卡片按下、卡片右键均先 `commitRename()`（不再取消）；`renameCommitAt` + `handleKey` 回车 250ms 守卫防自动重复误开；`commitRename` / `cancelRename` 的焦点恢复改 `Qt.callLater` 且要求 `win.active`；空名/未变/非法名不提交。
  - 服务端链路已由新增单测 `desktopRenameRefreshesItems` 确认：`requestRename → FileTransferService::taskCompleted → DesktopIconService::onTaskCompleted → refresh → itemsChanged` 生效更新路径/名称（QML Repeater 数组模型更新会重建 delegate）。

### 47.2 传输窗口取消无响应（删除/还原任务）

- 根因：
  - `cancelTask` 置取消标志后任务状态仍为 `running`，UI 无「正在取消」反馈；`restore` 分支完全没有检查 `exec->cancel`；`delete`（到回收站）的 `recycleDeleteOne` 为阻塞 shell 调用，返回成功后直接 `done`，取消被忽略；`emptyRecycle` 不检查取消；`actionLabel("restore")` 原样返回 `restore`。
- 修复（`src/core/FileTransferService.cpp`、`qml/TransferWindow.qml`）：
  - 任务新增 `cancelRequested`：`cancelTask` 立即置位（`message=正在取消…`），`decorateTask` 在活动状态显示「正在取消…」；TransferWindow 单任务 ✕ 在取消请求后隐藏、「全部取消」切换为「正在取消…」并禁用。
  - `restore` 每项检查取消；若 shell 已还原该瞬时项则 `undoRestore`（等待落盘后重新回收）使取消真实生效，后续项不再处理。
  - `delete` 到回收站：`recycleDeleteOne` 返回成功但 `cancel` 已置位时，用 `recycleItemForSource` 按原路径在回收站查找并 `shellRestoreOne` 回滚当前项，返回 `cancelled`；`emptyRecycle` 开始前检查取消。
  - `actionLabel("restore")` → 「还原」。
- 单测：`transferCancelFeedbackAndRollback`（等待 Unlock 时取消的即时反馈与取消、删除取消、还原立即取消后回收站内仍保留项目并清理测试回收项）。

### 47.3 验证与部署

- `ctest --preset windows-msvc-release`：core **81 passed, 1 failed**（唯一失败 `routineServiceRecurrenceCompletionAndSnooze` 是既有日期敏感用例：用例固定 `2026-12-20 09:00`，运行时已过 09:00；与本轮改动无关）+ tokens 通过。
- scratch dist-smoke（`TENDER_CONFIG_DIR` 隔离）：`--show-transfer` 与 `--show-desktop` 截图/日志无 QML 错误/警告；退出后原生 DefView 由 Tender 重新隐藏、无遗留副作用。
- 部署 `dist\Tender.exe` = `build/release/Release/Tender.exe`，SHA256 `3b91667742a86bf5896d64d4098f43270bf9ec578e53099ba71a4aeb75eefae0`；新实例 pid `17492` Responding，桌面层（owner=Progman 全屏）与任务栏状态正常。

## 48. 2026-12-20 第二十七轮（大目录重命名无响应/无占用 + 传输进度条）

### 48.1 大目录重命名很久不响应后弹强制重命名、却不见占用进程

- 根因 1：`FileTransferService::runTaskWorker` 对 `rename` 也在开头递归 `computePathSize(src)` 统计整棵目录树（15k 文件实测 6.5s 才开始 MoveFileEx）；目录含 junction/符号链接时还会循环。改为**重命名不再统计大小**（约 0.27s，含进程启动），`computePathSize` 改迭代实现并跳过 `FILE_ATTRIBUTE_REPARSE_POINT` 目录；copy/move/delete 的每源大小缓存复用（`sourceSizes`），不再二次扫描。
- 根因 2：目录改名在任一进程打开其**子文件/子目录句柄**（`MoveFileEx` 返回 5）或某进程**当前工作目录在该目录内**（同样返回 5，无打开句柄）时失败；`UnlockService` 的句柄表扫描因**探测句柄在 NtQuerySystemInformation 快照之后才打开**永远找不到 File 类型索引（`hasFileType=0`），所以扫描结果恒为空；且不检测 CWD 占用方。
- 修复（`UnlockService.cpp`）：把 probe 句柄打开移到快照之前；新增 `scanWorkingDirectories`（Toolhelp32 枚举进程 + 读 PEB `ProcessParameters.CurrentDirectory`）把 CWD 在目标目录内的进程列为占用方（source `working-directory`，自身进程标 critical）；`UnlockWindow.qml` 显示来源「工作目录」。
- 修复（`FileTransferService.cpp` rename）：遇到 transient busy 先自动重试 5 次×80ms 再弹 Unlock，避免索引器/杀毒/缩略图瞬时占用就弹窗。
- 单测：`unlockScanFindsChildHandleHolder`（子文件被无 FILE_SHARE_DELETE 打开 → 扫描命中自身进程）、`unlockScanFindsWorkingDirHolder`（工作目录在目标目录内的 ping 进程 → 命中）。

### 48.2 传输进度条

- 根因：`decorateTask` 用 `qBound(0.0, percent, 1.0)` 把未知总大小的 `-1` 夹成 `0.0`（进度条永远是 0）；且 worker 的 `bytesTotal` 从未同步到任务 map（`percent`/`bytesTotalText` 恒空）。
- 修复：`postProgressFromWorker/onWorkerProgress` 增 `bytesTotal` 参数并写入任务；未知大小保留 `percent = -1`（`qml/components/ProgressBar.qml` 走不确定动画）；`decorateTask` 运行态用 `message` 作 stateText；扫描大小期间显示「正在统计大小… N 项」；`TransferWindow.qml` 进度文本加百分比。
- 单测：`transferProgressTotals`（4MB 复制：运行中 `bytesTotal == size`、结束 `percent == 1.0` 且 `bytesTotalText` 非空）。

### 48.3 验证与部署

- `ctest --preset windows-msvc-release`：core **84 passed, 1 failed**（仍为既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens 通过。
- 真机探针（scratch dist-smoke）：`--unlock-scan` 目录目标命中子文件句柄持有者 powershell 与 CWD 持有者 ping；15k 文件目录 rename `--transfer-probe` 旧 build 6.53s → 新 build 0.27s；`--show-transfer` QML 冒烟无告警。
- 部署 `dist\Tender.exe` = `build/release/Release/Tender.exe`，SHA256 `4ba8b14ba042c8f38e76f922c20f2df5433b986dfe829a2f148b361ab10123ff`；新实例 pid `10104` Responding，桌面层/taskbar 正常。

## 49. 2026-12-20 第二十八轮（传输窗口最小化 + 关闭通知；已实现并部署）

> 用户最终口径（已确认，可直接据此实现）：传输窗口加最小化按钮；最小化与关闭语义分离。**最小化**→留存在 Tender 任务栏，全部完成后窗口自动消失、任务栏按钮撤掉（消失即完成提示）。**关闭**→不进任务栏（clean）；若仍有进行中任务，在通知中心挂一条「传输中」通知：**不在屏幕上常驻**（Toast 走普通短暂显示），**在通知中心里不允许清除**，**点击可重新弹出传输窗口**；完成后再弹「完成通知」。其他细节见 §49.3 的已接受项。

### 49.1 最小化（—）

- `qml/TransferWindow.qml` 标题栏 ✕ 左侧加「—」按钮 → `App.minimizeTransferWindow()` → `QQuickWindow::showMinimized()`（可选复用 FileWindow 的 120ms 缩放淡出）；保留现有 `onClosing` 拦截。
- 传输窗在「可见/最小化」期间注册进 `WindowTracker`：`registerOwnWindow(hwnd, "传输 — Tender", "glyph:tender")` → Tender 任务栏出现「传输」按钮；点击规则同普通窗口：可见+前台→最小化，最小化→恢复置前，可见+后台→置前（`taskbarWindowClicked` 可加传输窗 `playMinimize` 特判，可选）。
- 标题可随 `tasksChanged` 更新（如「传输 · 进行中 1」），便于最小化时从任务栏看到状态。
- 全部任务结束（`FileTransferService::maybeCloseWhenIdle` 500ms 清空任务 + `closeWindowRequested`）：若窗口处于最小化 → 清空任务、隐藏窗口、`unregisterOwnWindow` 注销任务栏按钮。**任务栏按钮消失即完成提示，不发通知。**
- 最小化期间来新任务（`windowRequested`）：**保持最小化**，不自动恢复/置前，只更新标题（用户确认）。
- Win+D：`enterShowDesktop/leaveShowDesktop` 的 `m_showDesktopTransferVisible` 只记录「可见且未最小化」的传输窗；最小化状态保持最小化，不误当可见窗口保存/恢复。

### 49.2 关闭（✕ / 底部「关闭」/ Esc）与「传输中」/「完成」通知

- 关闭：`closeTransferWindow()` → `clearFinished()` + 淡出隐藏；**不注册任务栏按钮**（若最小化过需注销）。
- 仍有进行中/排队任务时：挂一条「传输中」通知并弹出短暂 Toast（普通 5s 自动隐藏，**不常驻屏幕**）。
- 「传输中」通知在通知中心（Win11 风格自绘 `NotificationCenter`，Tender 任务栏铃铛 / Win+N 打开）里的行为：
  - **不允许清除**：该行不显示关闭 X；`全部清除`（`clearNotificationHistory`）跳过它；`dismissNotificationHistory(key)` 对运行中项忽略；`dismissNotification/hideNotification` 只影响 Toast 显隐，不删除中心里的运行中项。
  - **点击可重新弹出**：点击 Toast 卡片或通知中心该行 → `showTransferWindow()` 重新打开传输窗口；运行中常驻项随窗口打开自动撤掉（状态交回窗口）；若再次关闭且任务仍在跑则重新挂上。
  - 通知列表条目用 `ShellController` 虚拟项（`kind:"transfer"`, `transferState:"running"`，固定 key 如 `transfer:active`，同 `kind:"routine"` 先例，不进 `NotificationService` 持久化 JSON）。
- 任务全部完成/失败/取消（`closeWindowRequested` / busy→idle）：撤掉「传输中」项，替换为**完成通知**（`kind:"transfer"`, `transferState:"done"`）：Toast 弹出 + 进通知列表（可 X / 可全部清除，普通通知）；正文给出结果摘要（如「完成 N · 失败 M · 已取消 K」/ `summaryText`）；调用 `MessageBeep(MB_ICONASTERISK)` 提示音；点击打开传输窗口。
- **保留结果**（用户确认）：关闭隐藏期间完成时保留这批已完成/失败任务结果，直到：从完成通知打开窗口、清除完成通知、或发起新任务；避免点通知打开空列表。
- 新增「传输中」/「完成」通知的图标用 Tender glyph（或空 iconKey 走 Tender 图标），来源名「传输」，时间 `HH:mm`。

### 49.3 已接受细节（用户确认）与实现落点

- 已接受：① 传输中通知不常驻屏幕（Toast 普通短暂显示）；② 关闭状态下完成通知点击后保留本批任务结果供查看；③ 最小化期间新任务保持最小化只更新标题。
- 代码落点：
  - `qml/TransferWindow.qml`：标题栏「—」按钮 + 调用 `App.minimizeTransferWindow()`。
  - `src/shell/ShellController.{h,cpp}`：
    - 新增状态：最小化/关闭态、`m_transferNoticeState`（none/running/done）、本批结果摘要、Toast 是否仍活跃（`notifications()` 含 running 项，5s 后由 `hideNotification` 仅撤 Toast；`notificationHistory()` 在隐藏+运行中始终含 running 项）。
    - 新 `Q_INVOKABLE`：`minimizeTransferWindow()`、`openTransferFromNotification()`（或复用 `showTransferWindow()` 并消费通知）；`showTransferWindow()` 需处理最小化恢复（`showNormal` + 注册任务栏）、`closeTransferWindow()` 负责隐藏+注销任务栏+按 `busy()` 挂通知；`closeWindowRequested` 处理完成/替换通知/注销。
    - 连接 `m_transfer->tasksChanged`/`taskCompleted` 更新任务栏标题与结果摘要；`WindowTracker::registerOwnWindow/unregisterOwnWindow` 生命周期。
    - `notifications()` / `notificationHistory()` 返回 transfer 虚拟项；`activateNotification` / `activateNotificationHistory` / `dismissNotification` / `dismissNotificationHistory` / `hideNotification` / `clearNotificationHistory` 全部加 transfer 分支（运行中不可清除、点击打开窗口）。
  - `FileTransferService`：为「关闭隐藏期间保留结果」加开关（建议 `setKeepFinished(bool)` 或等价机制，由 ShellController 控制）：hold 时 `maybeCloseWhenIdle` 不清空已完成任务、不发隐藏关闭（或发空闲事件由 ShellController 决策）；失败/取消任务当前在 `onWorkerFinished` 直接丢弃，hold 模式需保留供结果列表展示与摘要统计；打开窗口/清完成通知/新任务时释放并恢复原清空逻辑。
  - `qml/NotificationToast.qml`：`keyOf()` 支持 `transfer:*`；`kind==="transfer"` 卡片来源图标/名称、5s 自动隐藏（`App.hideNotification` 只撤 Toast）；Get It 只隐藏 Toast，运行中/完成通知保留在 Win+N 历史（2026-12-20 用户修订：运行中同样显示 Get It）；点击卡片打开传输窗。`qml/NotificationCenter.qml`：行渲染 `kind==="transfer"`，运行中隐藏 X，点击行打开传输窗；`全部清除` 不清运行中项。
- 验收（实现时）：QML 冒烟 `--show-transfer` 截图确认「—」；scratch 下最小化 `IsIconic(hwnd)`、任务栏按钮出现/完成消失；关闭→Toast 5s 消失但通知中心保留→X/全部清除无效→点击重开传输窗；完成→完成通知+提示音+通知中心可清除→点击打开能看到结果；最小化期间新任务保持最小化；ctest 基线 84 passed + 1 既有日期用例失败（tokens 通过）。

### 49.4 实现记录（2026-12-20）

- **FileTransferService**：新增 `setKeepFinished(bool)`（`keepFinished()` 只读）与静态 `batchResultSummary(tasks)`（「完成 N · 失败 M · 已取消 K」，`skipped` 计入已取消）。`keepFinished` 开启时：`maybeCloseWhenIdle` 不清任务也不发 `closeWindowRequested`；`onWorkerFinished` 不丢弃 failed/cancelled 任务（保留供结果列表与摘要）。空闲且存在已完成/失败/取消任务时入队新任务会先释放旧批次（清掉终态任务并关闭 hold），使完成摘要只覆盖新批次。
- **ShellController**：
  - 新 `Q_INVOKABLE`：`minimizeTransferWindow()`、`openTransferFromNotification()`、`hideTransferToast()`。
  - 状态：`m_transferNoticeState`（"" / "running" / "done"）、`m_transferSummary`、`m_transferNoticeTimestamp`、`m_transferToastVisible`、`m_transferOwnRegistered`、`m_transferOwnTitle`。
  - 最小化：`showMinimized()` 前 `registerOwnWindow(hwnd, transferOwnWindowTitle(), "glyph:tender")`；标题随 `tasksChanged` 更新为「传输 · 进行中 N」/「传输 — Tender」（仅在变化时重注册）；`windowRequested` 在最小化时不恢复/不置前；`closeWindowRequested` 先注销任务栏按钮再隐藏（最小化态直接 hide）；`showTransferWindow()` 遇最小化 `showNormal()` 恢复并重新注册置前。
  - 关闭：`closeTransferWindow()` 先 `clearFinished()`、注销任务栏按钮、隐藏/淡出；若 `busy()` 则 `setKeepFinished(true)` 并挂 running 通知（Toast 可见、5s 自动 `hideTransferToast()` 仅撤 Toast）。`tasksChanged` 在 closed+running 且队列转空闲时生成 done 通知（`batchResultSummary`、Toast 重新弹出、`MessageBeep(MB_ICONASTERISK)`）；`consumeTransferNotification()` 在打开传输窗时撤通知并 `setKeepFinished(false)`（保留已显示任务，不自动清理）；`discardTransferResults()` 在清除完成通知/全部清除时清结果。
  - 通知列表：`notifications()`（Toast）含 transfer 项仅当 `m_transferToastVisible`；`notificationHistory()`（通知中心）在 `m_transferNoticeState` 非空时始终含 transfer 项（key `transfer:running` / `transfer:done`，`kind:"transfer"`，`transferState`，`appName:"传输"`，iconKey 空由 QML 画 Tender glyph）。`activateNotificationHistory` 遇 `transfer:*` 打开传输窗；`dismissNotificationHistory` 仅允许清除 done（running 忽略）；`clearNotificationHistory` 跳过 running、清除 done 并释放保留结果。
  - Win+D：`enterShowDesktop` 只保存「可见且未最小化」的传输窗；`onHotkeyShowDesktop` 的重开检测忽略最小化传输窗；`leaveShowDesktop` 恢复后重新注册任务栏项。
  - 通知对话框类 API 保留原签名；QML 对 transfer 项走专用 `hideTransferToast()` / `openTransferFromNotification()`，避免与 test 通知 `id=0` 冲突。
- **QML**：`TransferWindow.qml` 标题栏 ✕ 左侧加「—」按钮（`App.minimizeTransferWindow()`），标题 Row 右锚改为 `minimizeButton.left`，底部提示改为「完成后自动关闭 · 最小化到任务栏 · 关闭后任务继续在后台执行」。`NotificationToast.qml`/`NotificationCenter.qml`：增加 `transferState` role；`kind==="transfer"` 用 `FileGlyph kind:"tender"`、来源名 accent 色；Toast 运行中无 Get It、5s 自动隐藏走 `hideTransferToast()`；点击卡片/行 → `openTransferFromNotification()`；中心运行中行不显示 X，done 行可 X/全部清除。
- **测试**：新增 `transferKeepFinishedRetainsResults`（hold 时成功结果保留不自动关闭；入队新任务释放旧结果并恢复自动清理；hold 时取消任务保留且摘要为「完成 0 · 失败 0 · 已取消 1」；`batchResultSummary` 计数含 skipped）。`ctest --preset windows-msvc-release`：core **85 passed, 1 failed**（唯一失败为既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens 通过。
- **验证（scratch dist-smoke，`TENDER_CONFIG_DIR` 隔离，`taskbar.mode=metro` 时验证任务栏）**：
  - `--show-transfer` 截图确认「—」按钮与底部提示；任务栏出现「传输 · 进行中 2」按钮；点击「—」后 `IsIconic(hwnd)=true` 且任务栏按钮保留；点击任务栏该按钮恢复可见。
  - 点击 ✕：窗口隐藏，右下角「传输中 / 进行中 1 · 等待 1」Toast 出现（无 Get It）；点击 Toast 重新打开传输窗；再次关闭后 Toast 5s 自动消失、窗口保持隐藏。
  - `--show-transfer --show-notification-center` + `WM_CLOSE`：通知中心保留「传输中」行（无 X）；点击「全部清除」后该行仍在；点击该行重新打开传输窗并关闭通知中心。
  - 构建/部署：`dist\Tender.exe` = `build\release\Release\Tender.exe`，SHA256 `6ded8077d81733cd0453ebdff84feb31d660cd6cb9b29868c18ab2ef0bcf0d04`；新实例 pid `19036` Responding=True。

## 50. 2026-12-20 第二十九轮（双通道传输调度 + 重队列置顶/上下移 + 平滑行移动；**已实现并部署**，记录见 §50.6）

> 用户确认口径（2026-12-20）：轻任务与重任务走**双通道**（各自单线程）；重队列支持状态列表式的「置顶 / 上移 / 下移」，**置顶 = 照状态列表的一次性移到队首（不存持久 pinned 标记）**，**上下移只限重队列内部**；任务卡片行移动要**平滑动画**（状态的平滑重排效果）。设计阶段用户要求只写 SPEC 与 handoff；随后「29轮开做」点名实现，§50.1–§50.5 保留为设计记录，§50.6 为实现与验收记录。

### 50.1 双通道调度（两条单线程通道）

- 执行模型：不再单一 `m_runningTaskId`/`m_exec` 串行所有任务，而是**两条互不抢占的单线程通道**，每条通道同一时刻最多 1 个 worker，可同时各跑 1 个任务（总计最多 2 个活动任务）：
  - **轻通道**（metadata-only）：`rename`、`newFolder`。单线程 FIFO。与重通道并行，普通重任务在跑时 `rename`/`newFolder` 立即执行（除非路径重叠保护或全局提示串行化要求等待，见下文）。
  - **重通道**：`copy`、`move`、`delete`、`restore`、`emptyRecycle`。保持单线程，保持现有 FIFO 顺序，但按 50.2 的置顶/上下移在当前重队列中重排。
- 轻/重判定用纯静态函数（便于单测），规则：
  - 轻：`kind == "rename"` 或 `kind == "newFolder"`（元数据操作，无字节流、无 `computePathSize`）。
  - 重：`copy` / `move` / `delete` / `restore` / `emptyRecycle`，以及未知 kind（失败安全）。
  - 不按体积/目录大小动态判定；轻/重只由 kind 决定。
- 不做单文件分块多线程，不把 `CopyFile2` 改成多线程；「多线程」仅指上述两条独立通道。
- 入队/出队：
  - 重任务 append 到任务列表末尾（保持现有卡片追加体验），重通道取队列中当前顺序最靠前的 queued 重任务。
  - 轻任务也 append 到列表末尾（不在卡片列表里自动插队跳动）；轻通道取最靠前的 queued 轻任务立即调度。
  - `windowRequested`（1.2s 弹传输窗）只由重通道任务触发；`rename`/`newFolder` 不弹传输窗（保持现有 `rename` 排除；`newFolder` 通常瞬间结束）。
  - 传输窗任务栏标题「传输 · 进行中 N」与 `summaryText` 的活动任务计数包含两通道（`busy()` 语义不变：queued/running/waiting* 任一存在即忙）。
  - `maybeCloseWhenIdle` / 自动清理 / round 28 的 `keepFinished` 结果保留按「两通道均无活动任务」判定（现有 `m_runningTaskId != 0 || busy()` 改为活动任务表为空 + `busy()` 判定）；任务全部完成后 500ms 清空并 `closeWindowRequested` 的行为不变；关闭时 `busy()` 为真（任一通道在做或排队）仍挂「传输中」通知。
- `FileTransferService` 内部改造要点（实现时参考）：
  - 活动执行状态由单个 `m_exec` 换成 `taskId -> std::shared_ptr<ExecutionState>` 映射（或两条通道各存一个 + 映射查找），`onWorkerProgress(taskId, ...)`、`onWorkerFinished(taskId, ...)`、`cancelTask(id)`、`cancelAll()`、`maybeCloseWhenIdle()`、`windowRequested` 1.2s 校验、`onWorkerPrompt()`、`resolveConflict()`、`resolveError()`、`handleUnlockResult()` 均按 taskId 查找/更新，不再假设 `taskId == m_runningTaskId`。
  - `pumpQueue()` 拆成 `pumpLane(Light)` / `pumpLane(Heavy)`（或等价逻辑）：每通道只允许 1 个活动任务；某任务完成/取消后立即补位下一同通道任务。
  - `cancelTask(id)`：活动任务按 id 找到对应 `ExecutionState` 置 `cancel` 并唤醒提示等待；queued 任务仍按现有规则移除（`cancelAll` 遍历取消两通道活动任务并删除 queued）。
  - `m_completionGeneration` 等空闲收尾逻辑随双通道调整；`retryTask(id)` 对 failed/cancelled 任务重新入队后按 50.2 排序键放回重队列（建议保留原 order 或队尾，实现时定一条并测试）。
- 提示串行化：
  - 现有冲突对话框 / 错误对话框 / UnlockWindow 都是单实例（`m_conflictInfo`/`m_errorInfo`/`m_promptTaskId`/`ShellController::openUnlockForPath`）。轻通道的 `rename` 也可能因占用走 Unlock，重通道可能正在等冲突/错误提示。
  - 必须全局串行：同一时刻只允许一个任务持有提示（提示请求排队，或 worker 在 `ask()` 内先获取全局提示锁再进入现有 `promptActive/answered/cond` 等待）；`resolveConflict` / `resolveError` / `handleUnlockResult` 用 `m_promptTaskId` 在活动任务 map 中查找对应 exec；取消等待提示的任务要能解锁/解除等待；`onWorkerPrompt` 只在提示锁持有者上设置 UI 状态与 `promptChanged()`。
  - ShellController 侧 `openUnlockForPath(path, hint)` 一次只显示一个；服务串行化保证不会并发调用。
- 路径重叠保护：
  - 轻任务与重任务可能操作同一路径树（复制/删除目录中 rename 或 newFolder，或目标目录内新建）。调度任一通道任务前检查它与另一通道当前活动任务的源路径/目标路径是否重叠（祖先/后代关系，复用 `isDescendantOrSelf`；大小写不敏感、native 分隔符规范化）。
  - 重叠规则：轻任务与活动重任务重叠 → 轻任务延后（留在 queued，等重任务结束后再调度）；活动轻任务与重任务重叠 → 重任务延后派发（轻任务 O(1) 很快结束）。无重叠则并行。
  - 不重叠的轻任务立即跑；重通道仍只单线程。

### 50.2 重队列排序：状态列表式「置顶 / 上移 / 下移」

参考实现（已存在）：`qml/Flyout.qml` 日历状态列表（`EntryActionButton`：置顶 `\uE718` / 上移 `\uE70E` / 下移 `\uE70D`，26×28；仅行 hover 时显示；`dayList` 的 `move`/`displaced` 过渡 180ms OutBack）与 `src/core/StateService.cpp`（`moveState(id, delta)` 与相邻同日期项交换 order、边界报错；`pinState(id)` 把 order 设为同日期最小值 - 1、到顶报错）。

传输队列语义（**用户已确认**）：
- **置顶 = 一次性移到重队列队首**（照状态列表 `pinState`，不存持久 `pinned` 布尔标记）：把该 queued 重任务的顺序键设为当前 queued 重任务最小顺序 - 1（或等价地移动到第一个 queued 重任务之前）；已在队首则 no-op/按钮禁用。后续新入队的重任务仍 append 到队尾，不会越到它前面。
- **上移 / 下移 = 只限重队列内部**：只在 queued 重任务集合内与相邻 queued 重任务交换顺序；不跨过运行中/已完成/失败任务，不对轻任务（`rename`/`newFolder`）显示或响应排序操作（轻通道是 FIFO 即时通道）。到队首/队尾 no-op（按钮禁用或点击无效）。
- 排序键实现建议：任务 map 增加 `order`（int，按入队递增；`pin`/`move` 只改 `order` 或等价地改 `m_tasks` 内相对位置）；「queued 重的顺序」由 `order` 决定，调度与显示都取该顺序；保留同一重队列任务间的相对顺序稳定（稳定排序，order 相同按 id/入队序）。
- 新增 `Q_INVOKABLE`（命名实现时定，建议）：`moveTransferTask(int id, int delta)`（delta 只接受 -1/+1，越界/非 queued 重任务返回 false 不改动）、`pinTransferTask(int id)`（队首返回 false 不改动）。两者都会改任务顺序并发 `tasksChanged()`（供 QML 平滑移动）。
- 卡片操作只对 `state === "queued"` 且属于重通道的任务显示/可用；运行中、完成、失败、取消及轻任务不显示排序按钮（取消 ✕ 仍按现有逻辑保留）。是否在卡片上显示「轻/重」小标记可选（未定，默认不做/或只对轻任务显示）。

### 50.3 QML：卡片按钮 + 平滑行移动

- `qml/TransferWindow.qml`：
  - 任务卡片 delegate（92px 高）右侧现有：右上 `stateText`、右下 `taskButtons` 取消 ✕（`qml/TransferWindow.qml:449`）、进度条右锚 `taskButtons.left`。为 queued 重任务在 hover 时显示置顶/上移/下移三个 26×28/28×28 按钮（状态列表同款 glyph `\uE718` / `\uE70E` / `\uE70D`，hover 高亮；按钮组放 `taskButtons` 旁或右侧操作组），未 hover 时隐藏但预留宽度防文字/进度条跳动；取消 ✕ 保持常显。队首禁用上移、队尾禁用下移、已在队首禁用置顶（视觉禁用态）。
  - **平滑行移动动画（用户已确认要）**：当前任务列表 `ListView { model: Transfer.tasks }` 直接绑定 C++ `QVariantList`，且进度每 ~100ms `notifyTasksChanged()` 重发整个列表；直接交换列表项会重置 delegate/丢失平滑移动，进度更新也会干扰动画。需改为 keyed `ListModel` 增量同步（参考 `NotificationCenter.qml`/`NotificationToast.qml` 的 `syncHistory/syncItems` 模式）：
    - `ListModel` 每行带 `taskId` 与 `task` 对象/必要字段；`syncTasks()` 按 taskId 做 drop stale / insert new / move reorder / update fields in place，**仅顺序变化时调用 `ListModel.move`**，进度更新只 `setProperty` 同行不重建 delegate。
    - `ListView` 增加 `move: Transition` 与 `displaced: Transition`（y 动画，`App.reducedMotion ? 1 : 180ms`，`Easing.OutBack` overshoot `1.04`，与 `Flyout.qml` 状态列表一致）；`add/remove` 保留/补充淡入淡出。
    - 委托字段当前从 `modelData` 取 `task`（kindLabel/nameText/destText/stateText/percent/speedText/etaText/bytesDoneText/bytesTotalText/cancelRequested 等），改 ListModel 后需把委托里所有使用到的字段都纳入同步 row 或在 row 里保留完整 `task` map 并于 in-place 更新（更新 `task` role 属性会触发绑定刷新）。
    - 动画/排序验收：hover 卡片出现三按钮；点置顶/上移/下移后卡片行平滑滑动到新位置（非重置闪烁），进度条在移动期间继续更新；`reducedMotion` 下立即到位。
- 其他 QML/controller 行为保持：最小化按钮、任务栏 own window 标题、关闭/Toast/通知中心 transfer 分支、完成通知/keepFinished 等 round 28 语义不因排序/双通道改变。

### 50.4 验收（实现时）

- 单测（`tests/test_core.cpp`）：
  - 轻/重分类静态规则（`rename`/`newFolder` 轻；`copy`/`move`/`delete`/`restore`/`emptyRecycle`/未知 重）。
  - 双通道并行：重通道长任务（可用等待 Unlock 或慢拷贝）运行中入队 `rename` → 轻任务先完成；重队列任务仍单线程 FIFO；两通道均完成才触发空闲清理/关闭。
  - 重队列置顶/上移/下移：`pinTransferTask` 一次性移到队首、再次置顶 no-op；`moveTransferTask(id, ±1)` 只在 queued 重任务间交换，边界 no-op；不越过 running/done/轻任务；顺序变化发 `tasksChanged`。
  - 路径重叠保护：重任务活动时同树 `rename`/`newFolder` 延后到重任务完成；不同路径轻任务立即完成。
  - 提示串行化：重通道等待冲突/错误提示时轻通道任务不覆盖提示（按排队规则等待或执行后不弹第二个提示）；取消等待提示任务能释放。
  - `cancelTask` 对轻/重活动任务分别生效；`cancelAll` 取消两通道；round 28 `transferKeepFinishedRetainsResults` 在双通道下仍通过。
- QML/scratch 冒烟：
  - `--show-transfer` 卡片 hover 显示置顶/上移/下移（仅排队重任务）；点置顶/上下移观察平滑移动（截图/录帧）；边界按钮禁用；轻任务卡片无排序按钮。
  - 现有 round 28 冒烟（最小化、任务栏、关闭 Toast/通知中心、`全部清除`、点击重开）回归不退化。
- 基线：本轮开工前 `ctest --preset windows-msvc-release` core **85 passed, 1 failed**（既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens。

### 50.5 未决/实现注意

- 当前仅设计记录，用户明确「不实现」；开工前等用户点名。
- 排序键/列表同步实现方式（`order` 字段 vs `m_tasks` 位置）需保持「显示顺序 = 队列顺序」一致；若选择 `m_tasks` 位置，注意 `cancelTask` 删除 queued 项、`clearFinished`、`retryTask` 插入位置、`transferKeepFinished` 保留终态任务与快速进度重发列表之间的交互。
- 轻通道任务若弹 Unlock/错误提示会占用全局提示；需保证重通道冲突对话框不丢状态，且 `ShellController::openUnlockForPath` 单实例不被并发打开。
- 用户指定图标/按钮布局可参照 `Flyout.qml` 的 `EntryActionButton`，但传输卡片右侧已有 `stateText` 与取消 ✕，注意进度条宽度和窄窗口（620 逻辑宽）不拥挤。

### 50.6 实现记录（2026-12-20 第二十九轮）

- **双通道（`FileTransferService.{h,cpp}`）**：
  - 新增公开静态 `isLightKind(kind)`：`rename`/`newFolder` 轻，其余（含未知 kind）重。
  - 单一 `m_pool`/`m_exec`/`m_runningTaskId` 换成两条 `QThreadPool`（各 `maxThreadCount(1)`：`m_lightPool`/`m_heavyPool`）+ `QHash<int, shared_ptr<ExecutionState>> m_active` + `m_lightTaskId`/`m_heavyTaskId`。`pumpQueue()` 依次 `pumpLane(LightLane)`/`pumpLane(HeavyLane)`，每条通道只取队列头同 lane queued 任务，完成/取消后立刻补位。
  - 调度前路径重叠保护：`transferTaskPaths`（sources + rename 目标/新建文件夹路径/destDir）与 `transferTasksOverlap`（`isDescendantOrSelf` 双向、大小写不敏感）检查另一通道活动任务；重叠则本通道队首延后（保持 FIFO），解除后由 `pumpQueue()` 自动补位。
  - `onWorkerProgress`/`onWorkerFinished`/`cancelTask` 均按 `m_active` 查 taskId；`maybeCloseWhenIdle` 与 500ms 收尾改用 `m_active.isEmpty()`；1.2s `windowRequested` 只对重通道任务排定并校验 `m_heavyTaskId`；重通道冲突/错误提示才 `emit windowRequested()`（轻通道只走独立对话框/Unlock 窗口）。
  - 全局提示串行化：`onWorkerPrompt(int taskId)` 在 `m_promptTaskId` 被其他任务占用时直接返回（worker 继续 `cond.wait`）；`resolveConflict`/`resolveError`/`handleUnlockResult`/`cancelTask`/`onWorkerFinished` 用 `m_promptTaskId` 在 `m_active` 找 exec，清空后 `promptNextPending()` 按任务顺序展示下一个等待提示；`handleUnlockResult` 用 `QTimer::singleShot(0)` 延后下一提示避免与 `closeUnlockWindow` 重入；worker `ask()` 取消退出时清 `promptActive`；`cancelAll` 用 `m_suppressPromptNext` 批量取消两通道活动任务并避免闪现排队提示。
- **重队列排序**：
  - 直接用 `m_tasks` 位置作为显示顺序=重队列顺序（无持久 pinned 字段）。新增 `Q_INVOKABLE pinTransferTask(id)`（移到首个 queued 重任务位置，队首 no-op 返回 false）与 `moveTransferTask(id, delta)`（仅 ±1，在当前 queued 重任务集合内与相邻项交换 `m_tasks` 位置，越界/非 queued 重/轻任务/运行中返回 false）；两者改序后 `notifyTasksChanged()` 并 `pumpQueue()`。
  - `decorateTask` 为每项追加 `light`、`canPin`、`canMoveUp`、`canMoveDown` 供 QML 用。
  - `retryTask` 保留原位（原 `m_tasks` 位置即重队列顺序）；`cancelAll`/`clearFinished`/`keepFinished` 语义不变。
- **QML（`qml/TransferWindow.qml`）**：
  - `ListView` 模型改为 keyed `ListModel` + `syncTasks()`（drop stale / insert / `ListModel.move` 改序 / `setProperty` 原地更新进度字段），`Connections { target: Transfer; onTasksChanged: syncTasks() }`；`add/remove` 淡入淡出、`move/displaced` y 180ms `Easing.OutBack` overshoot 1.04（`reducedMotion ? 1`）。
  - 卡片 delegate 改用 `model.*` 角色；新增 `actionArea` 固定 116px 宽（进度条右锚 `actionArea.left`，hover 显隐不跳动），内部 `OrderButton`（26×28，Segoe MDL2 Assets，`\uE718`/`\uE70E`/`\uE70D`，hover 高亮、禁用 0.32 透明度）仅在 `!light && state==="queued"` 且卡片 hover 时显示；取消 ✕ 保持常显。
- **验证**：
  - 新增 `transferLaneClassificationAndReordering`、`transferDualLaneParallelAndOverlap`、`transferPromptSerializationAndCancelAll`：覆盖轻/重分类、双通道并行（重任务等 Unlock 时轻 `rename` 先完成）、双向路径重叠延后、提示串行化（重通道解锁提示占用时轻提示排队、resolve 后展示）、`cancelAll` 双通道取消且不闪现排队提示、置顶/上下移/边界/轻任务拒绝、`canPin/canMoveUp/canMoveDown`。
  - `ctest --preset windows-msvc-release`：core **88 passed, 1 failed**（仍仅既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens 通过。
  - scratch（`TENDER_CONFIG_DIR` 隔离，`--show-transfer --grab-window transferWindow`）：截图正常、无 QML 警告/错误；任务卡片布局无拥挤。
  - 部署：`dist\Tender.exe` = `build\release\Release\Tender.exe`，SHA256 `A8C7F1E1594C3FD583D1A29DF2CCC6419779E6ECB3F3CFD86616D5414D7D9703`；新实例 pid `22020` Responding=True。

## 51. 2026-12-20 第三十轮（传输 Toast Get It + 重叠判定细化 + 长路径复制 + 拖拽翻页复位；已实现并部署）

- **传输中 Toast 也有 Get It**（用户口径：Get It 只收起 Toast，通知仍留在 Win+N 通知历史里，所以无所谓）：`qml/NotificationToast.qml` 的 `getItButton.visible` 由 `!card.isRoutine && !card.transferRunning` 改为 `!card.isRoutine`；点击仍走 `card.isTransfer ? App.hideTransferToast() : App.dismissNotification(notifId)`，即只撤 Toast、保留中心里的 `transfer:running` 项；5s 自动隐藏行为不变。
- **轻任务被长复制卡住（用户截图：复制 `C:\Users\37549\Desktop\Vibe Coding` 期间，`Desktop\tender.md → s.md` 的轻 rename 一直等待）**：
  - 根因：`transferTaskPaths()` 对 copy/move 直接把整个 `destDir` 当作受影响路径。复制目标是 `Desktop\Vibe Coding`（destDir=`Desktop`），于是 Desktop 根下的任何 rename/newFolder 都命中祖先/后代重叠判定，被 `pumpLane(LightLane)` 延后到重任务结束（screenshot 里 27 分钟）。
  - 修复：copy/move 只登记实际写入路径 `destDir/<source basename>`（每个 source 一条），不再登记整个 destDir；rename 登记旧路径+新路径；newFolder 只登记 `dir/<newName 或 新建文件夹>`（不再登记父目录本身）；delete/restore 仍登记 sources。这样 `Desktop\tender.md` 与 `Desktop\Vibe Coding` 互不重叠，轻 rename 立即在轻通道执行；真正写同一目标路径（如向 `d2\lockedA.txt` 新建同名项）仍会延后。
  - 测试：`transferDualLaneParallelAndOverlap` 增加「同一 destDir 的 sibling 新文件夹立即完成」回归断言，并把原重叠用例改为与活动目标同名（`d2\lockedA.txt`）。
- **复制深层目录失败：「系统找不到指定的路径」（error 3）**：
  - 根因：`Vibe Coding` 下存在 270 字符的 node_modules 路径；Tender exe 内嵌 manifest 没有 `longPathAware`（即便系统 `LongPathsEnabled=1`），`CreateDirectoryW`/`CopyFile2`/`GetFileAttributesExW` 等 Win32 API 在 ~260 字符处返回 `ERROR_PATH_NOT_FOUND`；`copyTree` 把错误冒泡成顶层 source 的「复制失败：系统找不到指定的路径。」（`--transfer-probe` 已用 299 字符 fixture 复现，errorCode 3）。
  - 修复：`FileTransferService.cpp` 新增 `extendedWinPath()`（本地绝对路径 → `\\?\C:\...`，UNC → `\\?\UNC\...`）与 `listDirectoryChildren()`（`FindFirstFileW` 扩展路径枚举，替代 `QDir::entryInfoList`）；`attrsOf/fileSizeOf/computePathSize/copyFileMeta/copyTree/copyFileStreaming/deleteSimpleRecursive/deleteRecursiveProgress/removeExisting/同卷 MoveFileExW/rename MoveFileExW/newFolder CreateDirectoryW` 全部走扩展路径。清理半成品也走扩展路径。
  - 测试：新增 `transferLongPathCopy`（QTemporaryDir 下构造 >280 字符嵌套目录+文件，复制后读回内容；清理走扩展路径），通过。
- **桌面拖拽复制 Vibe Coding 后「学习/页面」跑到 page 2（`desktop-icons.json` 仍写 学习 page 0）**：
  - 根因：桌面翻页在拖拽指针停靠屏幕边缘时切换页面；`ensureAdjacentPage(-1)` 在 page 0 左边缘会创建 `m_tempPage && m_tempPrepend` 临时前置页，使内存里所有已有页整体 +1（学习 page 0 → page 1 = UI 第 2 页）。`DesktopLayer.qml` 在拖拽移出窗口启动外部 OLE 拖拽（`startDesktopFileDrag`）时只调用 `endDrag()`，没有 `cancelTemporaryPage(true)`；外部拖拽返回后 `dragPath` 已清空，`cardReleased` 早退，临时页残留——于是只改内存不改 JSON，正好对应「JSON 里学习还在 page 0、界面却在 page 2」。普通文件拖放分支也未恢复被边缘停靠切换的现有页。
  - 修复：`qml/DesktopLayer.qml` 新增 `restoreDragPage()`（临时页 → `cancelTemporaryPage(true)`；现有页被切走 → `setCurrentPage(dragStartPage)`）；`cancelDrag`、移出窗口启动 OLE 拖拽、立即启动 native 拖拽、`draggingExternal` 释放、普通文件拖放（reorder 除外，保持其跨页提交语义）均调用/恢复到 `dragStartPage`。
- **验证**：`ctest --preset windows-msvc-release` → core **89 passed / 1 failed**（既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens 通过；`transferLongPathCopy`、`transferDualLaneParallelAndOverlap` 通过；`--transfer-probe` 长路径 fixture 修复后复制成功。
- 部署：`dist\Tender.exe` = `build\release\Release\Tender.exe`，SHA256 `debf2cc8c86912acb7e73e04baf5568f9533f65b8178b4f35c8494d070c517d3`；新实例 pid `21920` Responding=True，Shell_TrayWnd/Tender 任务栏与工作区 0..2240×1340 正常。

## 52. 2026-12-20 第三十一轮（桌面新图标分页错位交换修复 + Unlock 窗口重试；已实现并部署）

- **拖入桌面新目录后与原图标交换位置（用户：拖 Tender 到桌面第 2 页，结果落点成了第 1 页的「学习」，学习跑到 Tender 该在的位置）**：
  - 根因：`DesktopIconService::refresh()` 分页分支为每个当前 key 构造 `savedForLayout` 时，对**没有保存过位置的新 key** 也塞入了三元组 `{0,0,0}`（`savedBase.value(lower, {0,0}).value...` 与默认 page 0）。`computeLayout()` 因此把新项当成「已保存于 page0 (0,0)」的项参与占位，新项（按 locale 排序靠前时）抢走 page0 (0,0) 槽位，原占用者被判冲突后按 `currentPage`（用户正在第 2 页）找当前页第一个空位——两图标跨页互换。
  - 修复：分页分支中 `if (!savedBase.contains(lower)) continue;`，新项不进入 `savedForLayout`，由 `computeLayout()` 放到当前页第一个空位；`originalSaved` 已只含旧 key，故 `saveCurrentLayout()` 会持久化新项的当前页位置。
  - 回归测试：`desktopPagingNewItemDoesNotStealSlot`（Zeta page0(0,0)、Beta page1(0,0)、currentPage=1，新增 Alpha 后断言 Zeta 仍在 page0(0,0)、Beta 在 page1(0,0)、Alpha 落 page1(1,0)）。
- **Unlock 窗口加重试**：`qml/UnlockWindow.qml` 新增 `retryAction()` 与失败态的「重试」主按钮（`finished && !resultOk && !executing`）；复用已选 move 目标目录 / rename 输入框文本 / delete 动作直接重新 `Unlock.execute()`，成功后仍走 `App.closeUnlockWindow(true)` 自动关闭并触发传输队列重试。三个 hint（强制删除 / 强制移动 / 强制重命名）共用同一窗口与逻辑。
  - 实测（scratch `--unlock-context a.txt --unlock-action-hint rename`）：先改名到已存在的 `b.txt` → 失败显示「重试」；外部删除 `b.txt` 后点击「重试」→ `a.txt` 改名为 `b.txt` 成功、窗口自动关闭。
- **验证**：`ctest` core **91 passed / 1 failed**（既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens 通过；`desktopPagingNewItemDoesNotStealSlot`、`fileDialogWatcherHelpers`、`settingsDefaultsAndPersistence` 通过。

## 53. 2026-12-20 第三十二轮用户反馈（第三十三轮已实现）

> 用户原话分三段：①「能否在第一页和最后一页尝试上/下一页时，不像现在那样无响应，而是翻过一点再弹回来」；②「将所有内容记入 handoff 和 spec，不实现」；③「选择器接管改为默认关闭」；④（截图：`强制删除 — 无标题.md`，占用方 1 个 `MDPad.exe`，底部只有 取消/删除）「你也没重试啊，我就要删除、移动和重命名的窗口重试好吧？」；⑤「另外我注意到现在删除窗口不可移动，我想让删除、移动和重命名的窗口，传输、冲突这些窗口都可以独立移动」。本轮只落文档，不改代码、不构建、不部署。

### 53.1 Unlock 三窗口的「重试」按钮（纠正第 31 轮实现）

- **要求**：删除 / 移动 / 重命名三个 Unlock 窗口都要有「重试」按钮，**不能只在失败态（`finished && !resultOk`）才有**；如用户截图所示，初始显示占用方（`MDPad.exe (7996)`）时底部只有「取消 / 删除」，用户要在这里也能直接点「重试」。
- **语义**：有时用户自行解除占用（手动关闭/结束占用程序）后需要重试——点击「重试」应重新扫描占用方并重试当前动作：
  - 当前 hint 为 `delete`：重新 `Unlock.execute("delete", path, ...)`；
  - `move`：复用已选目标目录 `dest`（未选过则先 `pickFolder()`）；
  - `rename`：复用输入框中的新名称 `renameField.text.trim()`（空则聚焦输入框）；
  - 若上一轮已失败（`finished`）则先清除 finished/result/error 状态再执行；成功仍 `App.closeUnlockWindow(true)` 并刷新 File 窗口/触发传输队列重试。
  - 按钮显示/禁用：非执行中即可用（扫描中可显示「重试/重新扫描」或禁用，按实现定）；执行中不显示重试（主按钮为「停止」）。
- **实现（第三十三轮）**：`qml/UnlockWindow.qml` 的「重试」按钮改为 `visible: !win.executing`、`enabled: !Unlock.busy && !win.scanPending`（初始/占用方/失败态均可见，扫描中禁用，执行中隐藏只留「停止」），`buttonRole: 0` 不再与主操作同色；`retryAction()` 校验参数后先 `Unlock.scan(path)` 重新扫描占用方（`pendingRetry=true`），扫描完成后在 `Unlock` 的 `onChanged` 中自动 `Unlock.execute(hint, path, dest, allowSystem)`；仍复用已选 `dest` / `renameField.text`，失败态会先清除 `finished/result/error`，成功照旧 `App.closeUnlockWindow(true)`。窗口隐藏时清 `pendingRetry/scanPending`。
- 涉及文件：`qml/UnlockWindow.qml`；状态：**已实现（第三十三轮）**。

### 53.2 删除/移动/重命名、传输、冲突窗口独立可移动

- **要求**：删除、移动、重命名（UnlockWindow）、传输窗口（TransferWindow）、冲突/错误对话框（TransferConflictDialog / TransferErrorDialog）都要能独立拖动移动（各自移动、互不影响）。用户特别指出现在「删除窗口不可移动」。
- **现状（代码查证）**：
  - `qml/UnlockWindow.qml`：`Window { flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool; width: 520; height: 472 }`，**没有任何拖拽 MouseArea / `startSystemMove()`**；`ShellController::openUnlockForPath()` 居中设置几何 → 固定不可拖动。delete/move/rename 共用此窗口。
  - `qml/TransferWindow.qml`：titleBar（高 44）已有 `WindowSnapDrag { anchors.fill: parent; targetWindow: win; supportsSnap: false }` → 已有拖动；需与本次统一确认并保证独立移动。
  - `qml/components/TransferConflictDialog.qml` 与 `TransferErrorDialog.qml`：整卡 MouseArea `onPressed` 调 `win.startSystemMove()` → 已可整卡拖动。
- **实现方向（待实现）**：
  - 给 `UnlockWindow.qml` 加标题栏/头部拖动区（如 header 或空白标题区域 `MouseArea` 调 `win.startSystemMove()`，或复用 `WindowSnapDrag` `supportsSnap:false`），按钮/输入框/列表控件优先接收自身点击（避免拖拽吞点击）。
  - 确认传输窗、冲突/错误窗、Unlock 窗都能独立移动；如需要可记录/恢复各自位置（配置项/临时几何，注意与 `ShellController` 居中逻辑配合：用户拖动过后再 show 不要每次都强制居中重置；`openUnlockForPath` 当前每次设居中几何，需要记住用户位置）。
  - **实现（第三十三轮）**：`qml/UnlockWindow.qml` 头部（标题/路径区）加 `MouseArea` 调 `win.startSystemMove()`；`ShellController` 新增 `clampWindowPos` 与 `m_unlockSavedPos/m_transferSavedPos`，在窗口可见时跟踪 `xChanged/yChanged` 记住用户拖动位置，`openUnlockForPath` / `showTransferWindow` 再次显示时沿用保存位置（钳制在屏幕内），仅首次显示居中；`TransferWindow` 的 `heightChanged` 不再每次重算居中，只钳制当前坐标。`TransferConflictDialog` / `TransferErrorDialog` 同样记住 `savedX/savedY`（打开时不再强制居中），整卡 `startSystemMove()` 保持有效。传输窗 titleBar 的 `WindowSnapDrag` 继续作为拖动区。
  - 涉及文件：`qml/UnlockWindow.qml`、`src/shell/ShellController.{h,cpp}`、`qml/TransferWindow.qml`、`qml/components/TransferConflictDialog.qml`、`qml/components/TransferErrorDialog.qml`。
- 状态：**已实现（第三十三轮）**。

### 53.3 桌面翻页越界回弹

- 详见 `docs/SPEC-DESKTOP-ICONS.md` §22（首页上一页 / 末页下一页：先向该方向偏移一点再弹回，不静默无响应；**第三十三轮已实现**）。

### 53.4 选择器接管默认关闭

- 详见 `docs/SPEC-FILE-DIALOGS.md` §12：`fileManager.takeoverFileDialogs` 默认值已改为 `false`（设置页开关保留；**第三十三轮已实现**，测试与文档已同步）。

## 54. 2026-12-20 第三十四轮：回收站直接移出保留原名称

- **用户要求**：「回收站直接移出的文件或目录，恢复原来的名称」。
- **根因**：从回收站视图拖出到 Tender 桌面层（`DesktopIconService::dropPaths`）时来源是 `$R...` 回收站内部路径，被当作普通 move/copy 执行，目标位置得到 `$R...` 名称；`FileManagerService::dropPaths` 也只在当前视图为回收站时才走 restore。
- **实现**：`FileTransferService::isRecycleItemPath` 提为公开静态；`DesktopIconService::dropPaths` 检测回收站来源后改发 `restore`（带目标目录 `dest`），由 restore 任务先 shell undelete 还原原位置/原名、再在目标目录不同时移动过去，因此文件与目录都保留原名称；`FileManagerService::dropPaths` 对任意当前视图收到回收站来源同样走 restore 分支。
- **验证**：扩展 `tests/test_core.cpp::recycleBinRestorePermanentDeleteAndDrop`（真实回收站文件 + 目录）：`DesktopIconService` 拖出到桌面目录发出 `restore`；恢复后目标目录出现原名称文件、原名称目录及子文件；`ctest` core **91 passed / 1 failed**（既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens 通过。
- 涉及文件：`src/core/FileTransferService.{h,cpp}`、`src/core/DesktopIconService.cpp`、`src/core/FileManagerService.cpp`、`tests/test_core.cpp`。

## 55. 2026-12-20 第三十五轮：回收站视图允许拖回（解除「禁用」）

- **用户反馈**：「那为啥我不能移回回收站，显示禁用」。
- **根因**：`qml/FileWindow.qml` 在回收站视图（`recycleView`）下把所有 DropArea 都关掉了：空白区 `enabled: !win.recycleView`、侧栏回收站行被 `!sr.current` 排除、面包屑 `dropEnabled: !win.recycleView`；同时 `FileManagerService::dropPaths` 在 `recycleView()` 分支遇到 `targetIsRecycle` 直接 `return`，所以即使放宽 QML 也不会发出删除。结果窗口停在回收站视图时，从桌面/别处拖文件回来光标显示禁用（划斜线）。
- **实现**：
  - `FileManagerService::dropPaths`：`targetIsRecycle` 先于 `recycleView()/recycleSources` 处理——非回收站来源发 `delete`（`permanent=false`）；回收站来源拖回回收站为 no-op；回收站项拖到普通文件夹仍走 `restore`。
  - `FileWindow.qml`：回收站视图空白 DropArea 恢复启用（`acceptDrop(drop, File.path, win.recycleView)` → `dropPaths(..., "shell:RecycleBinFolder", "move")`）；`SideRow` 增加 `recycleRow` 使当前回收站行也接受拖放；面包屑 `dropEnabled: true` 并对回收站目标放行；拖入回收站目标统一显示 `App.updateExternalDragHint("", "delete")`（「移入回收站」）。
- **验证**：`recycleBinRestorePermanentDeleteAndDrop` 增加断言：回收站视图内 `dropPaths({普通文件}, "shell:RecycleBinFolder", "move")` 发 `delete`（非永久），`dropPaths({回收站项}, "shell:RecycleBinFolder", "move")` 不产生信号；`ctest` core **91 passed / 1 failed**（既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens 通过；scratch `--show-file-window --file-path shell:RecycleBinFolder` 截图与日志无 QML 告警。
- 涉及文件：`src/core/FileManagerService.cpp`、`qml/FileWindow.qml`、`tests/test_core.cpp`。


## 56. 2026-12-20 第三十六轮：文件窗口多实例 / Win+E 新实例 / FileWindow 纳入原生 Snap Assist

- **用户要求**：文件窗口支持多实例（用户可能同时打开多个文件夹）；Win+E 不再激活已有窗口，而是新建一个实例，并定位到「经常访问」的第一个目录。
- **多实例实现**：
  - 每个 FileWindow 实例独占一个 `FileManagerService`（导航历史/选中/排序/watcher/撤销栈各自独立）；`ShellController::openFileWindow()` 动态创建 `QQmlComponent("qrc:/qt/qml/Tender/qml/FileWindow.qml")` + 子 `QQmlContext`，把该实例服务以 `File` 注入子上下文；`FileWindow.qml` 的 `File.*` 绑定自然落到各自服务，`title` 改为 `File.windowTitle`。
  - `FileWindow.qml` 关闭/拖拽调用改为带窗口对象：`App.closeFileWindow(win)` / `App.finishCloseFileWindow(win)` / `App.startFileDrag(win, ...)`；`ShellController` 维护 `m_fileWindows` 列表，按窗口查找关闭、拖动源、Win+方向贴靠目标、任务栏最小化动画、锁定时隐藏、shutdown 清理、`--grab-window` 查找（`findQmlWindow`）。
  - 全局 `File` 上下文跟随当前激活的文件窗口（`setActiveFileService` 更新 rootContext；无窗口时回退默认服务），供桌面 Ctrl+Z、选择器面包屑、Unlock 窗口刷新等使用。
  - 服务间信号按实例接线（`wireFileService`）：pathChanged/标题注册、locationsChanged 同步侧栏（quick/frequent）、pick/文件传输/重命名/新建/还原/撤销的 origin 服务映射（`m_taskFileOrigin`，`taskCompleted` 记录撤销 / `transferFinished` 刷新来源窗口）、picker 来源窗口恢复前台；`FileManagerService` 新增 `windowTitle` 属性与 `reloadLocations()`。
  - 新窗口初始目录：`initialFileWindowPath()` 取 `fileManager.frequent` 中第一个仍存在的目录，回退 `lastPath` / 家目录；这是 Win+E（`explorerTapped -> openFileWindow()` 空路径）与 `--show-file-window` 的初始目录。多窗口几何按打开数量 +32px 级联并钳制在屏幕内。
  - 关闭窗口动画结束后 `finishCloseFileWindow` 保存几何、注销自有窗口、移除实例并 `deleteLater` 窗口/子上下文/服务；第一个窗口关闭后若有其他可见窗口则激活其服务续为全局 `File`。
- **FileWindow 纳入原生 Snap Assist（§39.2 的 B 方案）**：
  - 先做 Win32 原型（scratch）：`WS_POPUP|WS_THICKFRAME|WS_MAXIMIZEBOX|WS_MINIMIZEBOX|WS_SYSMENU` + `WM_NCCALCSIZE` 返回 0 的窗口（含 `WS_EX_LAYERED` 不透明 alpha 255）会出现在 Windows 11「贴靠助手」（`XamlExplorerHostIslandWindow`，标题「贴靠助手」）候选里；纯 `WS_POPUP`（无 `WS_THICKFRAME`）对照窗口不出现。
  - 落地：`ShellController` 安装 `QAbstractNativeEventFilter`，缓存 FileWindow HWND 集合，仅对这些 hwnd 吞 `WM_NCCALCSIZE`（返回 0），窗口 `show()` 后 `enableNativeSnapStyles()` 追加 `WS_THICKFRAME|WS_MAXIMIZEBOX|WS_MINIMIZEBOX|WS_SYSMENU` 并 `SWP_FRAMECHANGED`（不出现原生边框，QML surface 仍占满整窗）。
  - 实测（scratch 同一二进制 + 部署版）：外部窗口 Win+Right 后原生 Snap Assist 列出「fb — Tender」卡片；方向键/Enter 选中后 Tender 文件窗口被原生贴靠到左半屏（rect 约 0,0,1140,1328，渲染正常、无原生标题栏）；Windows 样式 `0x960f0000` 含 THICKFRAME/MAX/MIN/SYSMENU；窗口关闭路径正常。
- **验证**：
  - scratch（`TENDER_CONFIG_DIR` 隔离）：`--show-file-window --file-path fb --open-folder fa` 同开两窗标题分别 `fa — Tender` / `fb — Tender`、位置级联；关闭其一另一存活、全关进程仍存活；仅 `--show-file-window`（空路径）打开窗口定位到 frequent 第一个目录 `fb`；`out*.log` 无 QML 报错。
  - 原生 Snap Assist：上述截图 + Enter 选择后窗口落到左半屏；`XamlExplorerHostIslandWindow`「贴靠助手」窗口存在。
  - 部署版：`--open-folder` 第二实例消息连续打开两个独立窗口（fa/fb 标题、几何独立），关闭后进程仍存活。
  - `ctest --preset windows-msvc-release`：core **91 passed / 1 failed**（既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens 通过。
  - 部署：pid 29204 Responding，dist 与 build SHA256 `4E10487D8A371362C83111A498240A1E501F78E1FC477CAF111640FA62F12442` 一致。
- 涉及文件：`src/shell/ShellController.{h,cpp}`、`src/core/FileManagerService.{h,cpp}`、`qml/FileWindow.qml`、`src/main.cpp`、`docs/SPEC-FILE-MANAGER.md`。


## 57. 2026-12-20 用户补充待办（仅记录设计，尚未实现）

### 57.1 FileWindow 多实例窗口边界 / 阴影

- **用户要求**：多实例文件窗口后，需要给窗口绘制边界（类似阴影），否则窗口叠在一起区分不开。
- **现状（代码查证）**：`qml/FileWindow.qml` 根 Window `color: "transparent"`，内部 `id: surface` 为 `Rectangle { anchors.fill: parent; radius: maximized ? 0 : Expressive.shapeXl; color: Expressive.surface; clip: true }`，没有边框/阴影；DWM 侧此前用 `DWMWA_WINDOW_CORNER_PREFERENCE=DONOTROUND` + `DWMWA_BORDER_COLOR=COLOR_NONE` 把原生圆角/边框关掉（避免原生标题栏图标露出）。两个白底窗口落在白底桌面/彼此重叠时边界消失。
- **实现方向（待排期）**：
  - 在 `surface` 外层/边缘加可见边界：1px `Expressive.outlineVariant`/半透明描边 + 外圈多层渐淡圆角阴影（或在 `surface` 后加略大一层半透明圆角 Rect/`MultiEffect`）；活动窗口描边/阴影更明显、非活动更弱；最大化/贴靠态（radius 0）阴影/圆角随之收掉，贴边不出现透明缝。
  - 注意不要破坏现有 `FileWindow` 透明窗口 + 圆角 + 原生贴靠几何：若通过透明外边距做外部阴影，会让原生 Snap Assist 半屏贴靠/最大化露出缝隙或缩小可见区域；优先考虑窗口内部边缘阴影/描边，或同时验证原生贴靠后几何与视觉无缝隙。
  - 验收：同时打开 2+ 文件窗口互相重叠时，边界/阴影明显可区分；最大化、Win+方向贴靠、原生 Snap Assist 贴靠、最小化/恢复、多 DPI（150%）下不裁边、不出现白边/黑角；QML 日志无告警。

### 57.2 不占用用户目录/文件 + FileWindow 路径自适应（用户授权"自己看着实现"）

- **用户原则**：Tender 不允许占用任何应用/文件（否则会被自己的 Unlock 杀死；此前 dyn 壁纸占壁纸文件、现在 FileWindow 打开目录占用目录都是同类问题）。
- **实测事实（2026-12-20）**：
  - FileWindow 打开 `parent\child` 时：`os.rename(parent\child)` OK；`os.rename(parent)` → **WinError 5**；`Tender --unlock-scan <parent>` 报 holder `Tender.exe`，`heldPath = parent\child`（`source=handle-table`）。
  - 自测目录句柄（`CreateFileW(FILE_LIST_DIRECTORY, share, ..., FILE_FLAG_BACKUP_SEMANTICS)`）：share 含 `DELETE` 时 rename 子目录自身 OK、**rename 祖先目录仍 FAIL 5**；不含 DELETE 时子目录自身也 FAIL 32。
  - 结论：Windows 目录改名/移动语义 = 被移动目录整棵子树里只要还有任意打开句柄，祖先目录就不能改名/移动/删除；不是补 `FILE_SHARE_DELETE` 能解决的。当前长期句柄来自 `FileManagerService` 的 `QFileSystemWatcher`（`ReadDirectoryChangesW`）。
- **用户要求行为**：
  1. 移动目录后 FileWindow 重定位到新位置（路径自适应）；
  2. 删除后重定位到「经常访问」第一个目录（`fileManager.frequent` 第一条有效目录，回退 `lastPath`/家目录）；
  3. 重命名后窗口跟着更新目录名（1/3 合并为路径前缀自适应）。
- **实现方向（待实现）**：
  - 先去掉在用户目录树中长期持有的句柄：移除 `FileManagerService` 的 `QFileSystemWatcher` 持久句柄；改为可见/激活时短命轮询（`GetFileAttributesExW/FindFirstFile`，读完即关，共享冲突退避重试）+ `SHChangeNotifyRegister`（`SHCNE_RENAMEFOLDER` / `SHCNE_RMDIR` / `SHCNE_UPDATEDIR`，消息窗口，不在目标目录树持句柄）+ Tender 自身 `FileTransferService::taskCompleted`（已有 `kind/sources/destDir/newName/producedPaths`，可覆盖跨卷 move）。
  - 路径自适应：对所有 FileWindow 的当前 `m_path` 及其祖先做 old→new 前缀重写；同步 `breadcrumb`、back/forward 历史、`quickAccess`/`frequent` 持久列表、`lastPath`、`windowTitle`、`WindowTracker` owned window 标题；同名重建用 FileId 区分（不能当 rename）；删除/外部跨卷移动（表现为删除）重定位到 frequent 第一有效目录；多窗口各自独立更新。
  - 其他模块同样原则：`WallpaperService`（dyn）、视频首帧/缩略图/图标提取等不要跨交互长期持有用户文件句柄；短命打开后立即关闭。
  - Unlock 安全网：`UnlockService` 过滤 Tender 自身 PID，或对自身 holder 显示"Tender 自身，稍后重试"，禁止"退出程序"杀死 Tender；目录/文件操作遇 busy 做退避重试。
  - 验收：FileWindow 打开目录时 `--unlock-scan <父/祖先目录>` holders=[]；Explorer/Tender 移动祖先目录成功不再 WinError 5/32；移动/重命名后窗口路径、标题、面包屑、历史、侧栏配置同步；删除当前目录/被删祖先 → 跳 frequent 第一有效目录；Tender 内部跨卷 move 能跟到新路径；多窗口同时受影响各自正确；ctest + scratch 真机验证。


### 57.3 Tender 自研贴靠候选框（用户已选：方案 1，尚未实现）

- **决定**：采用**方案 1（Tender 自研 SnapAssistWindow，只接 Tender 自己触发的贴靠）**，不采用「停止吞 Win+方向、蹭原生 Snap Assist」的方案 2；也不全局屏蔽/接管原生候选框（外部窗口触发的原生 Snap Assist 保持不动，FileWindow 已因 §56 的 B 方案出现在其候选中）。
- **触发**：仅当 Tender 自己触发的贴靠落到左/右半屏后显示——FileWindow 激活时的 Win+Left/Right（`HotkeyHook` 已吞掉走 `ShellController::windowSnapRequested → FileWindow.snapWindow()`，不会与原生冲突）以及 Tender 自绘拖边松手贴靠（`WindowSnapDrag` 落位左/右半屏；可选接入）。Win+Up（最大化）/Win+Down（还原/最小化）不弹；贴靠未实际改变几何不弹。
- **候选面板**：
  - 新建顶层 QML `SnapAssistWindow`（objectName 例如 `snapAssistWindow`，`FramelessWindowHint | WindowStaysOnTopHint | Tool`，透明圆角卡片风格，Tender M3/Expressive 视觉），定位到另一半工作区（取 `App.screenAvailableGeometry`，跟随 AppBar workarea），先定位后 `show()`，不闪左上角。
  - 候选来源复用 `WindowTracker::snapshotForSwitcher()` + `DwmRegisterThumbnail` 实况缩略图（`Switcher.qml` 卡片样式）；排除来源窗口自身、Tender 工具窗口（Taskbar/Start/页/面板/overlay）、最小化/cloaked/无效窗口；Tender 自有 FileWindow 通过 `registerOwnWindow` 来源自然可选。
  - **阶段**：阶段 1（MVP）先只列 Tender 自己的可见 FileWindow 实例；阶段 2 再纳入外部窗口（`SetWindowPos` 到对面 workarea，需按每屏 DPI/物理像素、最小尺寸/窗口风格处理；局限：不进入 Windows 原生贴靠态，Win+Down/拖出还原语义丢失，elevated/UWP 受 UIPI 可能失败；可作为 best-effort）。
- **交互**：
  - 面板设为激活窗口（同 `SwitcherWindow` 的 `forceForeground` 模式），QML `Keys` 处理 ↑/↓ 切换、Enter/点击确认、Esc 取消（恢复原前台）；焦点离开/点击面板外/超时（如 4s）或下一次贴靠/输入自动收起。不通过 LL hook 抢方向键。
  - 选中 Tender FileWindow：调该窗口 `applySnapGeometry(oppositeRect)`（同步 `snapped=true`、`maximized=false`、`normalGeometry`），并激活该窗口。
  - 选中外部窗口（阶段 2）：必要时恢复最小化后 `SetWindowPos` 到对面半屏；失败/不可移动时保持原状并收起面板（不报错弹窗，可静默或轻提示）。
  - 取消（Esc/点击外/超时）：只关闭候选框，已贴靠的窗口保持当前半屏不动。
- **不改动**：外部窗口 Win+Arrow / 鼠标拖边触发的 Windows 原生贴靠助手流程；不改 HKCU `SnapAssist`；不注入 explorer。
- **验收**：FileWindow 激活时 Win+Left/Right（及拖边贴靠）→ 对面半屏出现候选面板；↑/↓/Enter/点击可把所选 Tender FileWindow 贴到对面；Esc 仅收面板；原生 Snap Assist 对 FileWindow 的纳入不受影响；多显示器/150% DPI/最大化/最小化边界不闪屏、不抢错焦点；ctest + scratch 真机验证。


## 58. 2026-12-20 第三十七轮：FileWindow 边界线 / 不持锁路径自适应 / 自研贴靠候选框 / 上移定位 / WinRAR 压缩

- **FileWindow 边界（§57.1，用户要求「老老实实一条线」）**：`qml/FileWindow.qml` 去掉渐变内阴影方案，只保留一条 1px 边框线（`windowEdge`：`border.width: 1`，活动窗口 `content α0.38` / 非活动 `α0.22`，锚在窗口内绘制、不占几何）；`surface.radius` 在最大化或贴靠时归 0；最大化时边框隐藏，贴靠时保留 1px 边框（不露透明缝）。不改原生 Snap 几何。
- **不长期占用用户目录/文件（§57.2）**：
  - `FileManagerService` 移除 `QFileSystemWatcher/ReadDirectoryChangesW` 持久句柄；改为 450ms 短命轮询 `GetFileAttributesExW`（无保留句柄）+ 120ms 防抖刷新。目录身份 = `ftCreationTime`（区分重命名与同名删除重建）；`updateWatch` 记录当前路径到根的祖先 `(path, creationTime)` 链，轮询发现当前目录消失时 `tryResolveMovedPath` 逐级在同父目录找相同 creationTime 的目录，命中则 `applyMovedPath`（重写当前路径与 back/forward 历史）；否则 `applyRemovedPath` 清理被删前缀历史并跳 `defaultFallbackPath`（`frequent` 首个有效且不在被删前缀下的目录 → `lastPath` → 家目录）。
  - 新增 `ShellChangeWatcher`（`src/core/ShellChangeWatcher.{h,cpp}`）：隐藏顶层窗口 + `SHChangeNotifyRegister`（`SHCNRF_InterruptLevel|SHCNRF_ShellLevel|SHCNRF_RecursiveInterrupt`，注册桌面 + 各磁盘根，事件 `RENAMEITEM|RENAMEFOLDER|RMDIR|DELETE`）。实测通知消息 `wParam` 是 **PIDL 指针数组**（rename 两个、delete 一个），`lParam` 是事件号；rename 同时会广播 `RMDIR(old)`，因此 delete/rmdir 延迟 200ms 合并，rename 命中则取消待删除，避免误跳回退目录。跨父目录/其他 shell 应用移动由它覆盖；Tender 内部 `move`/`rename`/`delete` 在 `taskCompleted` 直接调用 `handlePathsMoved/Removed`（含跨卷 move 的 `producedPaths`），无需等通知。
  - `ShellController::handlePathsMoved/Removed` 对所有 FileWindow 及其 `m_file` 做前缀重写/重定位，同步 `fileManager.lastPath`、`quickAccess`、`frequent`、面包屑/标题/`WindowTracker` 标题并 `reloadLocations()`。同名删除重建因 creationTime 不同按删除处理。
  - `DesktopIconService` 同样移除 `QFileSystemWatcher`（桌面目录），改为 700ms 短命元数据轮询 + 150ms 防抖刷新。
  - `UnlockService`：Holder 增加 `self`；Tender 自身 PID 一律 `critical=true`（持久化到 scan 结果，`releaseHolders` 跳过），`UnlockWindow.qml` 显示「Tender 自身（稍后重试）」。
  - 验证：`ctest` 新增 `fileManagerPathPrefixHelpers`、`fileManagerPathFollowingAndNoHandleLock`、`shellChangeWatcherNotificationParsing`（含运行时 `SHChangeNotify` 反射）；scratch：FileWindow 打开 `bparent/bleaf` 时 `--unlock-scan bparent` holders=[]；外部重命名祖先/叶子、跨父目录移动（`SHChangeNotify`）窗口标题跟随；删除当前目录重定位到有效目录。
- **Tender 自研贴靠候选框（§57.3，阶段 1+2）**：
  - 新增 `qml/SnapAssistWindow.qml`（`objectName: snapAssistWindow`，`FramelessWindowHint|WindowStaysOnTopHint|Tool`，玻璃卡片 + 标题「贴靠到另一侧」+ 候选列表卡片与该窗口的 DWM 实况缩略图）；`main.cpp` 加载、`ShellController::initWindows` 绑定 4s 超时与 120ms 失焦检查。
  - `FileWindow.snapWindow` 返回几何是否实际变化；`ShellController::windowSnapRequested`（Win+Left/Right）仅在 FileWindow 且变化后 150ms 调 `showSnapAssist`；`WindowSnapDrag.qml` 拖边贴靠 left/right 落位后同样调用。Win+Up/Down、重复同向贴靠（几何未变）不弹。
  - 面板定位到对面半屏（同 `screenAvailableGeometry`，halfW=max(760, avail.width/2)）；候选先列 Tender 可见未最小化的其他 FileWindow（`registerOwnWindow` 标题），阶段 2 再列 `WindowTracker::snapshotForSwitcher()` 的非自身/非 Tender/非最小化/非 cloaked 外部窗口；最多 8 项。
  - 交互：面板 `forceForeground` + QML `Keys` ↑↓ 循环、Enter/Space 确认、Esc 取消恢复来源窗口前台、点击选择；选中 Tender FileWindow 调 `applySnapGeometry(oppositeRect)` 并激活；外部窗口 `ShowWindow(SW_RESTORE)` + `SetWindowPos` 到对面半屏（best effort）；Enter 后/失焦/超时/下一次贴靠自动收起，取消不改已贴靠窗口。
  - 验证 scratch：Win+Right 贴右半屏→对面左侧出现面板（DWM 缩略图正常）→ Down/Up/Enter 将另一 FileWindow 贴左半屏并激活；左贴后 Win+Right→面板在左、Esc 收面板且窗口保持贴靠、来源恢复前台；重复同向 Win+Right 不弹；Win+Left→面板超时 4s 自动隐藏且窗口保持贴靠。
- **上移父目录定位（用户追加）**：`FileManagerService::up()` 传当前目录名给 `loadDirectory(parent, NewEntry, {childName})`，父目录加载后选中刚离开的子目录并通过既有 `revealRequested → applyRevealRow`（`positionViewAtIndex(PositionAtCenter)`）滚到该行，高亮标出；与「打开文件所在位置」一致。单测 `fileManagerUpRevealsChildAndWinRarNaming` + scratch Alt+Up 截图验证。
- **WinRAR 压缩（用户追加）**：WinRAR 7.01 的 shell 扩展是打包 COM（`WinRAR.ShellExtension` / PackagedCom），不在经典 `HKCR\*\shellex\ContextMenuHandlers`，`IContextMenu` 枚举看不到。新增 `FileManagerService::winRarExecutable()`（`HKLM\SOFTWARE\WinRAR\exe64/exe32` 或 Program Files 路径）、`defaultArchiveName()`（单项目=目录/文件基名，多选=父目录名；同名自动 ` (2)`）、`winRarCompress()`（`WinRAR.exe a -r -y -ibck [-afzip] <archive> <relative sources...>`，工作目录=源父目录，`QProcess::startDetached`）；`FileManagerService::contextMenuItems` 与 `DesktopIconService::contextMenuItems` 在「复制文件地址」后加入顶层子菜单「WinRAR 压缩」→「添加到 "<name>.rar" / "<name>.zip"」，`invokeContextMenu` 支持 `winrarRar`/`winrarZip`（多选时压缩全部选中项）。实测临时目录生成 rar/zip 成功（`-afzip` 为 PK 头）。

## 59. 2026-12-20 用户新增待办（仅记录，未实现）

### 59.1 桌面文件拖入任务栏 = 固定到任务栏

- **用户要求**：桌面图标（文件/快捷方式等）可直接拖到任务栏上，松开即视为「固定到任务栏」（与右键菜单的固定动作等价）。
- **现状（代码核对）**：`qml/Taskbar.qml` 现有 DropArea 只在「任务栏窗口按钮」上（拖入文件经过窗口按钮 → 激活该窗口；drop 时 `accept(Qt.IgnoreAction)` 交给窗口），固定应用区/任务栏空白没有接收文件的落点；`DesktopLayer.qml` 的拖动走内部拖拽/`App.startDesktopFileDrag`（OLE CF_HDROP），没有针对任务栏的 drop 语义；`ShellController::toggleFilePathPinned(path, "taskbar")` 是右键固定入口。
- **实现方向（待排期）**：
  - `Taskbar.qml` 给固定应用区/任务栏背景加 DropArea（窗口按钮的 DropArea 保留优先：拖到窗口按钮仍激活窗口；拖到空固定区/任务栏空白显示高亮与「固定到任务栏」提示），drop 读取本地路径（内部拖动 dragPaths / OLE urls），逐项固定到 taskbar（不 toggle 取消：已固定则保持/去重），完成后刷新置顶列表与提示；escape/拖出不落。
  - 需兼容 Tender 内部桌面/文件窗口拖拽与外部 OLE 拖拽（CF_HDROP）；多文件 drop 逐项固定；拖到任务栏固定区的反馈与现有 accent hover 一致。
  - **用户已定口径：万物皆可固定**——任何存在的文件系统项目（任意文件、文件夹、快捷方式、exe 等）都可固定到任务栏（以及启动页），不再按 exe/lnk 限制；`taskbar.pinned` 统一存 `path:<绝对路径>`（.lnk/exe 仍优先解析已有 appId 以复用既有图标/启动；其余走 path 条目）。文件夹也可固定；固定项的图标按类型取（exe/lnk→应用图标，文件→shell 文件图标/图片视频缩略图，文件夹→folder glyph）；点击按 ShellExecute("open") 打开（文件用关联应用，文件夹按当前 folderHandler：Tender FileWindow 或 explorer）；按规范化路径去重，重复拖入视为已固定、不再取消；固定区 DropArea 与运行窗口按钮互不误触（拖到窗口按钮仍激活窗口，固定区/任务栏空白接收固定）；「设置应用锁」仍仅对 exe/lnk 提供（应用锁目标语义不同，不属于本次固定口径）。

### 59.2 为什么当前只允许固定 exe / lnk（用户提问，代码事实；待按「万物皆可固定」解除）

- **UI 层**：`FileManagerService::contextMenuItems` 只在 `if (isExe || isLnk)` 分支添加 `pinStart/pinTaskbar/lockApp`；`DesktopIconService::contextMenuItems` 同样 `appLike = it->isLnk || extension == "exe"` 才加「固定到任务栏/置顶到启动页/设置应用锁」。普通文件和文件夹右键菜单没有「固定到任务栏」项。
- **解析/数据层**：`AppRegistry::appIdForPath` 只对已扫描的 `.lnk` 条目（路径或 exeTarget 匹配）返回真实 appId，其余合成 `path:<绝对路径>`；`ShellController::pinnedAppInfo` 对 `path:` 条目只能用 `winutil::exeIcon(path, 256)` 取图标（非 exe/文档/文件夹通常无有效图标），显示名取 `completeBaseName`；`AppRegistry::launch` 对 `path:` 用 `ShellExecuteW("open")`；`AppRegistry::lockTarget` 对 `path:` 只接受 `.exe`（或 `.lnk` 解析到 exe），应用锁也复用 `appLike` 分支。
- **结论**：限制不是存储层硬限制——`toggleFilePathPinned` 实际接受任意存在路径并写入 `taskbar.pinned`（`path:<abs>`），`pinnedAppInfo`/`launch` 也有 `path:` 分支；限制来自任务栏固定项被建模为「应用启动器」（appId/图标/启动/锁目标都按应用设计），普通文件的图标、点击打开与固定态语义未补全，所以菜单只在 exe/lnk 暴露。按用户「万物皆可固定」口径，59.1 落地时需解除 UI 的 exe/lnk 限制（`FileManagerService` / `DesktopIconService` 的右键固定项对所有非回收站项目显示），并补全普通文件/文件夹的固定后图标（shell 文件图标/缩略图/folder glyph）、点击启动（ShellExecute open）、固定态判断与按路径去重；`AppRegistry::lockTarget` 的 exe/lnk 限制仅保留给「设置应用锁」。

## 60. 2026-12-20 第三十九轮：第 38 轮反馈修复 + 万物皆可固定（已实现/部署）

### 60.1 SnapAssist 候选框自动弹出 / 焦点守卫
- 空候选不再 `return`：没有其他可贴靠窗口时面板仍显示（高度 116，`SnapAssistWindow.qml` 空态「没有其他可贴靠的窗口」）。
- `windowSnapRequested` 选目标优先 `GetForegroundWindow()`/`GetAncestor(GA_ROOT)` 匹配 FileWindow，其次 Qt `isActive()`，仅一个可见非最小化 FileWindow 时兜底选中；`updateSnapAvailability` 同样认前台 HWND，避免 Qt active 滞后导致 Win+方向无目标。
- `showSnapAssist` 改 `show()+raise()+forceForeground`；焦点守卫改 160ms 最多 4 次重试激活，只有面板**拿到过焦点后再失焦**才自动收（前台锁拒绝激活时不再 120ms 内秒收）；4s 超时仍自动收。`hideSnapAssist` 对任何已显示面板（含空候选）Esc/取消都恢复来源 FileWindow 前台。
- 验证：scratch 双 FileWindow，拖标题栏到右边缘 → sample 贴右半屏 + 面板出现在左半屏且 `GetForegroundWindow()==panel`；Enter 把 child 贴左半屏并激活；Esc 收面板并恢复来源前台且 child 不动；持续可见 >1.2s 未秒收。

### 60.2 回收站卡片图标/文件名重叠
- `qml/components/FileCard.qml`：`showDeleted` 时图标区 `iconY=12/iconSize=44`（普通模式保持 24/52），名称 bottom 锚 `deletedLabel.top - 2`，删除日期 `bottomMargin=8`；两行长文件名顶部约 70px，始终低于图标底部 56px。lnk 角标随 `iconY/iconSize` 移动。
- 验证：scratch 回收站视图截图（2 行 docx 名 + 多行截图名）图标与名称/日期无重叠。

### 60.3 桌面 Ctrl+Z 撤销回归（多实例后失效）
- 根因：`28effec` 多实例后 `taskCompleted` 只记录有 origin 的任务；桌面 `transferRequested/renameRequested/newFolderRequested` 入队未映射 origin，且 `DesktopLayer` Ctrl+Z 读全局 `File`（会指向最近激活的 FileWindow）。
- 修复：`ShellController` 新增专用 `m_desktopUndo`（独立 `FileManagerService` 撤销栈）；桌面转移/重命名/新建任务入队时 `m_taskFileOrigin.insert(id, m_desktopUndo)`；新增 `Q_INVOKABLE undoDesktopLastAction()`，`DesktopLayer` Ctrl+Z 调 `App.undoDesktopLastAction()`；其 `undoActionRequested` 走 `enqueueUndo` 并带原 origin（`undoOrigin=true` 不重复入栈）。

### 60.4 上移/面包屑/后退揭示子目录 + 高亮动画
- `FileManagerService::back()` 目标为当前目录祖先时，计算刚离开的首层子目录名传给 `loadDirectory(target, Back, {childName})`，选中并 `revealRequested`。
- `FileManagerService::navigateSelect` 标 `Q_INVOKABLE`；`FileWindow.navigateFromBreadcrumb(target)` 找面包屑当前段，取下一段名调 `File.navigateSelect`（末段/未知路径回落 `File.navigate`）；面包屑 `onNavigateRequested` 改走该 helper。
- `FileWindow` 新增 `revealRow` + 900ms `revealPulseTimer`，`FileCard` 新增 `revealPulse` 2.5px accent 描边环 480ms 渐隐；`applyRevealRow` 滚动居中并触发脉冲。
- 验证：单测 `fileManagerUpRevealsChildAndWinRarNaming` 扩展 back reveal / 普通文件+文件夹右键 pin 项（FileManagerService 与 DesktopIconService）；`navigateSelect` 路径由 QML 调用。

### 60.5 FileWindow 白色方角（录屏诊断）与安装副本
- `openFileWindow` 在首次 `show()` 前显式 `win->setColor(QColor(0,0,0,0))`，`enableNativeSnapStyles` 后再 re-assert，避免 QML `Window.color` 绑定尚未生效时原生窗口以默认白色背景实现，导致圆角 QML surface 外露出纯白方角（录屏帧像素实测：surface `#FEF7FF`，角部 `#FFFFFF`；默认尺寸透明测试四角为背景色）。
- `tools/install.ps1 -NoStart` 更新 `%LOCALAPPDATA%\Programs\Tender` 固定副本到本轮 dist（此前为旧 SHA `f46b…`）。

### 60.6 万物皆可固定 + 桌面/文件窗口拖入任务栏固定
- 右键菜单：`FileManagerService::contextMenuItems` 与 `DesktopIconService::contextMenuItems` 对所有非回收站存在项都加 `pinStart`/`pinTaskbar`（在「显示更多选项」子菜单）；`runAsAdmin`/`openLocation`/`lockApp` 仍仅 exe/lnk。
- `ShellController::pinnedAppInfo("path:…")`：名称按类型（exe/lnk 去扩展名，其余/目录用 `fileName()`）；图标按类型：目录 `shellFileTypeIcon(path,"",false)`、exe/lnk `exeIcon`、图片/视频先 `shellThumbnail`、其余文件 `shellFileTypeIcon`，缓存键 `fp2_<hash>`，失败回落空 iconKey（任务栏首字）。
- `setFilePathPinned(path, where, pinOnly)` + `toggleFilePathPinned`：要求路径存在；规范化绝对路径比较；等价判定涵盖 registry appId、`path:<abs>` 与 `path:` 规范化小写路径去重；pin 时仅 lnk/uwp appId 直接存，其余统一存 `path:<abs>`；unpin 删除所有等价项。`Q_INVOKABLE pinDroppedPathsToTaskbar(items)` 对 `file:` URL/本地路径逐项幂等固定（已固定不再取消）。
- `Taskbar.qml`：`contentViewport` 加 taskbar-wide `DropArea`（`pinDrop`，固定区/空白生效；窗口按钮和窗口自身 DropArea 保留优先），拖动悬停仅显示 accent 高亮描边（第四十轮移除「松开以固定到任务栏」文字胶囊）；drop 取 `drop.source.dragPaths` 或 OLE `drop.urls`，调 `App.pinDroppedPathsToTaskbar(paths)` 并 `drop.accept(Qt.IgnoreAction)`（不移动源文件）；移除固定应用槽位上的「拖入即打开应用」DropArea。
- `TrayMenu.qml` app 菜单：新增 `ShellController::canLockApp(appId)`（`AppRegistry::lockTarget` 非空），仅 exe/lnk 才有「设置应用锁」项。
- 验证：scratch 拖 FileWindow `a.txt` 卡片到任务栏 → `config.ini` 写入 `taskbar.pinned=path:C:\tmp\...\a.txt`，任务栏显示文本文件关联图标；拖 `child` 目录 → `taskbar.pinned=path:C:\tmp\...\child`，任务栏显示黄色文件夹图标。

### 60.7 测试 / 部署
- `ctest --preset windows-msvc-release`：core **95 passed / 1 failed**（仅既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens 通过。
- scratch `QT_FORCE_STDERR_LOGGING=1` 文件窗口日志无 QML 告警。
- 部署 `dist\Tender.exe` SHA256 `ADC9A7AD4F452E5565727BFDE9583174135A87A4BE0900992CFB20759348D98F`（= build），dist pid 23688 Responding=True；`%LOCALAPPDATA%\Programs\Tender\Tender.exe` 同步为同一 SHA。

## 61. 2026-12-20 第四十一轮：原生贴靠 / 最大化状态同步 + SnapAssist 外部窗口真原生贴靠（已实现/部署）

- **背景**：第四十轮调研发现（1）原生 Windows 贴靠/原生最大化只改 HWND 几何，Tender `FileWindow` 的 `snapped/maximized/normalGeometry` 不更新，拖标题栏离开不能恢复贴靠前尺寸，且普通移动/缩放不更新 `normalGeometry`；（2）Tender SnapAssist 对原生外部窗口只 `ShowWindow(SW_RESTORE)+SetWindowPos`，Windows 不记录 native snap/restore 状态，拖离不恢复。
- **FileWindow 原生状态同步（`qml/FileWindow.qml`）**：
  - 新增 `geometrySyncSuppressed`；几何变化（x/y/width/height/visibility/maximizing）经 160ms `geometrySyncTimer` 调 `syncNativeGeometryState()`：最小化跳过；`visibility === Window.Maximized` → `maximized=true, snapped=false`（保留 `normalGeometry`）；`isSnapGeometry(avail, cur)` 命中（Win+Left/Right 半屏、拖边 half/quarter/bottom、SnapAssist opposite half、原生半屏；容差 6，含 C++ 最小宽高 clamp 后的实际矩形）→ `snapped=true, maximized=false`（保留 `normalGeometry`）；否则清状态并把当前普通几何写入 `normalGeometry`（≥ 最小尺寸）。
  - `leaveNativeMaximize()` → `App.restoreWindowFromMaximize(win)`；在 `applySnapGeometry`、`snapWindow("down")`、`toggleMaximize` 还原分支调用，保证从原生最大化直接切 Tender 贴靠/还原时不卡在 WS_MAXIMIZE。
  - **坑**：QML `Window` 没有可读的 `windowState`（读到 undefined，位与恒 0，原生最大化会误判成普通几何并覆盖 `normalGeometry`）；必须用 `win.visibility === Window.Maximized / Window.Minimized`。
- **拖拽同步（`qml/components/WindowSnapDrag.qml`）**：拖动期间 `setSyncSuppressed(true)`（松开/取消/隐藏时清并 `scheduleGeometrySync()`）；从最大化/贴靠拖离时调用 `App.restoreWindowFromMaximize(targetWindow)` 再恢复尺寸。
- **`ShellController::restoreWindowFromMaximize(QObject*)`（Q_INVOKABLE）**：`IsZoomed(hwnd)` → `ShowWindow(SW_RESTORE)`，并把仍为 `Qt::WindowMaximized` 的 QWindow state 清为 `WindowNoState`（仅 QML `showNormal()` 在原生最大化下不足以清掉 WS_MAXIMIZE）。
- **SnapAssist 外部窗口真原生贴靠**：
  - `HotkeyHook::synthesizeWinArrow(bool right)`（public static）：用带 `kInjectedTag` 的 scan-code `SendInput` 注入 Win down + Left/Right down/up + Win up；Tender 自己的低级钩子视为 injected 直接放行，Windows 执行原生 Win+Arrow 贴靠；`sendKey` 复用 `sendTaggedKey`。
  - `ShellController::snapAssistCommit` 外部窗口分支：`WindowTracker::activateWindow(target)` → 60ms 后若前台为 target 则注入 Win+Left/Right（按 `targetRect` 相对屏幕 available center 决定方向）；未拿到前台重试一次（再 90ms）；仍失败则回退 `ShowWindow(SW_RESTORE)+SetWindowPos` best-effort。
  - 已知行为：Windows 原生「贴靠助手」可能在注入 Win+Arrow 后弹出（Windows 侧行为；未改 HKCU SnapAssist、未注入 explorer，不抑制）。
- **验证（scratch `TENDER_CONFIG_DIR`，`--no-hook --no-folder-redirect --no-desktop-layer --allow-multiple`，150% DPI 物理 2240x1400 / workarea 2240x1340）**：
  - FileWindow 同步：外部 `SetWindowPos` 左半屏（0,0,1140,1340）→ SendInput 拖标题栏离开 → 恢复 1680x1080；普通外部缩放 1350x900 → 原生右半屏 → 拖离恢复 1350x900；`ShowWindow(SW_MAXIMIZE)` → 拖离恢复 1350x900。全过；`QT_FORCE_STDERR_LOGGING=1` 日志无 QML 告警。
  - 原生贴靠后再被 Tender 候选框移动：FileWindow 先外部左半屏（1140x1340）→ 另一 FileWindow 拖左边缘触发面板 → 点选候选 0 → 被移到右半屏（1140..2280,1340）→ 拖离恢复初始 1680x1080。通过。
  - SnapAssist 外部窗口：tk 窗口 902x648 → FileWindow 拖右边缘触发面板 → 点候选 0 → 外部窗口被原生贴到左半屏（visible frame 0,0,1120,1327；原生半屏物理宽 1120）→ 拖离恢复 902x648。通过。
  - `ctest --preset windows-msvc-release`：core **95 passed / 1 failed**（既有日期敏感 routine）+ tokens 通过。
- **部署**：`dist\Tender.exe` SHA256 `1CB9E14BDD61028A85E3B1520A6018F2D3F349C8493C2FFAD148112FB14810B8`（= build），pid 3432 Responding=True；`%LOCALAPPDATA%\Programs\Tender\Tender.exe` 已同步同 SHA。

## 62. 2026-12-21 第四十二轮：Tender 原生窗口 / 可执行文件图标（Windows Alt+Tab/任务视图/系统 shell 统一为 T 图标）

- **问题**：Windows 原生 shell 界面（Alt+Tab / 任务视图 / 原生任务栏 / Snap Assist / 窗口图标）里 `Desktop — Tender` 显示的是系统通用可执行文件图标（蓝绿小窗）；原因是 `Tender.exe` 没有内嵌图标资源、`QQuickWindow` 也没有 `WM_SETICON`，只有 Tender 自己的任务栏用 QML `FileGlyph`（`glyph:tender`，accent 圆角方块 + T）显示 T 图标，造成内外不一致。
- **实现**：
  - 新增 `assets/tender.ico`（16/20/24/32/40/48/64/128/256 多尺寸，accent 圆角方块 `#AA00FF` + 白色 T，透明圆角外区域）与 `assets/tender.rc`（`1 ICON "tender.ico"`）；`CMakeLists.txt` 启用 `RC` 语言并把 `assets/tender.rc` 加入 `qt_add_executable(Tender WIN32 ...)`（`/I assets`），exe 内嵌图标资源。
  - `ShellController::makeTenderWindowIcon()` 用 QPainter 生成与 `FileGlyph "tender"` 相同的图标（当前 accent / onAccent，9 档尺寸）；`applyTenderWindowIcons()` 调 `QGuiApplication::setWindowIcon` 并遍历 `QGuiApplication::topLevelWindows()` 调 `QWindow::setIcon`；在构造、`initWindows`、`onSettingsChanged`（accent 切换跟随）调用；动态创建的 FileWindow 在 `openFileWindow` 中 `win->setIcon(makeTenderWindowIcon())`。
- **验证**：
  - scratch 图标探测：`WM_GETICON` big/small 均非 0（之前 0）；保存的窗口图标中心为白 T、填充为当前 accent（scratch 默认 cobalt `(0,80,239)`；真实配置 violet `(170,0,255)`）。
  - dist `Tender.exe`：`ExtractAssociatedIcon` 32px 像素 `(8,8)=(170,0,255)` 白 T、外角透明（非默认通用图标）。
  - `ctest --preset windows-msvc-release`：core **95 passed / 1 failed**（既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens 通过。
- **部署**：`dist\Tender.exe` SHA256 `D5E08724EDBFFBFD1AE3E298CA0F46B2EEDBCCE362A8382C3D7F07D52165AC2D`（= build），pid 9416 Responding=True；`%LOCALAPPDATA%\Programs\Tender\Tender.exe` 已同步同 SHA。
- **备注**：窗口标题 `Desktop — Tender` 按既有设计保留（本次只补原生窗口/可执行文件图标）。

## 63. 2026-12-21 第四十三轮：Win+Left/Right 贴合原生三态循环（左边 → 原始大小 → 右边）

- **用户反馈**：「原生是左边->原始大小->右边，tender 是左边->右边、↓原始，请你让 tender 贴合原生」。
- **原生实测（Windows 11 build 26300、150% DPI；tk 窗口 + 注入 Win+Arrow）**：整高左右半屏的三态循环——`Win+Left`：正常→左半屏→右半屏→正常；`Win+Right`：正常→右半屏→左半屏→正常。即：已贴左半屏时按 `Win+Right`（对侧方向）**先恢复原始大小/位置**，再按一次 `Win+Right` 才贴右半屏；同侧方向再按一次（左半屏+`Win+Left` / 右半屏+`Win+Right`）翻到对侧半屏。
- **实现**：
  - `qml/FileWindow.qml` 新增 `horizontalSnapSide(avail, cur)`：在 `win.snapped && !win.maximized` 时按当前几何匹配整高左/右半屏（覆盖 snapWindow、拖边 clamp、SnapAssist、原生半屏各目标变体，容差 6）。
  - `snapWindow(direction)` 左/右分支改为返回结果侧字符串：`win.snapped` 且当前侧与请求相反 → 恢复 `normalGeometry`（`snapped=false`，返回 `""`，不弹 SnapAssist）；当前侧与请求相同 → 翻到对侧半屏；正常/最大化 → 贴请求侧，返回 `"left"`/`"right"`。
  - `applySnapGeometry` 记录 `normalGeometry` 增加 `!win.maxAnimating` 守卫，避免连续按键在恢复动画进行中把中间几何写成原始大小。
  - `ShellController::windowSnapRequested` 读取 `snapWindow` 返回的实际侧字符串（`QVariant.toString()`），用实际落位侧调 `showSnapAssist`（翻转时面板出现在结果对侧；恢复原大小时不弹面板）。
  - Win+Up / Win+Down 语义保持不变（最大化 / 最大化→还原、贴靠→还原、普通→最小化）；未实现原生 Win+Up/Down 的四分屏网格行为。
- **验证（scratch；停止真实 dist Tender 以避免双钩子干扰；`--allow-multiple --no-folder-redirect --no-desktop-layer --show-file-window`，150% DPI workarea 2240x1340）**：
  - 序列 `Left → Right → Right → Left → Left → Left → Right → Left` 对 FileWindow 的实测：`LEFT → NORMAL → RIGHT → NORMAL → LEFT → RIGHT → LEFT → RIGHT`，全部符合原生循环；日志无 QML 警告。
  - SnapAssist 面板侧验证：贴左半屏后候选面板在右（x=1401..1977）；贴右半屏后候选面板在左（x=261..837）；`左半屏+Left` 翻到右半屏后面板出现在左；恢复原始大小时无面板。
  - `ctest --preset windows-msvc-release`：core **95 passed / 1 failed**（既有日期敏感 routine）+ tokens 通过。
- **部署**：`dist\Tender.exe` SHA256 `22590C374D75199DD70EE048582EEC0DED28C5BF6CA211441D6987A601CF438E`（= build），pid 31752 Responding=True；`%LOCALAPPDATA%\Programs\Tender\Tender.exe` 已同步同 SHA。

## 64. 2026-12-21 第四十四轮：SnapAssist 候选包含最小化窗口 + 原生贴靠助手选中 FileWindow 后拖离恢复原大小

- **需求 1**：Tender SnapAssist 候选列表此前跳过了最小化窗口（`FileWindow.windowState & Qt::WindowMinimized` 与 `IsIconic(h)` 过滤）。现在最小化的 FileWindow 与最小化的外部原生窗口都作为候选；提交时已有的 `showNormal()` / `WindowTracker::activateWindow`（`raiseWindow` 还原）会先恢复窗口再贴靠。
  - `ShellController::showSnapAssist`：移除 FileWindow 候选循环的 minimized 跳过与外部 `snapshotForSwitcher` 候选循环的 `IsIconic(h)` 跳过。
  - 验证：scratch `--show-file-window` + Win+E 开第二个 FileWindow；缩小化第二个 FileWindow 后触发 SnapAssist → 候选 0 选中后恢复并贴到右半屏 `(1140,0,2280,1340)`；缩小化外部 tk 窗口（900×650）后触发 SnapAssist → 选中对应候选后恢复并原生贴到右半屏 `(1111,0,2249,1337)`（e2e 两次 PASS）。
- **需求 2（Bug）**：从 Windows 原生「贴靠助手」选中 Tender FileWindow 贴靠后，拖标题栏离开侧边不恢复原始大小（Tender 自己触发的贴靠正常）。
  - 根因：Windows 原生贴靠助手按原生工作区（原生 48px 任务栏预留）贴靠，而 Tender AppBar 预留 40px，原生半屏比 Tender 自己的半屏在底部短约 8 逻辑像素（150% DPI 实测：右半屏 `(1100,0,2240,1328)`，Tender 目标高 1340）；`syncNativeGeometryState` 的 `isSnapGeometry` 容差 6 匹配失败，于是把贴靠矩形误当普通几何清掉 `snapped` 并覆盖 `normalGeometry`，拖离时 `WindowSnapDrag.restorePending` 为 false。
  - 修复（`qml/FileWindow.qml`）：新增 `geometryNearHalf(a, b, tol)`，全高半屏目标（Win+Left/Right、拖边左右半屏、SnapAssist 对侧半屏、原生半屏）在高度上允许额外底部余量 12 逻辑像素；`isSnapGeometry` 把全高半屏目标与 quarter/bottom 分离匹配，`horizontalSnapSide` 同样使用 `geometryNearHalf`。
  - 验证：用真实 Windows 原生「贴靠助手」（UIA 点选 `sample — Tender` 列表项）贴右半屏 `(1100,0,2240,1328)` → 拖标题栏离开 → 恢复原尺寸（宽高回到初始 1680×1080，e2e RESULT PASS）；外部 `SetWindowPos` 复现原生左/右半屏矩形后拖离同样恢复。`ctest --preset windows-msvc-release`：core **95 passed / 1 failed**（既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens 通过。
- **备注**：同日曾实现「SnapAssist 选外部窗口后自动收起原生贴靠助手」，因仍有约 0.2s 原生叠层闪现，用户要求整体回退到 f9e47c4，未保留；本轮不含该改动。

## 65. 2026-12-21 第五轮修：最小化 FileWindow 不再吞掉原生窗口的 Win+方向

- **现象**：按住 Win+方向键对原生窗口贴靠时无响应（Tender 自己的 FileWindow 主动贴靠正常）。
- **复现/根因**：FileWindow 用 `Win+Down`（`showMinimized()`）最小化后，Qt 侧 `isVisible()`/`isActive()` 仍为 true（且 Qt `activeChanged` 未可靠刷新），`ShellController::updateSnapAvailability` 仍把 `windowSnapEnabled` 置 true；之后聚焦原生窗口按 Win+Left/Right，Tender 低级钩子把按键吞掉并派发 `winSnapLeft/Right`，不再转发给系统 → 原生窗口无响应。hook log 实测：最小化后原生窗口 Win+Left 记录为 `swallow=1 action=winSnapLeft`（应为 `inject=+5b;+25`）。
- **修复（`src/shell/ShellController.cpp`）**：
  - `updateSnapAvailability` 跳过最小化 FileWindow（`windowState() & Qt::WindowMinimized` 或 `IsIconic(hwnd)`），绝不因最小化窗口把 `windowSnapEnabled` 保持 true。
  - `wireFileService` 连接 `QWindow::windowStateChanged` → `updateSnapAvailability`（最小化/还原立即刷新）。
  - 构造函数额外连接 `WindowTracker::windowsChanged` → `updateSnapAvailability`（前台切换 500ms 轮询兜底）。
- **验证**（scratch dist-smoke，`--show-file-window`，带钩子与 `--hook-probe`，150% DPI）：
  - 激活 FileWindow → `Win+Down` 最小化（`IsIconic=true`）→ 激活原生 tk 窗口 → `Win+Left`：hook log 显示 `inject=+5b;+25`（转发），原生 tk 从 `(300,200,1222,906)` 贴左到 `(-9,0,1129,1337)`，最小化 FileWindow 保持最小化（`(-32000,...)`）；PASS。
  - 回归：FileWindow 激活时 `Win+Left` 仍由 Tender 处理并贴左 `(0,0,1140,1340)`；FileWindow 可见但非激活时按原生窗口 `Win+Left` 正常转发贴靠；真实原生 Snap Assist 选中 FileWindow 后拖离恢复原大小仍 PASS（前置轮次）。
  - `ctest --preset windows-msvc-release`：core **95 passed / 1 failed**（仅既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens 通过。
- **部署**：`dist\Tender.exe` = build = `%LOCALAPPDATA%\Programs\Tender\Tender.exe`，SHA256 `780DC534CB2F0CFF5BC04B5F44666DAC89F499D8330EB707C997B8062ADABE56`；部署后 pid 27004 Responding=True。

## 66. 2026-12-21 第四十六轮：桌面图标悬停浮层恢复 + 文件窗口卡片悬停（创建时间/修改时间）

- **用户需求**：
  1. 桌面图标悬停显示全名和大小（「这个之前有，不知道怎么丢失了，请你照之前设计就好」）。
  2. 文件资源管理器（FileWindow）卡片也加悬停工具提示：「悬停的内容变成创建时间和修改时间，分行显示、宽度自适应，跟随鼠标」。
- **桌面图标悬停浮层（`qml/components/DesktopIconCard.qml`、`qml/DesktopLayer.qml`）**：
  - 原实现（§13.4 / §31.5）保留：300ms 延迟、完整名称（`Text.Wrap` 不截断）+ 大小行（文件 `formatSize`；目录先「计算中…」再异步回填，截断 `≥ …（部分）`；驱动器 `已用 / 总量`）、按 `TextMetrics.advanceWidth` 自适应宽度 clamp 112..300、跟随指针 +16/+20 并贴边翻转夹紧。
  - 触发路径改为 `DesktopIconCard` 的 MouseArea（`hoverEnabled: true`）`onEntered/onExited/onPositionChanged`（未按下时）发 `hoverEntered/hoverMoved/hoverExited`（坐标 `mapToItem(null, …)` 为场景坐标），不再从 `HoverHandler.onHoveredChanged/onPointChanged` 发信号；`HoverHandler` 仅保留 `hovered` 提供高亮/缩放样式。
  - `DesktopLayer.flipPage` / `jumpToPage` 时调用 `hideTooltip()`，避免翻页后浮层滞留。
  - 真机验证（dist）：悬停桌面 `Big3-A-Review` 显示「Big3-A-Review / ≥ 192 MB（部分）」，浮层宽随内容收缩（非固定 280）、跟随鼠标；无 QML 告警。
- **文件窗口卡片悬停工具提示（`qml/components/FileCard.qml`、`qml/FileWindow.qml`）**：
  - `FileCard` 新增 `hoverEntered/hoverMoved/hoverExited` 信号；MouseArea `hoverEnabled: true`，`onEntered/onExited/onPositionChanged`（未按下时发 hoverMoved；按下逻辑不变）。
  - `FileWindow` GridView delegate 增加 `required property string createdText/modifiedText`（`FileListModel` 既有 `createdText`/`modifiedText` 角色），连接 FileCard hover 信号到 `win.cardHoverEntered/Moved/Exited`；hover 状态保存在窗口级（`hoverCardPath/Created/Modified/X/Y/Active`）+ 300ms `cardHoverTimer`。
  - 浮层：两行 `创建时间：yyyy-MM-dd HH:mm` / `修改时间：yyyy-MM-dd HH:mm`（空值显示 `—`），风格对齐桌面浮层（`surfaceContainerHigh` + `shapeMd` + 1px outlineVariant 0.6），宽度 `max(TextMetrics.advanceWidth)+24` clamp 112..300，位置 `+16/+20` 跟随指针并贴窗口边缘翻转夹紧（z 950，位于 `surface` 内）。
  - 隐藏时机：离开卡片、点击/双击卡片、右键或空白按下、开始拖拽、重命名、打开任意菜单、导航（`pathChanged`）、排序（`sortChanged`）、GridView `contentY` 变化/`countChanged`、窗口 resize 导致网格重排（`countChanged`/`contentY`）。
  - scratch 验证（`--show-file-window` + scratch 配置，悬停「短名.txt」）：浮层显示「创建时间：2026-12-21 11:01 / 修改时间：2026-12-19 11:01」两行，宽度贴合内容、随光标定位，无 QML 告警。
- **测试/部署**：`ctest --preset windows-msvc-release` core **95 passed / 1 failed**（既有日期敏感 `routineServiceRecurrenceCompletionAndSnooze`）+ tokens 通过；`dist\Tender.exe` = build = `%LOCALAPPDATA%\Programs\Tender\Tender.exe`，SHA256 `6E4C22F4155C4D4C0D466F516D297C7D70240A9CB9C0A6AA3CD6EC6499A562D6`，部署后 pid 21288 Responding=True。

## 67. 2027-01-02 第四十七轮：文件窗口当前文件夹搜索（工具栏搜索框 + 过滤）

- **用户需求**：「我注意到 tender 也没有搜索框（资源管理器），请先后完善……搜索框只匹配当前目录下的文件即可」。
- **模型过滤（`src/core/FileListModel.{h,cpp}`）**：新增 `m_filter` / `m_visible`（可见行 → 条目下标映射）；`Q_PROPERTY(int totalCount)`、`Q_PROPERTY(QString filter)`、`setFilter(query)`（trim 后大小写不敏感子串匹配 `name`，含目录与文件；非递归，只过滤已加载的当前目录条目）；`rowCount/data/entryAt/count/emitSelectionDiff/selectRange/selectAll/selectPaths/applyMarquee/setCutPaths/restoreSelection` 全部按可见行工作；`selectAll` 只选可见项；`setFilter` 重置模型并剪除被隐藏条目的选中态（避免对不可见项执行复制/删除/拖拽）；`setEntries` 重建可见行（保留过滤）；`setIconKeyForPath` 对隐藏条目也更新 `iconKey`。
- **服务（`src/core/FileManagerService.{h,cpp}`）**：`Q_PROPERTY(QString searchQuery)` + `Q_INVOKABLE setSearchQuery(query)` + `searchQueryChanged` 信号；目录切换（`loadDirectory` 且 `target != previous`，含进入/后退/前进/上一级/面包屑）清空过滤并 emit `searchQueryChanged`；同目录 `refresh()` 保留过滤；`statusText()` 过滤时显示 `N 项（共 M 项）`；`applyScanResult` 的 reveal 行按可见行计算。
- **UI（`qml/FileWindow.qml`）**：工具栏新增 `SearchBox`（宽 220、高 40、占位「搜索当前文件夹」，位于面包屑与右侧按钮之间；面包屑右锚定到搜索框）；`onEdited → File.setSearchQuery`；`Connections.onSearchQueryChanged` 同步输入框（导航清空时 `fileSearch.setText("")`）；`shortcutsBlocked` 增加 `fileSearch.inputActiveFocus`（搜索框聚焦时 Backspace/Ctrl+A/Return/Delete/F2 等窗口快捷键不抢键）；新增 `Ctrl+F` 聚焦搜索框；`Esc` 优先清空搜索并把焦点还给网格，再清选择/关菜单；空态文案：过滤生效且 0 行时显示「没有匹配的文件」（否则「此文件夹为空」/「回收站为空」）。
- **测试**：`tests/test_core.cpp` 新增 `fileListModelSearchFilter`（大小写/trim/映射行/选择剪除/selectAll 只选可见/范围与框选/restoreSelection 可见校验/隐藏条目 iconKey 与 cut/无匹配/新条目保留过滤）与 `fileManagerSearchFilter`（过滤计数与 statusText、selectAll 仅可见、无匹配 selection 剪除、清空恢复、refresh 保留过滤、导航切换目录清空并 emit）。
- **验证**：`ctest --preset windows-msvc-release` **2/2 全绿**（core Passed 64.31s + tokens Passed）；新增测试单跑 10 passed（含本轮 2 项与下文个人信息/默认值相关项）。

## 68. 2027-01-02：文案称谓调整（离开一下 / 信使）、附近说明精简、设置 → 个人信息（锁屏头像与名称）

- **称谓（用户口径）**：顶层功能/开关/设置/状态/对话框统一称「离开一下」（开启离开一下？、离开一下已开启 / 离开一下关闭、离开一下 API 地址/模型/API Key/测试连接/接收目录、离开一下与安全、离开一下可读写删除本机文件等）；「信使」（`via=courier` 自动回复角色）保留为离开一下底下的名词：消息角色「我的信使 / 对方信使」、开启后的处理描述「由本机信使自动处理」、通知 appName「附近 · 对方信使」、`/m` 调试页 courier 标记、会话历史提示「对方信使……」（详见 `docs/SPEC-AWAY.md` 顶部备注）。
- **附近页面说明精简（`qml/pages/AwayPage.qml`）**：顶部说明由长段精简为：「附近传输始终开启：靠近的设备会自动出现，点进会话即可聊天或点右侧「发送文件」收发大文件（对方无需确认）。消息接收仅限已信任设备；开启离开一下后，消息由信使自动处理并回复。」
- **设置 → 个人信息（新页 `SettingsProfilePage.qml`）**：
  - 设置侧栏「设置」分组新增「个人信息」（id `profile`，副标题「锁屏显示的头像与名称」）；`SettingsPage.sourceFor("profile") → SettingsProfilePage.qml`；搜索条目「头像」「名称」。
  - 页面：个人信息卡（72dp 圆形头像预览 + 「选择头像…」（`App.openPicker("pickImage", …, "profile.avatar")`）+ 「移除头像」+ 状态说明）；「显示名称」卡（`InputField`，maxLength 32，留空回退默认 `Blinvo`）。
  - 持久化（`lock.json` 新增 `profile: {name, avatar}`）：`LockService` 新增 `profileName`（WRITE `setProfileName`）、`profileAvatar`、`profileAvatarUrl`、`Q_INVOKABLE setProfileAvatarFromFile(path)` / `clearProfileAvatar()` 与 `profileChanged` 信号；`lockScreenUserName()` = `profileName` 非空则用之，否则回退 `Blinvo`（`kLockScreenName`）；`lockScreenUserInitial()` 取显示名首字符大写。
  - 头像文件：`ShellController::handlePickerResult` 处理 requester `profile.avatar` → `LockService::setProfileAvatarFromFile`（`QImageReader::canRead` 校验，复制为 `<configDir>/profile-avatar.<ext>`，旧扩展名清理；无效图片忽略）；`clearProfileAvatar` 删除文件并清空路径。
  - 图像提供器：`ProfileAvatarProvider`（`image://profileavatar/<revision>`，注册于 `main.cpp`）：读取头像、居中裁方、圆角/圆形 alpha 遮罩（按 `sourceSize` 输出 32–512px）；`LockScreenWindow.qml` 封面大头像（104dp）与解锁卡片头像（56dp）在有头像时显示图片，未设置/加载失败回退首字母。
- **测试**：`tests/test_core.cpp` 新增 `lockServiceProfileNameAndAvatar`（默认 Blinvo/首字母 B、名称 trim/空回退/信号去重、无效文件拒绝、头像复制/存储路径/URL、provider 圆形遮罩与尺寸、重复选择自身不删文件、重载持久化、清除删除文件；配合原 `fileListModelSearchFilter`/`fileManagerSearchFilter`）。

## 69. 2027-01-02：配置默认值以用户当前设置与开始屏排布为准

- **用户需求**：「以我目前的设置和启动界面排布为准设置为配置默认值」。
- **默认值更新（`src/core/Settings.{h,cpp}` 与相关）**：
  - 开始屏排布：`defaultStartCardLayout()` = `clock:0:0, weather:264:0, usage:590:0, lock:869:0, reminder:0:264, state:264:264, away:516:264, help:800:264`（`start.cardOrder` 默认序已与当前一致：clock/weather/state/reminder/lock/usage/away/help）。
  - `taskbar.pinned` 默认 = `path:<home>/Desktop/Breezer.lnk`、`path:<home>/Desktop/Microsoft Edge.lnk`；`start.pinned` 默认 = Office Word/Excel/PowerPoint（ProgramData 开始菜单）+ `<home>/AppData/Roaming/.../Programs/Hermes.lnk`；`seedPinnedDefaults()` 在已有非空默认（或配置键已写）时不再覆盖。
  - 文件管理快速访问默认（`FileManagerService` 首次种子）= Downloads、Videos/屏幕录制、Pictures/Screenshots、Pictures/Camera Roll（存在才加入，全不存在回退旧已知文件夹）；`fileManager.sortKey=modified` / `sortOrder=desc` 本就一致。
  - 离开一下：`away.enabled` 默认 `true`，`away.apiUrl` 默认 `https://api.deepseek.com/chat/completions`，`away.model` 默认 `deepseek-flash`；`nearby.deviceName` 缺省回退 `Blinvo`。
  - 截屏：`captureColor("pen")` 默认 `#ff5a5f`（text/arrow 已是）；`capture.recordDir` 默认 `<home>/Videos/屏幕录制`。
  - 锁屏：`LockService` 闲置锁屏超时默认 `300` 秒（5 分钟；`loadSettings` 缺省与回退值、`ShellControllerSystem.cpp` 兜底同步 300）；LockPage/HelpPage 文案「默认 5 分钟」。
  - 其余（accent=violet、theme=system、taskbar=metro、hotkey.*、switcher.*、notify/battery takeover、dyn.active、desktopIcons.*、cursor.*、feel.*、capture 颜色/录屏、nearby.*、fileManager 视图项）经核对已与用户当前 `config.ini` 一致，未改动；密钥/历史/几何/缓存等易变项不写入默认值。
- **测试**：`settingsDefaultsAndPersistence` / `settingsCaptureDefaultsAndPersistence` / `lockFingerprintSettingsAndIdleDefaults` 断言同步新默认值。
- **构建/测试/部署（§67–§69 合计）**：`Tender` + `TenderTests` Release 构建成功；`ctest --preset windows-msvc-release` **2/2 Passed**（core 64.31s + tokens）；新增单测 `fileListModelSearchFilter` / `fileManagerSearchFilter` / `lockServiceProfileNameAndAvatar` 与更新后的默认值断言全通过；部署 `dist\Tender.exe` = `%LOCALAPPDATA%\Programs\Tender\Tender.exe` = build，SHA256 `e216fb41ddf19dc01a8ae48d2e029c0801730d5637f6f5b57916bfb6b1348933`，重启后 pid 3620 Responding=True（无 e2e，用户口径）。
