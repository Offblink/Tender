# Tender 文件管理器 / 资源管理器入口接管 · SPEC

- 状态：已定稿（2026-12-18，四个方向由用户拍板）
- 范围：自绘 QML 文件窗口 + 入口重定向 + 窗口内右键菜单 + 框选
- 硬前提：**零 HKLM、零管理员、零注入、不改系统文件；Windows 更新与 Tender 更新后不失效**
- 风格：沿用当前仓库的 **M3 Expressive** 深浅主题与 `qml/components`，不是旧 `docs/SPEC.md` 的 Metro 直角规范（那份已过期，勿引用其 token/圆角规则）

---

## 0. 已拍板决定（不要重新讨论）

| 决定 | 取值 | 后果 |
|---|---|---|
| 文件视图 | **自绘 QML 列表** | 右键菜单要枚举 `IContextMenu`，框选要自己写状态机 |
| 接管边界 | **入口重定向** | Win+E、HKCU 文件夹动词、`CabinetWClass` 窗口 watcher → Tender 窗口；explorer 继续后台跑，不碰桌面/托盘/COM 文件操作 |
| 原生 Explorer 菜单 | **不加任何项** | 不写新的 HKCU 经典动词、不做稀疏 MSIX；所有菜单只在 Tender 自己窗口里。既有 Unlock 原生右键开关保持开启、不纳入本次改动（见下） |
| Unlock | **常驻、不设开关** | 自绘右键菜单恒有「解锁文件…」项（不读 `unlock.contextMenu`）；目标被占用或文件操作因占用失败时，自动弹出既有 `UnlockWindow`（显示占用方与强制操作） |
| 回收站 | **特殊文件夹，纳入接管** | 回收站是特殊资源管理器窗口：侧栏/面包屑/地址栏都进 Tender 自己的回收站视图（列举、还原、清空在 Tender 内做）；watcher 遇到 `CabinetWClass` 的回收站命名空间也重定向进 Tender，不放给 Explorer |
| Tender 更新形态 | **exe 固定路径原地覆盖** | 固定安装位 `%LOCALAPPDATA%\Programs\Tender\Tender.exe`；配置/备份在 `%APPDATA%\Tender`；路径变化时启动 reconcile 自愈 |

---

## 1. 目标与非目标

### 1.1 目标

1. **Win+E / 双击文件夹 / 其它程序打开文件夹** → 进 Tender 自己的文件窗口（`--open-folder`），不再弹 Explorer。
2. Tender 文件窗口：地址栏/面包屑、侧栏、详细信息列表（列：名称/修改日期/类型/大小）、键盘操作、文件操作（打开/复制/剪切/粘贴/删除/重命名/新建文件夹/属性/复制路径/用资源管理器打开）。
3. 窗口内右键菜单：Tender 自己的顶项 + 运行时从 Shell `IContextMenu` 枚举的全部系统/第三方动词（不自维护动词清单）。「解锁文件…」是常驻顶项，不是可选项；目标被占用/操作因占用失败时自动弹出 `UnlockWindow`。
4. 框选（marquee）：空白处按住拖动矩形选多项，带自动滚动、修饰键、Esc 取消，不与文件拖出（OLE）抢左键。
5. 回收站作为特殊文件夹纳入接管：Tender 内列出回收站内容（名称/原位置/删除日期/大小/类型），支持还原、清空回收站与永久删除（shell 动词）；默认地址 `shell:RecycleBinFolder`，不跳回 Explorer。
6. 以上全部机制在 **Windows 功能更新/Cumulative Update** 与 **Tender 原地更新** 后保持有效；被重置时自动修复并有降级路径。

### 1.2 非目标

- 替换 `explorer.exe` / Winlogon Shell / IFEO / 注入 explorer / 修改系统文件。
- 往 Windows 原生 Explorer 菜单加项（经典或 Win11 一级）。
- 接管桌面图标与其它虚拟文件夹（此电脑/控制面板/网络）的完整导航（v1 watcher 遇到非回收站虚拟路径放行给 Explorer）；**回收站除外**，必须由 Tender 自己显示。
- 自带文件操作进度/冲突 UI（沿用 `IFileOperation` 的系统进度/冲突对话框，删除确认用 Tender 自己的 Dialog）。
- 多标签页、双栏、预览窗格、内置递归搜索（递归搜索留给 Everything 集成，后续里程碑）。
- 多屏文件窗口、多选跨文件夹。

---

## 2. 更新免疫契约（贯穿所有里程碑）

### 2.1 允许写入的系统状态（白名单）

| 位置 | 用途 | 条件 |
|---|---|---|
| `HKCU\Software\Classes\Folder\shell\open\command` | 文件夹默认打开重定向（含 `DelegateExecute` 遮蔽，见 §6.1） | 仅 `fileManager.folderHandler=true` |
| `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` | 自启（既有） | 仅 `autostart=true` |
| `HKCU\Software\Classes\{*,Directory,lnkfile}\shell\Unlock...` | 既有 Unlock 功能，**本次不动** | 既有 `unlock.contextMenu` |

除此之外**不写任何注册表/系统目录**。键盘钩子、`SetWinEventHook`、窗口、文件列表全部是运行期状态。

### 2.2 路径与数据

- exe 固定路径：`%LOCALAPPDATA%\Programs\Tender\Tender.exe`（安装/更新脚本原地覆盖；开发期 `dist\` 可继续用，reconcile 按实际 `QCoreApplication::applicationFilePath()` 写入）。
- 配置：`%APPDATA%\Tender\config.ini`（QSettings）。
- 备份：`%APPDATA%\Tender\folder-association.json`（见 §6.2）。
- 所有状态键带版本；不把任何数据放进安装目录（更新覆盖不丢）。

### 2.3 Reconcile（自愈）规则

`FolderAssociation::reconcile()` 纯逻辑 + 可注入注册表读写接口（可单测），触发时机：

1. 启动完成、窗口初始化后；
2. 设置页切换 `fileManager.folderHandler` / `fileManager.redirectWindows` 时；
3. 检测到 `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\CurrentBuild` 与 config 里 `env.lastBuild` 不同（功能更新后）→ 全量校验一次；
4. 每 10 分钟轻量校验（只读合并视图 `HKCR\Folder\shell\open\command` 是否指向当前 exe；不一致才重写）。

行为：

- `folderHandler=true`：校验/重写 HKCU 键，命令必须指向当前 `applicationFilePath()`，缺 `DelegateExecute` 遮蔽则补，写完 `SHChangeNotify(SHCNE_ASSOCCHANGED)`；状态写 `fileManager.assocStatus`（`ok` / `repaired` / `disabled` / `failed`）供设置页显示。
- `folderHandler=false`：把我们写过的键按备份删回原样（只删属于 Tender 的值/键，不动用户原有其他动词）；`SHChangeNotify`。
- 幂等：重复执行不产生额外改动、不覆盖我们的备份快照（首次写入前才快照）。
- 降级：任何一步失败只记状态，不阻塞 Tender 启动，不弹模态框。

### 2.4 崩溃/异常兜底

- `--open-folder` 窗口加载失败或路径解析失败 → `ShellExecuteExW("explorer.exe", "/select,\"<path>\"")` 回落原生，退出码 3（不把用户卡在“点了没反应”）。
- watcher 重定向时：先隐藏 Explorer 窗口 → 等 Tender 文件窗口确认可见（≤1000ms）→ 才 `WM_CLOSE` Explorer；超时则把 Explorer 窗口 `SW_SHOW` 还原，并记日志/状态 `fallback`。
- watcher 和 HKCU 动词都可单独关闭（设置页开关）；两者都关时行为与原版 Windows 完全一致。
- `Tender.exe --restore-folder-association` 无条件还原并退出（对齐 `--restore-taskbar` 语义）。

---

## 3. 架构与落点

### 3.1 新增 C++

| 文件 | 职责 |
|---|---|
| `src/core/FileManagerService.{h,cpp}` | 导航（path/历史/刷新/错误）、模型持有、选择集、文件操作（打开/剪贴板/粘贴/删除/重命名/新建/属性）、回收站特殊视图（枚举/还原/清空）、QML 上下文属性名 `File` |
| `src/core/FileListModel.{h,cpp}` | `QAbstractListModel`，角色：`path/name/isDir/size/sizeText/modified/modifiedText/typeName/iconKey/selected/hidden/extension`；首次详情列 + 网格复用 |
| `src/core/FolderAssociation.{h,cpp}` | HKCU 读写/备份/还原/reconcile/合并视图校验；全纯函数 + 注入 `IRegistry` 接口；不被 QML 直接调用（经 `Settings`/`ShellController`） |
| `src/core/FileShellWatcher.{h,cpp}` | `SetWinEventHook` + `CabinetWClass` 识别、路径解析（`IShellWindows`/`IShellBrowser`/`IFolderView`）、回收站命名空间 (`::{645FF040-5081-101B-9F08-00AA002F954E}`) 识别并重定向到 Tender 回收站视图、抑制表、防抖、超时回滚、probe 日志 |
| `src/core/FileContextMenuClient.{h,cpp}` | 父进程侧：`QProcess` 管菜单 helper，JSON Lines 协议（`create/invoke/native/quit`），崩溃/超时收尾 |
| `src/core/ContextMenuHost.cpp`（同一 exe，`--context-menu-host` 模式） | **子进程**：STA COM，`IShellFolder::GetUIObjectOf` / `CreateViewObject` → `IContextMenu(2/3)` 枚举树；`InvokeCommand`；原生 `TrackPopupMenuEx` 回退 |

**为什么菜单要子进程**：第三方 shell 扩展（7-Zip/Git/云盘/杀软）会在进程内加载，坏扩展能把 Tender 主进程带崩（Tender 同时还是任务栏/应用锁，不能死）。helper 只影响一次菜单弹出。协议细节：

```jsonl
parent → host: {"cmd":"create","paths":["C:\\a\\x.txt",...],"backdrop":false}
host  → parent: {"ok":true,"session":"s1","menu":[{"id":100,"label":"打开","enabled":true,"default":true,"submenu":[]},...]}
parent → host: {"cmd":"invoke","session":"s1","id":100}
parent → host: {"cmd":"native","session":"s1","x":640,"y":420}   // 回退原生菜单（物理屏幕坐标）
parent → host: {"cmd":"quit"}
```

- `paths` 为空表示当前目录背景菜单；多选传多条。
- 菜单树只读一次；`invoke` 用 `CMINVOKECOMMANDINFOEX`：`lpVerbW=MAKEINTRESOURCEW(id - idCmdFirst)`、`fMask=CMIC_MASK_UNICODE|CMIC_MASK_ASYNCOK`、`nShow=SW_SHOWNORMAL`。
- 子菜单展开需要 `IContextMenu3::HandleMenuMsg2(WM_INITMENUPOPUP)`；`MF_OWNERDRAW` 或枚举异常 → 自动降级为 `native`。
- host 空闲 15s 自退；父进程在菜单关闭后发 `quit`；host 崩溃 → 菜单关闭，不影响 Tender。

### 3.2 改动现有 C++

| 文件 | 改动 |
|---|---|
| `src/shell/HotkeyState.{h,cpp}` | 新常量 `KeyE=0x45`、`m_explorerKeyDown`、`setEnabled(..., bool explorerEnabled = false)`；仅吞纯 `Win+E`（`m_winDown && !m_altDown && !m_ctrlDown && !m_shiftDown && vk==KeyE`），key-up 只吞不放；其它 Win+E 修饰组合放行 |
| `src/shell/HotkeyHook.{h,cpp}` | 新信号 `explorerTapped()`；`updateEnabled()` 传 `settings->hotkeyExplorer()`；`dispatchAction("explorer")` |
| `src/core/Settings.{h,cpp}` | 新键见 §5；`hotkey.explorer` 默认 `win+e`；`fileManager.*` 默认安全值（folderHandler/redirectWindows 默认 `false`，用户开过一次后持久化） |
| `src/shell/ShellController.{h,cpp}` | 持有 `FileManagerService*`、`FileShellWatcher*`、`FileContextMenuClient*`；`m_fileWindow`（`findWindow("fileWindow")`）；`Q_INVOKABLE void openFileWindow(path = "", select = "")`、`closeFileWindow()`；`handleSecondInstance` 新命令 `open-folder:<path>`；锁定/退出/切换页面时隐藏/收尾；把窗口 HWND 注册进 `WindowTracker`（见下） |
| `src/core/WindowTracker.{h,cpp}` | 新 `registerOwnWindow(HWND, title, iconKey)` / `unregisterOwnWindow(HWND)`：**只**把 FileWindow 放进 Tender 任务栏/切换器候选（`isCandidateWindow` 放行被登记的自有窗口）；其它 Tender 自有窗口继续排除 |
| `src/core/Settings` 的 UI 映射 | `ShellController` 暴露 `Q_PROPERTY`：`hotkeyExplorerEnabled`、`folderHandlerEnabled`、`redirectWindowsEnabled`、`assocStatus` 与 `Q_INVOKABLE setFolderHandlerEnabled/setRedirectWindowsEnabled/reapplyFolderAssociation/restoreFolderAssociation` |
| `src/main.cpp` | 注册 QML context：`File`（FileManagerService）、`FileMenu`（FileContextMenuClient）；`loadFromModule` 列表加 `FileWindow`；新 CLI 选项（§7）；`initWindows`/`shutdown`/锁定时窗口列表加 `m_fileWindow`；`--context-menu-host` 在创建 QApplication 前分流到 host 入口（隐藏控制台：`FreeConsole` 或用 GUI 子系统 + stderr 丢弃） |
| `CMakeLists.txt` | 新源文件与 `tests` 目标 |

### 3.3 新增/改动 QML

| 文件 | 内容 |
|---|---|
| `qml/FileWindow.qml` | `objectName: "fileWindow"`，`Qt.Window \| Qt.FramelessWindowHint`（**非** `Qt.Tool`、非置顶），1120×720 默认、min 720×480，geometry 持久化；M3 Expressive 自绘标题栏（拖动 `startSystemMove()`、最小化/最大化/关闭、`startSystemResize()` 边角热区） |
| `qml/components/FileBreadcrumb.qml` | 面包屑 + 可编辑地址（`Ctrl+L`），支持 `%ENV%` 展开、盘符、UNC、`shell:` 只做提示不接管 |
| `qml/components/FileMenu.qml` | M3 自绘菜单（支持子菜单、分隔线、勾选/单选、禁用、默认项加粗、键盘上下/Enter/Esc/右键关闭） |
| `qml/components/FileMarqueeLayer.qml`（或内联） | 选框 overlay、命中测试、自动滚动、Esc 恢复（§4.3） |
| `qml/pages/SettingsPage.qml` | 新「文件管理器（接管资源管理器）」区：三个开关 + 状态行（正常/已自动修复/已还原/失败）+ 两个按钮（重新应用 / 恢复为 Windows 资源管理器，`Dialog.qml` 二次确认） |

### 3.4 集成落点

- 图标：走既有 `IconStore`/`icon` image provider，key 有界：`file:folder`、`file:drive`、`file:ext:.png`、`file:special:<type>`；不按全路径缓存。
- 剪贴板：`OleSetClipboard` 写 `CF_HDROP` + `Preferred DropEffect`（与 Explorer/其他程序互通）；粘贴读 `CF_HDROP`；剪切态用 `Preferred DropEffect=DROPEFFECT_MOVE`。
- 详情面板/确认框：复用 `Dialog.qml`、`Button.qml`、`InputField.qml`、`ScrollBar.qml`、`TenderGlyph.qml`、`SearchBox.qml`。
- `Unlock` 集成（**常驻、不是可选项**）：
  - Tender 自绘右键菜单（条目与背景菜单）恒有「解锁文件…」项，**不读取** `unlock.contextMenu`；既有原生 Explorer 右键开关保持开启、不关不删（那是 Unlock 自己的开关，与 Tender 菜单无关）。
  - 点击 / 或文件操作因占用失败触发：调用既有 `ShellController::openUnlockForPath(path, hint)` 弹出 `UnlockWindow.qml`（内部 `UnlockService::scan` 列出占用进程，支持强制删除/移动/重命名，不重复实现）；`hint` 来自触发操作（delete / rename / move，菜单直接打开时为空）。
  - 占用判定：`ERROR_SHARING_VIOLATION (32)` / `ERROR_LOCK_VIOLATION (33)` / 删除/重命名/移动返回 `ERROR_ACCESS_DENIED (5)` 时，调用 `UnlockService::scanSync` 或既有扫描确认有占用方后自动弹窗；未占用只内联报错，不弹窗。
- 回收站视图：内部地址 `shell:RecycleBinFolder`；`FileManagerService` 用 `SHGetKnownFolderItem(FOLDERID_RecycleBinFolder)` 枚举，条目显示原名称/原位置/删除日期/大小/类型；操作走 shell 动词（还原、删除=永久删除、清空回收站）；文件窗口菜单/快捷键在回收站视图禁用「回收站删除」语义改为永久删除确认。
- `App.openPage`/页面路由不动；FileWindow 是独立窗口，不是 `PageWindow` 的页。

---

## 4. 行为规格

### 4.1 入口重定向

**A. Win+E（M0，零系统状态）**
- 纯 `Win+E` 在 LL 钩子吞掉并 `explorerTapped()` → 打开/聚焦 FileWindow（已有则聚焦并导航到 `fileManager.lastPath` 或桌面/此电脑）。
- `Win+Shift+E` 等修饰组合仍走系统（原行为）。
- 设置 `hotkey.explorer=off` 恢复原生。

**B. HKCU 文件夹动词（M4）**
- 开启 `fileManager.folderHandler` 后写 HKCU（键位与 `DelegateExecute` 处理见 §6.1），命令 `"<exe>" --open-folder "%1"`。
- 覆盖入口：双击文件夹、`Win+R` 输入文件夹、`ShellExecute("open", dir)`、`ShellExecute(NULL, dir)`。
- 恢复：`--restore-folder-association` 或设置页「恢复为 Windows 资源管理器」→ 按备份还原 + `SHChangeNotify`。
- 注意：不覆盖 `explorer.exe` 手动启动；不写 `Folder\shell\explore` 之类其它动词（除非 spike 证明必须，且纳入备份）。

**C. CabinetWClass watcher（M4）**
- `SetWinEventHook`：`EVENT_OBJECT_CREATE/SHOW`、`EVENT_SYSTEM_FOREGROUND`、`EVENT_OBJECT_NAMECHANGE`（覆盖 Explorer 复用已有窗口导航的情况）；回调只做判定与 `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`。
- 命中条件：可见、非 cloaked、类名 `CabinetWClass`（26H2 实测确认；`ExploreWClass` 一并兼容）、不是 Tender 进程。
- 取路径/选中项：`IShellWindows` 枚举匹配 HWND → `IServiceProvider`→`IShellBrowser`→`QueryActiveShellView`→`IFolderView`→`GetFolder`→`IShellItem`：先 `SIGDN_FILESYSPATH`，失败时取 `SIGDN_DESKTOPABSOLUTEPARSING`；若解析名以回收站 CLSID `::{645FF040-5081-101B-9F08-00AA002F954E}` 开头（或 `SIGDN_PARENTRELATIVEPARSING` 定位到回收站）→ 识别为回收站，重定向到 Tender 的 `shell:RecycleBinFolder` 视图（含选中项尽量保留）；其它虚拟文件夹（此电脑/控制面板/网络，无 FILESYSPATH 且不是回收站）→ 放行不拦，记 probe。
- 流程：防抖 120ms/窗口 → 隐藏 Explorer 窗口（`SW_HIDE`，避免闪）→ `openFileWindow(path, selectNames)` → 确认 FileWindow 可见后 `PostMessageW(hwnd, WM_CLOSE, 0, 0)`；任何一步失败/超时 1000ms → `ShowWindow(SW_SHOW)` 还原 Explorer 并记 `fallback`。
- 抑制：`m_suppressUntil` + 允许列表；Tender 自己的「用资源管理器打开」、文件对话框、用户设置关闭时不拦；watcher 自己产生的操作不再触发（防环）。
- 退出/关闭 `fileManager.redirectWindows` 时即卸钩子；无任何持久化状态。

**D. 逃生舱**
- 文件窗口菜单/Toolbar 恒有「用资源管理器打开」（`explorer.exe /select,"<path>"`，带抑制窗口登记，不在 watcher 里被立刻转回）。
- 设置页一键关闭两个接管开关并恢复关联。

### 4.2 文件窗口与文件操作

**布局（M3 Expressive，沿用现有主题 token 与 `App.accentColor/onAccentColor/darkTheme/reducedMotion`）**
- 标题栏：拖动移动、双击最大化、最小/最大/关闭；标题 `文件名 — Tender`。
- 工具栏：后退/前进/向上、`FileBreadcrumb`（地址栏：目录间用 `>` 隔开，每一段可独立点击跳转；`Ctrl+L` 或点空白可编辑路径）、刷新、搜索框（当前目录名过滤，300ms 防抖）、视图切换（详细信息/网格，P1）、溢出菜单（显示隐藏文件、用资源管理器打开、选项）。
- 排序：支持 **名称、类型、大小、修改时间、创建时间** 五个键；点列头切换键/升降序（列头显示 ▲/▼），持久化到 `fileManager.sortKey` / `fileManager.sortOrder`；目录始终排在文件前，同键值用自然序名称兜底（`QCollator` numeric）。
- 侧栏：
  - **快速访问**（用户固定/添加到收藏夹的目录 + 默认 桌面/下载/文档/图片；`fileManager.quickAccess` 持久化）；
  - 分隔线；
  - **经常访问**（`FileManagerService` 自动累计访问次数，取前 6 条，`fileManager.frequent` 持久化）；
  - 分隔线；
  - 此电脑与磁盘（含回收站条目），**回收站**进入 Tender 自己的回收站视图（内部地址 `shell:RecycleBinFolder`，不跳 Explorer）。
- 回收站视图：列头显示 名称/原位置/删除日期/大小/类型；空时显示「回收站为空」；右键走回收站条目/背景的 shell 动词（还原、删除=永久删除、属性、清空回收站）；M0 只读（双击调用 shell open/属性；M1 起「还原」走 shell 动词，不直接移动 `$R` 文件）。
- 主区：`ListView` 详细信息（名称/修改日期/创建日期/类型/大小，回收站视图为 名称/原位置/删除日期/类型/大小，目录始终排在前面）或网格（P1）。
- 状态栏：`N 项` · `已选 M 项` · 单选时大小/路径 tooltip。
- **双击**：双击目录进入该目录；双击文件用系统关联打开（`ShellExecuteExW`，多选时逐个打开）；与单击选区分开（间隔 `< QStyleHints::mouseDoubleClickInterval()`），不触发慢双击重命名。
- **慢双击重命名（Explorer 语义）**：先单击图标/条目（只选中）→ 停顿（> 双击间隔，默认 ~500ms，重命名窗口 ≤ 1.5s）→ 再单击同一项的名称文本区域 → 进入内联重命名（预选主文件名，不含扩展名；目录全名）；间隔过久或点到其它项/空白则只重置状态；位移 > 4px 取消重命名起拖；`F2` 始终可重命名。提交走 `IFileOperation::RenameItem`，占用失败自动弹 `UnlockWindow`（hint=rename）。
- **拖放（DnD）**：
  - 拖出：选中项上左键位移超过 4–6px 阈值 → OLE `IDataObject`（`CF_HDROP` + `Preferred DropEffect`）+ `DoDragDrop`，可拖到 Explorer/桌面/其它程序；同卷默认移动、跨卷复制由 Shell 处理。
  - 拖入：窗口实现 `IDropTarget`（`RegisterDragDrop`），接收 `CF_HDROP` + `Preferred DropEffect`；落点：目录行（移入/复制到该目录）、侧栏 快速访问/经常访问/盘符/回收站、面包屑路径段（拖到上级目录）、空白处=当前目录；同卷默认移动，跨卷复制，Ctrl 强制复制、Shift 强制移动；用 `IFileOperation::MoveItems/CopyItems`（系统进度/冲突 UI，`FOFX_SHOWELEVATIONPROMPT`），完成后刷新并选中落入项；禁止把目录移进自身/子孙目录；占用失败自动弹 `UnlockWindow`（hint=move）；拖到回收站条目=删除进回收站（`FOFX_RECYCLEONDELETE` + 确认）。
  - 内部拖拽：列表/网格拖动选中项到目录行/侧栏/面包屑/回收站；落点高亮（accent 描边）；与框选按“按下点是否命中 item”分流（item 上=点击/拖拽/慢双击，空白=框选）。
  - 拖拽期间不重建 delegate/模型；落点判定用内容坐标；高 DPI 坐标按物理/逻辑换算一致。
- 桌面图标层（接管桌面图标与拖动重排）见独立规格 `docs/SPEC-DESKTOP-ICONS.md`（D1–D4）。
- 空态/加载中/错误行（不可访问目录用 `Caption` + `red` token，不用模态框）。

**数据层**
- 枚举在 worker 线程（每线程 `CoInitializeEx(COINIT_APARTMENTTHREADED)`），`IShellFolder::EnumObjects`（或 `IShellItem` 枚举）拿显示名/大小/修改时间/类型/属性；取消令牌支持快速切目录；只保留 name/大小/类型/图标 key，路径由父路径 + 显示名重建，菜单调用时再按解析名创建 `IShellItem`。
- 刷新：`ReadDirectoryChangesW` 监听当前目录（或 `SHChangeNotifyRegister`），300ms 防抖，按路径保持选区；正在地址栏编辑/重命名时不打断。
- 隐藏文件默认不显示，`fileManager.showHidden=true` 时显示（半透明）；系统文件不显示。
- 长路径：统一用 `\\?\` 前缀/Shell API 解析，不自己拼 MAX_PATH 缓冲。

**操作**
| 操作 | 实现 |
|---|---|
| 打开 | 目录→导航；文件→`ShellExecuteExW`（多个全开）；失败内联错误行 |
| 复制/剪切/粘贴 | 系统剪贴板 `CF_HDROP` + `Preferred DropEffect`；粘贴用 `IFileOperation::CopyItems/MoveItems`（`FOFX_SHOWELEVATIONPROMPT`、系统进度/冲突 UI），完成后刷新并按新路径选中粘贴项 |
| 删除 | `IFileOperation::DeleteItems` + `FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE`（回收站）；`Shift+Delete` 永久删除且二次确认；确认框用 `Dialog.qml`（`fileManager.confirmDelete` 可关回收站确认）。**失败且占用（32/33/5 且确认有占用方）→ 自动弹 UnlockWindow（hint=delete）** |
| 重命名 | 列表内联编辑（预填原名、不含扩展名选中），提交 `IFileOperation::RenameItem`；非法字符 `\/:*?"<>|`、保留名、空名拒绝；Esc 取消；因占用失败 → 自动弹 UnlockWindow（hint=rename） |
| 新建文件夹 | `Ctrl+Shift+N` → 创建后进入内联重命名 |
| 属性 | `ShellExecuteExW` `verb="properties"`（需 STA + 消息泵） |
| 复制路径 | `QGuiApplication::clipboard()` |
| 在资源管理器中打开 | `explorer.exe /select,"<path>"`，登记 watcher 抑制 |
| 解锁文件… | 调 `UnlockService` 既有流程 |
| 拖出 | OLE `IDataObject`（`CF_HDROP` + `Preferred DropEffect`）→ `DoDragDrop`，按下点在 item 上且移动 ≥ 阈值（4–6px）才启动 |

### 4.3 框选（marquee）

状态机：`Idle` →（空白区左键按下）`Armed`（记内容坐标起点 + 选区快照）→（移动 > 4px）`Dragging` →（松开）`Commit` → `Idle`；`Esc`/失焦/右键任意时刻 → `Cancel` 并恢复快照。

- 起手分流：`pressed` 时若命中 item → 点选/双击/拖出分支，**永不进框选**；空白区 → 框选分支。右键 → 取消框选并按选区弹菜单。
- 坐标：起点/终点用 `contentItem` 内容坐标（`contentY/contentX` 补偿），overlay 在视口坐标裁剪显示；`Rectangle` overlay `enabled: false`，不参与命中。
- 命中：遍历已实例化 delegate（`listView.contentItem.children`，仅可见项），矩形与 item 矩形**相交**即命中（Explorer 语义）；`Ctrl`/`Shift` = 追加（保留已有选区），无修饰 = 替换。
- 选区存储：C++ `FileListModel.selected` 角色 + `FileManager.selectedPaths()`；`FileManager.applyMarquee(ids, mode)` / `restoreSelection(snapshot)`；增量更新 `dataChanged`，不得 `beginResetModel`；不在 delegate 局部保存选中态。
- 自动滚动：光标距视口上/下边缘 ≤28px 时每帧按比例滚动（最大约 12px/帧），起点固定在内容坐标；滚出再回来命中持续正确。
- 性能：每次 pointer 更新只比较可见 delegate（~30 项）与上次命中集合的差量。
- 多选后右键：保持既有选区并作用于全部；右键未选中项先把它设为单独选中（Explorer 语义）。
- 网格视图同样使用 delegate 矩形，不另写逻辑。

### 4.4 右键菜单

- 打开：`FileMenu.qml` 自绘（M3 风格）。
- 文件条目菜单（Tender 自己，顶项按用户定稿）：
  - 通用：打开、复制文件地址（`Ctrl+Shift+C`）、压缩为 ZIP（对应截图「压缩到…」；系统压缩动词在 M2 并入）、解锁文件…（恒在，不读 `unlock.contextMenu`）、属性（`Alt+Enter`）、在资源管理器中显示（逃生舱）。
  - `exe` / `lnk`：**以管理员身份运行**（`ShellExecuteExW` `verb="runas"`）、**置顶到启动页**（Tender `start.pinned`）、**固定到任务栏**（`taskbar.pinned`）、**打开文件所在的位置**（在 Tender 文件窗口打开父目录并选中该项）。
  - 目录：**固定到快速访问 / 取消固定**（对应截图「添加到收藏夹」）、在终端中打开、在新窗口打开（P1）。
  - 回收站条目：还原、删除（永久）、属性（M1/M2 走 shell 动词）。
  - 其后是 Shell 动词树（M2：`FileContextMenuClient` 从 helper 枚举）；截图里的「固定到“开始”」映射为 Tender 自身的置顶启动页（不写系统开始菜单固定项）。
- 空白处背景菜单（Tender 自己）：
  - **新建目录**（`Ctrl+Shift+N`，创建 `新建文件夹` / `新建文件夹 (2)`… 后选中）、**在终端中打开**（优先 `wt.exe -d <dir>`，回落 PowerShell `Set-Location`）、刷新（`F5`）、解锁此文件夹…、用资源管理器打开；
  - 回收站背景：清空回收站（二次确认，`SHEmptyRecycleBinW`）+ 刷新；
  - M2 并入文件夹 `IContextMenu` 的背景动词（新建/粘贴/在终端中打开等，运行时枚举）。
- 被占用自动弹窗：菜单内点击「解锁文件…」总是打开 `UnlockWindow`（它自己扫描并列出占用方；无占用时显示既有「未发现占用」状态）；文件操作失败且检测到占用时同样自动打开，不需要用户再点菜单。
- 快捷方式：`Ctrl+Shift+C` 复制选中项完整路径；`Alt+Enter` 打开属性；`Ctrl+Shift+N` 新建目录。
- 规则：
  - 菜单内容**运行时枚举**，不硬编码系统/第三方动词；新装软件自动出现；Windows 更新不改变代码。
  - helper 失败/超时（800ms）/检测到 owner-draw 无法枚举 → 菜单底部保留「更多选项（系统菜单）」，调用 helper `native`（`TrackPopupMenuEx` at 物理坐标）或降级用 `ShellExecute` 逐个内置动作；宿主崩溃只关菜单。
  - 菜单选中执行后若涉及文件变化（删除/复制/粘贴/重命名/新建）→ 触发一次刷新 + 选区按路径修正。
  - 键盘：↑↓ 导航、→/← 进出子菜单、Enter 执行、Esc 关闭；点击外部关闭。
  - 多个选中项：传全部路径；单项目与背景分别处理。

### 4.5 快捷键

| 键 | 行为 |
|---|---|
| Win+E | 打开/聚焦文件窗口（全局；可关） |
| Enter | 打开选中项 |
| Backspace / Alt+Up | 上级目录 |
| Alt+Left / Alt+Right | 历史后退/前进 |
| Ctrl+L | 聚焦地址栏（Esc 还原） |
| F5 | 刷新 |
| Ctrl+A | 全选 |
| Ctrl+C / X / V | 复制 / 剪切 / 粘贴 |
| Delete / Shift+Delete | 回收站 / 永久删除（永久需确认） |
| F2 | 重命名 |
| Ctrl+Shift+N | 新建文件夹 |
| Alt+Enter | 属性 |
| Ctrl+W | 关闭窗口（回托盘/保留 FileWindow 隐藏；下次 Win+E 重开） |
| ↑↓ / Home / End / PageUp / PageDown | 列表导航（Shift 扩展选区 P1） |
| Esc | 依次：关菜单 → 取消框选 → 取消内联编辑 → 清选区 |
| 直接打字 | 列表内按名称前缀跳转（P1） |

---

## 5. 配置项（`%APPDATA%\Tender\config.ini`）

| key | 默认 | 说明 |
|---|---|---|
| `hotkey.explorer` | `win+e` | `win+e` / `off`；Win+E 重定向 |
| `fileManager.folderHandler` | `false` | HKCU 文件夹动词重定向（写入前自动备份） |
| `fileManager.redirectWindows` | `false` | CabinetWClass watcher |
| `fileManager.selfHeal` | `true` | 启动/build 变化/定时校验并自动修复 |
| `fileManager.assocStatus` | `disabled` | `ok` / `repaired` / `disabled` / `failed` / `fallback` |
| `fileManager.showHidden` | `false` | 显示隐藏文件 |
| `fileManager.viewMode` | `details` | `details` / `grid`（grid 为 P1） |
| `fileManager.sortKey` / `fileManager.sortOrder` | `name` / `asc` | 排序键：`name`/`type`/`size`/`modified`/`created`；`asc`/`desc` |
| `fileManager.quickAccess` | 桌面/下载/文档/图片 | 侧栏「快速访问」固定目录列表（QStringList） |
| `fileManager.frequent` | 空 | 侧栏「经常访问」：`"<count>\t<path>"` 列表，最多 6 条 |
| `fileManager.lastPath` | 空 | 上次目录（Win+E 打开这里） |
| `fileManager.windowGeometry` | 空 | `x,y,w,h`（QSettings 写入带引号或用单独数值键） |
| `fileManager.confirmDelete` | `true` | 回收站删除前 Tender 确认框 |
| `env.lastBuild` | 空 | 上次运行时的 Windows CurrentBuild（触发 reconcile） |

---

## 6. 文件夹关联与更新免疫细则

### 6.1 HKCU 文件夹动词（**M4 先做 spike 再写死**）

本机 26H2 (build 26300) 实测：`HKCR\Folder\shell\open\command` 默认值=`C:\WINDOWS\Explorer.exe`，并且带 `DelegateExecute={11dbb47c-a525-400b-9e80-a54615a090c0}`（委托 Explorer 的 `IExecuteCommand`）。因此只改 command 默认值不会生效。

Spike S1 必须实测（记录结果进本 spec 附录）：
1. `HKCU\Software\Classes\Folder\shell\open\command` 写默认值指向 Tender，并把 `DelegateExecute` 写成空串/删除（HKCU 值遮蔽 HKLM 合并视图）——用 `RegGetValue(HKCR\Folder\shell\open\command)` 与真实 `ShellExecute` 验证是否走 Tender。
2. 备选：`HKCU\Software\Classes\Directory\shell\open\command`（更具体类，HKLM 下 `Directory\shell` 无 `open`，可能天然无 `DelegateExecute` 遮蔽问题）。
3. 覆盖测试五种入口：双击文件夹、`Win+R` 输路径、`ShellExecute("open", dir)`、`ShellExecute(NULL, dir)`、Explorer 内「在新窗口打开」。
4. 若 HKCU 遮蔽 `DelegateExecute` 在 26H2 不可行 → 不硬改 HKLM，改由 watcher 作为主路径（有短暂 Explorer 窗口闪现，接受），`folderHandler` 置为不可用并在设置页说明。

### 6.2 备份与还原

`%APPDATA%\Tender\folder-association.json`：

```json
{
  "version": 1,
  "writtenAt": "2026-12-18T...",
  "exePath": "C:\\Users\\...\\AppData\\Local\\Programs\\Tender\\Tender.exe",
  "keys": [
    {"path": "HKCU\\Software\\Classes\\Folder\\shell\\open\\command",
     "values": [{"name": "", "type": "REG_SZ", "data": "\"<exe>\" --open-folder \"%1\""},
                {"name": "DelegateExecute", "type": "REG_SZ", "data": ""}],
     "createdKey": true}
  ]
}
```

- 首次写入前记录原有值（存在则存值，不存在标记 `createdKey:true`）；还原时逐值恢复/删除，最后删空键（仅限我们创建的键）+ `SHChangeNotify`。
- 还原后 `fileManager.assocStatus=disabled`；不删备份文件（下次开启重新快照）。

### 6.3 更新验收矩阵

| 场景 | 模拟方式 | 期望 |
|---|---|---|
| Tender 原地更新 | 同一路径覆盖 exe、重启 | 键值不变；reconcile 报 `ok`；功能区全通 |
| exe 路径变化 | 拷安装目录到别处并启动（临时改配置） | 启动 rewrite 命令指向新路径，`repaired`，旧备份更新 exePath |
| 用户/系统重置关联 | 删除 HKCU\Software\Classes\Folder\shell\open | 下次启动 reconcile 重写，`repaired`；双击文件夹仍进 Tender |
| Windows 功能更新 | 伪造 config `env.lastBuild` 为旧 build 后启动 | 触发全量校验；状态/日志可读 |
| 还原 | 设置页还原或 `--restore-folder-association` | 注册表与开启前快照一致（除备份元数据）；Explorer 正常 |
| 权限红线 | 进程完整性级别 + 注册表前后 diff | 无 HKLM 写入、无管理员、无系统文件改动 |
| watcher 失效降级 | 关闭/杀掉 Tender 后系统行为 | 文件夹动词由 Tender 重新拉起（正常）；或关闭开关后就是原生 |

---

## 7. CLI（验收/调试，沿用现有风格）

| 选项 | 说明 |
|---|---|
| `--open-folder <path>` | 转发 `open-folder:<path>` 给主实例并退出；主实例不在则本进程打开 FileWindow；路径不存在/失败回落 explorer `/select` 退出码 3 |
| `--show-file-window [--file-path <path>]` | 启动即显示文件窗口（配合 `--grab-window fileWindow`） |
| `--file-probe <file>` | 写出 FileWindow/后端状态 JSON（path、条目数、选区、history、assocStatus）后退出 |
| `--file-context-probe <file> --file-context-path <dir> [--file-context-item <name>]...` | 走 helper 枚举菜单树并写 JSON（item 的 id/label/enabled/default/submenu 深度/是否有 owner-draw 标记）后退出 |
| `--folder-association-probe <file>` | 写合并视图关键值 + HKCU 值 + 备份摘要 JSON 后退出 |
| `--apply-folder-association` / `--restore-folder-association` | 应用/无条件还原并退出（0 成功，1 失败） |
| `--redirect-probe <file>` | 逐行写 watcher 决策（event/hwnd/class/path/suppressed/redirected/fallback） |
| `--no-folder-redirect` | 冒烟时禁用 watcher 与关联处理（即使设置开着） |
| `--context-menu-host` | 内部 helper 模式（stdin/stdout JSON Lines），不在 `--help` 主表宣传 |

---

## 8. 里程碑与顺序（每步独立可用、可验收）

> 顺序理由：先做**零系统写入**的文件窗口和 Win+E（即使后面全失败也能用）；菜单/框选依赖稳定的列表模型与选区；HKCU 动词与 watcher 放最后——只有窗口可信后才值得劫持“双击文件夹”，否则一个崩溃就把用户的文件夹入口弄坏。更新免疫是横切契约（§2），从 M0 就在代码里落 reconcile 框架与备份格式。

### M0 · 文件窗口骨架 + 只读浏览 + 回收站只读 + Win+E（零系统写入）
- 落盘：`FileListModel`、`FileManagerService`（枚举/导航/历史/侧栏/排序/刷新/图标/回收站视图）、`FileWindow.qml`、`FileBreadcrumb.qml`、`HotkeyState/HotkeyHook` KeyE、`ShellController` 窗口接线、`WindowTracker` 自有窗口登记、`main.cpp` 注册与 CLI（`--open-folder`、`--show-file-window`、`--file-probe`）。
- 行为：Win+E 打开/聚焦窗口、地址栏（面包屑 `>` 分隔、每段可点）/侧栏/后退前进向上、五键排序（名称/类型/大小/修改时间/创建时间）列头切换、侧栏「快速访问」「经常访问」分区带分隔线、双击进入、双击文件打开、F5 刷新、Ctrl+L、Alt+左右/上；不可访问目录内联报错；**侧栏「回收站」进入 Tender 回收站视图并列出回收站条目（名称/原位置/删除日期/大小/类型），不退回 Explorer**。
- 验收：`ctest`；scratch 配置 `--show-file-window --file-path C:/... --grab-window fileWindow` 截图；`--file-probe` 条目/路径 JSON；`--file-probe --file-path shell:RecycleBinFolder` 回收站条目 JSON；注入 Win+E 探针确认吞键并开窗；Tender 任务栏/切换器出现 FileWindow 按钮；排序/快速访问/经常访问/面包屑点击实测；不写任何注册表（前后快照）。
- 风险退路：窗口加载失败时 `--open-folder` 回落 explorer（§2.4）。

### M1 · 文件操作 + 系统剪贴板 + 任务栏/切换器打磨
- 落盘：操作表 §4.2 全部（打开/复制/剪切/粘贴/删除/重命名/新建文件夹/属性/复制路径/用资源管理器打开/解锁文件…）、**回收站还原/清空/永久删除**、**操作因占用失败自动弹 `UnlockWindow`**、内联重命名、**慢双击重命名（单击图标→停顿→单击名称）**、**拖放（OLE 拖出/`IDropTarget` 拖入/目录与侧栏落点/移动复制语义）**、`ReadDirectoryChangesW` 自动刷新、隐藏文件开关、`File` 剪贴板桥。
- 验收：单测（路径规范化、排序、非法文件名、回收站路径识别、慢双击时间状态机、落点解析/自身子孙目录守卫）；scratch 实测复制/粘贴/回收站/永久删/重命名/新建（进程内与跨 Explorer 剪贴板互认）；**慢双击时间矩阵（<双击间隔=双击打开、>间隔且点名称=重命名、间隔过久=仅选中、F2 直接改名）**；**拖拽移动/复制用例（列表→目录行、→侧栏、→面包屑、Explorer→Tender、Tender→Explorer、→回收站、Ctrl 复制 vs 默认移动、拖到自己子孙被拒）**；删除确认框截图；`--file-probe`；**用被占用文件测删除/重命名失败 → 自动弹 UnlockWindow**；回收站视图还原/清空实测；Explorer 中「用资源管理器打开」不被 watcher 干扰（watcher 还未上，先测命令本身）。

### M2 · 右键菜单（子进程 helper + 自绘 M3 菜单）
- 落盘：`ContextMenuHost.cpp`、`FileContextMenuClient`、`FileMenu.qml`、菜单顶项（含 Unlock 集成、exe/lnk 管理员运行/置顶启动页/固定任务栏/打开文件所在位置、快速访问固定、复制地址、压缩为 ZIP、属性、空白处新建目录/在终端中打开）；`--file-context-probe`。
- 行为：单/多选/背景菜单；枚举 `IContextMenu` 树；`invoke`；子菜单；owner-draw/失败自动原生菜单回退；helper 崩溃恢复；菜单动作后自动刷新；置顶启动页/固定任务栏对非开始菜单 exe/lnk 用 `path:` 合成 appId 持久化并可在任务栏/开始屏启动。
- 验收：`--file-context-probe` 对「空白/文件夹/一个文本文件/多选」四组，断言含系统动词且无崩溃；**断言 Tender 菜单在 `unlock.contextMenu=false` 时仍恒有「解锁文件…」并点击弹出 UnlockWindow**；scratch 里实际点击「属性」「压缩(zip)」「发送到」等；**回收站条目/背景菜单含还原/清空回收站/永久删除**；故意让 helper 崩溃验证 Tender 存活；截图 M3 菜单。
- 依赖：M1 的选区与路径。

### M3 · 框选（marquee）
- 落盘：`FileMarqueeLayer.qml`/内联 overlay、`FileManager.applyMarquee/restoreSelection`、`selected` role 增量更新、自动滚动、修饰键、与拖出分流。
- 验收：单测（矩形相交命中、选区快照恢复、修饰键语义）；scratch 实际拖拽：空白区拖选/滚出视口拖选/Ctrl 追加/Esc 取消/松手在窗外/拖出文件不被当框选；帧采样或 `--file-probe` 选区结果。

### M4 · 入口重定向（HKCU 文件夹动词 + watcher + 自愈 UI）
- 前置 spike S1（§6.1）先出结论记录在本文件附录。
- 落盘：`FolderAssociation.{h,cpp}`、备份/reconcile、`FileShellWatcher.{h,cpp}`、`Settings` 新键 + SettingsPage 区块、`ShellController` 第二实例 `open-folder:<path>`、CLI（`--folder-association-probe`/`--apply-folder-association`/`--restore-folder-association`/`--redirect-probe`/`--no-folder-redirect`）。
- 行为：§4.1 B/C/D 全部；两个开关默认关、打开后写入并立即生效；退出/还原必恢复；watcher 抑制与 1s 回滚。
- 验收：五种入口测试（§6.1.3）全进 Tender；watcher 测试（Tender 启动后用 `explorer.exe <dir>` / 已有 Explorer 窗口导航 / 任务栏固定图标打开）都转 Tender 且无残留 Explorer 窗口、看不到闪烁；**打开 Explorer 回收站窗口（`explorer.exe shell:RecycleBinFolder`）也被重定向进 Tender 回收站视图**；「用资源管理器打开」不被拦；关闭开关立即恢复原生；杀 Tender 后行为回原生（watcher）/动词重拉起 Tender；恢复后注册表与快照一致。

### M5 · 更新免疫验收 + 收尾
- 落盘：`--restore-folder-association` 常驻；安装/更新脚本（固定路径 `%LOCALAPPDATA%\Programs\Tender`，退出→替换→启动）；设置页状态/修复按钮；日志/状态写入 config。
- 验收：执行 §6.3 全矩阵并留证据（注册表快照 diff、`whoami /groups` 非提权、`--folder-association-probe`）；`ctest` 全绿；README 增补「文件管理器」一节与已知限制；scratch 临时件清理。

---

## 9. 测试清单（新增）

- `tests/test_filemanager.cpp`（或加入 `test_core.cpp`）：
  - 路径规范化/面包屑分段/`%ENV%` 展开/非法路径拒绝；
  - 排序：目录优先 + `QCollator` 自然序（`file2 < file10`）；
  - 框选命中：`rectsIntersect` 矩形相交语义、修饰键模式、快照恢复；
  - `FolderAssociation`：fake registry 上 enable→verify→delete key→reconcile→rewritten→restore==baseline；路径变化重写；`folderHandler=false` 清理自己写的键但不动用户原有动词；
  - `HotkeyState`：纯 Win+E 吞 + up 吞；Win+Shift+E / Win+Ctrl+E 放行；关闭开关后 Win+E 放行；
  - watcher 纯逻辑（路径/抑制/防抖判定，注入时钟与 fake window 事件）。
- 真实环境探针（scratch，不动用户真实配置）：`--file-probe`、`--file-context-probe`、`--folder-association-probe`、`--redirect-probe`、`--grab-window fileWindow`。
- 现有测试：`ctest --preset windows-msvc-release` 2/2 不得回归；改默认任务管理器规则/设置项时同步已有断言。

---

## 10. 风险与待验证 spike

| ID | 风险 | 应对/判据 |
|---|---|---|
| S1 | 26H2 `Folder\shell\open` 的 `DelegateExecute` 无法用 HKCU 遮蔽，或 `Directory` 备选不走 | M4 前先 spike；不可行则 watcher 主路径 + 设置页说明；不碰 HKLM |
| S2 | Explorer 复用已有窗口/标签页导致 create 事件不出现 | 监听 `EVENT_OBJECT_NAMECHANGE` + 前台事件；26H2 实测 |
| S3 | 第三方 Shell 扩展在 helper 里慢/崩溃/owner-draw | 子进程隔离 + 800ms 超时 + 原生菜单回退 + 忽略枚举失败项 |
| S4 | OLE 拖出与框选/点击抢左键 | pressed 首行分流 + 4px 阈值；M3 验收专测 |
| S5 | QML 中文 IME 在地址栏/重命名内联编辑组合输入 | 沿用现有 `TextInput` 并实测（README 既有已知限制） |
| S6 | 删除/复制系统 UI 进度对话框在 worker STA 线程消息泵 | 按 `IFileOperation` 要求在 STA 线程运行 + 消息泵；实测回收站/冲突/取消 |
| S7 | 长路径 >260 / junction / 无权限目录 | 全 Shell API 解析 + `\\?\`；错误内联展示；不崩 |
| S8 | 功能性更新真来了但本机无法实测 | 代码层靠 watcher/HKCU 双路径 + reconcile + 状态提示；下次更新后按 §6.3 人工复验 |

---

## 11. 完成定义（DoD）

- 五类入口（Win+E、双击文件夹、Win+R、ShellExecute、其它程序的打开文件夹）都进 Tender FileWindow；「用资源管理器打开」与关闭开关可回到原生。
- 右键菜单列出系统+第三方动词且可执行；helper 崩溃不影响主进程；菜单 UI 为 M3 自绘（失败可回退原生）。
- 框选全部行为（自动滚动/修饰键/Esc/与拖出分流）实测通过。
- §6.3 更新验收矩阵通过；无 HKLM/管理员/注入/系统文件改动；`--restore-folder-association` 可完全回退。
- `ctest` 全绿；README / 本 spec 同步；临时 scratch 清理干净。
