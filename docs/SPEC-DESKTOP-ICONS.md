# Tender 桌面图标层 / 桌面图标拖动接管 · SPEC（D1–D4）

- 状态：已定方向（2026-12-18，用户确认要做；排在文件管理器 M0–M5 之后）
- 目标：接管桌面图标的显示、选中、拖拽重排与文件拖放；拖拽动效对齐启动页应用卡片
- 硬前提：沿用 `docs/SPEC-FILE-MANAGER.md` §2 的更新免疫契约 —— **零注入、零 HKLM、零管理员、不改系统文件**

---

## 0. 结论与边界（为什么不能外挂）

- Windows 11 桌面图标是 explorer.exe 的 `Progman/WorkerW → SHELLDLL_DefView → SysListView32` 远程 listview；拖拽命中、让位、吸附、绘制都在 explorer 进程内，**不注入就改不了它的拖拽动画**；注入违反 Tender 原则且每个 Windows build 都要重新适配。
- 因此采用**整层替代**：隐藏 explorer 的桌面图标 listview（explorer 本体继续后台跑，桌面文件操作/COM/窗口最小化不受影响），Tender 在 `WorkerW` 的 DirectComposition 层里自绘桌面图标层，动效照 `StartScreen.qml` 的 `startCards` 卡片拖拽。
- 与文件管理器共用：`IContextMenu` helper（M2）、marquee 状态机、`FileGlyph`、`IFileOperation`、Unlock 弹窗、`PropertyWindow`（文件管理器 M-P 接管属性窗口，桌面右键「属性」同样打开它）、M3 Expressive token。
- 图标硬规则：**桌面层全部图标（文件/文件夹/快捷方式/驱动器/回收站/系统项）由 Tender 自绘**（`FileGlyph` 家族），禁止 Shell/Win 图标（无 `SHGetFileInfo`/exe 图标/文件类型 Shell 图标）。**（2026-12-19 第十二轮已变更：`.lnk/.exe` 改显示真实应用 Shell 图标，见 §11.2；文件夹/回收站/驱动器/普通文档仍保持 `FileGlyph`。）**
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
- 卡片：图标 48 默认由 Tender 自绘 `FileGlyph`；**第十二轮变更**：`.exe/.lnk` 显示真实应用 Shell 图标（§11.2），其余仍 `FileGlyph`（系统特殊项 此电脑/回收站用 `drive`/`recycle` glyph）；名称 12px 居中两行省略、**白色文字**（§11.1）；悬停/按下/选中：**有色透明 accent hover**（§11.1，不再用 `surfaceContainerHigh` 近白）；无阴影/无渐变（沿用 M3 当前主题与 `Expressive` token）。
- 位置持久化：`{col,row}` 网格坐标（支持自定义空格，允许拖动图标到任意空槽/占用槽按最近槽让位）；首次运行按名称自然序自动填充；`autoArrange=true` 时始终紧凑排列。
- 系统特殊项：**回收站**（由 Tender 绘制 `FileGlyph` recycle，可被拖入文件触发回收，位置可移动）、可选「此电脑」（P1）；公共桌面与用户桌面合并去重（同名策略与 Explorer 一致：公共桌面为 base，用户桌面覆盖）。**（2026-12-19 第十二轮变更：桌面不再显示回收站图标；删除改为非 Alt 拖动时底部居中滑出的垃圾桶区域，见 §11.4 / §12.2。）**

---

## 4. 交互规格

### 4.1 选中与启动

- 单击：选中该项（Ctrl 切换、Shift 连选、点空白清空）；框选（marquee）沿用文件管理器状态机：空白处按住拖动矩形、相交命中、Esc 取消。
- **双击**：`< doubleClickInterval` 的第二次点击 → 启动：`.lnk/.exe` 走 `ShellExecuteExW`（`.lnk` 解析后执行，参数/工作目录沿用 Shell）；文件夹打开 Tender FileWindow；其它文件用关联程序打开；UWP `.lnk` 由 Shell 处理。
- 右键：图标菜单/空白菜单由 `FileContextMenuClient` 枚举系统 `IContextMenu`（子进程隔离），顶项与文件管理器一致（**无压缩项**）：打开、以管理员身份运行（exe/lnk）、置顶到启动页、固定到任务栏、固定到快速访问、打开文件所在的位置、复制文件地址（Ctrl+Shift+C）、解锁文件…（常驻）、属性（Alt+Enter，打开 Tender 自绘 `PropertyWindow`）、在资源管理器中显示；空白处：刷新、排列图标、显示/隐藏桌面图标、显示设置、桌面背景等。菜单带 M3 Expressive 渐显动效。
- 键盘：方向键移动选中（网格）、Enter 打开、F2 重命名、Delete 回收站（Shift+Delete 永久+确认）、Ctrl+A 全选、Esc 清选/取消菜单、直接打字按名称前缀跳转（P1）。
- 拖入文件/Drop：从 Tender 文件窗口/Explorer 拖文件到桌面层空白处 → `IFileOperation::MoveItems/CopyItems` 到 `Desktop`（同盘移动/跨盘复制；Ctrl 复制、Shift 移动）；拖到桌面上的**回收站图标** → 回收站删除（确认可关）。**（第十二轮变更：桌面回收站图标取消，外部拖入改为落到拖动时底部居中的垃圾桶 DropArea，见 §11.4。）**

### 4.2 拖拽重排（核心：对齐启动页应用卡片动效）

> **2026-12-19 第十二轮变更（见 §11.4）**：本节「桌面层内图标拖拽默认是重排」作废 → **Alt+拖动 = 网格重排（本节的槽位/让位/写盘逻辑）**；**默认（无 Alt）拖动 = 文件操作**（拖到文件夹移入、拖到回收站删除、拖出窗口 QDrag、落空白无操作）。重排动效去掉松手后的 180ms 「从松手点吸到终点」收尾（删除 `settlePath`/`settleTimer`），对齐启动页 `ReorderTileGrid`：源卡跟指针、其它卡 180ms OutBack 1.04 让位、松手直接落最终槽。以下保留原始 D2 规格供对照。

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
| `desktopIcons.showRecycleBin` | `true` | 桌面上绘制 Tender 回收站图标（**第十二轮起废弃/忽略：桌面不再显示回收站，即使为 true 也不显示，见 §12.2**） |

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

## 11. 2026-12-19 第十二轮规格（待用户确认；仅更新 SPEC，未改代码/未构建/未部署）

> 对应 `docs/SPEC-FILE-MANAGER.md` §31。覆盖 §10 全部 6 项 + 桌面图标拖动改造 + 桌面图标名称白色。标注「待确认」的条目动手前与用户对齐。

### 11.1 悬停 / 选中 / 名称样式

- 悬停（`DesktopIconCard` 与 `FileCard` 统一，替代 §3 的 `surfaceContainerHigh`）：
  - 填充 `Expressive.withAlpha(App.accentColor, 0.12)`；描边 1px `Expressive.withAlpha(App.accentColor, 0.50)`；过渡 `Expressive.motionExpressiveFastEffects`（reducedMotion 1ms）。（用户已确认）
  - 选中保持：accent 22% 填充 + 2px accent 描边；落点高亮（拖动目标文件夹/回收站）：accent 20% 填充 + 2px accent 描边。
- 文件窗口 `FileCard`：常态底色 `surfaceContainerLow` 不变；hover 时叠 accent 色（解决当前 `surfaceContainerHigh` 近白看不出悬停的问题）。
- **桌面图标名称白色**（用户追加，已确认加轻微暗色阴影）：`DesktopIconCard` 名称文字固定 `#FFFFFF`（不随主题变深色），选中/悬停仍白色；加轻微暗色 text shadow（QML `Text` `style: Text.Shadow` + 半透明黑 `styleColor`）保证壁纸可读。文件窗口卡片名称仍用主题 `Expressive.content`。

### 11.2 真实图标规则（推翻 §0 全 FileGlyph 规约）

- `.lnk` / `.exe` / `.url`（用户已确认含 `.url`）：真实应用 Shell 图标，复用文件窗口同一套（`IconStore` + `shellFileTypeIcon` + 缓存 key `fic:<md5(lower(path))>`；异步加载，失败回退 `FileGlyph`）。
- 图片与视频（用户已确认都做缩略图）：复用 Shell 缩略图（`IShellItemImageFactory` `SIIGBF_THUMBNAILONLY` / `FileManagerService::shellThumbnail(path, 96)`；图片可加 `QImageReader` 缩放兜底），独立 1 线程 worker + 缓存（key 含 path+modified+size，如 `dthumb:<md5>`）；取不到缩略图回退 `FileGlyph` 类型图标。视频扩展名表复用 `FileManagerService::isVideoExtension`。
- 文件夹 / 回收站 / 驱动器 / 普通文档（txt/pdf/zip/文档类等）：保持自绘 `FileGlyph`。
- 落点：`DesktopIconService` 构造函数注入 `IconStore*`（`ShellController` 已有 `m_icons`）；`Item`/items/probe JSON 增加 `iconKey`；`DesktopIconCard` 用 `Image { source: "image://icon/" + iconKey }`（48×48，sourceSize 96，异步+缓存）可见且无错时替代 `FileGlyph`。
- **异步回填不重建 delegate**：`items` 数组变化会让 `Repeater` 重建 delegate（丢拖动/悬停状态）；图标 key 用独立属性 `DesktopIconService::iconKeys`（`QVariantMap path→key`，`NOTIFY iconsChanged`）下发，delegate 绑定 `Desktop.iconKeys[itemPath] || ""`；缩略图完成后仅更新该 map 条目；probe JSON 的 `items[].iconKey` 同步输出。

### 11.3 悬停浮层（全名 + 大小）

- 悬停桌面图标约 300ms 显示 Tender 风格浮层（非系统 QToolTip）：完整名称（自动换行、不截断）+ 格式化大小（B/KB/MB/GB/TB）。
- 目录（用户已确认显示名称和大小）：完整名称 + 大小。大小异步有界扫描：先显示「计算中…」，后台单 worker 调 `FileManagerService::boundedDirectorySize(path, budgetMs≈80–120ms, maxEntries≈5000–20000, &truncated)`（不跟随 reparse point）；返回后更新为大小，`truncated` 时前缀 `≥`（如「≥ 120 MB（部分）」）；按路径缓存（TTL≈30s）并在桌面 refresh/FS watcher 事件失效；同一时间只跑 1 个任务，换悬停目标取消旧任务（atomic cancel）；不阻塞 UI。驱动器根用现有 `GetDiskFreeSpaceExW` 语义（显示形态待确认）。
- 回收站：桌面已不显示回收站图标（§12.2），无需浮层。
- 位置（用户已确认跟随鼠标）：浮层跟随指针（偏移约 +16/+20px，不遮指针/图标），靠近屏幕边缘自动翻转夹紧；离开悬停/起拖/右键/重命名/开菜单立即隐藏。
- 数据：`DesktopIconService::Item` 增加 `qint64 size`（取 `FileEntry.size`），items 与 `--desktop-probe` JSON 增加 `size`；目录大小结果走 `DesktopIconService` 的独立 map/信号（`requestDirSize(path)` → `dirSizeReady(path, bytes, truncated)`）或 `dirSizes` 属性，不重建 `items` 模型。

### 11.4 拖动：Alt=排序 / 默认=移入；动效对齐启动页应用卡片

> **补充（2026-12-19 第十三轮 §13.5 / SPEC-FILE-MANAGER §32.8）**：**Alt+拖动=排序保持不变**（不冲突，不改 Shift）；新增「修饰键按按下时机分流」：**先 Ctrl+拖动=涂抹多选；拖动开始后再按 Ctrl=复制；拖动开始后再按 Alt=创建快捷方式**。详见 §13.5 / §32.8.1。

**修饰键分流（`DesktopLayer.qml` + `DesktopIconCard.qml`）**
- 位移越过 5px 阈值瞬间读取 `event.modifiers & Qt.AltModifier` 并锁存本次拖动模式，途中不切换。
- **Alt + 拖动 = 网格重排**（保留 §4.2 的槽位/让位/写盘逻辑）：空槽只动自身、占用槽链式让位、松手 `commitLayout` 写 `desktop-icons.json`；`autoArrange=true` 时禁用重排。
- **默认（无 Alt）拖动 = 文件操作，不重排**：
  - 拖动集合：按下项已选中且多选 → 全部选中项；否则仅按下项（桌面已无回收站特殊项）。
  - 源卡跟指针 1:1，不挤动其它图标，不显示网格预览。
  - 落在**文件夹图标**（`isDir`）上 → 高亮该文件夹；松手 `Desktop.dropPaths(paths, folderPath, ctrl ? "copy" : "move")`（默认 move，Ctrl=copy；走现有 `IFileOperation`/`FileTransferService`；目标为源自身/子目录时过滤）。
  - **底部垃圾桶区域（Android launcher 风格，替代桌面回收站图标）**：桌面不再显示回收站图标（§11.6 / §12.2）。非 Alt 文件拖动开始后，底部居中滑出垃圾桶浮层（M3 玻璃胶囊/圆环 + 垃圾桶图标，距任务栏上方 ~16–24px，约 200×64px，140ms 淡入 + 上移）；指针进入 → 高亮放大（accent/error 色）并显示「移入回收站（N 项）」；**松手直接移入回收站（无确认框，用户 2026-12-19 确认：回收站本身是逻辑删除，安全性足够）** → `Desktop.dropPaths(paths, "shell:RecycleBinFolder", "move")`；指针离开 → 恢复；Alt 重排拖动不显示垃圾桶。外部 OLE 拖入桌面时，垃圾桶同样作为底部居中 DropArea 出现并接受文件（替代原回收站图标的外部删除落点），落入同样直接移入回收站、无确认框。与页指示圆点同现时，圆点上移到垃圾桶上方 ~12px 避让。
  - 指针拖出桌面层窗口边界 → `App.startDesktopFileDrag(paths)`（现有 QDrag CF_HDROP）；松手在空白桌面 → 无操作（不重排）。
  - 外部拖入（Explorer/文件窗口 → 文件夹/底部垃圾桶/空白）DropArea 逻辑：文件夹/空白不变，底部垃圾桶为新增 DropArea（替代原回收站图标落点）。
  - 拖动中浮层提示「移到 <名称>」/「移入回收站」（用户已确认显示，跟随鼠标；多选显示「N 个项目 → 移到 X」）。
- **§11.4.1 多选批量拖动（用户补充 Bug）**：框选多选后拖动一个图标只动了单个。
  - 根因：`DesktopLayer.cardPressed` 只记录单卡 `dragPath`；`captureDragPaths()` 只用于拖出窗口 QDrag；页内重排/文件拖动未使用选中集合。
  - 规格：过阈值时若按下项属于多选（`selectedPaths` 含它且数量≥2）→ 拖动集合 = 全部选中项；否则仅按下项并切换选中为该项。
  - 非 Alt 文件拖动：整批随拖，落文件夹/底部垃圾桶/拖出/空白分别走 `dropPaths(paths,...)` / `startDesktopFileDrag(paths)` / 无操作。
  - Alt 重排：选中组作为原子块按同一 `delta = 目标槽 - 锚点槽` 平移（保持相对槽位），**允许推开/交换**（用户已确认）：
    1. 目标槽 T = 各选中项原槽 + delta；全部须在网格内、互不重复（越界则夹紧 delta 到最大合法；无合法则停在最后合法偏移/原位）。
    2. 被占目标槽的非选中项 = 阻挡者 B；选中组腾出的源槽 V = 原槽集合（排除仍被选中组占用的槽）。
    3. 交换：B 按行优先顺序优先填入 V 中的空槽（交换）；仍多的阻挡者沿拖动主方向（delta 的列/行符号方向）推进到后续空槽（不占用 T、V 已分配槽；其余非选中项依次链式让位，参数同单卡 180ms OutBack 1.04）。槽位总数守恒，容量必然够。
    4. 预览与松手：选中组跟手平移；让位项实时动画；松手 `commitLayout` 写入全部选中项 + 被让位项（含 page），无 settle 动画，选中态保留。
    5. 若扩展为跨页（§12.5），整批按同一 page 迁移，越界创建新页另见 §12.5。
  - 验收：框选 3 项后拖动（Alt 与非 Alt）3 项一起动/目标收到 3 项；未选中项拖动只拖该单个且选中切换。

**重排动效（对齐 `ReorderTileGrid.qml` / `StartScreen.startCards`）**
- 现状问题：① `cardReleased` 先 `endDrag()` 清 `previewMap` 再 `commitLayout()`，同帧被拖卡先回旧槽再被动画到新槽 → 抖动/二次位移；② `settlePath` + 260ms timer 给被拖卡 180ms `OutBack` 「从松手点吸到终点」收尾动效（冗余）；③ `dragPath` 按下即置位，未过阈值兄弟卡 Behavior 已启用。
- 目标：
  - **删除 `settlePath` / `settleTimer`**；松手不播放收尾吸附动画，被拖卡直接落在最终槽。
  - 提交无中间旧槽帧：先 `commitLayout` 更新 positions，再清 `previewMap`/`dragPath`（或同帧将源卡坐标固定到最终槽）。
  - `Behavior on x/y` 仅用于非被拖卡、且仅在越过阈值进入拖动后启用；参数与 `ReorderTileGrid` 一致：180ms `OutBack` overshoot 1.04（reducedMotion 1ms）；仅在目标槽变化时更新预览；松手后兄弟卡不二次弹跳。
  - 源卡 `scale` 对齐启动页 `Tile`（用户已确认）：拖动中 1.0、按下 0.96、悬停 1.025（取消 1.04/0.95；z 抬升保留）。
  - 保留桌面空槽语义（空槽只动自身、占用槽链式让位）。

### 11.5 验收口径

- ctest core 全绿（含 `desktopIconLayoutAndPersistence` 更新/新增纯逻辑断言：`size`/`iconKey` 输出、布局保持）。
- scratch 副本冒烟（不抢用户桌面焦点）：`--show-desktop` 截图核对真实图标/白色名称/悬停 accent 悬浮（桌面无回收站图标；拖动时底部垃圾桶出现）；`--desktop-probe` 含 iconKey/size；PostMessage 拖动：Alt 拖动写盘且松手无收尾动画；无 Alt 拖到文件夹触发 move（或 mock transfer 断言）、拖到底部垃圾桶直接移入回收站（无确认框）、拖空白无操作；悬停浮层截图；右键菜单「显示更多选项」子菜单与动态壁纸项（文件窗口 + 桌面层）；TrayProbe 实测延迟/阻塞/连点。
- 真实配置不动；实现完成按用户硬规矩自动部署 dist。

## 12. 2026-12-19 第十二轮扩展设计：桌面翻页（实验性功能；仅设计，未开发）

> 用户需求原话：桌面翻页（实验性）——「鼠标移动到左右两边界时，弹出翻页按钮」；「翻页相当于给桌面几个实例，每个实例允许不同的排布」；「类似于移动设备上的，页之间是连在一起的，而不是新的一页的割裂感」；快捷键 `Win+数字` 跳指定页，`Win+PgDn/PgUp` 或 `Win+鼠标滚轮` 右/左翻。以下为设计稿，含挑刺/扩充与待确认项；**本阶段只更新 SPEC，不开发**。

### 12.1 定位与总开关

- 实验性功能，默认关闭：`desktopIcons.paging.enabled = false`（设置页「桌面图标」→「实验性：桌面翻页」）。关闭时行为与单页完全一致（当前实现），`desktop-icons.json` v1 兼容读写；关闭时多页图标处理按 12.7-5（保留 page 数据 + 单页展开）。
- 页 = 独立图标排布实例（同一网格几何：cols × rows，每页各自的 `{col,row}`）；页数动态维护（**不设「＋ 新建空白页」按钮**）：
  - **跨页拖动自动建页**：拖动到已有页的边界外继续尝试跨页（边缘 dwell，见 12.5）时自动创建相邻新页并翻入（末页右侧 append；首页左侧 prepend 并把既有页索引 +1）；新页在拖动提交前只是临时页，取消/空落则不留。
  - **空页自动删除（用户已确认：一页没有文件或目录就自动删）**：桌面不再有回收站图标，页空判断只看文件/目录；任意空页（含原第 0 页）在存在非空页时自动删除并压缩后续页索引；所有页都空时保留 1 个空页（最小 1 页）；删除当前页时 `currentPage` 落到相邻页（优先前页）并同步 `pageOffset`。
  - 页数上限 12；壁纸仍为全局（静态/Dyn 不随页移动，只有图标横向滑动）。
  - **桌面回收站移除**：`DesktopIconService` 不再枚举/渲染回收站特殊项（即使旧 `desktop-icons.json`/`showRecycleBin` 配置存在也不显示）；删除改由底部垃圾桶拖放区（§11.4）或键盘 Delete/Ctrl+Delete 完成；文件窗口侧栏的回收站视图保留。
- 非目标：页级不同壁纸、页级文件夹/组件、由左键空白拖动翻页（与框选冲突，见 12.4 挑刺）。

### 12.2 数据模型（`desktop-icons.json` v2，向下兼容）

- 结构：`{version: 2, grid:{cols,cellW:96,cellH:108,padding:24}, pageCount: N, currentPage: 0, items:{<desktopPath>:{page, col, row}}, hidden:[]}`。
  - `pageCount`：派生 + 归一化保存：恒等于 `max(1, max(items.page)+1)`（无空洞页）；范围 `1..12`；不保存「空末尾页」。
  - `currentPage`：0 起，启动恢复并夹紧到 `[0, pageCount-1]`（用户已确认记忆）。
  - `items[path]`：新增 `page`；缺省按 0 处理。**桌面不再包含回收站特殊项**：`DesktopIconService` 不枚举/不插入 `shell:RecycleBinFolder`；旧 json 中的回收站条目忽略；`desktopIcons.showRecycleBin` 设置废弃（设置页移除/不生效，即使旧配置为 true 也不显示）；回收站仍可从文件窗口侧栏访问，桌面删除走底部垃圾桶拖放区（§11.4）或 Delete/Ctrl+Delete。
- 迁移：v1 无 `version:2/pageCount/page/currentPage` → 所有项 `page=0`、`pageCount=1`、`currentPage=0`；保存时写 v2；未知字段保留；`hidden` 语义不变。
- 归一化（每次保存/提交布局后执行 `normalizePages`）：对所有空页（无文件/目录）删除并压缩后续页索引（`items.page` 连续重编号，原第 0 页不再豁免）；全空时保留 1 页；`currentPage` 重映射/夹紧；`pageCount = max(1, 非空页数)`。
- `computeLayout` 扩展：合法 `(page,col,row)` 保留（非法/越界忽略）；新项落**当前页**首个空槽（用户已确认当前页优先）→ 当前页满则按第 0 页起找首个空槽 → 全满则追加新页（≤12，满则落末页首槽避免丢项）；`autoArrange=true` 时按页内行优先紧密排列（逐页）。
- `commitLayout`（Alt 重排/批量拖动/跨页）扩展：entries 支持 `{path,page,col,row}`；未给 page 时保持原页；提交后归一化（空页删除/索引压缩）。
- 每页容量 `cols * rows`；分辨率/DPI 变化时每页按新列数重排（沿用现有 `relayout` 扩展到各页）。

### 12.3 连续翻页视觉与动效（「页之间连在一起」）

- **横向轨道**：所有页排成 `pageCount * width` 的连续画布；页 `p` 的本地坐标 `x = pad + col*cellW`，全局 `x = x + (p - pageOffset) * width`；`pageOffset` 为实数（整数=静止页，小数=滑动中间态）。卡片 delegate 不重建，位置由 `pageOffset` 驱动（与当前 `win.positions`/`previewMap` 同机制，增加 page 偏移）。
- **滑动动画**：切换页时 `pageOffset` 以 ~380ms 动画到目标页（M3 Expressive 曲线：`Easing.BezierSpline` `Expressive.curveMain [0.2,0,0,1]`；`reducedMotion` 直接跳）。过程中当前页与目标页（及中间页）横向连续滑过，背景壁纸不动（层窗口透明，壁纸由 Progman/Dyn host 在后面）——类似手机翻页的「连在一起」，不是淡入/换窗口/割裂。
- **边界阻尼**：首页再左 / 末页再右无动作（或轻微回弹，可选）；页间无空隙。
- **懒渲染**：只渲染当前页 ±1（距 `pageOffset` 超过 1.5 页的页 `visible:false`），页数上限 12 时性能可控；翻页动画期间渲染源页与目标页及中间页。
- **页指示（用户已确认「瞬态页码浮层采用，但用圆点」——瞬态圆点设计）**：
  - **理由**：常驻圆点会占桌面底部空间、与图标/壁纸打架；常驻文字「2 / 4」又不符合 Tender/Windows 语言。方案 = **只在翻页交互时出现的圆点胶囊**（不是常驻指示器，也不显示数字）。
  - 形态：底部居中（距桌面工作区底边 ~16px，位于任务栏之上）玻璃胶囊（`Expressive.glassRegularBg` + 1px `glassBorder`，全圆角，高 28px，左右内边距 10px，z 高于图标卡）；内含 N 个圆点（N=pageCount，仅 1 页不显示）。普通点 6px，颜色 `withAlpha(Expressive.content, 0.45)`；当前页为 accent 胶囊 18×6px（圆角 3），过渡 150ms；点间距 6px；最多 12 页宽度 ≈160px，屏幕底部居中放得下。
  - 显示时机（瞬态）：任何翻页（按钮/Win 快捷键/Win 滚轮/点击圆点）、边缘翻页按钮出现、跨页拖动 dwell 进行中时淡入（opacity 0→1 + y +4→0，150ms）；指针停在胶囊上时保持；停止操作或指针离开后 ~1.5s 淡出；`reducedMotion` 1ms。**不设底部居中 hover 热区唤起**（用户已确认去掉：底部居中与 Windows/Tender 任务栏 hover、自动隐藏、托盘浮层冲突）；显示只由翻页相关交互触发。与底部垃圾桶同现时胶囊上移到垃圾桶上方 ~12px 避让。
  - 交互：每个点带 ~18px 命中区（可点击跳页，动画同翻页 380ms）；悬停点轻微放大/高亮（不抢焦点、不激活层窗口）；翻页动画中当前胶囊随 `pageOffset` 四舍五入/插值移动。
  - 不占网格布局空间、不常驻，翻页时仍可感知页数与当前位置。
- **边界翻页按钮**：鼠标进入屏幕左/右边缘热区（宽 ~24–32px，全高或居中区段）并停留 ~150ms → 对应按钮从边缘滑入（圆形 M3 玻璃，chevron `‹`/`›`，不抢焦点、不激活层窗口）；离开热区或点击后淡出；首页不显示左按钮、末页不显示右按钮（**无「＋ 新建空白页」按钮**，新页只由跨页拖动自动创建）。层窗口位于其它窗口之下，鼠标在应用窗口上时不会触发热区；只在桌面露出处生效。
- 翻页期间：屏蔽框选/菜单/重命名交互；正在拖动的图标见 12.5。

### 12.4 输入与快捷键 + 挑刺

- **Win+数字（1..9）→ 指定页**（越界忽略）。
  - **冲突已确认（方案 A）**：仅当桌面层处于「激活」状态（用户刚点过桌面或桌面图标，`DesktopLayer.onActiveChanged` 同步给 `ShellController`/`HotkeyState`）时拦截 `Win+1..9` 翻页；否则放行系统（保留 Win+数字切任务栏应用）。
  - 实现：`HotkeyState` 新增桌面激活标志 + `VK_1..VK_9` 匹配；吞 key-down/up；自动重复去重（按住数字不连跳）。
- **Win+PgDn / Win+PgUp**：右/左翻一页（全局生效，不依赖桌面激活；首页/末页无动作）；hook 拦截、吞 key-up。
- **Win+鼠标滚轮**（用户已确认：仅桌面激活/露出区域）：向下滚=右翻一页、向上=左翻一页；一次滚轮档翻一页，翻页动画期间忽略/合并额外滚轮（避免连翻过头/动画堆叠）。
  - 作用范围：仅当桌面层激活或光标位于桌面露出区域（`WindowFromPoint` 命中 DesktopLayer）时吞掉并翻页；光标在其它应用窗口上时放行普通滚动。
  - 实现：低层鼠标钩子 `WH_MOUSE_LL` 在 `m_winDown` 且命中桌面时吞 `WM_MOUSEWHEEL`；或桌面层 `WheelHandler` + Meta modifier（需实测 Qt 在 Windows 能否拿到 Win 修饰）；优先 hook 与键盘一致。
- **左键空白拖动不翻页**（挑刺）：空白左键拖动已定义为框选/涂抹选择，若再叠加左右滑动翻页必然冲突；因此页切换只走边界按钮、Win 快捷键、Win+滚轮（可选：触控板横向滚动/三指手势后续再加）。
- 切页行为：清空选择、关闭右键菜单/子菜单、取消框选与重命名；拖动中的处理见 12.5；`Esc` 不退出页。

### 12.5 与图标拖动/多选/外部拖放的交互

- **同页**：Alt=重排、无 Alt=移入文件夹/底部垃圾桶（§11.4）；多选批量（§11.4.1）照常，整批限制在同一页。
- **跨页拖动（用户已确认：不靠按钮建页，跨页拖动自动建页、空页自动删，dwell 600ms）**：
  - 触发：拖动中（Alt 重排或无 Alt 文件拖动）指针停在层窗口**内**的左/右边缘热区（宽 24–32px 条带）持续 600ms → 播放进度反馈（边缘按钮高亮/环形进度 + 瞬态页指示圆点），到时翻到相邻页并继续拖动（锚点相对指针偏移不变；`previewMap` 按新页重算）。
  - 自动建页：该方向**无相邻页**时（末页向右 → append 新页并翻入；首页向左 → prepend 新页并把既有页索引 +1、currentPage +1）自动创建相邻空页并翻入；新页为临时页——拖动取消（Esc）或提交后该页仍无文件/目录则自动删除并回到原页。
  - 与外部 QDrag 的分流（必须保留拖出到其它程序）：dwell **只认层窗口内边缘条带**；指针一旦离开层窗口边界（`gx<0||gx>width||gy<0||gy>height`）且 dwell 未完成 → 立即取消 dwell 并走现有 `App.startDesktopFileDrag(paths)`（CF_HDROP）。上下边界离开直接 QDrag；左右边界快速拖出窗口 → QDrag；只有在窗口内边缘停满 600ms 才翻页/建页（鼠标 grab 下界外坐标仍上报，dwell 只计界内停留）。
  - 跨页松手：Alt 重排提交 `commitLayout`（含新 `page`）→ `normalizePages`：源页若无文件/目录则自动删除（不再豁免第 0 页；全空保留 1 页）、后续页索引压缩；锚点页成为当前页（源页被删则夹紧到相邻页）。无 Alt 文件拖动落在新页文件夹照常 `dropPaths`；落入底部垃圾桶（§11.4）直接移入回收站（无确认框）；落空白无操作（临时新页若空即删除）。
  - 多选整批随锚点一起跨页/一起进入新页（§11.4.1 算法 + 同 page 迁移）。
  - 拖动中禁用滚轮/快捷键翻页（避免拖拽状态与页切换竞争）；鼠标悬停边缘按钮不显示翻页按钮（拖动模式隐藏）。
- **多选批量**：按下项属于多选 → 整批一起（§11.4.1）；跨页时整批按锚点 delta 迁移到同一相邻页，非选中项推开/交换按同页算法处理。
- **外部拖入**（Explorer/文件窗口 → 桌面）：落到当前可见页（DropArea 覆盖当前页）；落在文件夹卡照旧；底部垃圾桶为删除落点（§11.4）；新项按 12.2 规则入槽（当前页优先，用户已确认）。
- **右键菜单**：桌面背景顶层（仅 paging 开启时）增加「上一页 / 下一页」（按边界禁用）；不提供手工新建/删除页项（页由跨页拖动自动建、空页自动删）。

### 12.6 设置 / CLI / 探针

- Settings：`desktopIcons.paging.enabled`（默认 false，实验性）；配置变更热生效（开启后恢复记忆的 `currentPage`；**关闭：保留 json 的 page 数据，单页视图按页顺序展开全部项，不丢项、不改写原排布，重新开启恢复**——用户已确认）。
- CLI：`--desktop-probe` 输出增加 `pagingEnabled/pageCount/currentPage/items[].page`；新增 scratch 验证参数如 `--desktop-page <n>`（启动后停在第 n 页）或 `--desktop-page-probe`（模拟翻页/读状态），用于无焦点验收；`--show-desktop --grab-window desktopLayer` 可逐页截图。
- 单测：json v1→v2 迁移/回写；`computeLayout` 多页保留/填槽/当前页优先/autoArrange；`normalizePages` 空页删除/索引压缩/第 0 页保留；跨页 commit 与自动建页/取消回滚；`pageOffset` 与 page 字段校验。

### 12.7 风险与边界（挑刺汇总）

1. **Win+数字冲突（已确认方案 A）**：仅桌面激活时拦截 `Win+1..9`，否则放行系统任务栏快捷键；需同步 `DesktopLayer.onActiveChanged` 到 `HotkeyState`。
2. **空白左键拖动已是框选**：不可用左键滑动翻页；采用边缘按钮 + Win 组合 + Win+滚轮（或后续触控板手势）。
3. **Win+滚轮范围（已确认）**：仅桌面激活/光标位于桌面露出区域时吞掉，其它窗口正常滚动。
4. **拖出窗口 vs 边缘翻页（已确认方案）**：dwell 只在层窗口内边缘条带计时（600ms）；离开窗口边界立即取消 dwell 并走外部 QDrag；窗口内停满才翻页/自动建页。
5. **关闭实验性开关后的多页项（已确认）**：保留 json 的 `page` 数据，单页视图按页顺序展开全部项；若单页容量不足（罕见）按行优先溢出处理并在右下角提示或临时缩小，不改写持久化数据。
6. **自动建页/删页竞态**：临时新页只在跨页拖动中存在；取消/Esc/提交后无文件目录 → 回滚删页并恢复 `currentPage`/`pageOffset`；删当前页需同步选择清空与拖动坐标；归一化在一次提交内原子完成（json 写盘一次）。
7. **桌面回收站移除 + 底部垃圾桶 + 页空判断**：桌面不再显示回收站图标；任意空页（无文件/目录，含原第 0 页）在存在非空页时自动删除；全空保留 1 页；垃圾桶 dock 仅在拖动时出现（非 Alt 内部拖动 / 外部 OLE 拖入），与页指示圆点同现时圆点上移避让；文件窗口回收站视图保留。
8. **性能**：页数上限 12 + 懒渲染（当前 ±1）；`pageOffset` 单一实数驱动所有卡片避免逐页重建；图标/缩略图异步回填不重建 delegate（§11.2）。
9. **更新/崩溃**：仅 json/config 变更，仍满足更新免疫契约（零注入/零 HKLM/零管理员）；DefView guard 不受影响。
10. **多显示器/DPI**：沿用仅主屏；DPI/分辨率变化时每页按新列数重排。

### 12.8 待确认（桌面翻页剩余细节）

**已确认**：`Win+数字` 方案 A（仅桌面激活拦截）；无「＋ 新建空白页」按钮（跨页拖动自动建页、空页自动删）；**瞬态圆点胶囊**（§12.3：翻页交互时出现、1.5s 自动淡出、可点击跳页、非常驻；**去掉底部居中 hover 热区唤起**，避免与任务栏冲突）；`Win+滚轮` 仅桌面激活/露出区域；关闭开关保留 page 数据 + 单页展开；新文件当前页优先；跨页拖边缘 dwell 600ms；当前页记忆；多选 Alt 重排允许推开/交换；首页向左跨页拖动自动 prepend 新页（既有页索引 +1、currentPage +1）；目录大小截断显示「≥ xx（部分）」、驱动器根沿用现有「已用/总量」；**桌面移除回收站图标（旧配置/旧 json 也不显示），改为拖动时底部居中滑出的垃圾桶区域（Android launcher 风格，拖入松手直接移入回收站、无确认框，含外部 OLE 拖入）**；空页（含原第 0 页）无文件/目录自动删除，全空保留 1 页。

**待确认**：无（第十二轮规格全部定稿，可进入开发）。

## 13. 2026-12-19 第十三轮用户反馈（桌面图标层；仅记录，未改代码/未构建/未部署；待实现）

> 对应 `docs/SPEC-FILE-MANAGER.md` §32（文件窗口 / 跨系统项在那里有完整描述；此处写桌面层专属细节与验收）。
> 来源：用户 2026-12-19 实测反馈 + 截图（`153012` md 文件与文件夹快捷方式、`152622` 浮层过长、`135146` 重命名不居中、`145427` 打开位置未定位、`095558` 拖出浮层）。
> **本轮只更新 spec 与 handoff**；代码实现留待用户点名。

### 13.1 桌面层 z-order 不变量（P0，最高优先级）

- 用户原话：「桌面图标层，现在我点击他会短暂位于顶层——这是无论何时都不可容忍的！事实上，桌面图标层什么时候都是严格位于壁纸之上，紧贴壁纸层，并在所有窗口之下的一层」。
- 现状/根因线索：`DesktopShellHost::reapplyLayer`（`src/core/DesktopShellHost.cpp:182`）只做 owner=Progman + `SetWindowPos(HWND_BOTTOM)`，由 1s `guardTimer` 复位（`guardTick`）；但点击桌面层会让该 Qt Window 被激活/抬升，系统/Qt 把它暂时提到 z-order 顶层，直到下一次 guard tick（最长 ~1s），用户可见短暂置顶。`DesktopLayer.qml` 的 `forceActiveFocus()`、`onActiveChanged`、菜单/重命名/拖动等都可能触发激活。
- 硬不变量（任何时刻，不得有 1 帧例外）：
  - 桌面图标层**紧贴壁纸层之上**（紧邻 Progman/隐藏 DefView/静态壁纸与 Dyn 的 `TenderWallpaperHost` 之上），并**严格位于所有普通窗口之下**（Tender 自己的 PageWindow/StartScreen/FileWindow/Taskbar/Flyout/菜单/通知与其他进程窗口皆在其上）。
  - 点击桌面图标、双击、框选、右键菜单、重命名、拖动、键盘快捷键、焦点切换、显示/隐藏、explorer 重启、Win+D、DPI 变化、Dyn 启停，均不得让桌面层短暂/持续位于任何普通窗口之上。
- 实现方向（选稳妥组合并实测）：
  1. 阻止激活抬升：`WS_EX_NOACTIVATE` / `WM_MOUSEACTIVATE → MA_NOACTIVATE`（或 `WM_ACTIVATE` 处理），同时保证点击桌面后 F2/Delete/Ctrl+A/方向键仍能到达桌面层（必要时用受控的键盘焦点/全局钩子路由，而不是靠抢 z-order）；
  2. 即时压回：在层 HWND 原生事件（`WM_WINDOWPOSCHANGING/WM_WINDOWPOSCHANGED/WM_ACTIVATE/WM_NCACTIVATE`）或 Qt `activeChanged` 中**同步** `SetWindowPos(hwnd, HWND_BOTTOM, ..., SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE)`，不依赖 1s guard；配合 `SetWinEventHook`（前景/对象重排）即时校正；guard 可保留但仅兜底；
  3. 相对壁纸的紧贴关系：按当前 z 链把层放在壁纸 host 之后、所有普通窗口之前；Dyn 启停/壁纸切换/DefView 隐藏恢复时重算；
  4. 菜单/重命名/拖动等任何 QML/C++ 路径不得调用 `show()/raise()/requestActivate()` 把层带到顶层；菜单必须留在层内或遵守相同 z 约束。
- 验收：写原生探针采样 z 链（`GetWindow(GW_HWNDNEXT/HWNDPREV)`/`EnumWindows`，≤16ms 或 `SetWinEventHook`）在有普通窗口遮挡桌面时执行点击/双击/右键菜单/拖动/重命名/快捷键，确认 0 帧在上层且紧贴壁纸；快捷键仍有效；Dyn 仍位于层下方；explorer 重启/Win+D 后保持。

### 13.2 桌面文件图标：显示「打开它的应用」高清图标（md 截图）

- 用户原话：「一个md文件，应该用打开他的应用显示」。截图 `屏幕截图 2026-12-19 153012.png`：`To-Do List.md` 是通用纸页 `FileGlyph`。
- 现状：`DesktopIconService::iconKeyForItem()` 只处理 `.lnk/.exe/.url` 与图片/视频；普通文件一律回退 `FileGlyph`。
- 规格：
  - 非目录桌面项图标规则：
    - `.exe/.lnk/.url`：per-file Shell 图标 `fic:<md5(lower(path))>`（保持）。
    - 图片/视频：缩略图 `dthumb:` 优先；失败回退关联应用/类型图标（`fext:`）；再无则 `FileGlyph`。
    - 其余普通文件（md/txt/pdf/zip/doc/…）：关联应用/类型图标 `fext:<hex(ext)>`（与文件窗口「打开它的应用」同源同 key，高清，见 §13.6）；无关联图标回退 `FileGlyph`。
    - 文件夹/驱动器：仍 `FileGlyph`（文件夹快捷方式 `.lnk` 属 `.lnk` 用真实 Shell 图标）。
  - 异步回填仍走 `iconKeys` map + `iconsChanged`，不重建 Repeater；`--desktop-probe` 的 `items[].iconKey` 输出 `fext:` key。
- 验收：桌面 `To-Do List.md` 显示其编辑应用图标；txt/pdf/zip 同理；与文件窗口一致；图标清晰（§13.6）。

### 13.3 文件夹快捷方式宿主改为 Tender 文件窗口

- 用户原话：「另一个文件夹快捷方式，宿主是原生资源管理器，但是我期望改成我们的资源管理器」。截图 `屏幕截图 2026-12-19 153012.png`：`屏幕截图` 文件夹快捷方式。
- 现状：`DesktopIconService::activate()` 对所有非目录直接 `ShellExecuteExW`；`.lnk` 被系统解析后由原生 explorer 打开目标文件夹。文件窗口 `FileManagerService::openItem()` 同类问题。
- 规格：
  - 激活 `.lnk` 前 `winutil::resolveShortcutTarget(path)`：目标存在且是目录 → 桌面层 `emit openFolderRequested(target)`（Tender 文件窗口打开）；文件窗口内双击 → `navigate(target)`；不得唤起原生 Explorer。目标为文件/exe 时保持现有 ShellExecute/应用打开（管理员规则不变）；目标不存在则现有错误/回落。
  - 图标仍为真实 Shell 快捷方式图标（文件夹+箭头）。
  - 「打开文件所在的位置」对文件夹快捷方式：打开父目录并选中目标目录（§32.6），与普通激活（进入目录）区分。
- 验收：桌面双击 `屏幕截图` → Tender 文件窗口进入目标目录；不出现 explorer.exe 窗口；exe 快捷方式正常启动；文件窗口内同样生效。

### 13.4 悬停浮层宽度自适应

- 用户原话：「这个那么长你做给谁看？宽度要自适应好吧」。截图 `屏幕截图 2026-12-19 152622.png`：`QQ` / `1 KB` 浮层固定 280 宽，大片空白。
- 现状：`qml/DesktopLayer.qml` `hoverTip.width: 280` 写死。
- 规格：宽度随内容自适应（`max(title 宽度, size 宽度) + 左右内边距`，clamp 到 min≈96–120 / max≈300–320）；短名紧凑；长名在 max 宽处换行；大小行不换行；避免 QML 绑定循环；位置偏移/贴边翻转/300ms 延迟/目录计算中与 `≥ xx（部分）` 不变。
- 验收：QQ 浮层贴内容宽；长文件名在 max 宽换行并完整显示；贴边翻转正常；无 QML 警告。

### 13.5 修饰键分时语义 + 排序模式（Alt 保持）：任意位置 + 网格吸附

- 用户原话（修正前一轮 Alt→Shift）：
  - 「不对！先ctrl+拖放是涂抹多选（桌面层你没做），先拖放+ctrl是复制（桌面层你也没做）」
  - 「先alt+拖放是排序其实不冲突（所以不用改了），而先拖放+alt是创建快捷方式（桌面层你也没做）请补上」
  - 原需求：「桌面图标层，无论何种模式现在都不支持任意位置+网格吸附，请你在排序模式完善」。
- **裁决**：**Alt+拖动=排序保持不变**（不改 Shift；修改 `§11.4` 原 Alt 描述恢复有效）；区分「先按修饰键」与「拖动开始后再按修饰键」；桌面层需补齐：**Ctrl 先按+拖=涂抹多选**、**拖动后再按 Ctrl=复制**、**拖动后再按 Alt=创建快捷方式**（完整矩阵与验收见 SPEC-FILE-MANAGER §32.8.1）。
- 桌面层手势矩阵：
  - **先 Ctrl + 按下拖动** = 涂抹多选（smudge，对齐 `FileWindow.qml:809-900`）：沿路径/扫过图标涂抹选/擦除，锚点已选则反向擦除，未选则添加；实时 `Desktop.setSelectedPaths`；**不启动文件拖动/排序/复制**；桌面空白框选：普通拖=框选清空、Shift+拖=追加框选、Ctrl+拖=涂抹（不再用 Ctrl 追加框选）。
  - **先 Alt + 按下拖动** = 排序/网格重排（Alt 在阈值处锁存；`autoArrange=true` 禁用；不显示垃圾桶）。
  - **无修饰键拖动** = 文件移动（落文件夹=move、垃圾桶=回收站、出窗=原生 QDrag、落空白=无操作）。
  - **拖动开始后再按 Ctrl** = 复制（copy）：实时提示「复制 / 复制到 X」；落文件夹 `dropPaths(..., "copy")`；落空白桌面=复制到桌面目录；垃圾桶仍回收站；出窗外部 `CopyAction`。
  - **拖动开始后再按 Alt** = 创建快捷方式（link）：实时提示「创建快捷方式 / 在 X 创建快捷方式」；落文件夹/空白桌面在目标目录生成 `.lnk`（重名避让），源保留；垃圾桶仍回收站；出窗外部 `LinkAction`。
  - 拖动开始后只改**动作**（move/copy/link），不改**模式**（smudge/reorder/files）；同时 Ctrl+Alt 未定义（默认 Ctrl 优先，与文件窗口 `dragActionModifier()` 对齐）；动作需兼容鼠标不动时的按键变化（`event.modifiers` + GetAsyncKeyState/短定时器轮询）。
  - 实现需扩展 `DesktopIconService::dropPaths` 支持 `"link"`（共享 `createShellShortcut`，参考 `FileManagerService.cpp:185-223`/`:2033`）与 `ShellController::startDesktopFileDrag` 的动作参数。
- **Alt 排序模式：任意位置 + 网格吸附**：
  - **任意位置**：可拖到网格任意空格（任意列 `0..cols-1`、任意行 `row>=0`），允许留空/不连续、不强制紧凑；多选块整体平移任意 delta、保持相对槽位；`autoArrange=true` 仍禁用自由重排；边界夹紧（列越界夹到 0..cols-1，行 >=0，且限制在可见桌面/工作区内）。
  - **网格吸附**：拖动过程中源卡/多选块磁吸到最近网格槽（按卡片中心/指针最近槽位），显示吸附预览/目标槽指示；松手落最终吸附槽并写 `desktop-icons.json`（翻页后含 page）；不是只提交后才跳槽。保留 180ms OutBack 1.04 让位、无 settle 收尾、先 commitLayout 后清状态、`dragOrigins` 防抖。
  - **占用/让位**：落空槽 → 吸附到该槽并允许旧槽留空；落占用槽 → 保持单卡链式让位 / 多选块推开交换（多余沿方向推进，无合法则停最后合法偏移）；空槽语义保持。
  - 关闭自动排列后保留用户散落布局并在重启恢复；右键「自动排列图标」可一键紧凑。
  - 默认文件拖动模式仍 1:1 跟手、不吸附、不重排。
- 验收：
  - Ctrl 先按住拖过多个图标 → 涂抹选中/擦除，无文件操作/排序；Alt 先按住拖→排序；默认拖→文件移动。
  - 拖起后再按 Ctrl 落文件夹/空白 → 复制且提示复制；拖起后再按 Alt 落文件夹/空白 → 生成 `.lnk` 快捷方式且提示创建快捷方式；鼠标不动按/松 Ctrl/Alt 提示即时更新。
  - Alt 拖单个图标到远距离空槽（如第 5 列第 3 行）→ 拖动中吸附可见、松手写盘、重启保持；占用槽让位/交换正确；多选块任意 delta；autoArrange 禁用。
  - 单测/JS 断言补 Alt 锁存、Ctrl 涂抹、拖后动作切换与吸附槽计算。

### 13.6 高清图标源替换（桌面 + 全系统）

- 用户原话：「我看现在的图标好糊啊，你有无别的办法得到清晰的？有的话，也将本系统其他涉及图标的地方替换源」。
- 根因（已定位）：
  - `FileManagerService::shellFileTypeIcon`（`src/core/FileManagerService.cpp:710`）用 `SHGFI_LARGEICON`=32px 后放大到 96（桌面 48 逻辑@1.5=72、文件窗口 52 逻辑）；`Win32Util::exeIcon`（`src/core/Win32Util.cpp:112`）同样 32px；`AppRegistry::shellIconForItem`（`src/core/AppRegistry.cpp:28`）用 `IShellItemImageFactory` 但传 `size=32`（`AppRegistry.cpp:234`）。
  - 缩略图：`shellThumbnail(path, 96)`（文件窗口视频/桌面图片视频）、`FileCard.sourceSize 104`、`DesktopIconCard.sourceSize 96` 未按 DPR 取图；`QImageReader` 图片兜底也只按 96。
  - 缓存 key：`fic:`/`fext:`/`dthumb:`/`vthumb:`/AppRegistry `i#`、`fp%1` 等等；换高清源需升级 key 版本避免旧低清图命中。
- 规格：
  - 统一高清取图 helper（建议 `Win32Util`/共享文件图标模块）：
    - 文件/类型图标：`IShellItemImageFactory::GetImage(SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK)` 请求 256×256（或按 DPR ≥128/192）；类型图标用 `SHGetFileInfoW(SHGFI_SYSICONINDEX|SHGFI_USEFILEATTRIBUTES)` + `SHGetImageList(SHIL_JUMBO/256)`（fallback SHIL_EXTRALARGE 48；再不行 32 但**禁止把 32 放大当高清**，只允许向下 Smooth 缩放）。
    - 缩略图：Shell 请求 256；`QImageReader` 按 DPR 缩放（≥96*ceil(DPR) 或 256）；`IconStore` 存高清原图；QML `Image.sourceSize` 按 `Screen.devicePixelRatio * 逻辑尺寸`（或 256）请求，避免放大。
    - 全系统替换范围：`FileManagerService::shellFileTypeIcon`/`shellThumbnail`（文件窗口、文件选择器、桌面层）；`Win32Util::exeIcon`（pinned/start/taskbar path 应用）；`AppRegistry::shellIconForItem`（应用列表/启动屏，32→256）；`ShellController::pinnedAppInfo` 的 `fp%1` 缓存；所有 `IconStore` 缓存 key 版本升级；`FileCard`/`DesktopIconCard`/`FilePicker`/StartScreen/Taskbar 等 `sourceSize` 核查。自绘矢量 `FileGlyph`/`TenderGlyph` 不在此列。
    - 异步/线程池复用现有 icon worker，缓存命中；记录 256px 取图后的内存/耗时。
  - `--desktop-probe` iconKey 反映新版本前缀。
- 验收：150% DPI 截图裁切：桌面/文件窗口/启动屏/任务栏图标清晰无 32→96 模糊；缩略图清晰；同文件在桌面与文件窗口图标一致；无 QML 警告。

### 13.7 桌面图标层快捷键对齐资源管理器（补齐缺失）

- 用户原话：「桌面图标层你连快捷键都没做？大姐啊，资源管理器有什么，桌面上能借鉴则借鉴好吧？」
  要求：以 Tender 文件窗口（资源管理器）快捷键为基准，桌面层能借鉴的全部补齐并保持行为一致；资源管理器专属（Ctrl+W/Ctrl+L/Alt+Left/Right/Up/Backspace）桌面不绑定。完整表格、实现要点与验收见 **SPEC-FILE-MANAGER §32.12**。
- 桌面层现状（`DesktopLayer.qml::handleKey`）：已有 Esc、F2（单选）、Delete / Shift+Delete、Return/Enter、Ctrl+A、Ctrl+Shift+C、F5、方向键、慢双击重命名、框选。
- **缺失需补**：
  - `Ctrl+C` 复制选中到系统剪贴板（共享 `FileManagerService::writeClipboardPaths`，桌卡片/文件窗口互相粘贴）；
  - `Ctrl+X` 剪切（写 cut 剪贴板 + 桌面卡片 cut 淡显，重复按取消，与 `FileManagerService::cutSelection` 一致）；
  - `Ctrl+V` 粘贴到桌面目录或选中的单个目录（readClipboardPaths + transfer copy/move，跨窗口双向粘贴）；
  - `Ctrl+Shift+N` 新建目录并自动进入内联重命名（复用 pendingNewFolder；菜单标签已写快捷键但 `handleKey` 未实现）；
  - `Ctrl+Shift+Return` 单选 exe/lnk 管理员身份运行一次（`DesktopIconService::runAsAdminOnce`）；
  - `Ctrl+Z` 撤销最近桌面文件操作（接入撤销栈/共享 `FileManagerService::buildUndoPlan`，`ShellController::undoActionRequested` 可复用；无历史无效）；
  - 统一 `shortcutsBlocked` 守卫（菜单/确认框/重命名/框选/涂抹/拖动中不触发；`Ctrl+Shift+C` 优先于 `Ctrl+C`；Esc 顺序对齐 `FileWindow.qml:2290`）；
  - 与 §13.1 z-order 不变量共存：点击桌面后快捷键有效但桌面层不得因此抬升到所有窗口之上。
- 验收：桌面 Ctrl+C → 文件窗口 Ctrl+V / 文件窗口 Ctrl+C → 桌面 Ctrl+V 副本正确；Ctrl+X 粘贴移动且 cut 态可见；Ctrl+Shift+N 新建并重命名；Ctrl+Z 撤销回收站删除/重命名/粘贴移动；Ctrl+Shift+Return 单选 exe/lnk 生效；菜单/重命名/拖动期间快捷键不误触；z-order 不回归。

### 13.8 桌面层相关其他项（引用 SPEC-FILE-MANAGER §32）

- 文件窗口（资源管理器）悬停未生效：见 §32.1。
- 文件窗口重命名不居中：见 §32.5。
- 打开文件所在位置需滚动条+选中定位（文件/目录）：见 §32.6。
- 拖放互通（桌面→资源管理器、资源管理器→桌面/外部、外部→桌面/资源管理器；出窗浮层消失）：见 §32.7。

### 13.9 验收与实现顺序（桌面）

1. §13.1 z-order 不变量（P0）→ 2. §32.1/§32.5/§13.4 小改 → 3. §13.2/§13.3/§13.6 图标与快捷方式 → 4. §32.6 定位滚动 → 5. §32.7 拖放互通 → 6. §13.5/§32.8 桌面修饰键分时语义（Ctrl 先=涂抹、Alt 先=排序、拖后 Ctrl=复制、拖后 Alt=快捷方式）+ Alt 排序任意位置+网格吸附 → 7. §13.7/§32.12 桌面快捷键对齐资源管理器。
- 实现后按硬规矩构建 + ctest + 部署 dist；测试不得改动真实桌面文件（用 scratch 副本/临时目录；模拟拖放不落盘或用副本）。

### 13.10 2026-12-19 已确认待实现：Alt 排序磁吸顺滑化（仅记录，不实现）

- 用户确认：现吸附生硬、没有中间态；方案见 `SPEC-FILE-MANAGER.md` §34（连续跟手底 + 磁吸混合/滞回 + 弹簧阻尼跟随 + 松手收尾动画；仅 Alt 排序，文件拖动仍 1:1 跟手）。
- 本项只记录，用户明确「别实现，写进文档」。

## 14. 2026-12-19 第十四轮实现记录（桌面相关）

- **Alt 排序磁吸顺滑化（§13.10，已落地）**：`DesktopLayer.qml` 新增连续 raw 坐标、滞回网格目标槽（40ms dwell）、`smoothstep` 磁吸混合、弹簧阻尼视觉跟随与松手收尾动画；多选块保持同一视觉位移增量；`autoArrange=true` 禁用；`reducedMotion` 无动画；默认文件拖动仍 1:1 跟手。
- **拖放动作浮层（§35，已落地）**：新增顶层无激活 `DragOverlay.qml` 窗口（`dragOverlayWindow`），在桌面/文件窗口自身拖动与外部 OLE 拖放进出 Tender 时跟随光标显示「移到/复制到/创建快捷方式/回收站」动作 pill；`ShellController` 每 16ms 置顶跟随、不抢焦点；`DesktopLayer`/`FileWindow` 的 DropArea 与卡片更新/结束/取消提示。
- **桌面「在终端中打开」**：改为打开独立窗口式嵌入终端 `TerminalWindow.qml`（ConPTY，支持拖动/8 向缩放/最大化/最小化/Win+方向键贴半屏/还原动画）；`RunWindow` 输入 `cmd`/`powershell` 同样打开该窗口；详见 `SPEC-FILE-MANAGER.md` §36。
- **启动/打开置顶**：`DesktopIconService::activate/openInExplorer/runAsAdminOnce` 接 `WindowRaise`（启动后跟踪新窗口并可靠置前）。详见 `SPEC-FILE-MANAGER.md` §36。
- 验证：ctest core 78 passed + tokens；dist 已部署（SHA256 `aab351ad7a0d65332602557e7be37385791a9abba1eabc632fe96d94cdb02eb4`），终端探针/输入与窗口截图通过。

## 15. 2026-12-19 用户追加待办（桌面相关；仅记录，未实现）

- **桌面自身移动浮层（小补）**：用户原话「桌面目前还缺少移动的浮层，小补一下」。当前桌面 `files` 拖动仅在层内 `dragHint`（z:850，空白桌面 move 无文案，且层在底部可能被窗口遮挡）显示；需统一接入顶层无激活跟随 `DragOverlay`，覆盖 move/copy/link/垃圾桶/多选/空白目标，更新与清理同 §14；详见 `SPEC-FILE-MANAGER.md` §38.1。
- **Alt 排序微调**：用户原话「Alt 排序：不要预选框（即吸附位置），且移动速度加快（我指的是被拖动的图标）」。删除 `DesktopLayer.qml` 的 `reorderIndicator` 目标槽高亮框；保留磁吸/滞回/让位/落盘逻辑，提高弹簧跟随速度（当前 k=260/c=28 → 目标跨格响应约 60–90ms）、多选块同步提速、松手收尾略缩短、`reducedMotion` 立即；详见 `SPEC-FILE-MANAGER.md` §38.2。
- 另：cmd 接管 powershell/控制台/终端/WSL 与 Win+R `omp` 打开 Tender 窗口终端，见 `SPEC-FILE-MANAGER.md` §37。

## 16. 2026-12-19 用户新反馈（桌面菜单与快捷方式角标；仅记录，未实现）

> 用户原话：「马上停止手头工作，以下内容记入handoff和spec：菜单穿透到任务栏底下了，请重新locate菜单」「快捷方式在图标左下角标识快捷方式图标」。截图：`pasted-image-8822eb8b29b4cffa.png`（桌面右键菜单底部「显示更多选项」被底部任务栏覆盖/菜单穿到任务栏下方）。

1. **桌面右键菜单被任务栏遮挡（重新定位菜单）**
   - 现象：桌面背景下在靠近屏幕底部的位置右键，上下文菜单（`DesktopLayer` 内 `contextOverlay`/`FileMenu`）向下超出桌面可见区域，底部条目「显示更多选项」穿透/被底部任务栏覆盖（任务栏文字与菜单重叠）。
   - 根因线索：`DesktopLayer` 是位于所有普通窗口之下（z-order 不变量）的底层窗口，其内部弹出的 `FileMenu` 也在底层；堆叠在桌面层之上的任务栏窗口会盖住菜单超出桌面区的部分；且 `showContextMenu(x, y)` / `FileMenu` 按鼠标点定位，未按桌面可用区域（`availableGeometry` / 任务栏上沿）做垂直翻转或夹紧。
   - 要求：重新定位桌面右键菜单——按桌面**可用区域**（任务栏上沿之上、屏幕左右/上边距内）定位并夹紧；下方空间不足时向上翻转（菜单底边不越过任务栏），必要时限制最大高度/滚动；菜单显示期间不能被任务栏遮挡（可选：菜单改由顶层无激活弹层承载或提升宿主层级但不得破坏 §13.1 桌面层 z-order 不变量）；同样适用于二级子菜单（「显示更多选项」）。文件窗口右键菜单不受影响。
2. **快捷方式图标左下角角标**
   - 现象/需求：快捷方式（`.lnk`）在图标左下角显示快捷方式角标（小箭头 overlay），而不是只有原图标/无标识。
   - 范围：桌面图标卡（`DesktopIconCard`）与文件窗口卡片（`FileCard`）中 `.lnk` 项；角标位于图标（48px 区域）左下角，带底色/描边以保证在深浅壁纸与主题下可读；桌面名称白色样式不变；`isDirShortcut`（文件夹快捷方式）也属于快捷方式应加角标；不影响真实 Shell 图标/缩略图显示。缓存 key 不需变更（角标为 QML 叠加绘制）。

## 17. 2026-12-19 第十五轮实现记录（桌面翻页 + §15/§16）

- **桌面翻页（§12，已落地）**：`desktop-icons.json` v2（`version:2`、顶层 `pageCount/currentPage`、`items[].page`，兼容旧 `paging` 子对象）；`DesktopIconService` 多页 `computeLayout`（当前页优先/容量分页/autoArrange 逐页）、`setCurrentPage/nextPage/prevPage/ensureAdjacentPage/cancelTemporaryPage`、临时新页（append/prepend）与 `commitLayout` 空页归一化；`Settings.desktopIconsPagingEnabled`（默认 false）、`HotkeyState` Win+PgUp/PgDn 与桌面激活态 Win+1..9、`ShellController` 接线与 `--desktop-page <n>` CLI；`DesktopLayer.qml` 连续 `pageOffset` 轨道（380ms Bezier、松手/提交压缩时禁用动画防抖）、边缘 150ms 悬浮翻页按钮、瞬态圆点胶囊（1.5s 淡出/可点击）、Win+滚轮、拖动 600ms 边缘 dwell + 自动建页、跨页提交与取消回滚、页面 ±1.5 懒渲染；`--desktop-probe` 输出 `pagingEnabled/pageCount/currentPage/items[].page`；`SettingsPage` 实验性开关。
- **§15**：桌面 files 拖动统一接入顶层 `DragOverlay`（`refreshFileDrag` → `App.updateExternalDragHint`，`endDrag` 清理；移除层内 `dragHint`）；删除 `reorderIndicator` 预选框；Alt 排序弹簧 k=520/c=42，收尾 90ms。
- **§16**：`ShellController::desktopSafeBottom()` 计算任务栏上沿，`FileMenu`/`FileSubMenu` 增加 `bottomInset` 并夹紧主/子菜单（下方不足自动上翻）；`DesktopIconCard`/`FileCard` 增加 `.lnk` 左下角箭头角标（`FileWindow` delegate 补 `extension` 角色与 `path` 判定）。
- 验证：ctest 78 passed + tokens（新增 paging 布局/持久化断言）；dist-smoke scratch 截图（普通桌面、page 2、快捷方式角标、文件窗口）、底部右键菜单夹紧在任务栏上方、`--desktop-probe` pageCount=2/currentPage=0 且 page1 项正确。

## 18. 2026-12-19 第十六轮用户反馈（仅记录，不实现；待办）

> 用户原话：「翻页的win+滚轮策略，在滚轮滚动后win应被消费，现在是松开win弹出启动」。本轮只写文档，不改代码、不构建、不部署、不提交。

### 18.1 Win+滚轮后松开 Win 弹出启动（bug，根因已定位）

- **现象**：开启桌面翻页后，`Win+滚轮` 翻页成功，但随后松开 Win 键会弹出 Tender 启动屏（等同单击 Win）。
- **根因**：
  - `Win+滚轮` 当前在 `DesktopLayer.qml` 的 `WheelHandler`（`pageWheel`）里用 `event.modifiers & Qt.MetaModifier` / `App.winKeyDown()` 判断并调用 `win.flipPage()`，**没有通知键盘钩子的状态机**「这次 Win 被组合键用掉了」。
  - `HotkeyState::onKey` 仅在键盘组合命中时设置 `m_winCombo = true`（如 Win+PgUp/PgDn、Win+1..9、Win+Tab 等）；QML 消费滚轮不会改它。
  - Win 键抬起时 `HotkeyState.cpp:148-168` 判断 `if (!m_winCombo)` → 若 `m_startEnabled` 则发出 action `"start"`（`HotkeyHook` → `startTapped` → 打开启动屏）；且 Win key-up 已被吞，系统不会收到，只弹 Tender 启动屏。
- **修复方向（待实现，二选一，优先 1）**：
  1. 把 `Win+滚轮` 迁入低级鼠标钩子 `WH_MOUSE_LL`（与 `WH_KEYBOARD_LL` 同线程/同状态机或共享 atomic 状态）：在 `m_winDown` 且光标命中桌面层/桌面激活时吞 `WM_MOUSEWHEEL`，**同时置 `m_winCombo = true`** 并发出 `desktopPageNext/Prev`（动画中合并/忽略）；Win-up 因 `m_winCombo` 被吞且不触发 `start`。需覆盖桌面层窗口可滚动区域与边缘，非桌面/非激活时放行普通滚轮；注意 `m_winDown` 的线程安全与 `injected` 过滤。
  2. 保留 QML `WheelHandler`，但消费到 Win+wheel 时调用 `ShellController`/`HotkeyHook` 新增的 `markWinComboConsumed()`（线程安全置 `HotkeyState::m_winCombo=true`），确保早于 Win key-up；并在翻页被消费（即使已在边界/动画中）也标记，面板不弹启动屏。
- **验收**：开启翻页，桌面激活时 `Win+滚轮上/下` 翻页后松开 Win 不弹启动屏；连续多档/翻到边界/动画中滚轮也不弹启动屏；不按滚轮单击 Win 仍正常弹启动屏；`Win+PgDn/PgUp`、`Win+1..9` 不回归；普通滚轮（无 Win）在其它窗口正常滚动；`--hook-probe`/真机实测。

### 18.2 设置页文案清理（桌面相关，用户截图）

- `qml/pages/SettingsPage.qml:537` 去掉「实验性：」前缀并简化翻页开关标签：现为 `实验性：桌面翻页（Win+PgUp/PgDn、Win+1..9、Win+滚轮、边缘按钮与跨页拖动）` → 去掉「实验性：」以及括号内长串快捷键/说明（如仅留「桌面翻页」/简短说明；具体文案待实现时统一）。
- `qml/pages/SettingsPage.qml:581` 删除整段长说明：`桌面快捷方式/程序显示真实图标，图片与视频显示缩略图，其余保持自绘 FileGlyph；拖动默认移动文件（Alt+拖动为排序），拖到底部垃圾桶直接移入回收站；悬停显示名称与大小，右键菜单收进「显示更多选项」。退出 Tender 或用 --restore-desktop 会恢复原生桌面。不改 HKLM、不需要管理员、不注入任何进程。`
- 其它设置页括号文案清理（同属本轮用户截图）：`开机自启（写入 HKCU Run）` 去掉「（写入 HKCU Run）」；`Win+T 打开 Tender 任务管理器（Ctrl+Shift+Esc 留给系统）` 去掉括号；`使用替代任务栏（隐藏 Windows 原生任务栏）` 去掉括号；`接管文件夹打开（HKCU 文件夹动词）` 去掉括号；相关说明句一并简化（详见 `SPEC-FILE-MANAGER.md` §39.3）。
- 桌面翻页功能本身保留，实验性开关语义不变（默认仍 false），仅改展示文案。

## 19. 2026-12-19 第二十轮实现记录（桌面相关）

- **§18.1 Win+滚轮消费 Win**：`DesktopLayer.qml` `pageWheel` 在命中 Win+滚轮并消费时调用 `App.markWinComboConsumed()` → `HotkeyHook::markWinComboConsumed()` → `HotkeyState::markWinCombo()`（若 Win 处于按下则置 `m_winCombo`）；Win-up 不再发 `start`；不按滚轮的 Win 单击仍打开启动屏。单测 `hotkeyWinComboConsumedByWheel`。
- **§18.2 设置页文案**：`SettingsPage.qml` 翻页开关标签简化为「桌面翻页」、删除桌面长说明段，其余括号/长说明清理见 `SPEC-FILE-MANAGER.md` §40。
- **开始按钮（§39.1-3）**：`TenderGlyph.qml` `drawWin` 重设计为 T/竹蜻蜓（静止 T 字横杆 + 竖柄，悬停/启动双叶旋转摆动 + 光环/影子，激活轴心强调色，`reducedMotion` 静帧）；`Taskbar.qml` 开始按钮补无障碍名称/角色，保留悬停胶囊与命中区。
- **QQ 悬停左上角闪窗（§39.6）**：`Taskbar.qml` `tipWindow` 改为 C++ `showTooltipAt` 先 `setGeometry` 后 `show`（初始位置 `-10000`），增加 hover item 有效性/坐标范围守卫、窗口列表结构变化 `hideTip()`、`Qt.callLater(refreshTip)` 重锚、hover 移动更新锚点；`NotificationToast.qml` 初始位置移出屏外（详见 `SPEC-FILE-MANAGER.md` §40）。
- **终端功能整体移除（2026-12-19）**：按用户要求删除内嵌终端、Win+R 终端路由、系统默认终端 handoff 与设置页终端段（详见 `SPEC-FILE-MANAGER.md` §40.2）。

## 20. 2026-12-20 用户纠正与新增待办（**已于第二十四轮实现，见 §21**；以下保留当时查证记录）

> 本节对应 `docs/SPEC-FILE-MANAGER.md` §44.3；第二十四轮已实现并验证，详见 `docs/SPEC-FILE-MANAGER.md` §45.3 与下方 §21。

### 20.1 桌面目录快捷方式应接受文件直接拖入

- **截图**：`C:\Users\37549\Pictures\Screenshots\屏幕截图 2026-12-20 012324.png`（把 `wallPaper.jpg` 拖向桌面上的目录快捷方式「屏幕截图」，出现「→ 移动」提示）。
- **要求**：桌面目录快捷方式（`.lnk` 指向目录，`isDirShortcut=true`）应作为文件夹拖放落点：拖动文件经过时高亮并显示 `→ 移到 <名称>` / 复制 / 创建快捷方式提示；松手后默认移动、Ctrl=复制、Alt=创建快捷方式到该快捷方式解析出的目标目录；保持自身/子孙守卫；目标不是目录的普通快捷方式/文件不接收 drop。
- **现状（代码已查证）**：
  - `DesktopIconService::Item::isDirShortcut` 已由 `FileManagerService` 的 `FileEntry::isDirShortcut` 填入（`.lnk` 目标含 `FILE_ATTRIBUTE_DIRECTORY`），但 QML 项模型 `m_itemsList` 与 `--desktop-probe` JSON **未输出** `isDirShortcut`（也没有解析后的目标目录字段）。
  - `qml/components/DesktopIconCard.qml` 的 `DropArea { enabled: root.isDir }` 对目录快捷方式为 false，直接拒绝 drop；delegate 也未绑定 `isDirShortcut`。
  - `qml/DesktopLayer.qml::findFolderTarget()` 只检查 `it.isDir`，`dragHintFor` / `dropHighlight` 因此不把目录快捷方式当文件夹目标。
  - `src/core/DesktopIconService.cpp::dropPaths()` 解析目标：`it->isDir ? it->key : it->dirPath`，目录快捷方式会错误落到其所在的桌面目录（`dirPath`）而非快捷方式目标目录。
- **修复方向（待用户点名）**：
  - `DesktopIconService` 在 `m_itemsList`（以及 `desktop-probe`）暴露 `isDirShortcut` 与解析后的目标目录（如 `shortcutTargetDir`，仅在目标目录存在且为目录时非空）；`DesktopIconCard` 增加 `isDirShortcut` 属性，`DropArea.enabled: root.isDir || root.isDirShortcut`；delegate 传入该属性。
  - `DesktopLayer.findFolderTarget()` / 拖拽高亮 / 提示把目录快捷方式视作文件夹目标（高亮、名称提示同上）。
  - `DesktopIconService::dropPaths()` 对 `isDirShortcut` 使用 `winutil::resolveShortcutTarget(it->key)` 并校验目标属性为目录作为 `dest`，其余 move/copy/link/自身子孙守卫逻辑复用；解析失败则回退当前行为或忽略。
  - 涉及文件：`src/core/DesktopIconService.cpp/.h`、`qml/DesktopLayer.qml`、`qml/components/DesktopIconCard.qml`。

## 21. 2026-12-20 第二十四轮实现记录（§20.1 桌面目录快捷方式拖入，已落地）

- `src/core/DesktopIconService.{h,cpp}`：`Item::shortcutTargetDir`；`resolvedDirShortcutTarget()` 解析 `.lnk/.url` 目标并校验目录；`refresh()` 填入并在目标失效时清除 `isDirShortcut`；`m_itemsList` 与 `--desktop-probe` JSON 暴露 `isDirShortcut/shortcutTargetDir`（signature 同步）；`dropPaths()` 对 `isDirShortcut` 解析目标目录为 `dest`，目标失效直接忽略（不回退桌面），保留 copy/link/move 与自身/子孙守卫；构造函数新增可选 `desktopDirsOverride` 供 scratch 单测。
- `qml/components/DesktopIconCard.qml`：`isDirShortcut` 属性，`DropArea.enabled: isDir || isDirShortcut`。
- `qml/DesktopLayer.qml`：`findFolderTarget()` 接受 `isDirShortcut`；delegate 传入 `isDirShortcut`（高亮、拖拽提示、松手落点与真实文件夹一致）。
- 验证：`--desktop-probe` 实测真实桌面 `屏幕截图.lnk` 输出 `isDirShortcut=true`、`shortcutTargetDir=C:\Users\37549\Pictures\Screenshots`；单测 `desktopDirShortcutDropTarget` 覆盖解析、item 暴露、move/copy/link 目标目录、同目录/子孙守卫、目标消失忽略与刷新降级；`ctest` core 79 passed + tokens 通过。部署 SHA256 `8f84f3f45dadf69d2998f7e50234b318c9df8044fa693cd15eddfc5a30fcff6a`。

## 22. 2026-12-20 第三十三轮（已实现）：首页/末页翻页越界回弹（橡皮筋）

> 用户原话：「能否在第一页和最后一页尝试上/下一页时，不像现在那样无响应，而是翻过一点再弹回来」。用户明确「将所有内容记入 handoff 和 spec，不实现」。

- **现状（代码查证）**：
  - `qml/DesktopLayer.qml::flipPage(dir)`：翻页入口统一走这里（边缘按钮 `onClicked`、`Win+滚轮` 的 `win.flipPage(dy < 0 ? 1 : -1)`、圆点/快捷键等），内部 `if (!pagingEnabled || dragMoved || !pageSettled) return`，再调 `Desktop.nextPage()` / `Desktop.prevPage()`；`DesktopIconService::nextPage/prevPage` 在首/末页做 clamp（不改变 `currentPage`），所以当前在首页点上一页 / 末页点下一页完全无视觉反馈。
  - 页面滑动由 `pageOffset`（实数，整数=静止页）驱动；`previewMap`/位置动画均基于它。边界按钮在首页/末页按 §12 隐藏（或不可用）。
  - §12 已定义翻页动画 ~380ms Expressive `curveMain`、`reducedMotion` 直跳、翻页中忽略额外触发。
- **期望行为（待实现）**：
  - 在首页尝试上一页 / 末页尝试下一页时（`flipPage(-1)` 在 `currentPage <= 0`，`flipPage(+1)` 在 `currentPage >= pageCount - 1`），不静默忽略：让页面整体（卡片层，背景壁纸不动）向该方向临时偏移一小段（例如 `pageOffset` 加一个约 ±0.06–0.10 页宽 / 固定 48–96px 的橡皮筋偏移），随后以短动画弹回整数 `currentPage`（如 ~180–260ms，可用 `curveMain` 或轻量冒泡曲线；`reducedMotion` 直接无动画/1ms）。
  - 不改变 `currentPage`、不写 `desktop-icons.json`、不创建/删除页、不触发空页清理；回弹中忽略新的翻页触发（或合并），不能与真正翻页动画叠加跳帧。
  - 适用于用户可见的所有「上一页/下一页」入口：滚轮翻页、快捷键、边缘/圆点入口（边缘按钮本身在边界可能隐藏，但快捷键/滚轮必须触发回弹）；拖动中/菜单/重命名等禁止翻页的状态保持现有规则不触发。
  - 视觉口径：与 §12.3「页之间连在一起」一致，只移动 `DesktopLayer` 的卡片/图标层，壁纸不动；不要出现空白页或页指示圆点误报新页。
- **实现（第三十三轮）**：
  - `qml/DesktopLayer.qml` 新增 `pageOverscroll`（视觉附加偏移，`visualPageOffset = pageOffset + pageOverscroll`，卡片 x 位置改用它），`pageBouncing` 期间 `pageSettled` 为 false，阻止新的翻页/跳页/拖拽触发。
  - `flipPage(dir)` 在 `nextPage/prevPage` 未改变 `currentPage` 且处于首/末边界时调用 `bouncePage(dir)`：`pageBouncePixels = clamp(width * 0.08, 48, 96)`，`SequentialAnimation` 先 60ms 推出再 200ms `OutCubic` 弹回 0（`reducedMotion` 两段各 1ms），完成后清 `pageOverscroll/pageBounceDir/pageBouncing`；不改变 `currentPage`、不写 JSON、不显示页指示器。
  - `flipPage` 统一拦截 `menuOpen` 与 `renamePath.length > 0`；`ShellController::desktopPageNext/Prev`（Win+PageUp/PageDown 快捷键）改为 `QMetaObject::invokeMethod(m_desktopWindow, "flipPage", ...)`，失败才回落直接调 Service；滚轮、边缘按钮、圆点入口原本就走 `flipPage/jumpToPage`。
  - `onCurrentPageChanged` / `onPagingEnabledChanged` 停止回弹并清零 `pageOverscroll`。
- 状态（第三十三轮）：**已实现、已构建、已部署**（详见 handoff）。
