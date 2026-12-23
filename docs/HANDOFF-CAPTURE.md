# Handoff：Tender 截屏 / 录屏 / OCR（PrtSc）—— 第四轮已部署（R22–R26）

- 日期：2026-12-22（凌晨）
- 交接对象：下一个开发 / 验收 agent
- 权威规格：`docs/SPEC-CAPTURE.md`（§1–§16 基础版；§17 各轮需求；**§19–§21 实现与验收记录**；§21 为第四轮）
- 技能：`skill://tender-capture-record-ocr`、`skill://tender-shell-integration`
- 本文件副本：`C:\Users\37549\Tools\handoffs\handoff-tender-capture.md`

## 0. 一句话现状

- 第一轮 M1–M5 + 第二轮 §17（R1–R16）+ 第三轮 §17.18（R17–R21）+ **第四轮 §21（R22–R26）已实现并部署**。
- `dist/Tender.exe` = `build/release/Release/Tender.exe`，SHA256 `a3b2b5ef863aec3120c7f06f24bd16044ae829fa85685a6ea153494be0bc9a1a`（含 R27 自身窗口可截），pid `22620` Responding。
- ctest：**118 passed / 1 failed**；唯一失败仍是既有日期写死用例 `routineServiceRecurrenceCompletionAndSnooze`（2026-12-20）。新增 saveFile 单测。
- Voice 模块已随第四轮一起提交（`8cad0e73eb`）；Away 已提交（`6f39856`）；R27 自身窗口修复随后提交。

## 1. 第四轮实现（R22–R26，详见 spec §21）

- **R22 通知自动消失 + 渐显渐隐 + 提示音**：
  - 根因：`begin()/beginPreview()` 曾静默清 `m_toastVisible` 不发信号，旧 `m_toastTimer` 到点后 `onToastTimeout` 提前返回 → 旧卡片永久滞留；C++ 到点直接清状态，卡片被直接移除走不到 `fadeOut()`；无提示音。
  - 修法：`CaptureService::dismissToast()`（停两个 timer + 曾可见则 emit `toastChanged`）；`begin()/beginPreview()` 调它；`onToastTimeout` 不再静默返回。淡出链改为 C++ 驱动：`showToast` 2.5s/4.5s 计时 → `toastDismissRequested` → `ShellController::captureToastDismissRequested` → `NotificationToast.fadeOutCapture()` 找 capture 卡片 `fadeOut(220ms)` → `App.dismissCaptureToast()` → `dismissToast()`；`m_toastDismissGuard` 600ms 兜底。`ShellController` 显示 capture toast 时 `MessageBeep(toastError ? MB_ICONHAND : MB_ICONASTERISK)`。
- **R23 另存可填文件名**：`FilePickerService` `saveFile` 模式：`fileName` 属性 + `Q_INVOKABLE setFileName`、`open(..., suggestedName)`、`validateSaveFileName/completeSaveFileName/saveFilePath`、`primaryText="保存"`、`statusText`（保存到当前文件夹 / 文件已存在，保存将覆盖 / 校验原因）、点选已有文件同步文件名；`FilePickerWindow.qml` 底部文件名输入框（默认名、选主干、Enter 保存、Esc 取消、输入时屏蔽全局 Backspace/Return 快捷键）。`pickCaptureSaveDir()` 开 `saveFile` picker（filter `png;jpg;jpeg`，建议名 `defaultFileName()`）；`capture.saveAs` 回调 `saveToPath(path)`；`saveToPath` 仅接受 png/jpg/jpeg（无扩展补 `.png`）；删除 `saveToDirectory`。
- **R24 切矩形自动关闭窗口列表**：`CaptureOverlay` `onSelectModeChanged` 非 window → `windowDropdownOpen=false` + `clearHoverWindow()`；矩形水滴先关列表；W 在列表打开时也能直接切换。
- **R25 录屏顶栏（用户澄清：在屏幕顶部）**：`recBar`（`captureRecBar`）固定屏幕顶部居中：`visible: isRecording && isPrimary`、`x` 居中 clamp、`y: 20`；删除旧的选区锚定 helper 与 `selectionHeaderHere`。
- **R26 选择窗口后置顶再截**：`selectWindowIndex()` 先 `raiseWindowForCapture()`（SW_RESTORE / SetForegroundWindow+BringWindowToTop / AttachThreadInput 兜底 / DwmFlush）→ 重取窗口框 → 重新冻结桌面（清 crops、`++sessionToken`、emit `screensChanged`）→ 更新窗口列表与 `m_windowImage` → `confirmSelection()` + `overlayFocusRequested`（ShellController 把焦点还给遮罩）。窗口点击改为按压时按坐标 hit-test，松开 `Capture.selectWindowAt(x,y)` 重命中；拖动阈值 4px。
- **探针**：`--capture-probe-file` 增 `toastWindowVisible / recording / windowDropdownOpen / recBar{x,y,w,h,visible}`、`windowTitles`；新增 `--capture-rebegin-ms <ms>`、`--picker-name <name>`。
- **R27 窗口列表包含 Tender 自身应用窗口**：`CaptureWindowList::enumerate(excludedOwnHwnds)` 只排除集合内自身窗口；`ShellController::captureExcludedWindowHwnds()` 允许 `m_pageWindow / m_unlockWindow / m_pickerWindow / m_transferWindow / m_fileWindows`，其余 QML 窗口（任务栏、桌面层、遮罩、通知、Flyout 等）全排除，`requestCapture()` 前 `setExcludedWindowHwnds()`。scratch 实测：`--show-page settings --capture-rebegin-ms 2500` 的 `windowTitles` 含自身设置页、窗口模式点中 → selection 2240×1400 → 保存 PNG 为设置页内容。详见 spec §21.3。

## 2. 第四轮验证（2240×1400@150% scratch `C:/tmp/scratch/capture4`）

- 构建 + ctest：118 passed / 1 failed（既有日期用例）；tokens 通过。
- 通知淡出/淡入/提示音：渐显 122→191 约 180ms；2.5s 后淡出 177→147→131→124 约 220ms，2.93s 窗口隐藏；错误路径 4.67s 隐藏；`S3 rebegin`（1.5s 重入截屏）旧提示立即消失、Esc 中止后无残留；`toastDismissRequested` 链路生效（QML delegate 自带 `Timer` 在本机从未触发，已改 C++ 驱动）。
- R23 E2E：点另存 → picker 打开、文件名 `Screenshot_...png` 主干选中 → 输 `myshot1` + Enter → 写出 `shots4/myshot1.png` 640×300、toast 文件名正确。
- R24：窗口列表打开 → 点矩形/按 W → 列表关闭。
- R25/R26 真桌面：target+blocker 两 tkinter 窗口重叠，点击 target → selection 与 target 窗口一致、z-order target 在 blocker 之上（`(3,4)`）；录屏中 recBar `{x:528.5,y:20,w:436,h:50,visible:true}`（屏幕顶居中，中心 746.5 vs 746.67）；遮罩抓图确认控制条在屏幕顶、target 压在 blocker 上；矩形录屏 recBar 同样 `y=20`；Esc 放弃回 idle。

## 3. 尚未做 / 下一步

- 真机手工验收：真 `PrtSc` 键完整遮罩、锁屏中断录制、多屏真实坐标、真实录屏文件画面无遮罩。
- 系统/传输通知卡自带的 QML `autoHideTimer`（5s）在本机实测也从未触发（仅 capture 改为 C++ 驱动）；若用户再提“系统通知不自动消失”，照 capture 同款改成 C++ 驱动 + `fadeOut`。recBar 现固定屏幕顶部后，录屏态顶部胶囊/文字不再与选区关联。
- Voice 并发模块仍未提交；提交 capture 时只选 capture 文件/行（见 §5）。
- **【已修 2026-12-23 · R28】选过截屏标注工具后回不到选区移动/缩放状态**：Esc 分层（`CaptureEscape::ExitTool`：编辑态有激活工具时第一下 Esc 只 `setTool("none")` 回选区态，第二下才丢弃）；工具组新增「选择」按钮；快捷键 T/P/A/E/R/Q 再按同键切回 none，新增 V → 选区态；`startOcrFromEditor()` 复位工具，OCR 返回编辑落在选区态。详见 spec §23。
- **【已修 2026-12-23 · R29】截屏通知没有渐显**：`NotificationToast.qml` 卡片改为等 `win.frameSwapped` 首帧呈现后再启动 `appearAnim`（窗口已可见时 callLater），`fadeOut` 标记 `appearStarted`；PrintWindow 实测渐显 `0→72→145→151`、2.5s 后淡出 `75→10→0` 并隐藏。新增 `--capture-preview-key` 进程内合成键探针与 probe `activeTool`。详见 spec §23。

## 4. 收尾纪律（并发协作）

- 编辑共享文件（CMakeLists/main/ShellController/Settings/SettingsPage/Hotkey*/tests）前先 `git diff`，只增量加 capture 行；不要覆盖 Voice 的改动。
- 临时文件只落 `C:\tmp\scratch\<task>\`，收尾删除；本轮 scratch `C:/tmp/scratch/capture4` 测试完成后删除。
- 本机测试 150% DPI：注入脚本需先 `SetProcessDpiAwarenessContext(-4)`；SendInput 绝对坐标按 2240×1400 归一化；SendInput 输入文件名用 `KEYEVENTF_UNICODE` 绕过中文输入法（VK 注入会被微软拼音转成“没有手套”之类）。
- scratch 里 QML `ListView` delegate 的 `Timer` 不触发；需要定时/动画由 C++ timer → signal → QML `fadeOut` 驱动。

## 5. 部署与提交

- 自动部署配方见 `skill://tender-file-manager-takeover` / `skill://tender-shell-integration`；本轮已部署（pid 1764，dist==build SHA `240a10ad…48435`）。
- 提交用 eval `commit.draft(repo=r"C:/Users/37549/Desktop/Vibe Coding/useful/Tender")` 只取 capture 文件与 capture hunk；Voice 文件与 hunk 保持未提交。
