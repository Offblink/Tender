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
