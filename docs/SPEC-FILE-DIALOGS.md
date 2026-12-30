# Tender 文件选择器 / 传输队列 / 冲突处理 / 打开方式 · SPEC（2026-12-19 草案）

> 范围：接管目前仍由 Windows/Shell 提供的「选择文件/文件夹」「复制/移动/删除进度与冲突」「打开方式」等对话框与窗口。
> 关联：`docs/SPEC-FILE-MANAGER.md` §14 清单、§4.4 文件操作、§7 M1/M2/M3；`docs/SPEC-DESKTOP-ICONS.md` D3。
> 状态：**F1/F2/F3/F4/F5（M1 部分）已实现（2026-12-19 夜）**；§8 两项已知问题已修复（圆角用 `DWMWCP_DONOTROUND` + `DWMWA_COLOR_NONE` 让 QML 28px 圆角成为唯一边界；传输窗口高度随任务数 `160 + 100n`，上限屏高 70%）。三个窗口改为**非模态独立窗口**（picker 去掉 `Qt.ApplicationModal`），冲突/错误对话框为独立可拖动顶层窗口，均有渐显/渐隐；文件窗口左下显示选中大小、右下显示选中全路径，图片卡片显示缩略图（`iconFile=图片路径`，≤64MB），复制到原目录自动 `name - 副本.ext`。D3 桌面层拖放待桌面图标层 D1/D2 落地后接入。
> - F1：`FilePickerService` + `qml/FilePickerWindow.qml`（`pickerWindow`），5 处 `QFileDialog` 已迁移并删除 include（Lock `pickExecutable`、Unlock `pickFile`/`pickFolder`、Wallpaper `pickGif`、FileManager `chooseCustomIcon`）。CLI：`--picker-probe <mode> <filter> <json>`、`--show-picker <mode>`（可配 `--picker-filter`、`--picker-path`、`--picker-requester`）。
> - F4：文件菜单「打开方式…」→ exe 选择器。**打开方式窗口先显示历史列表**（上次选择过的应用：应用名称 + 小字路径；点击行直接以该程序打开；右键菜单「删除」从历史移除；底部「选择文件」按钮进入程序选择器）。历史存 `fileManager.openWithHistory`（最多 12 条，新的在前）；选中的 exe/lnk 记入历史。
> - F2：`FileTransferService` + `qml/TransferWindow.qml`（`transferWindow`）+ `TransferConflictDialog`/`TransferErrorDialog`；复制用 `CopyFile2` 回调做字节级进度/取消/速度/ETA，移动同卷 `MoveFileExW`、跨卷复制后删源，永久删除自管递归，回收站删除走无 UI `IFileOperation`；`FileManagerService` 的 copy/move/delete/emptyRecycle 已改走队列。CLI：`--transfer-probe <json>`、`--show-transfer`。
> - F3：`classifyConflict` 纯函数 + 占用/权限冲突 move/delete/rename 直连 `UnlockWindow` 对应 hint（成功关窗自动重试，取消标 failed 可重试，单次解锁重试上限 2）；copy 同名走冲突 Dialog（替换/保留两者/跳过/全部应用），copy 错误与其它失败走错误 Dialog（重试/跳过/全部跳过/取消）；不出现系统弹窗。CLI：`--conflict-probe <json>` + `--conflict-probe-out`。
> - 用户 2026-12-19 明确：重点补「选择器、传输、冲突」；冲突若属于移动/删除/重命名，直接打开 Unlock 对应窗口；「打开方式」简化成文件菜单一个选项，点开后是 exe 选择器（历史列表见上）。

## 1. 总目标与硬约束

- **零系统对话框**：完成接管后，文件管理器/桌面层/设置页/壁纸/应用锁/Unlock/更改图标/打开方式流程中不得再弹 Windows 原生文件对话框（`QFileDialog`/`IFileOpenDialog`/`IFileSaveDialog`/`SHBrowseForFolder`）、Shell 传输进度窗、Shell 冲突/覆盖/权限/错误弹窗。
- **Tender 风格**：全部用 `Expressive.qml` token + 既有组件（Button / Toggle / Dialog / InputField / ScrollBar / TenderGlyph / FileGlyph / FileCard / FileMenu / FileSubMenu）与同款动效；`reducedMotion` 走 1ms 直显直隐；禁 Explorer/Qt/系统默认皮肤。
- **更新免疫**：零 HKLM、零管理员、零注入、零系统文件改动；不写文件关联注册表；全部状态在 `%APPDATA%\Tender\config.ini`、`%TEMP%` 或 Tender 自有窗口。
- **零 Windows/Shell 图标**：卡片/列表/菜单仍只用自绘 `FileGlyph`；用户通过「更改图标」自选的 `.ico` 由 `Image` 渲染（既有例外，不属 Shell 提取）。传输/选择器/冲突窗口内不出现系统文件类型图标或 exe 图标。
- **可验证**：每个模块提供服务层单测、CLI 探针/演示入口、`--grab-window` 截图对象名；交互验证仍以用户真机验收为主（用户 2026-12-18：「你要不别测这个了，我来测就好」）。
- **全局键盘与焦点**：选择器/传输窗口/冲突 Dialog 打开时，主文件窗口快捷键（Ctrl+C/X/V/Delete/F5/Alt+Left…）必须被拦截；Esc 逐层关闭（Dialog → 选择器/传输窗 → 主窗口），确认类 Dialog 的 Enter/Esc 行为与现有 `Dialog.qml` 一致。

## 2. 选择器（Tender Picker，工作项 F1）

### 2.1 目标与形态

- 一个可复用的 Tender 自绘选择器窗口 `qml/FilePickerWindow.qml`（objectName **`pickerWindow`**）+ 轻量服务层 `FilePickerService.{h,cpp}`（或复用 `FileManagerService` 的枚举/导航逻辑，勿复制第二套图标/排序/隐藏规则）。
- 窗口：无边框圆角（同 FileWindow DWM ROUND、无方框边框）、标题栏自绘（`FileGlyph kind:"tender"` + 模式标题 + 关闭按钮）、M3 Expressive 渐显/渐隐；建议默认 920×640，最小 720×480，可 8 向 `ResizeHandle` 缩放（复用 FileWindow 现有实现）；居中于调用窗口/主屏；`reducedMotion` 直显直隐。
- 复用 FileWindow 的**唯一卡片网格**（`FileCard`）、侧栏（快速访问/经常访问/驱动器/回收站，按模式决定是否显示回收站）、面包屑、Ctrl+L 地址栏编辑、返回/前进/上级、F5 刷新、排序下拉（可按主窗口当前排序或 picker 独立，v1 用主窗口排序键即可）。
- 模式决定：窗口标题、允许选择的条目类型、扩展名过滤、单选/多选、预览区、底部主按钮文案（如「选择」「打开」「使用此图标」）。

### 2.2 模式矩阵与现有调用点迁移

| 模式 | 现有调用点 | 过滤/可选 | 结果 |
|---|---|---|---|
| `openExecutable` | `LockService::pickExecutable()`（当前 QML 未挂）；**打开方式 exe 选择器**（§5） | 仅 `.exe`/`.lnk`（可执行目标） | 单文件路径 |
| `openFile` | `UnlockService::pickFile()`（当前 QML 未挂） | 全部文件 | 单文件路径 |
| `pickFolder` | `UnlockService::pickFolder()` ← `UnlockWindow.qml`（强制移动目标目录；由移动冲突触发时已自动带入目标路径，仅手动入口/无目标路径时兜底） | 仅目录；导航可进入目录；底部按钮「选择此文件夹」选中**当前目录**（也可点选卡片目录再确认） | 目录路径 |
| `pickImage` | `WallpaperService::pickGif()` ← `DynSettingsPage.qml:358` | `*.gif *.png *.jpg *.jpeg *.bmp *.tif *.tiff` | 单文件路径 |
| `pickIcon` | `FileManagerService::chooseCustomIcon()` ← 文件/文件夹右键「更改图标」 | `*.ico` | 单文件路径 |
| `saveFile`（预留） | 暂无调用点 | 文件名输入框 + 覆盖冲突（复用 §4 冲突 Dialog） | 保存路径 |

- 完成 F1 后，上述调用点全部改走 picker；**删除对应 `QFileDialog` 调用与 `#include <QFileDialog>`**（README/spec 注明零原生选择器）。
- 过滤规则：扩展名过滤只影响**文件卡片**的显示/可选性；目录始终显示且可导航进入；隐藏文件遵循设置 `fileManager.showHidden`（关闭时不显示隐藏文件；开启时半透明显示）；系统项（回收站除外）不显示；回收站视图在 picker 中不可作为选择目标（除 `pickFolder` 可导航但不可选回收站）。
- 点击/确认语义：
  - 单击卡片选中（Ctrl/Shift 同 FileWindow）；双击目录进入；双击文件 = 确认选择返回（与主文件窗口一致）；
  - 底部主按钮：有选中文件（或 `pickFolder` 当前目录）才 enabled；
  - Enter：对选中项确认/进入目录；Esc：取消并关闭（返回空结果，调用方按取消处理，无错误提示）；
  - 路径输入 Ctrl+L：输入存在的目录则导航，输入匹配文件则选中并确认（可选）；非法路径沿用 FileManagerService 的错误提示样式（Tender 内嵌错误行，不弹 MessageBox）。
- 结果传递：调用方等待 signal/回调（例：`picked(QString path)` / `cancelled()` 或 `Q_INVOKABLE` 异步 + 全局信号）；**不得阻塞 UI 线程**（不要用 `QFileDialog::getOpenFileName` 式阻塞模态）；QML 中由 `ShellController`/对应 Service 打开 picker 并监听结果。
- 焦点/模态：picker 打开时禁止主窗口交互（遮罩或置顶 modal 窗口）；关闭后恢复原窗口焦点；不抢锁屏/不显示在 Alt+Tab 以外（或按 Tender 自有窗口登记，与 FileWindow 一致，需在实现时定）。

### 2.3 各模式额外要求

- `pickIcon`：卡片显示 `.ico` 缩略图（`Image` source 为 `QUrl::fromLocalFile`，失败回落 `FileGlyph`）；右侧/底部预览区至少显示 32×32、48×48、64×64 三档预览；选中后写回 `File.setCustomIcon(path, icoPath)`。
- `pickImage`：选中预览区显示缩略图 + 尺寸/格式/动图帧数（GIF 用现有 `WallpaperService::inspectGif` 能力，大小限制与错误在预览区内显示）。
- `openExecutable`：显示 exe/lnk 卡片（lnk 用 `FileGlyph kind:"lnk"`），过滤非可执行文件；`pickExecutable` 默认打开 `C:\Windows\System32` 或上次目录（config 可加 `fileManager.lastPickerDir`，可选）。
- `pickFolder`：侧栏突出驱动器/快速访问；底部「选择此文件夹」始终显示当前路径；确认返回当前目录或选中的目录卡片。
- `saveFile`（预留不实现 UI 细节，留接口）：文件名 `InputField` + 路径面包屑 + 覆盖确认（走 §4 同名冲突 Dialog）。

### 2.4 验证

- 单测：过滤函数（exe/ico/image/folder 扩展名匹配、大小写、lnk 识别）、模式可选性（目录不可选/可选）、隐藏文件过滤、路径归一化。
- CLI：`--picker-probe <mode> <filter> <json>` 输出当前目录枚举与过滤结果（headless）；`--show-picker <mode> [--picker-filter <exts>] [--picker-path <dir>]` 启动显示选择器，配 `--grab-window pickerWindow --grab-file <png> --grab-delay 3500 --quit-after 6500` 截图验收。
- 真机验收：每个既有调用点（Unlock 强制移动选文件夹、Dyn 壁纸选图、更改图标选 ico、打开方式选 exe、Lock pickExecutable）都能走 Tender picker 完成；取消/关闭不发错误；无 Windows 对话框出现。

## 3. 传输队列（工作项 F2）

### 3.1 范围

把文件操作从「直接调 `IFileOperation::PerformOperations` 并交给 Shell UI」改为 **Tender 自管任务队列 + 自绘进度/冲突窗口**：

- 复制（Ctrl+V 粘贴；M1 拖放 Ctrl 复制）、移动（Ctrl+X 剪切后粘贴；拖放 Shift 移动/同卷默认移动）、删除（Delete 回收站 / Shift+Delete 永久）、重命名（M1 / F2）、新建目录（M1 Ctrl+Shift+N）、回收站还原/清空（M1）、桌面层 D3 拖入/拖出/移入文件夹、解锁后重试。
- 复制/移动同卷与跨卷语义：同卷剪切=移动（可 `MoveFileEx`/重命名瞬间完成），跨卷移动=复制后删除源；复制=新目标；重名走 §4；禁止把目录移入自身/子孙；源永远不丢。

### 3.2 架构

- `FileTransferService.{h,cpp}`（worker 线程，STA COM；`Q_OBJECT` 模型/信号；任务对象 `TransferTask` 含 id、kind、sources、destDir、newName、state、bytesDone/bytesTotal、speed、etaMs、errorCode、errorText、conflictPolicy）。
- `qml/TransferWindow.qml`（objectName **`transferWindow`**，Tender 风格独立无边框窗口或 FileWindow 内嵌面板 + 可独立弹出；列出所有任务及总体进度）与 `qml/components/TransferConflictDialog.qml`、`qml/components/TransferErrorDialog.qml`（或复用 `Dialog.qml` 扩展按钮）。
- **零 Shell UI**：调用 `IFileOperation` 时设置 `FOF_SILENT | FOF_NO_UI | FOF_NOERRORUI | FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR`（配合 `IFileOperationProgressSink` 或自管字节拷贝）；或复制/移动用 `CopyFile2`/`MoveFileEx`/自控 worker，删除/回收站用 `IFileOperation::DeleteItem` + 无 UI 标志。不得出现 Windows 复制进度窗、冲突框、权限错误框。
- 并发：v1 顺序执行（一次一个任务，队列 FIFO），后续再考虑多任务并行；UI 线程只收节流后的进度信号（建议 ≤100ms 更新一次）。
- 字节级进度与取消：
  - 大文件复制用带进度的 `CopyFile2`（或等效流式拷贝）支持字节进度/取消/速度；目录递归先枚举统计总量（不可统计/网络盘可先显示不确定进度条，随后按项更新）；
  - 移动同卷优先原子 `MoveFileEx`（瞬间完成）；跨卷走「复制→删除源」，复制完成前不删源；
  - 取消：当前任务立即停止并清理**未完成的临时目标**（不删源、不删已完成的其它项）；已队列未开始的任务标记 cancelled；已完成项保留；
  - 失败：保留源；已复制的临时/半成品清理；任务记失败原因。
- 完成后：通知 FileWindow/桌面层刷新；粘贴/复制完成后选中落入项（沿用既有行为）；剪切任务成功后清除剪贴板 cut 状态；批量操作部分失败时逐项标红。

### 3.3 窗口与交互

- 触发：文件操作开始时若预计耗时 > 300ms 或用户点状态栏/任务区入口后显示传输窗口；极快操作（小文件/重命名）不闪窗。
- 每行：操作图标（`TenderGlyph`/自绘箭头）/ 源名 → 目标目录（或新名）/ 进度条（`ProgressBar`）/ 百分比 / 速度 / 剩余时间 / 单任务取消按钮；队列中显示「等待中」；冲突/Unlock 等待时显示对应状态（高亮提示「等待解锁」等）。
- 底部：总体进度、速度、剩余时间、「全部取消」、「最小化/关闭」；关闭窗口不终止任务（后台继续，可从入口再打开）。
- 完成后：全部成功延迟 ~1.5s 自动收起或显示「已完成 N 项」；有失败/取消则停留并列出失败项与「重试」。
- 动效：打开/关闭渐显渐隐/scale，进度条/让位动效同 `Expressive`；`reducedMotion` 1ms。

### 3.4 验证

- 单测：队列状态机（queued→running→done/failed/cancelled；冲突暂停/恢复）、冲突分类（错误码→§4 分支）、速度/ETA 采样纯函数、路径/子孙守卫、取消清理规则。
- CLI：`--transfer-probe <json>`（在 scratch 内执行脚本化 copy/move/delete/rename 并输出每项结果/最终文件状态，不弹窗）、`--show-transfer`（显示示例任务窗口供截图）。
- 真机验收：复制大文件显示进度/速度/剩余时间，取消后源在、半成品清除；移动同卷/跨卷源删/目标在；删除进回收站与永久删除确认；全程无 Windows 复制/冲突/错误窗口；完成刷新文件窗口并选中新项；`ctest` 绿。

## 4. 冲突处理（工作项 F3）

**用户明确口径（2026-12-19）**：
> 冲突如果是移动、删除或重命名，直接打开 Unlock 对应窗口。

### 4.1 分类与动作矩阵

| 冲突类别 | 判定 | 行为 |
|---|---|---|
| **占用/权限冲突（move / delete / rename）** | 移动、删除（回收站/永久）、重命名失败且错误为 `ERROR_SHARING_VIOLATION`(32) / `ERROR_LOCK_VIOLATION`(33) / `ERROR_ACCESS_DENIED`(5) / 需管理员且识别为占用/权限（沿用 `UnlockService` 的占用分类） | **不弹通用冲突/错误框**；暂停当前任务并直接打开 `UnlockWindow`，hint 对应操作：`move`（强制移动；自动带入原操作的目标路径，无需再选文件夹）/ `delete`（强制删除）/ `rename`（强制重命名…）；Unlock 成功执行并关闭后自动重试该任务项；Unlock 取消/失败则该任务标记 failed/skipped，可重试，不影响队列中其它项（由用户决定继续/跳过）。 |
| **占用/权限冲突（copy）** | 复制失败 | Unlock 不处理复制；Tender 错误 Dialog：重试 / 跳过 / 全部跳过 / 取消 |
| **名称冲突（目标已存在）** | copy / move 目标同名（`ERROR_FILE_EXISTS`(80) / `ERROR_ALREADY_EXISTS`(183) 或预检查） | Tender **冲突 Dialog**（自绘 `Dialog` 外观）：源名与目标 | 替换（覆盖目标）/ 保留两者（自动 `name (2)` 规则，扩展名保留）/ 跳过 / 全部应用（对本次剩余同名冲突生效）；键盘：Enter 默认「保留两者」？——默认聚焦「跳过」安全项，按钮可 Tab/方向切换；Esc = 取消整个任务（或跳过，实现时定并在 spec 更新） |
| **删除到回收站/永久删除冲突** | 删除失败为占用/权限 | 直接打开 `UnlockWindow`（hint=`delete`）；成功后自动重试删除并刷新 |
| **重命名冲突** | 占用/权限 → Unlock(hint=`rename`)；仅目标同名（非占用） | Tender 冲突 Dialog（替换/取消）或内联重命名错误提示「名称已存在」（重命名场景优先内联提示，不弹系统框） |
| **移动目标同名** | 目标已存在 | 冲突 Dialog（同上 copy 四项）；若同时被占用 → 先冲突策略选定后再遇占用 → Unlock(hint=`move`) |
| **其它失败** | 磁盘满、路径过长、非法名称、网络断开、只读介质 | Tender 错误 Dialog（文字原因 + 重试/跳过/取消）；无系统弹窗 |
| **UAC/提权** | `ShellExecuteExW("runas")` | 系统安全桌面不可接管（不在本 spec 范围） |

### 4.2 流程细节

- Unlock 联动复用现有信号：`FileTransferService::unlockRequested(path, hint, dest)` / `ShellController::openUnlockForPath(path, hint, dest)` / `qml/UnlockWindow.qml`；现有 `UnlockWindow` 的 hint 语义（`move` → 强制移动，冲突触发时自动带入任务目标路径 `dest`（完整目标路径，保留 keep-both 等已解析目标名），手动入口或无目标路径时仍选目标目录；`delete` → 强制删除/重启删除；`rename` → 新名字 + 强制重命名）保持不变，不另造窗口。
- Unlock 成功后的自动重试：移动/重命名在重试时若源已不存在且目标已存在，即视为 Unlock 已完成该操作并按成功收尾；删除沿用「尝试后源不存在即成功」判定。
- 自动重试：`UnlockWindow` 执行成功（`Unlock.lastOk` / `closeUnlockWindow`）后，传输队列收到该 path 的解锁完成通知并重试对应项（重新走冲突检测）；若仍失败按矩阵再次处理（避免死循环：同一项连续 Unlock 失败则停下报错）。
- 批量任务中单个项冲突：队列暂停在该项，其余保持 queued；用户处理/跳过/取消后继续。
- 冲突/错误 Dialog 样式与文案：中文、简洁、显示源/目标路径（超长中间省略 + 可复制）；不显示英文系统错误码正文（可在详情折叠里显示 code 便于排查）。
- 不出现任何系统级 `MessageBox`/`TaskDialog`/Shell 冲突 UI。

### 4.3 验证

- 单测（纯函数）：错误码分类映射（32/33/5 + 操作种类 → `Unlock(move|delete|rename)` / error / conflict）；同名策略生成新名（`a.txt`→`a (2).txt`、无扩展名、多扩展名、大小写不敏感、目标重复递增）；`全部应用` 作用域状态机；重试计数防死循环。
- CLI：`--conflict-probe <json>`（给定 path/kind/errorCode 输出决策：unlockHint / conflictDialog / errorDialog / retry）。
- Scratch 真机：占用文件移动/删除/重命名 → 打开 UnlockWindow 对应 hint；Unlock 完成后自动重试成功并刷新；复制同名文件弹 Tender 冲突 Dialog 四选项生效（替换/保留两者/跳过/全部应用）；全程无 Windows 系统弹窗。

## 5. 打开方式（工作项 F4）

用户口径（2026-12-19）：**简化成文件菜单的一个选项，点开后是 exe 选择器**。

- 文件（非目录、非回收站）右键菜单新增 `openWith`「打开方式…」（放在「打开」附近；仅文件项显示）。
- 点击后打开 §2 的 **exe 选择器**（`openExecutable` 模式，过滤 `.exe`/`.lnk`；单选；默认目录 `C:\Windows\System32` 或上次选择目录）。选择 `.lnk` 时解析目标 exe（`winutil::resolveShortcutTarget`）再执行；无法解析则提示错误。
- 选定 exe 后：用该 exe 打开目标文件，参数为被打开文件的完整路径（引号包裹；多选时可传多个路径）；实现用 `CreateProcessW` 或 `ShellExecuteExW(lpFile=<exe>, lpParameters="\"<file>\"", verb="open")`；**不写注册表**（不改 HKCU 文件关联、不弹「始终使用」选项、不触发 Windows「打开方式」对话框）。
- 不记住关联；可选 P1：把上次选择的 exe 路径记入 `fileManager.lastOpenWith` 方便默认预选，v1 不做。
- 取消 picker 无动作。双击未关联文件仍按既有 `openItem`（ShellExecute 关联）；(未来可选：若 `openItem` 遇到未关联错误，再弹出 Tender 打开方式选择器——本 spec 暂不要求)。
- 验证：单测（菜单含 `openWith`、仅文件有、目录/回收站无；参数构造引号转义）；scratch 用 notepad.exe 打开 txt（选 exe 后命令行参数正确，无系统打开方式窗）。

## 6. 里程碑与依赖顺序

| 编号 | 内容 | 依赖 |
|---|---|---|
| **F1** | Tender 选择器基座 + 迁移 5 处 QFileDialog（Lock exe、Unlock file/folder、Wallpaper image、更改图标 ico）+ CLI/单测/截图 | 无 |
| **F4** | 文件菜单「打开方式…」→ exe 选择器（可与 F1 同批） | F1 的 exe 模式 |
| **F2** | `FileTransferService` + `TransferWindow.qml` + 进度/取消/速度/完成刷新；替换 `performFileOp` 的 Shell UI（copy/move/delete） | 无（与 F1 并行） |
| **F3** | 冲突矩阵 + Unlock 直连（move/delete/rename）+ Tender 冲突 Dialog / 错误 Dialog + 自动重试 | F2；复用现有 UnlockWindow |
| **F5** | 接入 M1（慢双击/F2 重命名、新建目录、拖放 OLE、回收站还原/清空/永久删除、自动刷新）与 D3 桌面层拖放 | F2/F3；`docs/SPEC-FILE-MANAGER.md` M1、`SPEC-DESKTOP-ICONS.md` D3。**M1 部分已实现**：行内重命名（F2/慢双击/菜单）→ `renameRequested` → `enqueueRename`；新建目录 → `newFolderRequested` → `enqueueNewFolder` 后自动行内重命名；回收站「还原/永久删除」（Shell `undelete` 动词 / `IFileOperation`）；QML Drag/DropArea 文件拖放（拖出 CF_HDROP、文件夹卡片/侧栏/面包屑/空白/回收站确认、自/子孙守卫）；`QFileSystemWatcher`（ReadDirectoryChangesW）120ms 防抖自动刷新并保留选区；复制到原目录自动 `name - 副本`。D3 待桌面图标层 D1/D2 实现后再接 |

- M1 中原先直接调 `IFileOperation` 的删除/粘贴等先接到 F2；拖放/重命名/新建/还原在其后接入统一队列与冲突规则。
- M2 系统/第三方右键菜单仍在 `FileManagerService`/`FileMenu` 自身框架，不属本 spec，但菜单视觉复用 `FileMenu.qml`。

## 7. 风险与待确认

- `IFileOperation` 的进度/取消粒度：若 sink 仅提供项级回调，大文件需 CopyFile2 等自管字节拷贝（实现时先做 spike 决定）；跨卷移动与 ACL/只读属性/时间戳保留需对齐 Explorer 行为（`CopyFile2` 不带 ACL 时可用 IFileOperation 或显式复制安全描述符，实现阶段定）。
- 符号链接/重解析点、OneDrive 占位文件、长路径（>260，需 `\\?\` 前缀/清单 longPathAware）、网络盘：v1 遵循既有 M1 风险表，失败走错误 Dialog，不崩溃。
- `saveFile` 模式无调用点，先留接口不实现 UI。
- 「打开方式」是否记住上一次 exe（P1）；未关联文件双击是否拦截到 Tender 打开方式（暂不做）。
- 冲突 Dialog 默认按钮/快捷键、Unlock 重试上限、后台传输完成后窗口收起行为，开发前可按用户偏好再确认。

## 8. 已知问题 / 待改（2026-12-19 深夜用户反馈）

> **已修复（2026-12-19 夜续）**：8.1 三窗口圆角（改为 `DWMWCP_DONOTROUND(1)` + `DWMWA_BORDER_COLOR=DWMWA_COLOR_NONE`，QML 28px 圆角成为唯一边界，真桌面截图验收）；8.2 传输窗口高度随任务数动态（`height = clamp(160 + 100*taskCount, 220, 屏高 70%)`，`dialogOpen` 时至少 320，ShellController 只 setX/setY 不写 height 以免破坏 QML 绑定）。以下保留原记录。

> 用户原话：「圆角？我问你这叫圆角吗？三个都不圆」「传输窗口，高度不要固定，你有一个任务就高一个任务就好」「记进Handoff和spec，暂时不开发了」。
> 桌面截图证据：`C:\Users\37549\Pictures\Screenshots\屏幕截图 2026-12-19 013354.png`（打开方式窗口实拍，四角为方角/几乎无圆角）。

### 8.1 【Bug】打开方式 / 选择文件 / 传输 三个窗口圆角无效

- 涉及窗口：`qml/FilePickerWindow.qml`（`pickerWindow`，涵盖「打开方式」与「选择文件」）、`qml/TransferWindow.qml`（`transferWindow`）。
- 现状实现（HEAD `a320343`）：
  - `Window { color: "transparent"; flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint }`（picker 额外 `modality: Qt.ApplicationModal`；transfer 无 modality），`visibility: Window.Hidden`，由 `ShellController` 设置 geometry 后 `show()`。
  - 根 `surface` Rectangle：`anchors.fill: parent; radius: Expressive.shapeXl`（28）；transfer/picker 有 `border.width: 1`。
  - `ShellController::openPickerInternal()` 与 `showTransferWindow()` 在 `show()` 前 `DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPref=2 /* DWMWCP_ROUND */, sizeof)`。
  - 前次尝试（`a320343`）仅将 flags 从 `Qt.Tool` 改为 `Qt.Window`；**用户桌面实拍仍为方角**。
- 验证陷阱：`QQuickWindow::grabWindow()`（`--grab-window`）抓的是 QML 场景（带 alpha），截图看起来是圆角，**不能代表桌面合成后的实际外观**；必须以真实桌面截图/PrintWindow 验收。
- 待排查方向（未定根因）：
  1. 对比 `FileWindow.qml` 在桌面上是否真的圆角（历史说法为 DWM ROUND，需实拍确认）；对比 `UnlockWindow.qml`。
  2. `color: "transparent"` 是否真正启用透明窗口（Windows 可能需要 `Qt::WA_TranslucentBackground` / `QQuickWindow::setColor(Qt::transparent)` / 正确 flags 组合）；若顶层窗口 clear color 不透明，QML 内 Rectangle 的 radius 之外会被窗口矩形底色填满。
  3. `Qt.WindowStaysOnTopHint` 是否影响 DWM corner pref；`DwmSetWindowAttribute` 是否应在 `show()` 之后或 `winId()` 创建后再调用；或窗口样式（WS_EX_*）导致 DWM 不圆角。
  4. 兜底：真正的透明窗口合成，或 `SetWindowRgn` / DWM 属性正确设置；需保持无边框、8 向 ResizeHandle 与阴影/拖动。
- 验收：真实桌面截图确认 打开方式 / 选择文件 / 传输 三窗口四角圆角生效且与 FileWindow 风格一致。

### 8.2 【待改】传输窗口高度固定 → 随任务数量动态高度

- 现状：`qml/TransferWindow.qml` `height: 460` / `minimumHeight: 360`；`listCard` 填满剩余高度；`ShellController::showTransferWindow()` 固定 `setGeometry(..., 620, 460)`。
- 要求（用户原话「你有一个任务就高一个任务就好」）：
  - 窗口高度随任务数量增减：1 个任务时紧凑（标题 44 + summary 40 + 列表 1 张任务卡 92 + 卡片内边距/间距 ~16 + footer 54 ≈ 250–280px）；多个任务逐增；
  - 设最小高度（约 220）与最大高度（屏高约 70%，超出列表滚动）；
  - 任务入队/完成/清空/重试时实时更新高度；`ShellController` 不应以固定高度覆盖（只设置宽度/居中位置，或读取 QML 期望高度后居中）；
  - 保留现有 1.2s 才显示、全部完成自动关闭清历史、失败留窗行为。
- 验收：1 个任务窗口紧凑；2+ 任务逐个变高；超出上限可滚动；窗口居中不漂移。

## 9. 2026-12-19 凌晨第二轮用户反馈（除 1 外已修复）

> 用户原话：左上角不明物暂缓（「暂时放下这个1，待会我来测」）；其余 2–11 本轮修复。ctest core 65 passed + tokens 绿；已构建并部署 `dist\Tender.exe`。

- **Alt 键透传（问题 2/3 同根）**：`HotkeyState` 不再 swallow/注入 Alt（硬件 Alt 直达系统，应用与 OLE 拖放能看到真实修饰键）；仅 `Alt+Tab` 的 Tab 仍被吞（切换器期间按键抬起也 swallowed），`Alt+Tab` 释放仍发 `altTabCommit`。`FileCard` `Drag.supportedActions` 增加 `Qt.LinkAction`；Qt Windows 拖放 `defaultAction` 因此映射为 Ctrl→Copy（+ 光标）、Shift/无修饰→Move、Alt→Link（快捷方式光标）。落盘：`FileBreadcrumb`/`FileWindow.acceptDrop` 解析 `CopyAction`→`copy`、`LinkAction`→`link`、否则 `move`；`FileManagerService::dropPaths(..., "link")` 用 `IShellLinkW`+`IPersistFile` 在目标目录创建 `.lnk`（重名走 `duplicateName`），不进传输队列。
- **重命名框（问题 7）**：`startRename` 先写 `renameNewName`/`renameOriginal` 再写 `renamePath`；delegate `onVisibleChanged` 用 `Qt.callLater` 填 `renameInput.text = win.renameNewName` 并只选主名；`FileCard.renaming` 为真时隐藏底部名称（不再出现灰框盖名）；框贴近名称区（`y = 6 + cardHeight - 50`）。
- **回收站还原 / 永久删除 / 拖出（问题 4/9）**：根因是合成解析名 `::{645FF040-...}\$R...` 无法被 Shell 解析。改为 `findRecycleShellItem` 枚举 `FOLDERID_RecycleBinFolder` 按 `$R` 路径匹配真实 `IShellItem`：还原 `SHGetIDListFromObject → SHBindToParent → IContextMenu("undelete")`；永久删除 `IFileOperation::DeleteItem` 该 item；回收站卡片允许拖动，拖到文件夹落点发 `restore` 任务并带 `destDir`（`recycleOriginalPathFor` 读 `System.Recycle.DeletedFrom` + 名称，还原后若目标不是原文件夹则复用 `processMoveOrCopy` 移动过去）。
- **快速访问落点 + 面包屑悬停（问题 5/6）**：快速访问每行加 `DropArea`（落点=该目录，`quickDrop.containsDrag` 时 accent 描边）；面包屑每段落点 `crumbDrop.containsDrag` 时高亮底+2px accent 描边；侧栏 `SideRow` 在回收站视图也接受落点（回收站路径自身除外）。
- **Ctrl+X 二次取消剪切（问题 11）**：`cutSelection` 检测所选均已在 `m_cutPaths` 时移除其剪切态；全部取消则清空剪贴板，否则以剩余项重写 `Preferred DropEffect=MOVE`。
- **传输窗口失败/取消不保留（问题 8）**：`onWorkerFinished` 对非 probe 的 `failed`/`cancelled` 直接移除任务；`cancelTask` 排队项立即移除、运行项标取消等 worker 结束移除；`cancelAll` 同步移除排队项；新增 `maybeCloseWhenIdle`：队列空闲（仅剩 done 或空）500ms 后清任务并 `closeWindowRequested`；非 probe 无效入队不落任务；`TransferWindow.qml` 删除「重试」按钮。probe 模式保留 failed/cancelled 状态供脚本断言。
- **FileWindow 最大化/还原动画（问题 10）**：改为 QML 自管 `maximized`/`normalGeometry` + `ParallelAnimation` 对 `x/y/width/height` 240ms `Expressive.curveMain` 过渡到 `ShellController::screenAvailableGeometry`（新增 Q_INVOKABLE）；按钮 glyph/圆角/标题栏拖动/8 向 ResizeHandle 跟随 `maximized`；`finishCloseFileWindow` 在最大化时保存 `normalGeometry` 并在隐藏后复位 `maximized`。
- **待用户验证**：问题 1（左上角不明物）用户已要求暂缓；真机交互（拖放光标/快捷键/回收站拖出/最大化手感）由用户复测。

## 10. 2026-12-19 凌晨第三轮修复（拖放图标提示 / 最大化动画 / 解锁冲突不弹传输窗）

- **拖放动作图标/提示（效仿原生）**：Qt Windows 的 `QWindowsDrag` 本身按动作切换 cursor（日志实测：无修饰 MoveAction/effect 2、Ctrl CopyAction/effect 1、Alt LinkAction/effect 4），但光标角标很小不够直观。新增 FileWindow 内拖拽提示浮标：`FileCard` 在超过 6px 阈值时先发 `dragStarting()` 再置 `dragging=true`（`Drag.Automatic` 的 `startDrag` 同步阻塞 OLE 拖放，必须在之前设置提示状态）；`ShellController::fileWindowCursorPos()`（GetCursorPos + GetWindowRect / DPR）与 `dragActionModifier()`（GetAsyncKeyState，按 Qt defaultAction 规则 Ctrl+Shift/Alt→link、Ctrl→copy、Shift→move、默认 move）每 40ms 轮询；浮标显示 `＋ 复制到 <目标>` / `→ 移动到 <目标>` / `↗ 快捷方式到 <目标>`（目标名来自 DropArea enter/exit：文件夹卡片、快速访问、侧栏、面包屑、网格空白/当前目录）。grab 验证截图：`drag-copy.png` / `drag-link.png`；`qt.qpa.mime` 日志三动作 `effect` = 1/2/4。
- **最大化/还原动画重做**：旧的 X/Y/W/H 逐帧改 layered QML 窗口几何 + 网格重排产生卡顿且 240ms 太慢。改为**快照覆盖层**：点击时 `surface.grabToImage` → 在顶层透明 `Window`（`fileSnapWindow`，`WindowStaysOnTopHint|Tool|WindowDoesNotAcceptFocus|WindowTransparentForInput`）里用单个 `Image` 做 GPU 几何动画（140ms `OutCubic`），同时真实窗口瞬间切换几何与布局（`surface.opacity=0` 被快照遮住，结束恢复 1）；`snapAnim` 结束后隐藏并释放 grab；`reducedMotion` 直接切换；关闭/最小化/隐藏时 `cancelMaxAnimation()`。
- **Unlock 冲突不再弹传输窗口**：`FileTransferService::pumpQueue` 的 1.2s 延时显示检查任务当前状态，`waitingUnlock/waitingConflict/waitingError` 一律不弹传输窗；`kind=="rename"` 永不弹传输窗。移动/删除/重命名的占用/冲突由 UnlockWindow 接管；只有真正的长耗时复制/移动/删除进度才出现传输窗。单测在 locked move 与 locked rename 场景等待 1.35s 断言 `windowRequested` 次数为 0。
- **左上角不明物 / 唤起 T 窗口不在顶层**：用户本轮明确「这个老问题由我来测」，未改动 `forceForeground`。
- 验证：core 65 passed + tokens；`qt.qpa.mime` 拖放三动作日志；桌面截图确认提示浮标与最大化中间帧/结束帧；QML 冒烟 fileWindow/transferWindow 无报错；已部署（见 handoff）。

## 11. 2026-12-19 凌晨第四轮用户反馈（仅记录，未改代码）

> 用户明确「我的意思本来是记进去就好的」；HEAD 仍为 `ba8c5cf`，未构建/未修改功能代码。

- **【待改】拖拽时 Qt 原光标仍在**：上一轮加的 `＋ 复制到 <目标>` / `→ 移动到 <目标>` / `↗ 快捷方式到 <目标>` 提示浮标已显示，但 `Drag.Automatic` 自带的 Qt 拖拽光标（箭头 + `+`/快捷方式角标，`QWindowsDrag` 生成的 32px pixmap cursor）仍同时显示，与浮标重复。用户原话：「那你得去掉原来的光标呀」。待办方向：在拖拽期间替换/隐藏 Qt 的 drag cursor（QDrag::setDragCursor 透明 pixmap 或等价方案，注意拖拽结束恢复系统指针），只保留自绘提示浮标（可效仿原生：无旧角标、图标+动作文案）。
- **【待返工】最大化/还原动画仍然很卡**：第三轮的 `surface.grabToImage` 快照 + 顶层透明覆盖窗（`fileSnapWindow`）140ms 方案在真机上仍不流畅（用户原话「最大化/还原现在的问题是很卡」）；快照读回 + 临时顶层窗口创建有启动卡顿。待办方向：去掉 readback/额外窗口，改纯 scene-graph transform/瞬时切换（例如几何一次到位 + 130ms 以内 surface scale/opacity 过渡），并在真机录屏验证帧率。
- **用户自测项（未改）**：左上角不明物（暂缓）；唤起 T 窗口不在顶层（用户明确「这个老问题由我来测」）；`forceForeground` 保持现状。
- **上一轮（§10）已交付仍待真机复测**：拖放提示浮标/Alt 快捷方式 .lnk、回收站拖出还原到目标文件夹、行内重命名框、Ctrl+X 取消剪切、失败/取消任务不留传输窗、Unlock 冲突不弹传输窗。

> 2026-12-19 第五轮已修复上述两条：拖拽期间隐藏 Qt 原光标（C++ QDrag + 透明 pixmap 全动作 setDragCursor）、最大化/还原改为几何一次到位 + 120ms 纯 scene-graph scale/opacity 过渡；并完成 M2 系统右键菜单。详见 `docs/SPEC-FILE-MANAGER.md` §19。

## 12. 外部应用文件对话框接管（F6，2026-12-20 已实现）

- **开关**：设置 → 文件管理器 →「接管其他应用的文件选择器」，配置键 `fileManager.takeoverFileDialogs`（默认 `false`，`[General]` 下扁平点号键；2026-12-20 第三十三轮由 `true` 改为 `false`，用户手动打开才接管）；关闭后停 hook 并中止进行中的接管（原生对话框从未被隐藏，直接露出）。
- **范围**：只接管其他进程的经典 Win32 `#32770` 打开文件对话框（`Edit id=1148`）与选择文件夹对话框（`Edit id=1152`，`FOS_PICKFOLDERS`）。保存对话框（`Edit id=1001`）保持系统原生；提权/无法查询完整性级别的进程、Tender 自身、非 `DUIViewWndClassName` 的自绘/现代 WinRT 选择器一律放行。
- **检测**：`FileDialogWatcher`（`src/core/FileDialogWatcher.{h,cpp}`）安装跨进程 `SetWinEventHook(EVENT_OBJECT_CREATE..EVENT_OBJECT_HIDE)`；顶层 `#32770` 创建后随子控件 `CREATE` 事件轮询识别（`inspectDialog` 要求 `DUIViewWndClassName` + 对应文件名 Edit），在 `EVENT_OBJECT_SHOW` 前发出 `dialogDetected`；`EVENT_OBJECT_SHOW` 时读取文件类型下拉框（ComboBox 1136）解析过滤器并通知 `dialogShown`；`EVENT_OBJECT_DESTROY`/200ms 轮询发出 `dialogGone`。若 `SHOW` 先于识别则直接放弃（宁可不接管也不晚盖）。
- **零闪烁遮挡**：`ShellController` 收到 `dialogDetected` 后立刻显示一个**原生 Win32 无激活置顶全屏窗口** `TenderDialogShield`（`WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE`，GDI 纯色填充 = `Expressive.surface` 深/浅色，`SetWindowPos` 后 `RedrawWindow(RDW_UPDATENOW)` 同步绘制），再把 Tender `FilePickerWindow` 置顶显示在它上面。原生对话框**不隐藏**、保持可见但被遮挡（所以异常/退出时只是露出原生对话框，不会留下隐身模态窗）。不能用 QQuickWindow 做遮罩：首次 `show()` 的 scene-graph/RHI 初始化实测延迟 ~700ms，而原生对话框创建后 ~0.8–3s 就会出现；原生 GDI 窗口 show→上屏实测 13–54ms，早于对话框 SHOW 约 0.5–0.9s。
- **焦点**：原生对话框在遮罩下 SHOW 时可能抢到前台；`dialogShown` 槽立即 `forceForeground(pickerWindow)`，并由 30ms `m_externalFocusTimer` 轮询：前台若为目标对话框或遮罩则重新抢回 Tender picker。
- **回填/取消**：`FileDialogWatcher::acceptDialog()` 重查控件 → `SendMessageTimeout(edit, WM_SETTEXT, path)` → 打开对话框 `PostMessage(dlg, WM_COMMAND, IDOK)`，文件夹选择器用 `SendMessageTimeout(okBtn, BM_CLICK)`（文件夹对话框不认 WM_COMMAND IDOK）；`cancelDialog()` 发 `PostMessage(dlg, WM_COMMAND, IDCANCEL)`（三种类型实测均生效）。`ShellController` 在确认/取消后保持遮罩并 30ms 轮询 `IsWindow(dialog)`，对话框销毁才隐藏遮罩；1200ms 仍未关闭则隐藏遮罩并用 `WindowTracker::activateWindow(dialog)` 把未完成的原生框（校验/覆盖提示等）交给用户，控件找不到时立即回落原生框。
- **验证（2026-12-20）**：`--probe` 子进程 `IFileOpenDialog` / `FOS_PICKFOLDERS` / `IFileSaveDialog` 端到端：打开/文件夹选中路径通过 `GetResult` 正确回传（`sample.txt` / `picks`，子进程 rc 0）；Esc 取消子进程收到 `ERROR_CANCELLED`（rc 2）；保存对话框不接管、原生可见；`fileManager.takeoverFileDialogs=false` 时不出现 picker/遮罩；z-order `picker < shield < dialog` 且前两者 `WS_EX_TOPMOST`；60Hz 屏幕采样在 SHOW 前已由遮罩覆盖、无原生对话框像素；`ctest` 新增 `fileDialogWatcherHelpers` 通过。

> **2026-12-20 第三十三轮（已实现）**：**选择器接管默认关闭**。`Settings::takeoverFileDialogs()` 默认值改为 `false`（`src/core/Settings.cpp`），`tests/test_core.cpp` 的 `settingsDefaultsAndPersistence` 断言同步为 `false`，设置页开关保留（说明文案注明「默认关闭」）；已存在的用户配置里显式写入的 `true` 不受影响。
