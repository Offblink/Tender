# Tender 桌面图标层 / 桌面图标拖动接管 · SPEC（D1–D4）

- 状态：已定方向（2026-12-18，用户确认要做；排在文件管理器 M0–M5 之后）
- 目标：接管桌面图标的显示、选中、拖拽重排与文件拖放；拖拽动效对齐启动页应用卡片
- 硬前提：沿用 `docs/SPEC-FILE-MANAGER.md` §2 的更新免疫契约 —— **零注入、零 HKLM、零管理员、不改系统文件**

---

## 0. 结论与边界（为什么不能外挂）

- Windows 11 桌面图标是 explorer.exe 的 `Progman/WorkerW → SHELLDLL_DefView → SysListView32` 远程 listview；拖拽命中、让位、吸附、绘制都在 explorer 进程内，**不注入就改不了它的拖拽动画**；注入违反 Tender 原则且每个 Windows build 都要重新适配。
- 因此采用**整层替代**：隐藏 explorer 的桌面图标 listview（explorer 本体继续后台跑，桌面文件操作/COM/窗口最小化不受影响），Tender 在 `WorkerW` 的 DirectComposition 层里自绘桌面图标层，动效照 `StartScreen.qml` 的 `startCards` 卡片拖拽。
- 与文件管理器共用：`IContextMenu` helper（M2）、marquee 状态机、`FileGlyph`、`IFileOperation`、Unlock 弹窗、`PropertyWindow`（文件管理器 M-P 接管属性窗口，桌面右键「属性」同样打开它）、M3 Expressive token。
- 图标硬规则：**桌面层全部图标（文件/文件夹/快捷方式/驱动器/回收站/系统项）由 Tender 自绘**（`FileGlyph` 家族），禁止 Shell/Win 图标（无 `SHGetFileInfo`/exe 图标/文件类型 Shell 图标）。
- 风格纪律：桌面层与文件窗口/StartScreen/Taskbar 同一套 Tender 语言（`Expressive.qml` token、既有组件、同款弹簧/渐显动效）；桌面层显示/隐藏、卡片动画不进系统默认观感，不做割裂的第二套 UI。
- 非目标（v1）：多显示器（先主屏，沿用 Tender 现状）、桌面小组件、任务栏交互重复实现、Windows 原生右键菜单项新增（仍只用 Tender 自己窗口/桌面层菜单）。

---

## 1. 更新免疫 / 生命周期契约

| 状态 | 位置 | 说明 |
|---|---|---|
| 桌面图标位置/尺寸/顺序 | `%APPDATA%\Tender\desktop-icons.json` | `{version, grid:{cols,cellW,cellH}, items:{<desktopPath>: {col,row, pinned?}}, hidden:[]}` |
| 其它配置 | `%APPDATA%\Tender\config.ini` | `desktopIcons.enabled`（默认 false）、`desktopIcons.gridGap`、`desktopIcons.autoArrange` 等 |
| 隐藏 DefView | 运行期（无持久化） | 启动开启后 `ShowWindow(SW_HIDE)`；1s guard（同任务栏隐藏）在 explorer 重启/重绘后重新隐藏；退出/崩溃/`--restore-desktop` 必恢复 |

- 隐藏对象：定位 `WorkerW`/`Progman` 下的 `SHELLDLL_DefView`（及其 `SysListView32` 子窗口）；只隐藏图标层，不隐藏桌面壁纸/WorkerW（壁纸继续由 Dyn/静态壁纸逻辑管理）。若改为 Tender 自绘壁纸+图标，则整层由 Tender 的 DComp host 呈现。
- 失败降级：找不到 DefView 或隐藏失败 → 不启动桌面层，关闭开关提示 `desktopIcons.status=unsupported`，保留原生桌面；**绝不**半隐藏导致桌面空无图标。
- 恢复路径：`Tender.exe --restore-desktop` 无条件 `ShowWindow(SW_SHOW)` + 退出；Tender 正常退出/关机/锁屏前恢复；崩溃后下次启动若检测到 DefView 隐藏则先恢复再决定。
- Windows 更新：无注册表/系统文件改动可被刷；即使未来 build 改了 DefView 窗口结构，guard 重找失败就自动退回原生桌面并在设置页显示状态。

---

## 2. 架构与落点

| 模块 | 职责 |
|---|---|
| `src/core/DesktopIconService.{h,cpp}` | 枚举桌面+公共桌面（`FOLDERID_Desktop`、`FOLDERID_PublicDesktop` 的 `IShellItem`/`IEnumShellItems`）；`IShellItemImageFactory` 取图标（按路径/扩展名有界缓存进 `IconStore`）；`desktop-icons.json` 读写；图标命中/选中/位置模型（`QAbstractListModel`，角色同文件列表 + `col/row/title/hidden/locked`）；`SHChangeNotifyRegister` / `ReadDirectoryChangesW` 监听桌面增删改；`IFileOperation` 删除/移动/新建；慢双击重命名状态；启动/隐藏/刷新 |
| `src/core/DesktopShellHost.{h,cpp}` | 隐藏/恢复 `SHELLDLL_DefView`（guard 定时器）、`Win+D`/显示桌面保护、explorer 重启检测、`--restore-desktop`/`--desktop-probe`；DComp 视觉挂载复用 `WallpaperService` 的 WorkerW host（或扩展其输出层） |
| `qml/DesktopLayer.qml` | 全屏无边框桌面层（WorkerW 内或透明覆盖窗；不抢焦点、不进 Alt+Tab）：图标网格、拖动重排、选框、落点高亮、内联重命名、右键菜单复用 `FileMenu`/`FileContextMenuClient` |
| `qml/components/DesktopIconCard.qml` | 单个图标卡片（M3 Expressive，参照 `StartScreen.qml` 应用卡片：96×110 槽、图标 48、底部名称两行省略、悬停/按下/选中态、拖拽抬升 `scale 1.04`） |
| `src/main.cpp` | `--restore-desktop`、`--desktop-probe <file>`、`--show-desktop`（scratch 验证/`--grab-window desktopLayer`）；设置项注册 |
| `qml/pages/SettingsPage.qml` | 「桌面图标」开关 + 状态行 + 「恢复为 Windows 桌面」按钮 + 二次确认 |

复用：`FileGlyph.qml`（回收站/文件夹等自绘图标）、`FileContextMenuClient`、`UnlockService`、`IFileOperation` 封装、`LockService` 的窗口事件钩子模式、`StartScreen` 的拖动重排逻辑（抽公共组件 `ReorderGrid` 或直接复用其位移算法）。

---

## 3. 布局与视觉（M3 Expressive，卡片化）

- 槽位网格：按主屏工作区（排除 Tender/原生任务栏高度）计算列数/行数；默认槽 `cellW=96, cellH=108`，内边距 `24`；超出视口时允许纵向分页/滚动（P1）或自动缩列（先按列数容纳，放不下时提示/滚动）。
- 卡片：图标 48 **全部由 Tender 自绘 `FileGlyph`**（`.exe/.lnk` 用 `exe`/`lnk` 类型 glyph；系统特殊项 此电脑/回收站用 `drive`/`recycle` glyph；禁止真实 Shell 图标），名称 12px 居中两行省略；悬停/按下/选中：`surfaceContainerHigh` + accent 描边；无阴影/无渐变（沿用 M3 当前主题与 `Expressive` token）。
- 位置持久化：`{col,row}` 网格坐标（支持自定义空格，允许拖动图标到任意空槽/占用槽按最近槽让位）；首次运行按名称自然序自动填充；`autoArrange=true` 时始终紧凑排列。
- 系统特殊项：**回收站**（由 Tender 绘制 `FileGlyph` recycle，可被拖入文件触发回收，位置可移动）、可选「此电脑」（P1）；公共桌面与用户桌面合并去重（同名策略与 Explorer 一致：公共桌面为 base，用户桌面覆盖）。

---

## 4. 交互规格

### 4.1 选中与启动

- 单击：选中该项（Ctrl 切换、Shift 连选、点空白清空）；框选（marquee）沿用文件管理器状态机：空白处按住拖动矩形、相交命中、Esc 取消。
- **双击**：`< doubleClickInterval` 的第二次点击 → 启动：`.lnk/.exe` 走 `ShellExecuteExW`（`.lnk` 解析后执行，参数/工作目录沿用 Shell）；文件夹打开 Tender FileWindow；其它文件用关联程序打开；UWP `.lnk` 由 Shell 处理。
- 右键：图标菜单/空白菜单由 `FileContextMenuClient` 枚举系统 `IContextMenu`（子进程隔离），顶项与文件管理器一致（**无压缩项**）：打开、以管理员身份运行（exe/lnk）、置顶到启动页、固定到任务栏、固定到快速访问、打开文件所在的位置、复制文件地址（Ctrl+Shift+C）、解锁文件…（常驻）、属性（Alt+Enter，打开 Tender 自绘 `PropertyWindow`）、在资源管理器中显示；空白处：刷新、排列图标、显示/隐藏桌面图标、显示设置、桌面背景等。菜单带 M3 Expressive 渐显动效。
- 键盘：方向键移动选中（网格）、Enter 打开、F2 重命名、Delete 回收站（Shift+Delete 永久+确认）、Ctrl+A 全选、Esc 清选/取消菜单、直接打字按名称前缀跳转（P1）。
- 拖入文件/Drop：从 Tender 文件窗口/Explorer 拖文件到桌面层空白处 → `IFileOperation::MoveItems/CopyItems` 到 `Desktop`（同盘移动/跨盘复制；Ctrl 复制、Shift 移动）；拖到桌面上的**回收站图标** → 回收站删除（确认可关）。

### 4.2 拖拽重排（核心：对齐启动页应用卡片动效）

状态机：`Idle` →（图标上左键按下，记住按下点、未起拖前不改变选中）`Pressed` →（位移 > 4–6px 阈值）`Dragging` →（松开）`Drop/Commit`；移动 < 阈值且未到双击间隔 → 视为点击。

- 起拖后：源图标 `scale 1.04` + z 提升 + accent 描边；卡片跟随指针（1:1 位移，无滞后；或极短 spring 跟随）；其余图标根据指针所在槽位实时让位，动画与 `StartScreen` 一致：`y/x 180–240ms OutBack overshoot 1.04`（`reducedMotion` 时 1ms），离场/入场淡入淡出 150–160ms；拖拽期间不重建 delegate（用 `ListModel`/稳定 id 更新属性，参照 Start 屏卡片重排）。
- 槽位判定：以指针中心最近的网格槽为目标；目标槽被占用时占用者按方向顺移让位；松手吸附到最终槽（180ms OutBack）；Esc 取消并回原位；拖拽中禁止同时触发框选/双击/菜单。
- 具体动效参数复用 `StartScreen.qml` 的 `startCards` 拖拽逻辑与常量（含磁吸/让位/松手归位）；抽公共逻辑避免两套参数漂移。
- 与 OLE 拖放的分流：同一左键按下既可能是“重排”也可能是“拖文件到其它程序”：**桌面层内图标拖拽默认是重排（位置移动）**；拖出到其它程序（指针离开桌面层/拖到窗口上）需要阈值+延迟或按住 Alt? 约定：指针拖出桌面层边界进入其它窗口区域 → 切到 OLE `DoDragDrop`（携带 `CF_HDROP`，移动到桌面以外按 Shell 语义）；若用户想拖文件到某文件夹图标上 → 指针在文件夹图标的名称/图标上停顿并松开 → `IFileOperation` 移入该文件夹（文件夹图标高亮为落点）；空白槽位松手 = 移动位置（不移动文件）。
- 拖到回收站图标：若来源是外部 OLE 文件 → 回收站删除；若来源是桌面图标本身 → 不删除（避免误删），仍按位置重排。

### 4.3 慢双击重命名（与文件管理器共用规则）

用户要求：**单击图标 —— 停顿 —— 再单击底部名称** 进入重命名（Explorer 慢双击语义）：

- 第一次单击（item 原未选中）：只选中，记录 `lastClickItem` 与 `lastClickTick`。
- 暂停后（间隔 > 系统双击间隔 `QStyleHints::mouseDoubleClickInterval()`，默认 ~500ms；且 ≤ 1.5s 窗口）再次单击**同一 item 的名称文本区域**（不是图标、不是空白）→ 进入内联重命名：编辑框替换名称，预选**主文件名**（不含扩展名）或文件夹全名；`Enter` 提交、`Esc` 取消、失焦提交（可配置）。
- 若第二次点击间隔 < 双击间隔 → 仍是双击打开；若位移 > 4px → 取消重命名/起拖；若点击其它 item 或空白 → 重置状态。
- F2 始终可进入重命名（不走慢双击）。
- 提交：`IFileOperation::RenameItem`；非法字符/保留名拒绝；因占用失败（32/33/5 且确认占用）→ 自动弹 `UnlockWindow`（hint=rename）；桌面改名后同步 `desktop-icons.json` 键（按新路径迁移位置）并刷新。

---

## 5. 配置与 CLI

| key | 默认 | 说明 |
|---|---|---|
| `desktopIcons.enabled` | `false` | 接管桌面图标层（开启前探测 DefView，失败自动回退） |
| `desktopIcons.autoArrange` | `false` | 自动紧凑排列（关闭时保留自定义槽位） |
| `desktopIcons.status` | `disabled` | `ok` / `disabled` / `unsupported` / `fallback` |
| `desktopIcons.showRecycleBin` | `true` | 桌面上绘制 Tender 回收站图标 |

CLI（对齐现有风格）：

| 选项 | 说明 |
|---|---|
| `--restore-desktop` / `--show-desktop` | 恢复原生桌面图标 / 启动显示 Tender 桌面层（scratch 验证） |
| `--desktop-probe <file>` | 写桌面层状态 JSON：DefView 定位/hidden、图标数、坐标、选中、status |
| `--grab-window desktopLayer --grab-file <png>` | 截图验收 |
| `--no-desktop-layer` | 冒烟时强制不隐藏/不接管（即使设置开着） |

---

## 6. 里程碑（D1–D4）

### D1 · 只读桌面层（不拖、不改）
- 落盘：`DesktopShellHost`（隐藏/恢复 DefView + guard + `--restore-desktop` + probe）、`DesktopIconService`（枚举/图标/位置 json）、`DesktopLayer.qml` + `DesktopIconCard.qml`、设置页开关/状态/恢复按钮。
- 行为：开关打开后隐藏原生图标、绘制网格图标（桌面+公共桌面+回收站），单击选中/双击启动/右键菜单（复用 helper）、`--desktop-probe`/截图验收。
- 验收：`ctest`；scratch 配置开启后截图；`--desktop-probe` 字段断言（hidden=true、图标数/坐标）；退出/`--restore-desktop`/杀进程后原生图标恢复；explorer 重启 guard 重隐藏；关闭开关不残留任何注册表变化。

### D2 · 拖拽重排 + 启动页卡片动效
- 落盘：拖动状态机、槽位计算/让位动画、位置持久化、Esc 回滚、autoArrange。
- 行为：按下 4–6px 阈值起拖、`scale 1.04`、邻位 180–240ms `OutBack 1.04`、松手吸附、重启后位置保持；reducedMotion 退化。
- 验收：合成/真实鼠标拖动探针（帧采样确认中间位移与最终位置）、json 持久化、与框选/双击/右键分流不冲突。

### D3 · 框选、慢双击重命名、文件操作与 OLE 拖放
- 落盘：marquee、慢双击/F2 重命名、Delete/清空回收站、`IDropTarget`/`DoDragDrop`、`IFileOperation` 移动/复制、Unlock 占用弹窗、右键全量顶项（与文件管理器对齐）。
- 行为：框选多选；单击图标→停顿→单击底部名称重命名；桌面↔Explorer/Tender 文件窗口互拖（移动/复制/拖入回收站）；右键菜单动作可用。
- 验收：真机拖放用例（桌面→文件夹、桌面→文件窗口、文件窗口→桌面、→回收站、Ctrl 复制 vs 默认移动）、慢双击时间矩阵（<双击间隔=打开、>间隔在名称上=重命名、间隔过久=仅选中）、占用文件重命名自动弹 UnlockWindow。

### D4 · 系统场景与更新免疫验收
- 落盘：Win+D/显示桌面保护、锁屏/全屏/远程桌面处理、DPI 变化重算网格、explorer 崩溃/重启 guard、`--restore-desktop` 冒烟。
- 验收：矩阵（Win+D 来回、Win+M、全屏应用、锁屏解锁、explorer 重启、DPI 100/150%、退出/崩溃恢复）全部通过；无 HKLM/管理员/注入；README 与设置状态同步；scratch 清理。

---

## 7. 风险清单

| ID | 风险 | 应对 / 判据 |
|---|---|---|
| DR1 | Win+D / 显示桌面 / Aero Peek 把 DefView 重新显示或抢焦点 | 实测后 guard 重新隐藏；我们的层在 WorkerW 内随桌面露出；必要时拦截/同步显示状态 |
| DR2 | OLE 拖入/拖出复杂（CF_HDROP、Preferred DropEffect、右键拖菜单） | 复用文件管理器 M1/M3 同一 `IFileOperation` + `IDropTarget` 实现；先左键拖 + Ctrl/Shift 修饰 |
| DR3 | 重排 vs 拖出文件到其它程序 共用左键 | 约定：页面内松手=重排；拖出桌面层边界切 OLE；文件夹图标落点=移入；统一 4–6px 阈值与 High-DPI 坐标 |
| DR4 | 多显示器 / DPI 变化 / OneDrive 占位 / 公共桌面合并 | v1 仅主屏；监听 `screenChanged`/DPI 重算网格；占位文件用自绘类型 glyph（不取 Shell 图标、不强制下载）；公共与用户桌面合并去重 |
| DR5 | 崩溃/更新导致桌面无图标 | 激活前探测 + 任何异常/退出/`--restore-desktop` 必 `SW_SHOW` 恢复；不用 HKLM/系统文件 |
| DR6 | 动画性能（几十个图标逐帧重排） | 只对受影响图标做位置动画，更新属性不复建 delegate；与启动页同样以 60fps 为基线；reducedMotion 直降 |

---

## 8. 完成定义（DoD）

- 开启后桌面图标完全由 Tender 绘制，拖动重排手感与启动页应用卡片一致；关闭/退出/崩溃后原生桌面完整恢复。
- 双击启动、慢双击单击图标→停顿→单击底部名称重命名、F2、右键菜单（含常驻 Unlock、管理员运行、置顶/固定）、框选、拖入拖出（移动/复制/回收站）全部实测通过。
- Win+D/显示桌面、explorer 重启、锁屏、DPI 变化、功能更新场景验收通过；零注入、零 HKLM、零管理员、零系统文件改动。
- `ctest` 全绿；README/本 spec 同步。

## 9. 实现记录（2026-12-19 第十轮，D1–D4 已落地）

- 落盘：`src/core/DesktopShellHost.{h,cpp}`、`src/core/DesktopIconService.{h,cpp}`、`qml/DesktopLayer.qml`、`qml/components/DesktopIconCard.qml`；Settings `desktopIcons.*`；ShellController 接线与 CLI `--show-desktop` / `--desktop-probe` / `--no-desktop-layer` / `--restore-desktop`；设置页「桌面图标」区。
- 层窗口形态：全屏 `Qt.Tool | Frameless` 透明窗口（WS_EX_LAYERED|TOOLWINDOW），owner=Progman + `HWND_BOTTOM`（owned 恒在 owner 之上）；隐藏 `SHELLDLL_DefView`，1s guard 负责 explorer 重启/Win+D 重隐藏与重挂；退出/崩溃启动/`--restore-desktop` 恢复。静态壁纸与 Tender Dyn（WallpaperService）均保留：Dyn host 仍在 Progman 下（DefView 之下）可见，透明层显示在其上。
- 交互：选中/Ctrl/Shift/框选/方向键/Enter/F2 慢双击/F2/Delete/Shift+Delete/Ctrl+A/Ctrl+Shift+C/F5；拖动重排（空槽只移位、占用槽链式让位、OutBack 1.04 180ms、Esc 取消、写 `desktop-icons.json`、autoArrange 禁用重排）；拖出窗口 → QDrag CF_HDROP；外部文件拖入空白/文件夹/回收站；右键菜单（自绘顶项 + `FileContextMenuClient` 系统菜单异步合并）；`Dialog` 确认（Enter/Esc）。
- 验证细节见 `docs/SPEC-FILE-MANAGER.md` §29.4（ctest 76 + tokens；scratch 冒烟截图/拖动写盘/右键菜单/框选/DefView 隐藏与 guard/恢复/探针/Dyn 兼容）。未做真实鼠标双击/键盘激活态/跨程序拖放/explorer 重启与 Win+D 的交互外测。

## 10. 第十一轮用户反馈（2026-12-19 晚，仅记录，未开发）

> 代码基线仍 `1085318`，未改源码/未构建/未部署。全部为待开发/待确认项。

1. **悬停信息（桌面层）**：悬停文件图标显示文件**全名**（不截断）与**大小**（桌面没有资源管理器底栏）；目录的大小/项数是否显示待确认。
2. **桌面快捷方式真实图标**：用户原话「现在桌面的快捷方式怎么还是无图标（宿主图标）？」——当前桌面层按本文 §0 旧规约全部自绘 `FileGlyph`（`.lnk`/`.exe` 只有统一占位 glyph）。需改为：快捷方式/应用显示真实应用图标（与文件窗口一致的关联/目标应用 Shell 图标），文件夹/回收站/驱动器/普通文件保留 `FileGlyph`；范围（是否含图片/视频缩略图）待确认。**本项推翻 §0「桌面层全部图标由 Tender 自绘 FileGlyph，禁止 Shell/Win 图标」的硬规则。**
3. **悬停态改为有色透明**：用户原话「桌面做了悬停，却用的是白色效果」「我想要使用有色透明来表征悬停」——不要 `surfaceContainerHigh` 近白效果，改为 accent 等有色低透明度叠加/描边，与文件窗口（待补悬停）统一；具体 alpha 待确认。
4. **右键菜单简化（Win11「显示更多选项」）**：顶层只留常用项 + 「显示更多选项」（二级菜单或原生系统菜单）收纳 Shell/第三方/冷门项；与文件窗口共用同一套收敛规则。
5. **图片/文件右键菜单的 dyn 入口（§27.1 更正）**：用户原话「我什么时候说开始右键菜单了？我说图片文件右键菜单」。即 dyn 选项属于**图片文件右键菜单**（文件窗口 + 桌面图标层上的图片文件），不是任务栏开始按钮右键菜单；第十轮在 `TrayMenu` start 菜单里加的「动态壁纸」为误加项，待移除/确认。菜单文案、触发条件（图片扩展名？）与点击行为（跳 `DynSettingsPage` 或直接设为壁纸）待确认。
6. **文件窗口悬停缺失**：用户指出资源管理器文件/目录卡片没有悬停反馈（见 `docs/SPEC-FILE-MANAGER.md` §30）。
