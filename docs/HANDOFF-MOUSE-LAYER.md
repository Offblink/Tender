# Handoff：Tender 鼠标层（自绘光标 + 摇晃定位）— 已部署，待重设计图标 + 整体删除摇晃定位

- 日期：2026-12-24
- 交接原因：用户要求把「重新设计符合 Tender 风格的光标图标」与「**整体不要摇晃定位功能**」写进 handoff；**本轮只写文档，不实现**（用户原话：「我说写进Handoff，不实现」「我TM让你写进Handoff。这个功能整体不要」）。
- 权威规格：`docs/SPEC-MOUSE-LAYER.md`（当前描述的实现包含摇晃定位；下轮删除功能时同步改 spec，删除后组件落点见 §2）。
- 建议下轮先读技能：`skill://tender-mouse-layer`、`skill://tender-shell-integration`、`skill://tender-file-manager-takeover`（部署流程）。
- 本文件副本：`C:\Users\37549\Tools\handoffs\handoff-tender-mouse-layer.md`

## 0. 一句话现状

鼠标层已实现并部署：`dist/Tender.exe` SHA256 `F0AF767C…E43` 与 build 一致；`dist/cursors/` 已部署；2026-12-24 部署时 pid `23912` Responding，`--cursor-probe` 确认 `ownerActive=true`、marker pid 存活、16 状态存在、`cursor.custom` 默认开启。

**当前下轮任务（按用户最新指示，均未实现）**：

1. **整体删除「摇晃找鼠标 / 摇晃定位」功能**（不是加关闭开关）。用户反馈「加一个去掉摇晃效果，感觉没用」→ 随即明确「**这个功能整体不要**」。
2. **重新自行设计整套 Tender 风格光标图标**，重点是点击/手型（`hand` 当前看着像竖中指）。

用户明确要求这两条**只写进 handoff，本轮不改代码**。

## 1. 任务 A：整体删除摇晃定位功能

### 1.1 用户口径

- 「加一个去掉摇晃效果，感觉没用」
- 「我TM让你写进Handoff。这个功能整体不要」
- **不是**加一个开关把默认改 off，而是把整个功能（摇晃手势、定位回声/光环动画、定位快捷键、相关设置/CLI/测试/文档）从代码库里删掉。保留「自绘光标图标」本身（`cursor.custom` + `SetSystemCursor` + 恢复机制）。

### 1.2 需要删除/回退的落点（核对仓库当前实现后逐项清理）

- `src/core/CursorService.{h,cpp}`：
  - 删 `CursorShakeDetector`、`locateOffsetPx()`、`kLocateDurationMs/kLocateReducedDurationMs/kLocateAmplitudePx`；删 `RawInput` 线程结构、`startInput/stopInput/onShakeDetected/onPollTick/triggerLocate/locateRequested` 与 `m_pollTimer`，删相关成员（`m_detector/m_rawInput/m_inputStarted/m_rawInputOk/m_usingPoll/m_lastPollPos/m_lastPollMs/m_allowInput`）。
  - `start()` 去掉 `allowInput` 参数；`onSettingsChanged` 只处理 `cursorCustom`（应用/恢复图标），不再启停 Raw Input。
  - `probeObject()` 的 `settings` 里删掉 `shake`/`hotkey` 字段（保留 cursor 图标/资源/owner 信息）。
  - **保留**：`stateSpecs`、`specForName`、`stateNameForHandle`、`cursorAssetsDir`、`markerPath`、`restoreSystemCursorsStatic`、`probeToFile/probeObject`、互斥体/崩溃标记/`WM_SETTINGCHANGE`、`applyNow/restoreNative/restoreSystemCursors`。
- `qml/CursorLocateOverlay.qml`：**删除文件**。
- `src/shell/ShellController.{h,cpp}`：
  - 删 `Q_PROPERTY cursorShakeLocateEnabled / cursorLocateHotkeyEnabled` 及读写方法；删 `locateCursor()/stopCursorLocate()/positionCursorLocateWindow()/onCursorLocateTick()`；删 `m_cursorLocateWindow/m_cursorLocateTimer/m_cursorLocateOrigin/m_cursorLocateStartMs/m_cursorLocateDurationMs/m_cursorLocateActive`；`setCursorLayerOptions` 去掉 input 参数/`m_cursorInputAllowed`。
  - 删 `m_cursor->locateRequested` 连接；删 `initWindows` 里 `cursorLocateOverlay` 查找与 `WDA_EXCLUDEFROMCAPTURE`；删 `shutdown/enterStandby/updateLockWindowState/showCaptureOverlays` 里的 `stopCursorLocate()` 调用。
  - 删仅定位用的辅助函数（`shellMouseButtonsDown`、`shellSystemAnimationsEnabled`、`cursorScreenForMonitor`、`logicalCursorPoint`；若无其它引用）。
  - **保留**：`cursorCustomEnabled/setCursorCustomEnabled`、`restoreSystemCursors()`、`CursorService` 成员/构造、`WM_SETTINGCHANGE` 转发、图标 apply/restore。
- `src/shell/HotkeyState.{h,cpp}`：
  - 删 `setEnabled` 末尾的 `locateCursorEnabled` 参数与 `m_locateCursorEnabled`；删 `locateCursor` action 分支。
  - 回退为定位热键引入的 Alt 跟踪改动：Alt 分支恢复 `if (!m_altTabEnabled) return r;` 早退（还原原行为）；`m_altTabEnabled` 守卫可一并还原为原始条件。
- `src/shell/HotkeyHook.{h,cpp}`：
  - 删 `locateCursorTapped` 信号、`dispatchAction` 的 `locateCursor` 分支、`updateEnabled()` 里 `cursorLocateHotkey()=="ctrl+alt+f"` 参数、以及仅为定位加的 `Settings::cursorChanged` 连接（若不再需要）。
- `src/core/Settings.{h,cpp}`：
  - 删 `cursorShakeLocateEnabled/setCursorShakeLocateEnabled`、`cursorLocateHotkey/setCursorLocateHotkey`。
  - **保留** `cursorCustom()/setCursorCustom()` 与 `cursorChanged()`（供图标应用/恢复和 QML 刷新）；清理旧 key `cursor.locate.shake` / `cursor.locate.hotkey`（真实用户 config 当前无 cursor 项；可选写一次性清理或忽略）。
- `qml/pages/SettingsPage.qml`「鼠标」区：
  - 删两个 ToggleRow：「摇晃鼠标找回指针（快速左右摇晃触发）」「Ctrl+Alt+F 定位鼠标」。
  - 保留「使用 Tender 鼠标图标」ToggleRow +「恢复 Windows 光标」按钮；说明文案删掉「摇晃定位」相关句子。
- `src/main.cpp`：
  - 删 `--cursor-locate` 选项与 `QTimer::singleShot(... locateCursor())`。
  - 保留 `--cursor-probe`、`--restore-cursors`、`--cursor-apply-test`、`--no-cursor-layer`（按图标层需要）；`setCursorLayerOptions` 调用随签名调整；QML `loadFromModule` 列表去掉 `CursorLocateOverlay`。
- `CMakeLists.txt`：
  - `QML_FILES` 去掉 `qml/CursorLocateOverlay.qml`；`cursor_icons` QRC（preview PNG 仅用于定位回声）可删；保留 `.cur/.ani` 资源复制（`assets/cursors` → exe 目录/`dist/cursors`）。
  - `assets/cursors/preview/*.png` 可保留为图标设计审查素材（不再进 QRC），或由下轮决定精简。
- `tests/test_core.cpp`：
  - 删 `cursorStateMappingAndShakeDetector` 里的 shake detector 断言（重命名为 `cursorStateMapping` 或保留纯映射部分）；删 `cursorLocateMathSettingsAndHotkey` 里的 envelope 断言、shake/hotkey 配置持久化与 Ctrl+Alt+F/Alt 跟踪测试；保留 `cursorCustom` 默认/持久化与图标映射测试。
  - 注意该文件当前有另一位 agent 的 Feel 未提交 WIP，**只删鼠标层的行，不要覆盖对方改动**（用 `commit` 命名空间只取自己的 hunk）。
- `docs/SPEC-MOUSE-LAYER.md`：删除/重写摇晃定位相关章节（§6、`cursor.locate.*`、`Ctrl+Alt+F`、定位覆盖层、相关 CLI/测试/里程碑），把规格收敛为「自绘光标图标 + 应用/恢复」；同步本 handoff 的完成状态。
- `tools/gen_cursors.py`：保留图标生成（含 preview 供设计审查）；删掉定位相关注释/说明（脚本本身没有 shake 逻辑）。
- `skill://tender-mouse-layer`（managed skill）：实现完成后更新，去掉摇晃定位，记录整体删除事实。

### 1.3 删除后的验收

- 代码/资源/构建中不再有 `CursorLocateOverlay`、`CursorShakeDetector`、`locateCursor`、`cursor.locate.*`、`--cursor-locate`、`locateCursorTapped` 等残留（grep 全仓 + build 产物检查）。
- 鼠标光标图标仍正常：设置只有「使用 Tender 鼠标图标」+「恢复 Windows 光标」；重启后 `--cursor-probe` 仍 `ownerActive=true`/marker/16 状态正常；`cursor.custom=false` 时恢复 Windows 光标。
- `Ctrl+Alt+F` 不再被 Tender 吞掉，应用可正常收到；Alt+Tab 禁用/启用行为回到删除前。
- 无 Raw Input 线程/占位定时器；空闲行为与图标层相同（无轮询）。
- `ctest --preset windows-msvc-release --output-on-failure` 通过；部署 `dist/Tender.exe`（+ `dist/cursors/`）后只读 `--cursor-probe` 复核。

## 2. 任务 B：重新设计整套光标图标（用户另一条待办）

### 2.1 用户反馈与现状

- 用户原话：「重新自行设计符合tender风格的图标，尤其是点击，我现在看着像竖中指」。
- 当前 `hand`（链接/可点击，`OCR_HAND` / Qt `PointingHandCursor`）在 `tools/gen_cursors.py:129-133` 用一个 polygon 画「食指竖直 + 拳头」；用户实际看到后**像竖中指**。
- 其余图标也是脚本里临时几何形状，风格不够 Tender；用户要求**整套重新自行设计**，不是只微调手势。
- 当前整套图标是「白填充 + 黑描边」（`compose()`：4× 超采样，`MaxFilter` 膨胀黑描边）；`wait` 用 Tender 五点环、`appstarting` 用箭头 + 迷你五点环（Tender 特色，可保留或重设计）。

### 2.2 设计要求

1. **风格统一且符合 Tender**：参考 Tender 的 Metro/Expressive 语言与 `qml/components/TenderGlyph.qml` / `FileGlyph` 的几何风格（直线、干净轮廓、少量 accent 点缀），不要照搬 Aero 光标，不画解剖感太强的手。
2. **重点：点击/手型**：一眼是「链接/可点击」而非竖中指。可自行选择方案，例如：清晰的食指点按轮廓（拇指/其余手指明确收起或简化）；Tender 风格「箭头 + accent 点击波纹/小圆点/小方框」；其他不产生冒犯联想的几何 pointer。用户说「自行设计」，但 32px（144 DPI→48px 物理）下必须清晰，并出灰底预览自查。
3. **全套一致性**：13 官方状态 + `help`/`pin`/`person`（16 个 `.cur`/`.ani`）一起重画；高对比（深浅背景可辨）、热点正确。
4. **热点/映射不能乱**：`HOTSPOTS` 与 `CursorService::stateSpecs()` 一致（当前 arrow (2,2)、ibeam (16,16)、hand (13,3)、up (16,3)、help (2,2)、pin (16,28) 等）；`hand` 热点必须在指尖。
5. **资源联动（重要）**：
   - `.cur`/`.ani` 运行期从 exe 同目录 `cursors/` 加载；只改图标时更新 `assets/cursors/` 并复制到 `dist/cursors/` 后，重启 Tender（或切换 `cursor.custom`）重应用即可。
   - 若删除摇晃定位后移除了 `cursor_icons` QRC，preview PNG 不再影响 exe；若保留 QRC 则改 preview 必须重编部署。
6. **生成器唯一来源**：`tools/gen_cursors.py`（Pillow 10.4，4× 超采样；`.cur` 128/96/64/48/32 多尺寸；`.ani` 15 帧 × 5 jiffies、帧内 64/48/32；preview 64px；跑一次约 55s）。改图改脚本后重跑，不手改二进制。
7. **检查**：灰底 montage 看 32/48px 观感；真机实际点击态让用户本人确认（之前约定不做前台/抢焦点/长时间改系统光标的 agent 实测；短探针须立即恢复）。

### 2.3 完成标准

- [ ] 16 状态新图标生成、热点经 `GetIconInfo`/探针正确。
- [ ] montage 自查：`hand` 不像竖中指、点击态清晰、整套与 Tender 一致。
- [ ] 重建（若 QRC 改）→ ctest → 部署（`dist/Tender.exe` + `dist/cursors/`）→ `--cursor-probe` 复核。
- [ ] 用户确认实际图标/点击态。

## 3. 已完成实现参考（删除任务 A 时对照，不删除图标层）

- 图标层：`CursorService`（`SetSystemCursor` 13 官方 + help/pin/person、`SPI_SETSCURSORS` 恢复、互斥体/崩溃标记/`WM_SETTINGCHANGE` 重应用、`--cursor-probe`/`--restore-cursors`/`--cursor-apply-test`/`--no-cursor-layer`）、`assets/cursors/`、`tools/gen_cursors.py`、Settings `cursor.custom` + SettingsPage 鼠标区、Tender 内 10 处 `OpenHand/ClosedHand`→`SizeAllCursor`。
- 摇晃定位（**任务 A 要整体删除**）：`CursorShakeDetector` + Raw Input 线程、`qml/CursorLocateOverlay.qml` + ShellController 16ms tick/遮盖抑制、`Ctrl+Alt+F`（HotkeyState/HotkeyHook）、Settings `cursor.locate.shake`/`cursor.locate.hotkey` 与两个 ToggleRow、`--cursor-locate`、相关测试/文档。
- 已修坑：资源缺失不得自动 `setCursorCustom(false)`（`8ac9c28`）；`SetSystemCursor` 销毁 hcur，需每 ID 独立 `LoadImageW(..., LR_LOADFROMFILE | LR_DEFAULTSIZE)`；恢复只能 `SPI_SETSCURSORS`；部署必须同时复制 `dist/cursors/`；不加常驻 `WH_MOUSE_LL`。
- 当前部署：`dist/Tender.exe` SHA `F0AF767CE297513D66358D3ADE09225C7F62437A534DB3BBF919807AAF567E43`，运行 pid `23912`（以实际为准）；`main` 本地含 `4b55ab9` handoff，`origin/main` 落后 1（未 push）。
- 工作区有**另一位 agent 的 Feel 未提交改动**（`CMakeLists.txt`、`qml/pages/FeelPage.qml`、`src/core/Feel*.{h,cpp}`、`src/core/OcrService.cpp`、`src/core/Settings.{h,cpp}`、`src/main.cpp`、`tests/test_core.cpp` 及未跟踪 Feel 文件）——**不要覆盖/不要提交对方改动**；用 `commit` 命名空间只取自己的 hunk。

## 4. 构建 / 测试 / 部署速查

```bash
# 构建（重定向到文件，不要 | tail：超时杀 shell 会让管道阻塞 MSBuild）
cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8 > log 2>&1
ctest --preset windows-msvc-release --output-on-failure
# 只读探针（可与运行实例并存；不改系统光标）
cd dist && ./Tender.exe --cursor-probe out.json
```

- 部署：停 dist Tender（等进程消失）→ 复制 `build/release/Release/Tender.exe` 与 `assets/cursors` 到 `dist/Tender.exe` / `dist/cursors/` → 还原 `Shell_TrayWnd`（清 `0x80020`、alpha 255、`ShowWindow(5)`、`SPI_SETWORKAREA`）→ 清 `TENDER_CONFIG_DIR/WAG_CONFIG_DIR/QT_*` → `Start-Process dist\Tender.exe` → 5s 后核对 SHA/Responding；期望 `--cursor-probe`：`ownerActive=true`、`marker.pid` 存活、`states=16`、`custom=true`。
- 真实 `%APPDATA%\Tender\config.ini` 不手改；`--cursor-locate` 会弹覆盖层，别在无人值守验收里跑（任务 A 后该选项删除）。
