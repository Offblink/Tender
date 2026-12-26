# Tender 截屏 / 录屏 / OCR（接管 PrtSc）SPEC

- 日期：2026-12-21（第一版基础实现同日落地；第二轮交互修订见 §17，待实现）
- 状态：M1–M5 基础版已实现并通过探针验收；**§17 第二轮交互修订（R1–R16）已实现，并通过单测、探针与合成桌面 E2E 验证**（未提交/未部署，因共享工作区有并发 Voice 功能改动，见 `docs/HANDOFF-CAPTURE.md` 与 §19）；§16 的默认决定除被 §17 明确修订的条目外继续有效。
- 范围：全局 PrtSc 入口；矩形 / 窗口选区；截屏标注编辑器；录屏控制条；Windows 本地 OCR；滚动截屏（长截图，见 §24）。
- 非范围：GIF、视频剪辑、摄像头画中画、直播、云 OCR、OCR 表格还原、接管 Win+Shift+S / Win+PrtSc。

## 1. 可行性评估（结论）

**总体：可行。** 零新增第三方依赖，全部走系统 API + 现有 Qt6/OpenCV 栈；工作量集中在录屏（Windows Graphics Capture + Media Foundation + WASAPI），其余模块风险低。

| 能力 | 判定 | 实现基座 | 主要风险 / 说明 |
|---|---|---|---|
| PrtSc 接管 | 可行，低风险 | 现有 `WH_KEYBOARD_LL`（`src/shell/HotkeyHook.cpp`）+ `HotkeyState` | Hook 仅在 Tender 运行时有效；锁屏时吞掉不触发；OEM 把 PrtSc 映射成别的键则拦不到 |
| 矩形截屏 | 可行，低风险 | `BitBlt` 冻结虚拟桌面（物理像素）+ Qt Quick overlay | 混合 DPI / 多屏坐标需按屏映射（§9.4） |
| 窗口截屏 | 可行，中风险 | 自有窗口枚举 + WGC 单帧（`windows.graphics.capture.h`），降级 `PrintWindow(PW_RENDERFULLCONTENT)` | Chromium/Electron 窗口 `PrintWindow` 可能全白；最小化/跨虚拟桌面窗口不可取 |
| 标注编辑器 | 可行，低风险 | C++ 矢量标注模型 + `QPainter` 导出；QML 负责交互 | 文本输入要处理 IME、焦点与 Esc 层级 |
| OCR | 可行，低风险 | `Windows.Media.Ocr`（WinRT，`windows.media.ocr.h`） | 本机 `C:\Windows\OCR` 已有 `zh-cn` / `en-us` / `en-gb`；仅印刷体，表格结构不保留；最大识别边长约 2600px |
| 保存 / 另存 / 仅复制 | 可行，低风险 | `QImage::save`、`QClipboard`、现有 `FilePickerService`（已支持 `saveFile`） | dist 只有 `qjpeg` 图像插件，格式限定 PNG/JPEG |
| 录屏（视频） | 可行，中高风险 | WGC → D3D11 纹理 → Media Foundation `IMF SinkWriter`（H.264/MP4） | Qt 6.8.3 未装 Multimedia，ffmpeg 不可依赖；需 D3D11 VideoProcessor 做 BGRA→NV12；编码器初始化失败要有明确报错 |
| 录屏（电脑声音 + 麦克风） | 可行，中风险 | WASAPI loopback（默认渲染端点）+ WASAPI capture（默认录音端点）+ PCM 混音 → AAC | 设备被拔出/切换、无音频端点、麦克风隐私开关被关；要能降级为纯视频；实时开关靠写静音实现 |
| 暂停 / 时长 / 结束 / 放弃 | 可行，低风险 | 录音/录屏时间线统一按“有效录制时长”计 | 暂停期间不写帧、不写采样，恢复后续接时间戳 |
| 自己的工具条不进视频 | 可行，中风险 | 对捕获 overlay 窗口调用 `SetWindowDisplayAffinity(hWnd, WDA_EXCLUDEFROMCAPTURE)` | WGC 下干净排除；需实测确认无黑块；失败时工具栏移到选区外 |

**代码现状（取证）**

- `HotkeyState` 只在 `isExtendedKey()` 里列了 `0x2C // PrintScreen`，`onKey()` 没有 PrtSc 分支；未接管时 `keyboardProc` 走 `CallNextHookEx`，系统截屏照常触发。
- `HotkeyHook::keyboardProc` 按 `result.swallow ? 1 : CallNextHookEx(...)` 吞键（`src/shell/HotkeyHook.cpp:538`），回调里不做 IO，信号经 hook 线程排队发回。
- `ShellController` 统一管理 QML 窗口与服务；`main.cpp` 把服务挂成 context property（`Lock`、`Unlock`、`File`…），`UnlockWindow` 是“独立小窗 + controller 显示/隐藏”的现成模板。
- `FilePickerService` 支持 `saveFile` / `pickFolder` 模式，另存与目录设置直接复用 Tender 自己的文件选择器。
- CMake 已链接 `mfplat mf mfuuid d3d11 dxgi dcomp windowsapp user32 gdi32 ole32` 和 OpenCV 4.10；**未链接** `mfreadwrite`（SinkWriter 需要，需补）。
- Qt 6.8.3 的 `lib/cmake` 下**没有 Qt6Multimedia**；本机 PATH 没有 ffmpeg（只有 Python Scripts 里的旧 ffprobe，可用于验收，不用于产品）。
- Windows SDK 10.0.26100.0 的 `cppwinrt/winrt` 头 + `Windows.Graphics.Capture.Interop.h` 可用；CMake 已把 SDK `cppwinrt` 加进 include。
- `C:\Users\37549\Pictures\Screenshots` 与 `C:\Users\37549\Videos\Captures` 都已存在。

## 2. 交互总览

```
PrtSc（或 Alt+PrtSc）
  └─ 冻结当前虚拟桌面 → 全屏遮罩（暗化，非冻结画面实时截取）
       ├─ 顶部模式胶囊：[ 截屏 | 录屏 | OCR ]   快捷键 Tab 循环；切换用「水滴」指示器动效
       ├─ 选区模式：[ 矩形 | 窗口 ]            快捷键 W 切换（Alt+PrtSc 直接进窗口模式）；同样用水滴动效
       ├─ 矩形：按住拖动出选框（实时选框 + 宽×高 徽标）→ 松开后选区框保持可调整：
       │        框内拖动平移选区（类似 Dyn 裁剪框）、边/角把手缩放、框外重新画框；
       │        双击框内 / Enter / 点「确认」才进入下一步（截屏编辑 / 倒计时 / OCR）
       ├─ 窗口：鼠标悬停高亮整窗 + 标题；点击选中；也可从顶部下拉列表选被遮挡的窗口
       │
       ├─ 截屏模式：确认选区 → 底部自适应工具条（标注编辑） → 保存 / 另存 / 仅复制 / 放弃
       │        - 保存 / 另存 / 仅复制 → 弹出保存通知；点击已保存文件的通知 → 打开所在位置并选中该文件
       ├─ 录屏模式：确认选区 → 选区中央 3 秒倒计时（3→2→1，可取消）→ 开始录制，顶部变成控制条（暂停/结束/时长/麦克风/电脑声音/放弃）
       └─ OCR 模式：确认选区 → 立即本地识别，底部结果面板（文本 + 复制全部 + 关闭）
```

- `Esc` 分层语义（§17.13）：先关闭当前弹层/结束当前文本编辑/取消进行中的拖动，再按一次才等同放弃并关闭遮罩；不写文件、不动剪贴板、删除录屏临时文件。
- 入口只有一个：PrtSc。录屏和 OCR 都从同一遮罩的顶部模式胶囊进入，不新增全局热键。
- 遮罩与工具条 `SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)`，不会出现在录出的视频里。
- 标注对象（文字/画笔/箭头/矩形/椭圆/橡皮）的活动范围**严格裁剪在选区矩形内**（§17.5）。

## 3. 全局入口：接管 PrtSc

### 3.1 按键语义

| 按键 | 当前行为 | 接管后 |
|---|---|---|
| PrtSc（无修饰） | Windows 截屏 | 吞掉；打开 Capture overlay，恢复上次模式（默认 `截屏`，矩形） |
| Alt+PrtSc | 系统复制活动窗口 | 吞掉；打开 Capture overlay，进入 `截屏` + `窗口` 模式并预选当前前台窗口 |
| Win+PrtSc / Win+Shift+S / Ctrl+PrtSc / Shift+PrtSc | 系统行为 | **放行**，保持系统原生（本次不接管） |
| 锁屏时按 PrtSc | — | 吞掉，不打开遮罩（不截锁屏） |

### 3.2 接线

- `HotkeyState`：新增 `static constexpr int KeySnapshot = 0x2C;`；`setEnabled(...)` 末尾追加 `bool captureEnabled = true`；新增 `m_snapshotKeyDown` 防自动重复。
- 在 `onKey()` 的 Alt/Win 组合处理**之前**处理 PrtSc（需同时识别 `m_altDown`）：
  - `vk == KeySnapshot && captureEnabled && !m_winDown && !m_ctrlDown && !m_shiftDown`：`r.swallow = true`；key-down 且未按下锁存时 `r.action = m_altDown ? "captureWindow" : "capture"`；key-up 仅吞并清锁存。
  - 带 Win/Ctrl/Shift 的组合走原有放行/转发路径。
- `HotkeyHook`：新增信号 `captureTapped(bool windowMode)`；`dispatchAction` 分发 `"capture"` / `"captureWindow"`；`updateEnabled()` 传 `settings->capturePrtscEnabled()`（默认 true，键 `capture.prtsc`）。
- `main.cpp`：`connect(&hook, &HotkeyHook::captureTapped, &controller, &ShellController::requestCapture)`。
- `ShellController::requestCapture(bool windowMode)`：
  - `lockActive()` → 直接返回（按键仍被吞）。
  - 遮罩已显示时的 PrtSc：`countdown` 状态 → 取消倒计时并关闭遮罩（不开始录制）；`selecting` / `editing` / `recording` / `ocr` → 视为无操作（不重开、不影响当前编辑或录制）。
  - 先隐藏 Tender 自己的开始屏/页面/开始屏卡片/Flyout/托盘菜单/通知中心/Run 等浮层？**不隐藏**：用户可能就是要截 Tender 的界面。只有 Capture 遮罩自己不进截图。
  - 调 `CaptureService::begin(windowMode)`；捕获冻结帧完成后再显示遮罩（避免把遮罩拍进去）。

### 3.3 限制

- Tender 未运行（或 `--no-hook`）时 PrtSc 回到系统行为；不写注册表改 PrtSc 映射（遵守零 HKLM / 不改系统设置契约）。
- 某些 OEM 键盘/驱动把 PrtSc 直接映射到厂商程序或注入合成按键（带注入标记会被 Hook 放行），无法拦截；在设置页说明。
- 锁屏期间 `LockService` 不卸载 Hook，所以 PrtSc 被正常吞掉且不触发截屏。

## 4. 选区：矩形与窗口

### 4.1 顶部模式胶囊（M3 Expressive 风格）

- 屏幕顶部居中：`[截屏 | 录屏 | OCR]` 分段按钮 + 右侧 `[矩形 | 窗口]` 分段按钮；Tab 切模式，W 切选区类型。
- **水滴效果（M3 Expressive 指示器）**：两组分段按钮的选中底色不是静态填充，而是每组装一个共享的「水滴」指示器（`CaptureDropletIndicator` / 内联组件）：切换时旧水滴位置向新段弹性拉伸（横向拉长至 ~1.2–1.35×、到达后回弹收束，类似 Dyn/Expressive 的水滴变形），描边与胶囊圆角 `shapeFull` 保持；New/old 交替不做淡入淡出叠影。时长 ~260–320ms，`OutBack`/M3 expressive spatial 曲线（overshoot ≈1.05）；`App.reducedMotion` 时退化为即时切换（无拉伸弹跳）。按钮文字颜色 160ms 交叉过渡。模式切换与 矩形/窗口 切换都走同一组件与参数。
- 模式与上次使用类型写回 `capture.lastMode`（默认 `screenshot`）与 `capture.lastSelect`（默认 `rect`）。
- 遮罩：冻结桌面截图铺满每块屏幕，选区外暗化（55% `#101014`），选区边框 2px `accent`，四角圆角 4px，选区上沿显示 `宽 × 高` 徽标（物理像素；拖动/缩放时实时更新）。
- **再次截取不闪旧内容**：每次 `begin()` 先把冻结帧/裁剪缓存/sessionToken 置空并保持 overlay 隐藏，等新的 BitBlt 冻结帧与窗口列表准备好后一次性发布新的 sessionToken 再显示 overlay；QML `Image.source` 仅在 `state !== "idle" && sessionToken > 0` 时绑定，隐藏/结束时置空，`cache: false`；绝不允许先显示上一帧再替换。

### 4.2 矩形模式（选框 + 可拖动调整）

- **实时选框**：鼠标按下拖动期间即显示选框：2px `accent` 边框 + 选区外暗化开洞 + 实时 `宽 × 高` 徽标（物理像素）；拖动过程逐帧重绘（不得等到松开才出现）。
- 松开后**不立即确认**：选框保持显示并进入「可调整」状态，交互对齐 Dyn 裁剪框：
  - 框内按住拖动 = 平移整个选区（保持尺寸，clamp 在虚拟桌面物理边界内）；箭头键可微调（1px，Shift 10px）。
  - 框边/四角命中 = 缩放（8 个热区；四角与边中点；最小 16×16；拖动等价于反向拖出，自动归一化）；Shift 约束等比。
  - 框外按住拖动 = 放弃当前框重新画框。
  - 确认 = 双击选框内 / `Enter` / 顶部或选区下方「确认」按钮（`Capture.confirmSelection()`）；确认后坐标锁定进入编辑/倒计时/OCR（标注坐标不再重映射）。
  - `Esc` 分层：有进行中的拖动/调整先取消本次拖动恢复上一个有效选区；无选区或再按一次才关闭遮罩。
- 小于 8×8 物理像素视为误触，松开后取消选区回到待选。
- 支持跨显示器矩形：截屏与 OCR 走虚拟桌面物理坐标（平移/缩放可跨屏；跨屏时每屏 overlay 各自裁剪显示选框与暗化）；录屏 v1 限制在单显示器内（确认时自动吸附到占面积最大那块显示器并提示“录屏暂支持单屏区域”），跨屏合成放 M5 可选。
- 窗口模式点击窗口即确认（窗口本身由系统决定，不做移动/缩放选区），确认后同样进入编辑/倒计时/OCR。

### 4.3 窗口模式

- 实时高亮：鼠标移动时按 z-order 找最上层可见顶层窗口（`WindowFromPoint` → 取顶层祖先；或 `EnumWindows` 列表按矩形命中），高亮边框 + 顶部浮出 `应用名 — 窗口标题` 小标签；点击即选中。
- 顶部提供**窗口下拉列表**（适配被遮挡窗口与键盘选择）：每行 图标 + 标题 + 进程名，按 z-order 排序，可输入筛选；上下键 + Enter 选中。列表数据来自 `CaptureService` 的窗口枚举（不是 `WindowTracker`，因为任务栏过滤规则会漏掉对话框/工具窗）。
- 枚举过滤：
  - 包含：`IsWindowVisible`、非 `DWMWA_CLOAKED`、有非零面积、非最小化、非 Tender 自己的窗口、非 shell 桌面类（`Progman` / `WorkerW` / `Shell_TrayWnd` / `Shell_SecondaryTrayWnd`）。
  - 允许：有 owner 的对话框、无标题窗口（标题回退为进程名/类名）。
  - 排除：`WS_EX_TOOLWINDOW` 且无标题的辅助窗、0 尺寸、当前虚拟桌面之外的窗口（`IVirtualDesktopManager::IsWindowOnCurrentVirtualDesktop`，不可用时跳过该过滤）。
- 窗口矩形：`DwmGetWindowAttribute(DWMWA_EXTENDED_FRAME_BOUNDS)` 取可见外框（排除 Win11 不可见阴影边距）；失败回退 `GetWindowRect`。
- 截取内容：优先 WGC `CreateForWindow(hwnd)` 单帧（能拿到被遮挡内容，且不含遮罩）；失败回退 `PrintWindow(hwnd, dc, PW_RENDERFULLCONTENT)`；再失败则从冻结桌面图裁窗口矩形并提示“该窗口可能被遮挡”。
- 录屏窗口模式：WGC `CreateForWindow(hwnd)` 持续会话；窗口大小变化时重建 frame pool；窗口最小化 → 暂停写帧；窗口关闭 → 自动结束并保存。
- Alt+PrtSc：直接进截屏 + 窗口模式，并预先高亮/需要一次点击确认（不静默自动截，避免误触）。

## 5. 截屏编辑器（底部工具条）

选区确认后，底部居中显示 M3 胶囊工具条。**宽度自适应内容**（宽度 = 内容隐式宽 + padding，不超过可用宽 - 48）；放不下时先自动换行，再放不下把低频项收进「更多」菜单；不允许固定 1080 宽导致左右大片空白。工具条不随截图导出。

| 顺序 | 项目 | 行为 |
|---|---|---|
| 1 | 保存 | 写入默认截图目录（PNG）并把合成图写入 `QClipboard::setImage`，关闭遮罩，弹出保存通知（§8/§17.3）；点击通知打开文件所在位置并**选中该文件** |
| 2 | 另存 | 弹出 **Tender 文件夹选择窗口**（`FilePickerWindow` 的 `pickFolder` 模式，起始目录=默认截图目录）；选定文件夹后以默认名 `Screenshot_yyyyMMdd_HHmmss.png`（冲突追加 `_2`）写入并把合成图写入 `QClipboard::setImage`，关闭遮罩，同样弹出带「打开所在位置」的通知并选中该文件；取消/失败留在编辑器 |
| 3 | 仅复制 | 把选区 + 标注合成图写入 `QClipboard::setImage`；关闭遮罩、不写文件（「仅」= 不写文件，复制为三者共有）；弹出通知「已复制到剪贴板」（无文件路径，点击仅关闭通知） |
| — | 分隔 | |
| 4 | 文字 | 点击选区内放置插入点，出现内联多行 `TextEdit`（支持中文 IME）；**Enter 换行**（不提交），**点击空白区域/失焦提交并退出编辑**，Esc 取消当前文本编辑（不退出整张截图）；颜色=文字颜色，字号三档 S/M/L（16/24/36 物理像素，可横条切换）。**点击已有文字可继续编辑**（预填文本、可改字/颜色/字号）；**文本框可拖动**移动位置。文字框/光标/渲染均约束在选区内 |
| 5 | 画笔 | 按住拖动自由手绘折线（`QPainterPath`），圆头圆角；拖动过程实时预览；线宽由「线宽」横条选择（3/6/10，默认 4）；颜色=画笔颜色；只在选区内生效（越界点 clamp/裁剪） |
| 6 | 箭头 | 按住拖动过程**实时显示**箭头（起点固定、箭头头部始终指向当前鼠标点）；松开提交；颜色=箭头颜色；只允许在选区内（起点/终点 clamp 到选区） |
| 7 | 颜色 | 仅对当前激活的 文字 / 画笔 / 箭头（或选中的文字对象）显示；点击弹出**颜色横条**（8 个 M3 预设色 + 自定义 hex），带弹出/收起动效（§17.7）；每种工具各自记住上次颜色（`capture.color.text/pen/arrow`），默认：文字/箭头 `#FFFFFF`（深色底自动描边/阴影提升可读性），画笔 `accent` |
| 8 | 线宽 | 类似颜色的**横条弹层**：横向排列 3 个线宽档位（3/6/10，圆点预览由细到粗），带同款弹出/收起动效；选中项高亮；作用于画笔/箭头/方框/圆框；默认 4（不落在 3/6/10 时显示为最近档或自定义值） |
| 9 | 字号 | 类似颜色的**横条弹层**：横向 S / M / L 三档（16/24/36，用对应字号的「A」或文本预览），带同款弹出/收起动效；作用于当前文字编辑或选中的文字对象 |
| 10 | 橡皮 | **对象橡皮 + 连续接触擦除**：按住鼠标**移动即连续擦除沿途接触到的对象**（不必先单击命中某个对象）；最上层命中优先；从按下点开始沿移动路径做线段-对象命中（`eraseAlong`），不擦背景像素；只在选区内生效 |
| 11 | 框选（方/圆） | 「方框」「圆框」两个独立工具（不是二选一开关）：按住拖动画空心描边，拖动过程实时预览（Shift 约束正方形/正圆）；线宽沿用当前线宽；颜色复用画笔颜色；只允许在选区内（对角点 clamp，超出部分裁剪） |
| 12 | 撤销 | 撤销上一个标注操作（含橡皮删除、文字改色/改字号/移动、对象修改）；`Ctrl+Z`；栈上限 200 |
| 13 | 前进 | 重做；`Ctrl+Y` / `Ctrl+Shift+Z`；有新操作时清空重做栈 |
| 14 | 放弃 | 丢弃全部并关闭；不写文件、不改剪贴板；分层 `Esc` 的最终结果等价（§17.13） |
| 15 | OCR | 对**未加标注的原始选区**做识别，打开结果面板（§7）；快捷键 `O`；顶部可「返回编辑」 |

### 5.1 交互细节

- 工具条出现时默认无工具（仅查看/可继续拖动选区？选区已锁定）；首次点选工具生效；上次使用的标注工具在会话内记忆。
- **全部标注工具仅在选区矩形内生效**（§17.5）：拖动起点在选区外时忽略（或 clamp 到边界）；落点/折线点/箭头终点/形状对角点 clamp 到选区物理矩形；文本编辑框位置 clamp 到选区；渲染/导出继续裁剪到选区；橡皮只命中选区内的对象/命中段。点击选区内/外空白不产生标注。
- **画笔 / 圆框有效**（修复 §17.11 的已知缺陷）：`onPositionChanged` 必须用 MouseArea 自身的 `pressed` 状态驱动拖动（Qt6 QML `MouseEvent` 没有 `pressed` 属性，原实现 `mouse.pressed` 恒为 undefined/false 导致画笔不记点、预览不更新）；圆框必须按当前激活工具判定（原 `addShape()` 只读 `m_shapeKind`，QML 切到 `ellipse` 工具未同步导致圆形画成矩形）。
- 文本输入：QML `TextEdit`（不是单行 `TextInput`）覆盖在画布对应位置，字体、颜色、字号与导出渲染一致；支持 IME 与多行。**Enter/Return 插入换行**；点击空白区域或失焦 = 提交并退出编辑；`Esc` 取消当前文本编辑（不提交本次更改）；失焦提交。点击已有文字对象 = 进入编辑并预填；编辑态改颜色/字号可实时作用于该对象；undo 可撤销修改。**文本框可拖动**：非编辑态（或拖拽边框/把手）按住文字框拖动移动位置（坐标更新计入 undo），拖动时文本随动；编辑态内点击用于定位光标，不触发移动。双击空白/已有文字可快速进入/退出文字编辑（可选增强）。
- 快捷键仅在未处于文本输入时生效：`S` 保存、`C` 仅复制、`T` 文字、`P` 画笔、`A` 箭头、`E` 橡皮、`R` 方框、`Q`/`椭圆键` 圆框（或点击工具条）、`O` OCR、`Ctrl+Z/Y`；`Enter` 在编辑器中不再等同保存（保留给多行文本/选区确认）。
- 标注模型命令化：`AddItem` / `RemoveItems`（橡皮）/ `UpdateItem`（文字内容/颜色/字号/位置）/ `Undo` / `Redo`；撤销橡皮恢复原对象与 z-order；所有修改（含文字编辑/拖动/改色/改字号）都生成历史快照。
- 颜色/线宽/字号弹层：3 个弹层都从工具条上方弹出，带同款缩放+上滑+淡入动效（约 160–220ms，反向收起 120–160ms，`reducedMotion` 时即时；同时只允许一个弹层打开，点击别处/Esc 关闭）。
- 工具条自适应：内容宽度优先，超出可用宽度换行；仍超出则把低频工具收进「更多」；窗口窄/多屏混合 DPI 下不溢出屏幕。
- 导出：`QPainter` 在选区物理像素的 `QImage` 上重放对象，文字/线宽按物理像素；QML 预览与 C++ 渲染共享同一几何（`scale(1/dpr) + translate(-physX,-physY)`），保证所见即所得；拖动过程预览也走同一坐标。
- 选区外区域不参与导出；标注超出选区部分裁剪（双层保证：创建时 clamp + 渲染时裁剪）。

## 6. 录屏

### 6.1 启动与停止

- 顶部模式切到 `录屏` → 选矩形（单屏）或选窗口 → 松开/点击后进入 **3 秒倒计时**，倒计时结束才开始录制。
- 倒计时（规格）：
  - 位置：**截取区域正中央**（矩形选区中心 / 窗口矩形中心）；显示大号 M3 数字 `3 → 2 → 1`，每个数字 1 秒（1000ms），切换动画为轻微放大+淡出（`reducedMotion` 时无动画）；选区边框保持显示，选区外暗化保持；顶部控制条此阶段显示“3 秒后开始 · 取消”（或由倒计时数字替代，不出现暂停/时长）。
  - 倒计时期间**不采集任何画面/音频**，不初始化 WASAPI/WGC 会话，不创建临时文件；录制时长从倒计时结束后的 0 开始；倒计时数字与遮罩均不进成片。
  - 取消：`Esc`、点控制条“取消”按钮或再次按 PrtSc 都会立即结束倒计时、关闭遮罩、不产生文件；锁屏遮罩出现也视为取消（直接退出本次捕获）。
  - 倒计时结束后：遮罩切换为录制态——选区外暗化消失，只保留 1px 边框 + 顶部控制条，同时启动 WGC/D3D11/MF 与音频采集；初始化失败按 §6.2 报错并清理。
- 顶部控制条（居中，位于选区上沿内侧；`WDA_EXCLUDEFROMCAPTURE` 排除出画面）：

| 控件 | 语义 |
|---|---|
| 暂停 / 继续 | 暂停时冻结当前帧（不写帧、不写音频，不推进有效时长）；图标切为播放；继续后时间线无缝续接 |
| 结束 | 停止并保存到默认录屏目录（MP4），清理临时文件，关闭遮罩，提示“已保存 · 点击打开文件夹”；录制时长少于 1 秒时提示过短并询问/直接放弃（默认：<500ms 丢弃并提示） |
| 时长 | `mm:ss`（超过 1 小时 `hh:mm:ss`），按有效录制时长计，暂停不走字 |
| 麦克风 | 开关，**默认关**；开时混入默认录音设备；会话内记住上次选择（写回 `capture.recordMic` 作为下次默认？见 §16：默认每次启动回到需求默认“关”，不做记忆） |
| 电脑声音 | 开关，**默认开**；WASAPI loopback 默认输出端点；无渲染端点时置灰并提示“未找到音频输出设备” |
| 放弃 | 立即停止、删除临时文件、关闭遮罩，不生成成片 |

- 快捷键：`P` 暂停/继续、`Esc` 放弃（两次确认？默认 Esc 直接放弃，控制条有明确按钮；暂停态 Esc 直接放弃）。
- 保存目录：`%USERPROFILE%\Videos\Captures`（已存在），文件名 `Tender_Recording_yyyyMMdd_HHmmss.mp4`，冲突加 `_2`；可在设置改。
- 临时文件：`%LOCALAPPDATA%\Tender\capture\rec-<pid>-<ts>.part.mp4`；`Finalize` 成功后原子改名移动到目标目录；异常退出留下的 `.part.mp4` 在下次启动清理（>24h）。
- 录屏过程中锁屏遮罩出现：自动暂停视频与音频采集，解锁后恢复（有效时长不含锁定期间）；因为锁屏遮罩本身也 `WDA_EXCLUDEFROMCAPTURE`，PIN 不进视频。

### 6.2 视频管线（实现契约）

- 采集：
  - 矩形：WGC `CreateForMonitor(monitor)`（`GraphicsCaptureItem` via `IGraphicsCaptureItemInterop`），在 D3D11 侧裁剪到选区相对显示器的像素矩形；选区必须在单显示器内（§4.2）。
  - 窗口：WGC `CreateForWindow(hwnd)`；`CaptureSession.IsCursorCaptureEnabled(true)`（录屏带鼠标指针）；`IGraphicsCaptureSession3::IsBorderRequired(false)`（Win11 22H2+，避免黄色边框；失败忽略）。
  - `Direct3D11CaptureFramePool::CreateFreeThreaded(DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size)`；`FrameArrived` 回调只取帧并尽快 `Close()`，不与 UI 线程耦合；固定输出 30fps（`capture.recordFps` 可设 30/60；60 仅硬件编码器支持时可用）。
  - 输出分辨率取偶（H.264 要求宽高为偶数），选区奇数边自动向下取偶，并保证 ≥16×16。
- 色彩空间转换：D3D11 Video Device / Video Processor（BGRA → NV12）或等价 shader；失败回退 CPU 转换。`ID3D11Texture2D` staging → `IMFSample`（`MFCreateVideoSampleFromSurface` 或 `MFCreateMemoryBuffer` 拷贝）。
- 编码与封装：`MFStartup(MF_VERSION)`（引用计数，与 FaceEngine 共存，stop 时 `MFShutdown` 平衡）→ `MFCreateSinkWriterFromURL(tmp, ..., sinkAttrs)`（MP4 container；`MF_TRANSCODE_CONTAINERTYPE = MFTranscodeContainerType_MPEG4`）→ 视频流输出 `MFVideoFormat_H264`（Main/High，`MF_MT_AVG_BITRATE` 按像素数取 5–12 Mbps，1080p≈6 Mbps、4K≈16 Mbps；`MF_MT_FRAME_RATE` 30/1；`MF_MT_INTERLACE_MODE = Progressive`），输入 NV12；音频流输出 `MFAudioFormat_AAC`（48000Hz、2ch、128kbps），输入 PCM 16-bit。
  - H.264 编码器分辨率上限按 `MF_MT_MAX_KEYFRAME_SPACING`/编码器返回错误处理：创建失败则按最大 3840×2160 等比缩放（明确提示）或报错退出，不静默卡死。
  - 失败（SinkWriter 创建/BeginWriting/WriteSample 连续失败）→ 弹 M3 错误卡片“录屏初始化失败：<原因>”，清理临时文件，关闭控制条。
- 时间线：统一 `QElapsedTimer` 基准 + 有效时长累加器；
  - 视频按目标帧率在写入线程派发样本，时间戳取有效时间（单位 100ns）；暂停期间不写样本、不推进有效时间；恢复后下一帧时间 = 暂停时时间。
  - 音频按 20ms 块（960 samples @48k）写入同一有效时间线；暂停期间不写；结束前补静音到最后一个视频帧时长，避免音画尾差。
  - `Finalize()` 成功后再改名；`Finalize` 失败 = 不落地目标文件并报错。
- 线程模型：WGC 事件线程（DispatcherQueue 专用线程）→ 帧队列（容量 2–4，丢旧帧防积压）→ 写入线程（SinkWriter 单线程独占）；WASAPI 采集线程 → PCM 环形缓冲 → 写入线程混音；UI 线程只通过 queued signal 更新时长/状态。`IMF SinkWriter` 只在写入线程访问。

### 6.3 音频管线（实现契约）

- 设备：`IMMDeviceEnumerator` 默认渲染端点（loopback）+ 默认录音端点（mic）；`CoInitializeEx` 在采集线程使用 MTA；STOP → 重新初始化（设备变化/拔出后重新取默认端点，失败则关闭对应轨并提示）。
- 电脑声音：`IAudioClient`（共享模式，`AUDCLNT_STREAMFLAGS_LOOPBACK | EVENTCALLBACK`），按设备 mix format（通常 48kHz float32 stereo）捕获；Windows 11 支持 loopback 的 `AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM` 时直接重采样到 48k/16bit；否则手写线性重采样到 48000Hz 立体声 int16。
- 麦克风：事件驱动 capture client；单声道上混双声道，重采样到 48kHz int16；不做回声消除/降噪。
- 实时开关：
  - 录制开始时无论开关状态都建立音频输出流（AAC、48k、双声道），这样录制中切换不需要重建 SinkWriter。
  - 任一轨关闭：客户端停采或忽略其样本，混音器把该轨当静音（写 0）。
  - 两轨都关：写全零 PCM，保证时间线连续。
  - 混音：int32 相加后饱和裁剪到 int16（两轨同时大音量不爆音削波由 `clip` 兜底；可选各 0.5 增益？默认等比直接相加 + 裁剪）。
- 隐私/权限：
  - 麦克风默认关；首次打开时若系统隐私“允许桌面应用访问麦克风”关闭导致 `AUDCLNT_E_DEVICE_INVALIDATED`/激活失败 → 自动关回并提示“无法访问麦克风（系统隐私设置）”。
  - 没有默认录音设备 → 麦克风按钮置灰。
  - 没有默认输出设备 → 电脑声音置灰 + 自动关闭，录屏继续（无音频轨仍可写静音 AAC 或跳过音频轨，默认写静音 AAC 保持容器结构一致）。
- 静音检测可后续增强，不在 v1。

### 6.4 排除自身遮罩

- Capture 的所有顶层窗口（选区遮罩、控制条、编辑器工具条、OCR 结果面板）显示后调用 `SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE)`。
- 录屏视频管线**只走 WGC**（不走 GDI），这样被排除窗口完全消失而不是黑色空洞；验收必须逐帧抽检确认选区顶部无黑块/无工具条残影。
- 该 API 失败时（罕见）降级：录屏时把控制条移到选区外并提示不要拖动选区；遮罩暗化层隐藏。

## 7. OCR

### 7.1 入口

1. PrtSc 顶部模式胶囊第三个 `OCR`：选矩形/窗口 → 立即识别 → 底部结果面板。
2. 截屏编辑器工具条的 `OCR` 按钮：对当前选区原始截图（不含标注）识别 → 结果面板覆盖/替换底部工具条，可“返回编辑”。

### 7.2 识别实现

- 引擎：`winrt::Windows::Media::Ocr::OcrEngine`（本地 WinRT，无网络、无新依赖），在专用 MTA 工作线程中同步完成，结果 queued 回 UI。
- 语言选择顺序：
  1. 设置 `capture.ocrLanguage`（`auto` / `zh-Hans-CN` / `en-US` / `en-GB`；`auto` 时按 `zh-Hans-CN` → 系统用户配置语言 `TryCreateFromUserProfileLanguages()` → `en-US`）；
  2. 语言包不存在时回退 `TryCreateFromUserProfileLanguages()`；都失败 → 结果面板显示“未安装可用的 OCR 语言包”。
- 图像预处理（`QImage` → `SoftwareBitmap`）：
  - 输入为选区原始物理像素（BGRA8888）。
  - `OcrEngine::MaxImageDimension`（通常 2600）：超过则保持宽高比缩小到上限；
  - 最大边 ≤ 1200px 时用平滑缩放放大 2×（小字提升识别率），再交给 OCR；
  - 不做二值化/去噪（WinRT OCR 自处理）；保留以后用 OpenCV 预处理的扩展点。
  - `SoftwareBitmap(BitmapPixelFormat::Bgra8, w, h, BitmapAlphaMode::Premultiplied)` + `CopyFromBuffer`（`CryptographicBuffer::CreateFromByteArray` / `DataWriter`）。
- 结果：按 `OcrResult.Lines` 顺序拼接每行 `line.Text()`，行间 `\n`；保留每行/每词 `BoundingRect` 到结果数据（v1 UI 不展示框，留给后续“点词定位”）。
- 性能：1920×1080 典型 < 300ms；异步执行，期间显示“正在识别…”，不阻塞主线程/输入；可取消（关闭面板丢弃结果）。

### 7.3 结果面板

- 底部 M3 卡片：多行可选中/可编辑的文本区（等宽或系统字体，只读预览？**默认只读以保证所见即所识**，提供“复制全部”即可；需要编辑可“复制全部”后自行粘贴）；
- 按钮：`复制全部`（写文本剪贴板并关闭面板/遮罩）、`返回编辑`（仅截图编辑器进入时有）、`关闭`（Esc）。
- 识别为空：显示“未识别到文字”，不写剪贴板。
- 窗口模式 OCR：使用窗口截取图（同 §4.3）。

### 7.4 已知限制（写入设置页说明）

- 仅印刷体；手写体、艺术字、低对比度、极小字（<10px）识别率下降。
- 不还原表格结构、多栏阅读顺序按 WinRT OCR 行顺序（可能串栏）。
- 系统语言包缺失（如未装 zh-cn）时中文不可识别；不联网下载语言包。
- 仅本机处理，不上传图片或文本。

## 8. 保存、剪贴板与目录

| 动作 | 结果 | 剪贴板 | 遮罩 / 通知 |
|---|---|---|---|
| 保存 | 写 PNG 到默认截图目录；同时把选区 + 标注合成图写入剪贴板；弹出保存通知；点击通知 → 打开所在位置并**选中该文件** | `setImage`（与写盘失败时均不写） | 关闭 / 是 |
| 另存 | 弹出 **Tender 文件夹选择窗口**（`FilePickerWindow` `pickFolder` 模式，起始=默认截图目录）；选目录后以默认名 PNG 保存；同时写入剪贴板；弹出保存通知（点击 → 打开该目录并选中文件） | `setImage`（写盘失败不改） | 成功后关闭；取消/失败留在编辑器 |
| 仅复制 | 不写文件 | `setImage`（选区 + 标注合成位图） | 关闭 / 通知「已复制到剪贴板」（无文件位置，点击仅收起） |
| 放弃 | 不写文件 | 不改 | 关闭 / 无 |
| 录屏结束 | 写 MP4 到默认录屏目录；弹出保存通知（点击 → 打开目录并选中文件） | 不改 | 关闭 / 是 |
| 录屏放弃 | 删除临时文件 | 不改 | 关闭 / 无 |

- 默认目录：
  - 截图：`%USERPROFILE%\Pictures\Screenshots`（设置键 `capture.screenshotDir`）；不存在时自动创建；创建/写入失败弹错误卡片并留在编辑器。
  - 录屏：`%USERPROFILE%\Videos\Captures`（设置键 `capture.recordDir`）。
- 文件名：
  - `Screenshot_yyyyMMdd_HHmmss.png`；同秒冲突追加 `_2`、`_3`。
  - `Tender_Recording_yyyyMMdd_HHmmss.mp4`；同上。
- 格式：截图默认 PNG；另存走文件夹选择，仍输出 PNG（如后续要 JPG，在文件名/格式选择再扩展；dist 图像插件只有 png 内置 + `qjpeg`，不支持 webp）。
- 剪贴板：保存 / 另存 / 仅复制三种动作成功后都写入选区 + 标注合成位图（`setImage`）；「仅复制」只是「不写文件」。OCR「复制全部」写文本剪贴板。捕获开始/放弃/失败都不动用户剪贴板。
- **保存 / 另存 / 仅复制通知**：**复用 Tender 现有右下角通知卡（`NotificationToast.qml`）**——`ShellController::notifications()` 在 capture toast 有效期间追加一个 `kind:"capture"` 项（`appName` 截屏与录屏 / `title` Tender 截屏 / `body` 已保存路径或「已复制到剪贴板」/ 错误时红色样式），与 transfer/routine/system 通知共用同一个 `notificationToastWindow`（右下角、堆叠、动效）；不走系统通知、不进通知中心；由 `CaptureService` 计时 2.5s（错误 4.5s）自动消失（`NotificationToast` 自身 5s 计时对 capture 禁用）。
  - 文案：`已保存到 <路径>` / `已复制到剪贴板`；带文件的成功通知右侧显示「打开所在位置」提示。
  - **点击有文件的通知** → 打开相片所在位置并选中所保存的文件：优先 `ShellController::openFileWindow(folder, fileName)`（Tender 文件窗口定位并选中该文件；若文件窗口不可用则回落 `explorer.exe /select,"<path>"`）。`CaptureService` 需新增 `toastRevealRequested(folder, fileName)` 信号，由 `ShellController` 接线；不再只是打开目录。
  - 仅复制与无文件错误通知点击无副作用（仅收起）；错误提示（写入失败等）用错误样式卡片并停留更久或提供关闭。
  - 保存通知在遮罩关闭后仍可见/置顶（复用现有 `notificationToastWindow` 置顶窗口）。

## 9. 架构与模块落点

### 9.1 新模块（`src/core/`）

| 文件 | 职责 |
|---|---|
| `CaptureModel.{h,cpp}` | 纯 C++ 标注数据模型与渲染：`TextItem` / `PenStroke` / `ArrowItem` / `RectShape` / `EllipseShape`，命令栈 undo/redo，对象橡皮命中测试（点到线段/包围盒/文本矩形），`render(cropImage, scale)` 用 `QPainter` 输出合成图。可单测，无 Qt Quick 依赖 |
| `CaptureWindowList.{h,cpp}` | 当前虚拟桌面可截窗口枚举（z-order、hwnd、title、process、rect、iconKey），过滤规则见 §4.3；纯逻辑 predicate 可单测 |
| `ScreenSnapshot.{h,cpp}` | 虚拟桌面冻结截图：GDI `BitBlt(SRCCOPY|CAPTUREBLT)` 虚拟屏幕 DC → `QImage`（物理像素），提供逻辑↔物理坐标换算、按显示器裁切；不含遮罩（调用时遮罩尚未显示） |
| `OcrService.{h,cpp}` | WinRT OCR 工作线程：QImage → SoftwareBitmap → 文本/行框；取消；语言枚举 |
| `ScreenRecorder.{h,cpp}` | WGC 采集 + D3D11 转换 + MF SinkWriter（H.264/AAC MP4）+ WASAPI loopback/mic 混音；暂停/恢复/结束/放弃；临时文件与原子改名。仅暴露 Qt 状态信号与槽（`begin(Request)`/`pause`/`resume`/`toggleMic`/`toggleSystemAudio`/`stop`/`discard`） |
| `CaptureService.{h,cpp}` | QObject 门面，注册为 QML `Capture`：状态机（idle/selecting/editing/countdown/recording/ocr/saving），选区与窗口列表属性，Q_INVOKABLE 操作（保存/另存/复制/放弃/工具/撤销/重做/OCR/录制控制/打开目录），倒计时定时器（3s，可取消，结束才调 `ScreenRecorder::begin`），文件名与目录逻辑，错误信息 |

### 9.2 改动点

- `src/shell/HotkeyState.{h,cpp}`：`KeySnapshot`、`captureEnabled`、`capture` / `captureWindow` 动作；测试。
- `src/shell/HotkeyHook.{h,cpp}`：`captureTapped(bool)` 信号、分发、Settings 接线。
- `src/shell/ShellController.{h,cpp}`：持有 `CaptureService`；`requestCapture(bool windowMode)`、`closeCapture()`、`findQmlWindow` 支持 capture 窗口、`lockActive` 屏蔽、`updateLockWindowState` 里隐藏 capture 遮罩/暂停录制、退出时 `shutdown` 收尾（放弃录制删临时文件）。
- `src/main.cpp`：构造 `CaptureService`、挂 `Capture` context property、加载 `CaptureOverlay`（通知复用已有 `NotificationToast`）、连接 hook 信号、新增 CLI 探针（§11）。
- `src/core/Settings.{h,cpp}`：新增键（§10.2），QSettings 读写 + notify 信号。
- `qml/CaptureOverlay.qml`（每屏实例，objectName `captureOverlayWindow` + 主屏沿用该名）、`qml/components/CaptureToolbar.qml`、`qml/components/CaptureColorPopover.qml`、`qml/components/CaptureWindowDropdown.qml`、`qml/NotificationToast.qml`（复用，加 `kind:"capture"` 卡）、`qml/pages/SettingsPage.qml`（新增“截屏与录屏”分区）。
- `CMakeLists.txt`：新增 sources / QML；链接补 `mfreadwrite`（必要时 `avrt`）；TenderTests 加入 `CaptureModel` / `CaptureWindowList` 与纯逻辑测试源。
- `tests/test_core.cpp`：新增测试（§13.1）。
- `docs/SPEC-CAPTURE.md`：本文件。

### 9.3 QML ↔ C++ 边界

- 选区绘制、鼠标交互、工具条/控制条/结果面板在 QML；标注对象数据、undo/redo、导出渲染、OCR、录屏、文件落地在 C++。
- QML 通过 `Capture` 的 Q_PROPERTY/Q_INVOKABLE 操作；路径/选区的坐标统一用**虚拟桌面物理像素**（QML 里用 `Screen.devicePixelRatio` 与屏幕原点换算）。
- QML 预览画标注：用 `Canvas` 或轻量 `Repeater + Shape` 读取 `Capture.annotations` 的 QVariantList（每项 `id/type/color/points/...`，随提交变化发 `annotationsChanged`）；预览仅用于交互反馈，最终像素以 C++ `CaptureModel::render` 为准（两者共享同一几何与比例，验收比对）。
- 文本输入框是 QML `TextInput`，提交时把文本、物理坐标、像素字号、颜色交给 `CaptureModel::addText`。

### 9.4 DPI 与多显示器

- Tender 以 Qt6 PerMonitorV2 运行。冻结图与导出图一律物理像素。
- 采用**每屏一个 overlay 窗口**（`QScreen` 几何 × DPR 定位），避免混合 DPI 下单窗缩放错位；所有 overlay 共享 `CaptureService`：
  - 每屏只显示屏幕对应的冻结图裁剪；鼠标事件换算成全局物理坐标；
  - 顶部模式胶囊/选区徽标/底部工具条/录屏控制条只渲染在**交互主屏**（最后一次鼠标所在屏；默认光标所在屏）；
  - 选区可跨屏：四个角的全局物理矩形；暗化用每屏独立遮罩（4 块矩形拼洞，跨屏时按屏裁剪）；
  - 录屏矩形限制单屏（§4.2）。
- 坐标换算工具放 `ScreenSnapshot`（`qScreen` 逻辑几何 → 物理矩形；`QGuiApplication::screens()` + `QScreen::devicePixelRatio`），并配单测（150% 缩放与负坐标副屏）。
- `--grab-window` 只截 QML 窗口自身，可用于验收 overlay 外观；真实截屏结果用文件尺寸/像素校验。

## 10. 数据与状态

### 10.1 状态机

```
idle
  └─ begin(windowMode) → capturing（冻结屏幕；清空旧帧缓存，overlay 仍隐藏）
       └─ → selecting（发布新 sessionToken 后显示遮罩）
            │   ├─ 矩形：拖出选框 → 选框可拖动平移/把手缩放/框外重画（hasSelection=true 但未确认）
            │   ├─ 窗口：悬停高亮 → 点击确认
            │   └─ confirmSelection()（双击框内 / Enter / 确认按钮 / 窗口点击）
            ├─ [截屏] → editing（自适应工具条 + 标注）
            │     ├─ save / saveAs（Tender 选文件夹）/ copy / discard → idle + 通知
            │     └─ ocr → ocrRunning → ocrResult → (copy/close/back→editing)
            ├─ [录屏] → countdown（3s，选区中央）
            │     ├─ 取消/Esc/PrtSc/锁屏 → idle（不建会话、不落文件）
            │     └─ 倒计时结束 → recording
            │           ├─ pause/resume（仍 recording）
            │           └─ stop → finalizing → idle；discard → idle
            └─ [OCR] → ocrRunning → ocrResult → idle / 返回选择
```

- `Esc` 为分层语义（完整表见 §17.13）：先退出当前编辑/关闭弹层/取消当前拖动；再次才取消/放弃本次捕获（countdown = 取消不开始录制；recording = 放弃并删临时文件）。
- 状态在 `CaptureService` 单一维护；QML 只根据 `Capture.state` 与 `Capture.mode` 显示对应界面。选择框的平移/缩放、文本编辑/拖动等交互状态放 `CaptureService` 或在 QML 中同步并通过 Q_INVOKABLE 回写，保证 undo/redo 与导出使用同一份几何。

### 10.2 Settings 键（`%APPDATA%\Tender\` INI）

| 键 | 默认 | 说明 |
|---|---|---|
| `capture.prtsc` | `true` | 接管 PrtSc / Alt+PrtSc |
| `capture.lastMode` | `screenshot` | `screenshot` / `record` / `ocr` |
| `capture.lastSelect` | `rect` | `rect` / `window` |
| `capture.screenshotDir` | 空（= `%USERPROFILE%\Pictures\Screenshots`） | 默认截图目录 |
| `capture.recordDir` | 空（= `%USERPROFILE%\Videos\Captures`） | 默认录屏目录 |
| `capture.recordFps` | `30` | 30 / 60 |
| `capture.recordSystemAudio` | `true` | 录屏默认电脑声音（每次开始回到该默认值，不记忆上次） |
| `capture.recordMic` | `false` | 录屏默认麦克风（同上，默认关） |
| `capture.ocrLanguage` | `auto` | `auto` / `zh-Hans-CN` / `en-US` / `en-GB` |
| `capture.color.text` / `.pen` / `.arrow` | `#FFFFFF` / accent / `#FFFFFF` | 各工具上次颜色（hex） |

- 文件名字符串写 QSettings 需 C++ `setValue`（避免 INI 逗号/引号解析问题，遵守 `skill://tender-shell-integration` 记录）。
- 设置页“截屏与录屏”分区：PrtSc 接管开关；默认截图目录/录屏目录（点行调用 `Picker` 的 `pickFolder`）；录制帧率 30/60；OCR 语言；一段限制说明（§7.4 + §3.3）。

## 11. CLI 探针（沿用仓库探针与 `--grab-window` 惯例）

| 选项 | 作用 |
|---|---|
| `--capture-window-list <file.json>` | 输出当前可截窗口列表（hwnd/title/process/rect/className/zorder），退出；用于核对过滤与 DWM 外框 |
| `--capture-preview <screenshot\|record\|ocr> [--capture-preview-file <png>]` | 用合成测试背景图显示 Capture overlay（不真正抓屏，便于无人值守截图）；`--grab-window captureOverlayWindow --grab-file ...` 抓外观 |
| `--capture-render-probe <out.png>` | 无窗口：构造 800×600 测试画布，依次画文字/画笔/箭头/矩形/椭圆、橡皮删一条、undo/redo 各一次，再导出 PNG；供像素/尺寸断言 |
| `--ocr-probe <image> <out.json>` | 对图片跑 OCR，输出 `{lang, ms, text, lines:[{text,x,y,w,h}]}`；用于验收语言包与识别文本 |
| `--record-probe <seconds> <out.mp4> [--record-rect x,y,w,h \| --record-window <hwnd>] [--record-mic] [--record-system-audio] [--record-pause-ms N] [--record-countdown-ms N]` | 无遮罩直接跑 `ScreenRecorder` 固定时长录制，输出统计 JSON（视频帧数、音频采样、有效时长、文件大小、编码器/设备名、倒计时耗时）；加 `--record-countdown-ms 3000` 可验证倒计时等待与最终时长不含倒计时；用于 CI/自动化验收 |
| `--capture-probe-file <json>` | 输出最近一次 PrtSc 捕获记录（模式、选区、耗时）供 hook 实测断言；配合 `--hook-probe` 观察 `vk=0x2c swallow=1 action=capture` |

## 12. 边界与已知限制

- 录屏单屏矩形（跨屏合成 M5 可选）；窗口可在屏间移动（WGC window item 跟随窗口）。
- 受保护内容（DRM/银行 App/FLAG_SECURE 类窗口）会被捕获为黑帧，无法绕过。
- 提权窗口（管理员运行的窗口）：Tender 非提权时遮罩可能拿不到键盘焦点（复用 `LockService` 的 `AttachThreadInput + SetForegroundWindow + SetWindowPos TOPMOST` 兜底）；截取其内容一般可行。
- 窗口被最小化时不在窗口列表中；录制中最小化 → 暂停写帧；关闭 → 自动结束保存。
- 系统休眠/锁屏/显示器分辨率变化：录制暂停并尝试重建 frame pool；重建失败按失败结束（保留已写内容尝试 Finalize）。
- HDR 屏幕按 SDR 捕获；屏幕旋转/缩放修改后坐标失效（录制中变更按重建/失败处理）。
- 麦克风与系统声音同时开启会有本机回放回声（loopback 会录进扬声器播放的麦克风？实际是系统声音，不涉及）；不做 AEC。
- 文字输入依赖 QML 输入法；全屏 overlay 需抢焦点（`activateWindow` + `forceForeground`），否则中文输入法候选窗不出现。
- 录屏编码 CPU/GPU 占用：1080p30 目标 < 10% CPU（本机 Iris Xe 硬件编码优先）；60fps 或 4K 允许更高。
- 不接管 Win+Shift+S / Win+PrtSc；不修改系统 Snipping Tool 设置。

## 13. 测试与验收

### 13.1 单测（`tests/test_core.cpp`，不依赖真屏/真声卡）

- `HotkeyState`：无修饰 PrtSc → `swallow=true, action="capture"`；key-up 吞；按住自动重复不重复触发；Alt+PrtSc → `"captureWindow"`；Win+PrtSc 仍转发；Shift/Ctrl+PrtSc 放行；`captureEnabled=false` 放行；注入事件忽略；`reset()` 清锁存。
- `CaptureModel`：添加/撤销/重做/新操作清 redo；橡皮命中（线段距离、箭头、矩形/椭圆包围盒、文本矩形）；z-order 删除与恢复；空栈行为；导出图尺寸 = 选区物理尺寸（150% 场景）；裁剪超界标注；文本渲染非空像素。
- `CaptureWindowList`：候选过滤 predicate（visible/cloaked/minimized/own/tool/shell/owner dialog）。
- 文件名生成/冲突递增/目录创建失败；截图路径默认值；坐标换算（`QScreen` 逻辑→物理）不依赖真屏的部分用纯函数测试。
- OCR 文本拼行 helper；录音时间线 helper（暂停/恢复有效时长、视频帧时间戳、音频样本数换算、静音混音裁剪）。
- `Settings` 新键默认值与读写。

### 13.2 探针 / 自动化

- `--capture-render-probe` 生成 PNG，校验尺寸、非白像素/各工具颜色存在；`--capture-window-list` 核对当前窗口与 DWM 外框；`--ocr-probe` 用本机渲染的中英文测试图断言文本包含关键字；`--record-probe 3` 生成 MP4，用 ffprobe 校验 `h264`/`yuv420p`/`aac`/`48000`/时长≈3s/宽高偶数，暂停测试有效时长≈录制时间−暂停时间；加 `--record-countdown-ms 3000` 断言墙钟等待≥3s 且成片时长仍≈3s（倒计时不计入）；`--capture-probe-file` + SendInput 注入真实 VK_SNAPSHOT（非注入标记）核对 hook 探针 `vk=0x2c swallow=1 action=capture`。

### 13.3 真机手工验收清单（本机 2240×1400 @150%，单屏）

1. PrtSc → 遮罩 250ms 内出现；系统 Snipping Tool 不弹出；`--grab-window captureOverlayWindow` 截图与屏幕一致。
2. 矩形框选 800×600 → 拖动过程中实时显示选框与尺寸；松开后框可框内拖动平移、边角把手缩放、框外重画；双击/Enter/确认进入编辑；底部工具条宽度自适应内容。逐项验证（第二轮 §17 全项）：文字（中文 IME、英文、Enter 换行、点击空白退出、点已有文字继续编辑、改色改字号、文本框拖动）、画笔（拖动实时出线）、箭头（拖动实时显示且指向鼠标）、颜色/线宽/字号横条弹层与动效、橡皮按住划过连续清除（不要求先点中对象）、方框、圆框、撤销/重做（含文字修改与移动）、放弃（无文件、剪贴板未变）；所有标注不得越出选区；Esc 分层逐级生效。
3. 保存 → `Pictures\Screenshots\Screenshot_*.png` 存在、尺寸 800×600、标注在图中；弹出通知，点击通知打开所在位置并选中该文件；另存 → 弹出 Tender 文件夹选择窗口，选定目录后保存并同样通知+定位选中；仅复制 → 粘贴到画图/QQ 得到带标注图、没有生成文件，并弹出「已复制到剪贴板」通知；再次按 PrtSc 不闪现上次截图。
4. 窗口模式：悬停高亮、点击截取（含被其他窗口遮挡的场景）、顶部下拉列表选后台窗口；Alt+PrtSc 进入窗口模式；截图不含遮罩/高亮框。
5. OCR：截取设置页中英文文字 → 识别结果正确率可读、复制到剪贴板文本一致；编辑器 OCR 忽略已画标注；空图提示“未识别到文字”；`--ocr-probe` 通过。
6. 录屏：选窗口/矩形 → **选区中央 3 秒倒计时 3→2→1**（可 Esc/取消，取消后无文件、无 `.part.mp4`、剪贴板未变）→ 倒计时结束才开始采集并变顶部控制条（暂停/结束/时长/麦克风默认关/电脑声音默认开/放弃），时长从 00:00 开始；倒计时期间按 PrtSc 取消而非重开；暂停 2s 时长停走、恢复续录；播放系统提示音验证有声；开麦克风说话验证混入；关闭电脑声音后静音；结束 → `Videos\Captures\Tender_Recording_*.mp4` 可播放、时长不含倒计时、无遮罩/倒计时数字/工具栏、无黑块；放弃 → 无文件无残留 `.part.mp4`。
7. 录屏期间锁屏遮罩出现 → 视频与音频暂停、锁屏画面/PIN 不进视频，解锁恢复；锁屏时 PrtSc 不弹遮罩。
8. 双击/拖动 overlay 边缘不崩溃；多屏/改缩放（如可测）坐标不错位；Tender 退出/被结束时录制临时文件清理。

### 13.4 门禁命令

```
cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8
ctest --preset windows-msvc-release --output-on-failure
```

通过后按 `skill://tender-shell-integration` 自动部署到 `dist/Tender.exe` 并核对 SHA/进程。

## 14. 里程碑

| 里程碑 | 内容 | 验收 |
|---|---|---|
| M1 | PrtSc/Alt+PrtSc Hook + 冻结截图 + 矩形/窗口选区（含下拉列表）+ 保存/另存/仅复制 + 设置与探针 | 真机截屏、窗口截取、剪贴板/文件、hook-probe |
| M2 | 标注编辑器：文字/画笔/箭头/颜色/橡皮/方+圆/撤销/前进/放弃 + QPainter 导出 + 单测 | `--capture-render-probe` + 真机逐工具验收 |
| M3 | WinRT OCR：OCR 模式 + 编辑器入口 + 结果面板 + 复制 + 探针 | `--ocr-probe` + 真机中英文识别 |
| M4 | 录屏视频：WGC + D3D11 + MF SinkWriter（H.264/MP4）+ 选区中央 3s 倒计时（可取消）+ 控制条（暂停/结束/时长/放弃，无音频） | `--record-probe` + ffprobe + 真机播放 |
| M5 | 录屏音频：WASAPI loopback + mic + 混音 + 实时开关 + 锁屏自动暂停 + 性能/稳定性/跨屏（可选）+ 设置页分区收尾 | 带声音验收清单全过 + CPU 指标 |
| M6 | **第二轮交互打磨（§17）**：选框拖动/缩放 + 水滴动效 + 通知定位选中 + Tender 选文件夹另存 + 标注选区约束 + 颜色/线宽/字号横条弹层（带动效）+ 不闪旧帧 + 自适应工具条 + 橡皮连续擦 + 画笔/圆框/箭头修复 + Esc 分层 + 文字多行编辑/拖动/继续编辑 | §17.16 单测 + 真机手工验收清单全过 |

## 15. 风险与对策

| 风险 | 等级 | 对策 |
|---|---|---|
| WGC 事件/DispatcherQueue 线程模型踩坑 | 中 | 专用线程 + `CreateFreeThreaded` + 帧队列容量 2；先用 `--record-probe` 无 UI 打通再进 overlay |
| H.264 编码器初始化/分辨率限制失败 | 中 | 明确错误提示 + 自动缩放到 4K 上限 + 软件 MFT 回退；绝不静默黑屏 |
| BGRA→NV12 转换性能不够 | 中 | D3D11 Video Processor/着色器；CPU 转换仅作回退；1080p30 性能验收 |
| 遮罩被录进视频/黑块 | 中 | `WDA_EXCLUDEFROMCAPTURE` + 仅 WGC 采集；逐帧抽检；失败时控制条移出选区 |
| 音频设备拔出/切换/隐私拒绝 | 中 | 每轨独立容错，失败轨置灰并继续；录制中设备失效重新取默认端点或静音该轨 |
| 混合 DPI 坐标错位 | 中 | 每屏 overlay + 物理坐标统一 + 150% 真机验收 |
| 全屏 overlay 抢不到焦点（提权窗口） | 中 | 复用 LockService 的 `AttachThreadInput + SetForegroundWindow + SetWindowPos TOPMOST`；鼠标点击自愈 |
| OCR 语言包/精度预期过高 | 低 | 启动检测可用语言；设置页写清限制；`--ocr-probe` 量化 |
| 内存/磁盘增长（长时间录制） | 低 | 帧队列有界；实时写文件不进内存；SinkWriter 直写磁盘；临时文件清理 |
| Hook 与系统截屏冲突 | 低 | 仅接管纯 PrtSc/Alt+PrtSc；Win+Shift+S/Win+PrtSc 放行；hook-probe 真机验证 |

## 16. 默认决定（如无异议按此做）

1. **入口**：PrtSc 打开遮罩，顶部 `截屏 | 录屏 | OCR` 胶囊切换；Alt+PrtSc 直接进截屏+窗口模式；不新增全局热键。
2. **默认保存**：截图 `%USERPROFILE%\Pictures\Screenshots\Screenshot_yyyyMMdd_HHmmss.png`；录屏 `%USERPROFILE%\Videos\Captures\Tender_Recording_yyyyMMdd_HHmmss.mp4`。
3. **录屏触发**：选完区域/窗口 → 选区中央显示 3 秒倒计时（3→2→1，可 Esc/取消/PrtSc 取消）→ **倒计时结束才开始录制与采集**；倒计时不计入时长、不进视频；暂停/结束/放弃都在顶部控制条。
4. **音频默认**：麦克风关、电脑声音开；录制中可实时切换（静音写零）；不记忆上次开关，每次录制回到默认。
5. **橡皮**：对象级整条删除（不是像素擦除）。
6. **形状**：“框选（圆与方）”实现为矩形/椭圆两个空心描边子模式，颜色复用画笔色。
7. **OCR**：仅 Windows 本机 OCR，`auto` 默认 zh-Hans-CN/en-US/en-GB；结果只读 + 复制全部；编辑器 OCR 不对标注做识别。
8. **其它系统截屏**：Win+PrtSc、Win+Shift+S 不接管，保持原生。
9. **录屏多屏**：v1 矩形限制单屏（自动吸附），跨屏合成作为 M5 可选项。
10. **优先级**：M1→M2→M3→M4→M5 顺序落地；M1–M3 先交付可用截屏与 OCR，再做录屏。

---

## 17. 第二轮交互修订（2026-12-21，待实现）

> 来源：第一轮实现后的用户真机体验反馈（逐条转写并规范化为 R1–R16），加上自行补全的打磨项（§17.12）。
> **冲突处理**：本节明确的条款覆盖前文旧条款（尤其 §4.2「松开即确认/不做把手」、§5 的固定宽度工具条/另存 saveFile、§5.1 单行 TextInput、§8 通知打开文件夹、§10.1 Esc 语义）。

### 17.1 选框实时可见 + 选区可拖动/缩放（R1/R14）

- 拖动矩形时**实时**显示选框（2px accent 边框 + 选区外暗化开洞 + 实时 `宽 × 高` 徽标）；松开后选框不消失、不立刻确认，而是进入可调整态（详见 §4.2）。
- 框内按住拖动平移整个选区（保持尺寸、clamp 在虚拟桌面物理边界内；类似 Dyn 裁剪框）；框边/四角把手缩放（8 热区、最小 16×16、Shift 等比、自动归一化方向）；框外拖动重新画框；方向键微调（1px，Shift 10px）。
- 确认方式：双击框内 / `Enter` / 选区下方或顶部「确认」按钮；窗口模式点击窗口即确认。确认后选区锁定进入编辑/倒计时/OCR（标注坐标以确认时的选区为基准，不在编辑中重映射）。
- 跨屏平移/缩放：四角坐标用虚拟桌面物理像素；每屏 overlay 各自裁剪显示选框与暗化；录屏 mode 确认时按最大交集吸附到单屏。
- 实现要点：选区调整 helper 做成纯 C++（`SelectionRect::moveBy` / `resizeHandle` / `clampTo` 等）以便单测；QML 侧维护 drag 状态（`dragMode: new|move|resize` + 当前 handle），仅调用 `Capture` 的 `updateSelection`/`confirmSelection`；拖动过程高频重绘合并（见 §17.12）。

### 17.2 模式切换 / 矩形窗口切换「水滴」动效（R2）

- 顶部两组分段控件（`截屏|录屏|OCR` 与 `矩形|窗口`）的选中背景为共享的「水滴」指示器（每个控件组一个）：切换时指示器从旧段位置拉长滑向新段（横向拉伸 ~1.2–1.35× 后回弹收束），圆角保持 `shapeFull`，不做双色叠影交叉淡入；文字颜色 160ms 过渡。
- 时长 ~260–320ms，`OutBack`/M3 expressive spatial 曲线（overshoot≈1.05）；`App.reducedMotion` 时立即切换；窗口宽度变化（文字测量）时指示器尺寸跟随目标项。
- 两个控件组共用同一可复用实现（`CaptureDropletBar` / 内联组件），避免两套参数漂移；切换模式仍写回 `capture.lastMode` / `capture.lastSelect`。

### 17.3 通知与定位选中 + 另存选文件夹（R3/R4）

- **保存 / 另存 / 仅复制**成功后都必须弹通知（复用 Tender 现有右下角通知卡 `NotificationToast`，经 `ShellController::notifications()` 的 `kind:"capture"` 项）：
  - 保存/另存：文案「已保存到 …」+ 右侧「打开所在位置」；点击通知 → 打开相片所在目录并**选中该文件**（优先 `ShellController::openFileWindow(folder, fileName)`；不可用回落 `explorer.exe /select,"<path>"`）。
  - 仅复制：「已复制到剪贴板」；无文件位置，点击仅收起。
  - 录屏结束同样弹出可定位选中的通知；放弃无通知。
  - 实现：`CaptureService` 新增 `toastRevealRequested(QString folder, QString fileName)`（或把 folder/fileName 附加到 toast 状态）；`NotificationToast.qml` 的 capture 卡点击/「打开所在位置」调用 `App.activateCaptureNotification()` → `Capture.revealToastFile()` → `toastRevealRequested` → `ShellController` 调 `openFileWindow(dir, fileName)`。失败/错误通知用错误样式并停留更久。
- **截图另存改为 Tender 选文件夹窗口**（R4）：点击「另存」→ 调 `ShellController::pickCaptureSaveDir()`（内部用 `openPickerInternal("pickFolder", "", defaultDir, "capture.saveAs")`）→ `FilePickerWindow` 选定目录 → 在 `handlePickerResult` 中调用 `Capture.saveToPath(QDir(dir).filePath(defaultFileName))`（冲突追加 `_2`）→ toast + 选中。取消时留在编辑器；不再使用 overlay 内的自定义路径输入框（删除 `saveAsOpen` 对话框）。若用户要求文件名/格式编辑，作为后续增强（本次按选目录 + 默认 PNG 文件名）。
- 设置页目录选择仍走已有 `capture.dir:*` picker requester（已实现，不动）。

### 17.4 底部工具条宽度自适应（R9）

- 工具条宽度 = 内容隐式宽度 + padding（不再固定 `min(width-48, 1080)`）；最大不超过所在屏可用宽 − 48。
- 溢出策略：先换行（Flow），仍超出（如窄屏/高 DPI）把低频工具（线宽/字号/OCR/重做等）收进「更多」弹出菜单；核心（保存/另存/仅复制/放弃）始终可见；不能覆盖选区或超出屏幕边界。
- 文字/图标间距随可用宽收紧一档；隐藏工具不占位；弹出层（颜色/线宽/字号/更多）锚定工具条上方且被屏幕边界 clamp。

### 17.5 标注严格限制在选区矩形内（R5）

- 适用于全部标注工具：文字、画笔、箭头、矩形、椭圆、橡皮（以及对象选择/拖动）。
- 规则：
  - 起点在选区外 → 忽略本次操作（文字点击选区外不创建；画笔从边界外进入时从进入选区的点开始采集，至少 2 点才成笔）。
  - 所有创建/更新点 clamp 到选区物理矩形：文字锚点 clamp 保证文本起始点在选区内（文本框渲染仍裁剪到选区）；画笔每个点 clamp 或仅保留选区内段；箭头终点 clamp；形状对角点 clamp；橡皮只对选区内的命中生效。
  - 渲染/导出继续用 clip 到选区（双保险）；QML 预览与 C++ 导出一致。
  - 文字拖动/编辑时坐标同样 clamp，不能把文本框拖出选区（允许部分裁剪但锚点必须在选区内，或整框 clamp 到选区 —— 取整框 clamp 到选区更直观）。
- 现有 `CaptureModel` 保持物理坐标全局制；限制在 `CaptureService` 入口处统一 `clampPoint/clampRect` 处理，避免每个工具各写一遍。

### 17.6 线宽 / 字号横条弹层（R6）

- 线宽与字号不再点击循环切换，改为与颜色一致的**横条弹层**（从工具条上方弹出，横向一排选项）：
  - 线宽：3 档 `3 / 6 / 10`（圆形点由细到粗预览；当前值高亮；默认 4 时显示为「4」或最近档，自定义值可保留）；作用于画笔/箭头/方框/圆框。
  - 字号：3 档 S/M/L = `16 / 24 / 36`（用对应大小「A」或文本预览；当前值高亮）；作用于当前文字编辑或选中的文字对象。
- 颜色横条：8 个 M3 预设色 + 自定义 hex 输入（保留现有）；仅当激活 文字/画笔/箭头 或选中文字对象时显示。
- 三类弹层互斥（同时只开一个）；点击外部/Esc 关闭；选中后不自动关闭颜色（可连续试色）但线宽/字号点击即选并收起（或均保持打开，实现取一并在 QML 统一）。

### 17.7 弹层动效（R7）

- 颜色 / 线宽 / 字号三个弹层统一动效：打开 180–220ms：`opacity 0→1` + 自工具条方向上滑/向上弹 `translateY 8px→0` + `scale 0.94→1`（`OutCubic` 或 M3 expressive fast spatial）；收起 120–160ms 反向（`InCubic`，不弹跳）；锚点跟随所属按钮。
- 弹层出现时按钮状态联动（active 高亮同 17.2 水滴或简单 background 过渡）；`App.reducedMotion` 时改为即时显示/隐藏。
- 「更多」菜单与窗口下拉列表沿用同类动画参数；不得阻塞 Canvas 重绘。

### 17.8 再次截取不闪现上次内容（R8）

- 问题现象：第二次 PrtSc 时遮罩先显示旧冻结帧/旧选区/旧标注，再被新帧替换（视觉「闪一下」）。
- 修复规格：
  - `CaptureService::begin()` 开始时立即清空 `m_desktop`、`m_screenCrops`、`m_windowImage`、`m_selection`、`m_model`、`ocr*`，把 `sessionToken` 置 0（或递增到不可复用值）并发出 `screensChanged`；此时 overlay 仍保持隐藏。
  - 完成 `captureVirtualDesktop()` + 窗口枚举后，**一次性**设置新帧/新 screens/新 token（递增）再发 `overlayShowRequested()`；`ShellController::showCaptureOverlays()` 最后才 show。
  - QML `Image.source` 绑定 `captureState !== "idle" && Capture.sessionToken > 0`；空闲/隐藏时 source 为空字符串；`cache: false`；provider 对任何旧 token/crop 返回空图而不是旧缓存；overlay `visible`/`opacity` 不依赖旧帧残留。
  - `finishSession()/abortCapture()` 同步清空帧与选区，避免下次残留；同时确保隐藏时 QML 不保留上一帧纹理。
  - 验收：连续两次 PrtSc（中间换不同桌面内容）逐帧抓屏 overlay 首次可见帧即为新内容，无旧标注/旧暗化/旧选区闪现；`--capture-preview` 两次不同合成图同理。

### 17.9 橡皮按住移动连续擦除（R10）

- 按下即进入连续擦除（无需先点中某个对象）：按下点在选区内 → `eraseAt(start)`（命中则删）；随后每次 pointer move 调用 `eraseSegment(last, current)`，沿路径把接触到的所有对象整条删除（最上层优先，不擦背景）；松开结束。
- 穿透式擦除：一次划过多对象全部删除；快速移动时用相邻采样点线段检测（`eraseAlong` 已支持线段-对象求交，修正 QML 侧 `pressed` 传参 bug 后生效）。
- 只在选区内生效：线段与选区外部分裁剪/忽略；命中测试不因手抖断触（合并 pointer 采样，若两次事件距离过大按线段处理）。
- 每次删除批次合并进一次 undo（一次连续擦除生成一个历史快照），撤销恢复全部被擦对象及 z-order。

### 17.10 文字对象完整编辑（R15/R16）

- **创建/编辑**：工具为文字时点击选区内空白 → 新建内联 `TextEdit`（多行、IME、支持中文）；点击已有文字对象（工具为文字，或点击文字命中）→ 进入编辑并预填内容（可改字、改颜色、改字号）。
- **Enter/Return 换行**（多行文本）；提交 = 点击选区外/空白区域（非文字对象处）或失焦或点其他工具/保存；`Esc` 取消当前文本编辑（回滚未提交改动，回到编辑态/清除新建空文本）。
- **文本框可拖动**：文字对象外围/拖动把手或非编辑态按住文本框拖动可移动位置（实时预览，松开写入 undo）；编辑态内部点击只移动光标不移动框；拖动坐标 clamp 到选区。
- **颜色/字号**：编辑态切换颜色/字号实时应用到正在编辑的文字；选中非编辑态文字对象时颜色/字号弹层作用于该对象（`UpdateItem` + undo），同时工具条显示其当前色/字号。
- **数据模型**：`CaptureModel` 增加 `updateText(index, text, color, fontSize)`、`moveText(index, newPos)`（或通用 `updateItem(index, CaptureItem)` / `translateItem(index, delta)` + `hitTestIndex(point)` 返回最上层命中索引）；多行要支持 `\n` 的渲染（`QPainter::drawText(QRectF, flags, text)` 已支持多行，但需按行测宽/高做文本包围盒与命中矩形）与 QML 预览多行绘制；`CaptureItem::text` 保留 `\n`，高度按行数计算。
- QML 侧 `TextInput` 换成 `TextEdit`（`WrapMode` 视需要；`Keys.onReturnPressed` 不提交）；编辑框位置/字体 pixelSize 按 `Capture.textSize / dpr`；点击空白用全屏 MouseArea 判断是否命中当前文字框。
- 选中态视觉：选中文字对象加 accent 虚线框/角点或半透明边框；非选中回到普通渲染；导出不包含选中框。

### 17.11 画笔 / 圆框 / 箭头拖动修复（R11/R12）

根因（已从当前代码取证，下一轮先修这三处）：

1. **`qml/CaptureOverlay.qml:616` 用 `mouse.pressed` 驱动拖动**。Qt 6 QML `MouseEvent` 没有 `pressed` 属性（只有 `buttons`/`button`），`mouse.pressed` 恒为 `undefined` → falsy：
   - `onPhysicalMoved` 开头 `if (!isEditing || !pressed) return` 直接返回 → 画笔只在按下时记 1 个点（`penPoints.length < 2` 不落笔 → **画笔失效**）；箭头/方框/圆框/选框的 `dragCurrent` 不更新（预览冻结在起点），松开时用 release 坐标一次性落最终形状（**箭头松开后直接指向终点**）；选框拖动也无实时（R1）。
   - 修法：`onPositionChanged: function(mouse) { win.onPhysicalMoved(..., surface.pressed) }`（或 `mouse.buttons & Qt.LeftButton`）；统一在 QML 用 `surface.pressed` 判定；同时把该参数命名 `dragging` 避免再次误用。
2. **圆框画成矩形**：`CaptureService::addShape()` 用 `m_shapeKind`（默认 "rect"），QML 只调 `setTool("ellipse")` 从未 `setShapeKind("ellipse")` → 椭圆变成矩形。修法：`addShape()` 直接按 `m_activeTool == "ellipse"` 判断（或 `setTool("rect"/"ellipse")` 时同步 `m_shapeKind`，并把 `shapeKind` 从属性/接口移除统一工具名）；QML 预览画椭圆、C++ 导出画椭圆、命中测试一致。
3. **箭头实时预览与方向**：修复 1 后，拖动过程 Canvas 每帧画 `dragStart → dragCurrent` 的直线 + 实心三角头（头部方向 `atan2(cur.y-start.y, cur.x-start.x)`，始终指向当前鼠标）；松开后才提交 `addArrow` 并清空临时状态；`dragCurrent` 变化需触发 `canvas.requestPaint()`（已在 handler 中调用）；预览线/头 style 与导出同色同宽；起点在选区外忽略、终点 clamp 到选区。
- 顺带修复：画笔/框/箭头的 QML 预览与 C++ 渲染几何一致（同一物理坐标系），`penPoints`/`dragCurrent` 属性变更的绑定重绘（若 Canvas 在 Cooperative 模式下拖影，改 `renderStrategy: Canvas.Immediate` 或拖动期间显式 `markDirty`+`requestPaint` 并合并到 ~60fps）。

### 17.12 自行补全的打磨项（未点名但同轮一并做）

- **选区/标注几何抽纯函数**：`SelectionGeometry`（move/resize/clamp、命中热区、min size、跨屏裁切）与 `AnnotationGeometry`（clamp 到选区、文本多行包围盒、箭头头部命中）放 C++ 单测覆盖，避免 QML 与导出各算一份。
- **光标形状**：按工具/悬停目标切换（选区 move = SizeAll/ClosedHand；handles = 对应 resize 方向；文字 = IBeam；画笔/箭头/形状 = CrossCursor；橡皮 = 自定义/Cross；可点击文字 = IBeam/PointingHand）。
- **选区交互反馈**：拖动/缩放时显示尺寸徽标与参考边；按住 Space/Alt 临时切换「平移选区」；双击框内确认、双击文字编辑/结束（可选）；拖动时禁用 hover 窗口高亮（window mode）。
- **撤销粒度**：连续橡皮划动合并为 1 次 undo；文本编辑提交生成 1 次 update（取消不产生历史）；拖动文字只在松开时提交 1 次；颜色/字号切换选中文字各为 1 次（可合并连续试色？取连续操作一条，若实现复杂先每条一次）。
- **弹层互斥与焦点**：点击工具条/弹层不提交正在编辑的文本（或先提交再操作，需统一）；弹层打开时键盘快捷键不穿透；TextEdit 聚焦时全局快捷键禁用。
- **IME/焦点**：overlay 抢到前台后 `rootItem.forceActiveFocus()`；TextEdit 获得焦点时发 `Qt.ImmediateFocus`/确保输入法候选窗；失焦提交逻辑防重入（提交中不再触发）。
- **回退/取消**：选区调整中的 Esc 取消当前调整恢复上一有效选区；文本框拖动中 Esc 取消拖动；弹层 Esc 只关弹层。
- **错误与空状态**：保存失败（权限/目录只读）弹错误通知并留编辑器；选文件夹取消无副作用；剪贴板失败提示；无可用窗口时窗口下拉空态文案。
- **录屏/OCR 联动**：选区可调整同样适用于录屏（确认后倒计时，倒计时期间 Esc/PrtSc 取消）与 OCR（确认后识别）；倒计时/识别中不显示编辑工具条；录制中不显示选区拖动（锁定）。
- **性能**：拖动/画笔移动合并 pointer 采样（按物理距离 ≥1px 才加点，或每 ~8ms 批处理）；Canvas 只重绘 overlay 所在屏；大选区（4K/多屏）预览裁剪到当前屏可见区域，避免整虚拟桌面重绘。
- **可访问/一致性**：颜色/线宽/字号弹层按钮带文本标签与 tooltip；键盘可达（Tab 聚焦、方向键选择）；`App.reducedMotion` 全动效降级。
- **文档/探针**：更新帮助页/设置页说明（选区可拖动、Esc 语义、文本 Enter 换行）；扩展 `--capture-render-probe`（多行文本、移动/改色/改字号、选区裁剪）；新增 `--capture-selection-probe`（纯几何）；必要时 `--capture-preview` 支持注入一个默认选区以抓编辑态 UI 截图（`--capture-preview selection x,y,w,h` 或 `--capture-preview-state editing`）。

### 17.13 Esc 分层语义（R13，完整表）

按优先级从高到低，每次 Esc 只处理最内层一项；处理完事件即消费（`event.accepted=true`），不继续传播：

| 顺序 | 当前状态 | Esc 行为 |
|---|---|---|
| 1 | 文字编辑中（新建或改已有） | 取消本次文本编辑（新建则丢弃空文本；改已有则还原进入编辑前内容/颜色/字号），回到编辑态，不关闭遮罩 |
| 2 | 文字框拖动 / 标注拖动 / 橡皮擦动 / 选区拖动或缩放中 | 取消当前拖动，恢复拖动前状态（选区恢复上一有效选区），不关闭遮罩 |
| 3 | 颜色 / 线宽 / 字号 / 更多 / 窗口下拉 / 保存对话框打开 | 仅关闭该弹层/对话框 |
| 4 | selecting（无论是否有选区，且不在拖动） | 退出截屏：清除选区并关闭遮罩（不写文件、不改剪贴板）；或若为 window mode hover 则清除高亮后关闭 |
| 5 | recording（未暂停） | 等同「放弃」：立即停止、删除临时文件、关闭遮罩（若实现二次确认，第一次弹确认条、第二次/确认才放弃；默认直接放弃，控制条也有「放弃」按钮） |
| 6 | countdown | 取消倒计时并关闭遮罩（不开始录制、不建文件） |
| 7 | ocrRunning | 取消识别：若来自编辑器则回 editing，否则关闭遮罩 |
| 8 | ocrResult | 关闭结果面板：来自编辑器 → 返回 editing；OCR 模式 → 关闭遮罩 |
| 9 | editing（无文本编辑/无弹层） | 等同「放弃」：丢弃全部标注并关闭遮罩，不写文件、不动剪贴板 |
| 10 | selecting（无选区或已清） | 关闭遮罩 |
| 11 | recording 暂停中 | 等同放弃（删除临时文件、关闭遮罩） |

- 「放弃」按钮与 Esc 最终层语义一致；`PrtSc` 在 countdown 也取消，其余非 idle 状态忽略（保持原 §3.2）。
- 窗口失焦不应关闭遮罩（仍可点回前台）；但若锁屏遮罩出现，按原规则中止捕获。

### 17.14 已知根因与取证记录（下一轮先看）

- `qml/CaptureOverlay.qml` `onPositionChanged` 参数传 `mouse.pressed`（不存在）→ 画笔/箭头/形状/选框拖动预览/橡皮连续擦全部受影响（§17.11）。
- `CaptureService::addShape` 读取 `m_shapeKind` 而非 `m_activeTool`；QML 切「圆框」只改 `activeTool` → 圆框失效（§17.11）。
- 当前移动端拖动状态存在 QML 多个 `property var`（`dragStart/dragCurrent/penPoints`），修改时需注意 var 属性替换才触发绑定；Canvas 使用 `Cooperative` 时拖动重绘可能节流/延迟，必要时改 `Immediate` 或批处理。
- 当前「另存」是 overlay 内 TextInput 对话框（`saveAsOpen`），需整体替换为 Tender picker `pickFolder` + `Capture.saveToPath`。
- 当前 `CaptureToast` 点击只 `QDesktopServices::openUrl(folder)` 打开目录，不选中文件；`CaptureService` 无 `toastRevealRequested` 信号。
- 当前工具条固定 `width: Math.min(parent.width - 48, 1080)`、`Flow` 布局，未按内容自适应/收进更多。
- 当前文字是单行 `TextInput`、`onAccepted: commitText()`（Enter 提交）、无点选已有文字编辑/拖动/颜色字号联动；`CaptureModel` 无 update/move 接口。
- 当前选区确认在 `rectPicked()` 释放时立刻 `confirmSelection()`，无拖动/缩放把手，`selecting` 状态无法保留可调选区。
- 当前 OCR/录屏的确认流程依赖上述「释放即确认」；改为双击/Enter/确认按钮后需同步更新 `--capture-preview` 操作与真机验收步骤。

### 17.15 模块/文件改动落点（建议）

| 文件 | 改动 |
|---|---|
| `src/core/CaptureModel.{h,cpp}` | 多行文本渲染/包围盒；`hitTestIndex`；`updateText/updateItem/moveItem/translateItem`；命令化 undo 覆盖更新/移动；矩形/椭圆/箭头命中按选区内坐标 |
| `src/core/SelectionGeometry.{h,cpp}`（新，可选） | 选区平移/缩放/热区/clamp/跨屏裁剪纯函数 + 单测 |
| `src/core/CaptureService.{h,cpp}` | `begin()` 清旧帧/延迟发布 token；`confirmSelection` 与选区调整 API；`clampToSelection`；文本 update/move/选中项；toast reveal 信号/字段；`saveAs` 走 picker；橡皮合并批；`addShape` 按工具；ESC 分层 helper（可测） |
| `src/shell/ShellController.{h,cpp}` | `pickCaptureSaveDir()`；`handlePickerResult` 对 `capture.saveAs` 调 `Capture.saveToPath`；`toastRevealRequested` → `openFileWindow(dir, fileName)`（或 explorer /select） |
| `qml/CaptureOverlay.qml` | `surface.pressed` 修复；选框拖动/把手/双击确认；水滴组件；自适应工具条 +「更多」；颜色/线宽/字号横条弹层 + 动效；TextEdit 多行/点选编辑/拖动/颜色字号联动；橡皮 sweep；箭头实时预览；选区限制；Esc 分层；无旧帧闪烁 |
| `qml/NotificationToast.qml`（复用） | 新增 `kind:"capture"` 卡：文件名/路径正文、错误红样式、点击或「打开所在位置」→ `App.activateCaptureNotification()` → `revealToastFile()`；不再使用独立 CaptureToast |
| `src/main.cpp` | 新 capture preview/probe 选项（如 `--capture-selection-probe`、扩展 `--capture-render-probe`） |
| `tests/test_core.cpp` | 新增/扩展单测（§17.16） |

### 17.16 测试与验收（第二轮）

**新增单测（`tests/test_core.cpp`）**
- 选区几何：拖动平移（边界 clamp）、8 向 handle 缩放（最小 16×16、反向拖归一化、Shift 等比）、框外重画、跨屏裁切。
- 标注约束：各工具点/矩形/文本锚点 clamp 到选区；选区外点击不创建；橡皮只删选区内对象。
- 文字：多行 `\n` 包围盒/命中；updateText（改字/色/字号）与 moveItem 的 undo/redo；hitTestIndex 最上层优先；两次不同文字重叠。
- 橡皮：`eraseAlong` 线段扫过多对象一次 undo 全部恢复；按下未命中后移动进入对象可删除。
- 箭头/画笔：序列化点、方向计算（头部指向终点）、选区 clamp。
- 工具映射：`tool=ellipse` → 椭圆（非矩形）；`tool=rect` → 矩形。
- Esc 分层 helper：逐状态/弹层/拖动断言返回值与状态转移（可通过提取纯状态判定函数测）。
- 通知/另存：`toastRevealRequested` 信号发出、`saveToPath` 冲突命名、`capture.saveAs` picker 结果处理（可在 controller 层用轻量单测或探针）。
- 旧帧：`begin()` 前置清除（token 清零后发布新 token）纯状态断言（模型测试/服务测试可 mock screen capture 或暴露 helper）。

**探针/自动化**
- 扩展 `--capture-render-probe`：输出含多行文本、移动文字、改色/改字号、选区内裁剪的合成 PNG + JSON 断言项。
- 新增 `--capture-selection-probe`（纯几何 JSON in/out）。
- 可选 `--capture-preview` 预置选区/编辑态/弹层态截图（用于 `--grab-window captureOverlayWindow` 抓 UI 外形）；两次不同背景预览验证不闪旧帧。
- 回归现有探针：`--capture-window-list`、`--ocr-probe`、`--record-probe`（记录接口未大改，但 `begin`/选区确认流程改动后必须重跑）。

**真机手工验收（按 §13.3 第 2/3 条与 §17 各条逐项；重点）**
1. 拖选框实时出现 → 松开后可移动/缩放/框外重画 → 双击/Enter/确认进入编辑；Esc 分层逐级验证（文字编辑 → 拖动 → 弹层 → 选区 → 放弃；倒计时/录制/OCR 各自）。
2. 画笔实时出线、圆框是椭圆、箭头拖动全程指向鼠标、橡皮按住划动连续删除；三者均不越出选区。
3. 文字：中文 IME、Enter 换行、点击空白提交、点已有文字继续编辑、改色/字号、文本框拖动、undo 全部覆盖。
4. 模式/选区切换水滴动效（含 reducedMotion 降级）；颜色/线宽/字号横条弹层弹出/收起动效。
5. 底部工具条随窗口/内容自适应；窄屏收进「更多」。
6. 保存/另存/复制通知；点击已保存通知打开目录并选中文件；另存弹出 Tender 选文件夹窗口并落盘。
7. 连续两次 PrtSc 无旧画面/旧标注闪现。

### 17.17 待确认/边界（若无异议按上述默认实现）

- 「回车确认选区」与「文字 Enter 换行」不冲突：Enter 只在非文字编辑态确认选区；文字编辑态 Enter 永远换行。
- 另存固定输出 PNG（选文件夹 + 默认文件名）；是否需要文件名编辑/JPG 选择待用户后续决定。
- 选区确认前调整（selecting 内）与编辑中锁定：本规格按「确认后锁定」实现；若用户希望编辑中还能改选区，需要重映射所有标注坐标（后续可做）。
- 录屏/OCR 确认同样改为 双击/Enter/确认按钮，是否影响用户习惯待真机反馈。
- 通知定位：优先 Tender 文件窗口（带 select），若用户偏好系统 Explorer 可改回落顺序（`capture.revealInExplorer` 设置可后续加）。

### 17.18 第三轮用户反馈（2026-12-21 晚，已实现，见 §20）

> 来源：第二轮部署后用户真机反馈。**覆盖前文冲突条款**：§4.2 / §17.1「松开后不立即确认，双击/Enter/确认按钮才进入编辑」、§8 / §17.3 通知文案「已保存到 <路径>」、§5 / §17.4 底部工具条固定在屏幕底部、§17.13 第 4 行「selecting 有选区先清选区」。

- **R17 保存通知不写路径（太长）**：保存 / 另存 / 录屏 / 仅复制通知正文不显示目录或完整路径（卡片里太长被截断）；改为简短文案：「截图已保存」/「录屏已保存」/「已复制到剪贴板」（错误仍用简短原因，不拼接长路径）。「打开所在位置」按钮/点击卡片仍用内部 `folder + fileName` 走 `openFileWindow(folder,fileName)` 定位选中文件；`CaptureService` 的 `toastText` 改为短文案，`toastFolder/toastFileName` 保留给 reveal；`ShellController::notifications()` 的 capture 项 body 直接使用短文案。
- **R18 选完区域立即显示底部工具栏（不要双击才出现）**：矩形选区鼠标松开后**立即进入编辑态并显示底部工具栏**；窗口模式点击窗口选中后同样立即显示；不再把「双击选区 / Enter / 点确认按钮」作为显示工具栏的前置条件。原 §17.1「选区可调整」交互保留（框内拖动平移、8 向把手缩放、方向键微调仍可用），只是不再阻止工具栏出现；双击框内/Enter 可作为可选的「锁定选区」增强或移除，实现时统一并同步 §17.13 Esc 分层语义。
- **R19 底部工具栏紧贴选区并跟随移动**：工具条不再固定在屏幕底部居中；锚定到选区矩形正下方（水平对准选区中心，屏幕/窗口边界 clamp；下方放不下时放到选区上方或紧邻选区的可见位置），与选区保持小间距；选区框内拖动平移 / 缩放 / 方向键微调时工具条实时跟随（绑定 `Capture.selection` 变化）。选区在编辑态下仍可移动/缩放时的标注策略需明确：标注使用虚拟桌面物理坐标，默认按新选区裁剪渲染（不随选区平移）；若要求标注随选区整体平移，需同步平移标注坐标或在进入编辑前锁定选区——实现前确认。弹层（颜色/线宽/字号/更多）随之锚定在工具条上…
- **R20 Esc 全状态语义与焦点修复**：selecting（无论有无选区）Esc 直接退出截屏模式并关闭遮罩；文字编辑中 Esc 只取消本次文本编辑（焦点回 `rootItem`）；拖动中 Esc 取消拖动并恢复原选区；弹层/下拉打开 Esc 只关闭弹层；editing Esc 等同放弃并关闭；countdown Esc 取消并关闭；recording Esc 放弃并删除临时文件；ocrRunning Esc 取消（来自编辑器回 editing，否则关闭）；ocrResult Esc 关闭（来自编辑器回 editing，否则关闭）。修复：取消文字编辑后隐藏的 `inlineText` 仍占焦点导致后续 Esc/快捷键失效 → `inlineText.focus=false` + `Qt.callLater(rootItem.forceActiveFocus())`；颜色 hex 输入框 / 窗口筛选输入框 Esc 同样清焦点、关闭弹层并恢复焦点。
- **R21 圆框按外接矩形对角线绘制**：Qt QML `Context2D.ellipse(x, y, w, h)` 的参数是外接矩形（不是 HTML5 的 center + radii）；实时预览与已提交标注都改为 `min(start,end)` + `|dx|, |dy|`，保证起点到终点是椭圆外接矩形的对角线。

### 17.19 第四轮用户反馈（2026-12-21 部署后实测，已实现，见 §21；R25 以「屏幕顶部」为准）

> 来源：第三轮部署 `dist/Tender.exe`（SHA256 `4df2caeb…`）后用户真机反馈。已实现并补充通知渐显渐隐/提示音与「选择窗口置顶再截」，见 §21。

- **R22 通知不会自动消失**：截屏/录屏保存后的 capture 通知卡（复用 `NotificationToast`）显示后停留不自动消失。预期非错误 2.5s、错误 4.5s 自动关闭（`CaptureService::showToast` 设 `m_toastTimer` → `onToastTimeout` 发 `toastChanged` → `ShellController::notifications()` 不再含 capture 项并 `notificationsChanged()/updateNotificationWindow()`；`NotificationToast.qml` `syncItems` 移除 `kind:"capture"` 行）。需排查：`m_toastTimer` 是否启动/单次触发；`toastChanged` → `updateNotificationWindow()` 是否真的隐藏/重排窗口；`NotificationToast` 的 `syncItems` 是否把 capture 行清掉（此前只有 `keyOf`/`isCapture` 逻辑，未真机验证自动消失）。
- **R23 另存文件夹选择需要能填文件名（包含扩展名）**：当前点「另存」只打开 Tender 文件夹选择器（`ShellController::pickCaptureSaveDir()` → `openPickerInternal("pickFolder", …)` → `capture.saveAs` → `CaptureService::saveToDirectory(dir)` 自动生成 `Screenshot_yyyyMMdd_HHmmss.png`），用户要求另存时可选文件夹并填写文件名（含扩展名，默认 `Screenshot_yyyyMMdd_HHmmss.png` / `.png`）。需评估：扩展 picker 支持文件名输入，或改为保存文件式对话框；`saveToPath` 已支持任意路径/自动补 `.png`，重点是 picker 返回目录+文件名（重名/非法名/扩展名）。
- **R24 切换成矩形后不会自动关闭窗口列表**：`Capture.selectMode` 为 window 且窗口下拉列表（`windowDropdownOpen`）打开时，点顶部「矩形」切换后列表仍保持打开/残留；预期切到矩形自动 `windowDropdownOpen = false`（`DropletBar` 选择矩形/window 模式切换处或 `Connections` 的 `onSelectModeChanged` 里关闭；窗口模式切走时也应 `Capture.clearHoverWindow()`）。
- **R25 录屏顶栏出现在原屏幕顶部，而不是窗口顶部**：用户原话「录屏的顶栏是原先的屏幕顶，不是窗口顶」。录屏控制条 `recBar` 应位于所选窗口/录屏区域的顶边内侧，但实测跑到了原先的屏幕顶。当前 QML：`visible: win.isRecording && win.selectionHeaderHere`，`y: Math.max(12, Math.min(parent.height - height - 12, win.toLocalY(Capture.selection.y) + 12))`，`x` 按 `selCenterLocalX`。需查：窗口模式下录屏的 `Capture.selection` 是否为窗口物理矩形、`Capture.m_windowSelection` 时坐标/单屏 snap、`selectionHeaderHere`/`toLocalY` 用的 `physY` 与 overlay 屏幕索引是否正确，以及是否误用了选区/屏幕顶而不是窗口顶。

## 18. 第二轮实施顺序（建议）

1. **P0 修复**：`surface.pressed`（画笔/箭头/选框实时/橡皮拖动）；圆框工具映射；箭头实时预览；§17.8 不闪旧帧。
2. **P1 选区**：选框实时 + 拖动/缩放/框外重画 + 确认入口 + Esc 分层（含 §17.13 helper 与单测）。
3. **P1 编辑**：橡皮连续擦；选区约束；文字多行/Enter 换行/点空白提交/点选编辑/拖动/颜色字号；undo 覆盖。
4. **P1 UI**：自适应工具条 + 更多；颜色/线宽/字号横条弹层 + 动效；水滴切换动效。
5. **P1 保存/通知**：Tender 选文件夹另存；toast 点击定位选中（截图+录屏）；仅复制通知。
6. **P2 打磨/验收**：§17.12 自行补全项、探针扩展、真机全项验收、自动部署（按主技能；并发 agent 协调后）。
7. **第三轮反馈（§17.18，R17–R19）**：通知短文案不写路径；松开选区立即显示底部工具栏（去掉双击/Enter 前置）；底部工具栏紧贴选区并跟随选区拖动/缩放/方向键移动。

---

## 19. 第二轮实现与验收记录（2026-12-21）

### 19.1 已落地改动

- **选中区/标注交互**：`src/core/SelectionGeometry.h`（平移/8 向缩放/翻转归一化/最小 16×16/Shift 等比/边界 clamp/命中热区）；`CaptureService` 提供 `beginSelectionDrag / dragSelectionTo / endSelectionDrag / cancelSelectionDrag / nudgeSelection / setSelectionRect / clearSelection / selectionHitName`；QML 选框拖动实时显示、松开后保持可调整（框内移动、边角把手缩放、框外重画、方向键 1px / Shift 10px 移动、双击框内 / Enter / 确认按钮确认）；录屏/OCR 确认流程同步改为显式确认，录屏矩形自动吸附单屏。
- **P0 修复**：`MouseArea.onPositionChanged` 改为传 `surface.pressed`（Qt6 `MouseEvent` 无 `pressed`）；`addShape()` 按 `activeTool == "ellipse"` 判定椭圆（并同步 `shapeKind`）；箭头拖动实时预览指向当前鼠标。
- **标注选区约束**：`CaptureService` 在入口统一 clamp（文字锚点/画笔点/箭头/形状/橡皮点），起点在选区外忽略；渲染 `drawPhysical` 额外 clip 到选区。
- **橡皮连续擦**：按下即 `eraseAt`，移动 `eraseSegment`，一次拖动通过 `CaptureModel::beginBatch/endBatch` 合并为一次 undo；`cancelEraseStroke` 可在 Esc 取消时回滚未提交批次（`cancelBatch`）。
- **文字编辑**：多行 `TextEdit`（Enter 换行、点击空白/失焦提交、Esc 取消、IME）；点已有文字继续编辑（按下-拖动可移动文字、单击进入编辑）；`CaptureModel` 增加多行 `textBounds`、`hitTestIndex/hitTestTextIndex`、`updateItem/updateText/moveItem`（undo/redo 覆盖）；选中文字可改颜色/字号/拖动（`selectedTextIndex` 属性与虚线选中框）。
- **工具条与弹层**：底部工具条按内容自适应宽度（隐藏测量 Row 量宽 + Flow 换行，窄窗 `<760` logical 把线宽/字号/撤销/前进/OCR 收进「更多」）；颜色/线宽(3,6,10)/字号(16,24,36) 三类横条弹层互斥、锚定工具条上方、上滑 8px + scale 0.94→1 动效（reducedMotion 即时），并做屏幕边界 clamp。
- **水滴切换**：顶部模式胶囊与 矩形/窗口 胶囊共用 `DropletBar` inline 组件（OutBack 拉伸-回弹，文字颜色 160ms 过渡）。
- **保存/通知**：`saveToDirectory` + `ShellController::pickCaptureSaveDir/handlePickerResult("capture.saveAs")` 走 Tender `FilePickerWindow` 选文件夹；**通知复用 Tender 现有右下角通知卡**：`ShellController::notifications()` 在 `m_capture->toastVisible()` 时追加 `kind:"capture"` 项（`captureKey` 每次显示递增 serial；`captureFolder/captureFileName/captureError` 传给卡片），`toastChanged` 触发 `notificationsChanged()+updateNotificationWindow()`；`NotificationToast.qml` 新增 isCapture 分支（图标 FileGlyph、正文、错误红框/红字、隐藏 5s 自动计时、点击/「打开所在位置」按钮调 `App.activateCaptureNotification()` → `m_capture->revealToastFile()` → `openFileWindow(folder,fileName)`，回落 `explorer /select,`）；仅复制也是 capture 卡（无文件夹→按钮「关闭」）；错误停留 4.5s。独立 `qml/CaptureToast.qml` / `captureToastWindow` / `m_captureToastWindow` 已删除。
- **不闪旧帧**：`begin()` 先 `clearSessionImages()`（token=0、清桌面/裁剪/屏幕列表并通知），冻结帧+窗口列表就绪后一次性发布新 token 再 `overlayShowRequested`；`finishSession()/abortCapture()` 同步清空；图像 provider 校验 `?t=` 与当前 token；`screenImage()` 在 token<=0 时返回空图。
- **Esc 分层**：QML 依次处理文本编辑 → 拖动取消（选区恢复原框/橡皮回滚批次）→ 弹层/下拉关闭 → 交给 `Capture.escape()`（清选区/取消倒计时/放弃录制/取消 OCR/放弃编辑/关闭遮罩）；`src/core/CaptureEscape.h` 提供纯函数分层表供单测。

### 19.2 新增/扩展探针

- `--capture-render-probe <out.png>`：扩展多行文本、updateText（改字/色/字号）、moveItem、选区裁剪输出；JSON 含 `multiLine/textHeight/updated/moved/cropWidth/cropHeight`。
- `--capture-selection-probe <out.json>`：`SelectionGeometry` 11 项纯几何断言（move clamp/free、resize min/flip/aspect、hitTest、归一化、clampPoint）。
- `--capture-preview` 扩展：`--capture-preview-state selecting|editing`、`--capture-preview-selection x,y,w,h`、`--capture-preview-tool <tool>`、`--capture-preview-popover color|width|size|more`、`--capture-preview-popover-delay <ms>`（用于抓弹层弹出过程帧）：

```
runp() { # 例：抓编辑态+字号弹层
  ./Tender.exe --allow-multiple --no-hook --capture-preview screenshot \
    --capture-preview-state editing --capture-preview-tool text \
    --capture-preview-selection 320,100,640,300 --capture-preview-popover size \
    --grab-window captureOverlayWindow --grab-file out.png --grab-delay 1800 --quit-after 2400
}
```

### 19.3 本轮验收结果（2026-12-21，scratch 合成桌面 1280×800 + 真桌面 2240×1400）

- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8` 通过。
- 单测：`ctest --preset windows-msvc-release --output-on-failure` → **112 passed / 1 failed**；唯一失败为既有日期用例 `routineServiceRecurrenceCompletionAndSnooze`（写死 2026-12-20），非 capture 回归。新增 `selectionGeometryMoveResize`、`captureModelTextEditMoveAndBatch`、`captureEscapeLayering` 全绿。
- 探针：render（ok=true, items=6, multiline/updated/moved=true）、selection（11/11）、window-list（6 个窗口）、ocr（ok=true zh-Hans-CN 111ms）、record-probe 1s（31 帧/48960 采样/320×240/cv2 首帧非黑）、`--capture-now` 真桌面冻结 2240×1400 无 QML 报错。
- 合成桌面 E2E（真实 SendInput 注入）：拖出新选区 (200,150)-(700,450) 后框内拖动 +50/+30 → `--capture-probe-file` 得 `{x:250,y:180,w:500,h:300}`；Enter 确认进入编辑态；画笔拖动画出可见笔迹；文字工具点击输入 `Hello\nWorld 中文` 多行渲染、虚线选中框、点击空白提交；点击线宽按钮弹出 3 档横条、点击颜色按钮弹出 8 色横条；动画帧测得弹层顶部 y=504→489→484（从下往上）；保存写出 640×300 PNG（含笔迹像素），toast 窗口位于物理 `(1526,1208)-(2216,1304)`（右下角），点击 toast 打开 `shots — Tender` 文件窗口并定位文件。
- 已知未覆盖：真 `PrtSc` 键触发完整遮罩流程（hook 单测+`--capture-now` 通过，未做真实按键 E2E）；Tender 文件夹选择器「另存」交互（代码接线已就绪，未点选 UI）；录屏/OCR 的 UI 级 E2E（后端探针通过）；多屏真实测试；并发 Voice 改动未提交期间未部署 `dist`。

---

## 20. 第三轮实现与验收记录（2026-12-21）

### 20.1 实现落点（R17–R21）

- **R17 短通知文案**：`CaptureService` 保存/另存 →「截图已保存」、录屏 →「录屏已保存」、仅复制 →「已复制到剪贴板」；错误文案去掉路径（`无法创建目录` / `无法写入文件` / `无法保存录制文件`）；`toastFolder/toastFileName` 保留给 `openFileWindow` 定位；`ShellController::notifications()` capture 项 body 直接使用短文案，录屏错误标题用「录屏失败」。
- **R18 松开选区立即进入编辑**：QML `onPhysicalReleased` 在 screenshot 模式松开矩形选区立即 `Capture.confirmSelection()`（进入 editing、显示工具条）；窗口模式点击本就立即 `confirmSelection()`；record/OCR 保持显式确认（Enter/确认按钮/双击）。editing 态保留选区可调：`CaptureService::selectionAdjustable()` 允许 `beginSelectionDrag / dragSelectionTo / endSelectionDrag / nudgeSelection / selectionHitName / setSelectionRect` 在 editing 工作；QML 工具为 none 时框内拖动移动、8 向把手缩放、Shift 等比、框外拖动重画（<4px 视为点击取消）、方向键 1px / Shift 10px 微调；点击激活工具按钮可再点一次切回 none（恢复选区把手）；标注按虚拟桌面物理坐标保留、按新选区裁剪（默认策略）。工具条自身加 MouseArea 吸收背景点击，避免穿透到选区。
- **R19 工具条跟随选区**：`editorBar` 去掉底部锚定，改为 `editorBarTargetX/Y()` 绑定（选区正下方 +10px、水平对齐选区中心并 clamp 窗口边界；下方放不下改上方；再不行紧邻可见位置）；`popoverBox` 锚定工具条上方/下方（`popoverTargetY()`），关闭时向工具条方向缩 8px；`selectionOnThisScreen` 决定多屏下哪块遮罩显示工具条。
- **R20 Esc**：见 §17.18 R20；新增 `lineEditFocusFallback()`，`handleKey` 顶部在 `textEditing` 时也处理 Esc；`CaptureEscape::resolve` 与 `CaptureService::escape` selecting → CloseOverlay；`windowFilterInput` / `colorHexInput` Esc 清焦点并恢复 `rootItem`。
- **R21 圆框**：`CaptureOverlay.qml` 两处 `ctx.ellipse`（预览 + 已提交标注）改为外接矩形 `(minX, minY, |dx|, |dy|)`。
- **探针扩展**：`--capture-probe-file` 增加 `toastVisible/toastText/toastFolder/toastFileName/toastError`、`popover/textEditing/focusObject`、`editorBar{x,y,w,h,visible}`（QML objectName `captureEditorBar`），并每 150ms 写一次（仅传该 CLI 时）。

### 20.2 验证结果（2026-12-21）

- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8` 成功（工作区同时含并发模块改动，未触碰其文件）。
- 单测：`ctest --preset windows-msvc-release --output-on-failure` → **115 passed / 1 failed**；唯一失败仍是既有 `routineServiceRecurrenceCompletionAndSnooze`（写死 2026-12-20）。`captureEscapeLayering` 已更新为 selecting → CloseOverlay。
- 预览截图：`--capture-preview-state editing` 工具条紧贴选区下方居中（y=310 logical @ 1280×800/1.5），弹层锚定工具条上方居中；编辑态显示 8 个缩放把手。
- 合成桌面真实 SendInput E2E（全部断言通过）：
  - 拖新选区 (200,150)-(700,450) 松开即 `editing`，selection 500×300；工具条 `y=310`（选区底 +10），`x` 随 clamp。
  - editing 内拖动 +50/+30 → selection (250,180,500,300)，工具条 `y=330` 跟随；拖右下把手 → (250,180,550,350)，工具条 `y=363.3` 跟随；方向键 Right×5 + Shift+Right → x=265，工具条 x 跟随。
  - 保存 S → 通知正文「截图已保存」，无路径；`toastFolder=C:/tmp/scratch/capture3/shots`、`toastFileName=Screenshot_*.png` 保留；写出 500×300 PNG；桌面抓图确认右下角卡片「截屏与录屏 / Tender 截屏 / 截图已保存 / 打开所在位置」。
  - Esc：selecting 空选区→idle；editing→idle；弹层打开时第一次仅关弹层、第二次关闭；文字编辑时第一次取消编辑并 `focusObject=captureRootItem`、第二次关闭；拖动中 Esc 恢复原选区 (320,100,640,300)；record 有选区单次 Esc→idle；countdown Esc→idle；OCR 结果面板 Esc→idle。
  - 圆框：编辑态 Q 切圆框，拖 (350,220)-(600,380)；抓窗截图实测描边像素 bbox (348,218)-(601,381)（4px 线宽向外 ±2），与起点/终点外接矩形一致。
- 未做（因并发模块改动未提交/未部署）：`dist/Tender.exe` 部署与提交留待与并发 agent 协调后按 capture 文件 + capture hunk 处理；真机 PrtSc 手工验收仍为后续项。

---

## 21. 第四轮实现与验收记录（2026-12-21 夜，R22–R26）

> **R25 口径以用户澄清为准**：「我说了在屏幕顶部」—— 录屏控制条固定在**屏幕顶部居中**（与选择态顶部胶囊同位置），不锚定窗口顶。§17.19 R25 原句据此理解为「应放在原先的屏幕顶」。

### 21.1 实现落点

- **R22 通知自动消失 + 渐显渐隐 + 提示音**：
  - 根因一（卡片滞留）：`CaptureService::begin()/beginPreview()` 曾静默 `m_toastVisible = false` 而不发 `toastChanged()`，旧 `m_toastTimer` 到点后 `onToastTimeout` 见 `!m_toastVisible` 提前返回又不再发信号 → 旧 capture 卡片永久留在通知窗（快速二次 PrtSc / 中途 Esc 即可触发）。
  - 根因二（无渐隐/提示音）：C++ 到点直接清状态，`NotificationToast` 的 capture 卡片被立即从模型移除，走了不到 `fadeOut()`；且 `showToast` 未播提示音。
  - 修法：`CaptureService::dismissToast()`（Q_INVOKABLE）统一停 `m_toastTimer`/`m_toastDismissGuard` 并在曾可见时 emit `toastChanged()`；`begin()/beginPreview()` 改调 `dismissToast()`；`onToastTimeout` 不再静默返回（不可见也 emit 兜底同步）。新增 C++ 驱动的淡出链：`showToast` 设 2.5s/4.5s 计时 → `toastDismissRequested` → `ShellController::captureToastDismissRequested` → `NotificationToast.fadeOutCapture()` 找 capture 卡片 `fadeOut(220ms)` → `App.dismissCaptureToast()` → `dismissToast()`；另有 600ms `m_toastDismissGuard` 兜底。`ShellController` 在 capture toast 每次显示时 `MessageBeep(toastError ? MB_ICONHAND : MB_ICONASTERISK)`。
- **R23 另存可填文件名（含扩展名）**：
  - `FilePickerService` `saveFile` 模式补齐：`Q_PROPERTY fileName` + `Q_INVOKABLE setFileName`；`open(mode, filter, startDir, suggestedName)`；`validateSaveFileName()`（空名/`.`/`..`/尾部点空格/`<>:"/\|?*`/控制字符/系统保留名 CON·NUL·COM1-9·LPT1-9/仅允许 `.png .jpg .jpeg`，缺扩展名自动补 `.png`）；`completeSaveFileName()` / `saveFilePath()`；`primaryTextForMode("saveFile")` = 「保存」，`extensionsForMode` = png/jpg/jpeg；`statusText()` 显示「保存到当前文件夹」/「文件已存在，保存将覆盖」/校验错误；点击/激活已有文件同步文件名到输入框。
  - `qml/FilePickerWindow.qml`：`saveFile` 模式底部显示「文件名」输入框（默认名、选中主干、Enter 提交、Esc 取消、grid 选择/双击同步并释放焦点、`shortcutsBlocked` 含输入焦点避免 Backspace 触发上一级）。
  - `ShellController::pickCaptureSaveDir()` 改开 `saveFile` 选择器（filter `png;jpg;jpeg`，建议名 `m_capture->defaultFileName()`）；`capture.saveAs` 回调改 `m_capture->saveToPath(path)`；删除 `saveToDirectory`；`saveToPath` 拒绝 PNG/JPG 以外扩展名（提示「仅支持 PNG / JPG 格式」）。
- **R24 切矩形自动关闭窗口列表**：`CaptureOverlay` 的 `Connections.onSelectModeChanged` 在非 window 模式时 `windowDropdownOpen = false` + `Capture.clearHoverWindow()`；矩形水滴点击同样先关列表；`handleKey` 允许 W 在列表打开时直接切换（由 `onSelectModeChanged` 关列表）。
- **R25 录屏顶栏在屏幕顶部**：`recBar`（objectName `captureRecBar`）改为 `visible: isRecording && isPrimary`、`x` 水平居中 clamp、`y: 20`（与选择态顶部胶囊同位）；删除 `recBarTargetX/Y` 与 `selectionHeaderHere`。
- **R26 选择窗口后置顶再截**：`CaptureService::selectWindowIndex()` 先 `raiseWindowForCapture(hwnd)`（`IsIconic → SW_RESTORE`、`SetForegroundWindow` + `BringWindowToTop`，失败时 AttachThreadInput 兜底、`DwmFlush()`），再重取 `windowFrameRect`，重新 `captureVirtualDesktop` 冻结桌面（清 `m_screenCrops`、`++m_sessionToken`、emit `screensChanged`）使遮罩预览/倒计时反映置顶后的窗口，更新窗口列表与 `m_windowImage`，最后 `confirmSelection()` + `overlayFocusRequested`（ShellController 把焦点拉回遮罩）；窗口点击改为按压时按坐标 hit-test（`hoverWindowAt`）并在松开时 `Capture.selectWindowAt(x,y)` 重新命中，避免快速点击用到陈旧 hover，拖动阈值 4px 才判 moved。
- **探针**：`--capture-probe-file` 新增 `toastWindowVisible`、`recording`、`windowDropdownOpen`、`recBar{x,y,w,h,visible}`；新增 `--capture-rebegin-ms <ms>`（启动后 N ms 再请求一次截屏，用于复现 toast 重入）与 `--picker-name <name>`（`--show-picker saveFile` 的建议文件名）。

### 21.2 验证结果（2026-12-22 凌晨，2240×1400@150% scratch）

- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8` 成功；单测 `ctest` → **118 passed / 1 failed**（唯一失败仍是既有日期写死用例 `routineServiceRecurrenceCompletionAndSnooze` 2026-12-20）；新增 saveFile 单测（`validateSaveFileName` / `completeSaveFileName` / 建议名 / 覆盖提示 / 无扩展补 `.png` / 点选已有文件）。
- 通知（预览 editing + 真实 SendInput）：卡片刻度实测渐显 122→142→182→191 约 180ms；语义 2.5s 后淡出 177→147→131→124 约 220ms（2.93s 窗口隐藏、`toastVisible/toastWindowVisible=false`）；错误路径 4.67s 隐藏（4.5s + 淡出）；`S3 rebegin`（1.5s 时二次截屏）旧提示立即消失且 Esc 中止后无残留窗口。
- R23 端到端：预览编辑态点「另存」→ `pickerWindow` 1380×960 打开，底部「文件名」显示 `Screenshot_yyyyMMdd_HHmmss.png`（主干选中）→ 键盘输入 `myshot1` + Enter → 写出 `shots4/myshot1.png` 640×300、toast 文案「截图已保存」、`toastFileName=myshot1.png`。
- R24：窗口模式点「窗口列表」→ `windowDropdownOpen=true`；点「矩形」→ `selectMode=rect` 且列表关闭；再 W→window→开列表→W→rect 且列表关闭。
- R25/R26 真桌面（双 tkinter 窗口 target+blocker 重叠）：点击 target → selection=(341,195,1142,828) 与 target 窗口一致；recBar `{x:528.5,y:20,w:436,h:50,visible:true}`（屏幕顶居中，中心 746.5 vs 屏中心 746.67）；z-order target(3) 在 blocker(4) 之上（置顶生效）；录屏中抓遮罩截图确认控制条在屏幕顶部居中、target 压在 blocker 上方；矩形录屏 recBar 同样 `y=20` 居中；Esc 放弃回 idle。

### 21.3 补充：窗口列表包含 Tender 自身应用窗口（2026-12-21 夜）

- 问题：`CaptureWindowList::enumerate()` 原先以 `pid == GetCurrentProcessId()` 过滤掉全部自身窗口，窗口选择模式/窗口列表里找不到 Tender 的窗口（设置页、文件窗口等）。
- 修法：`CaptureWindowList::enumerate(const QSet<quintptr> &excludedOwnHwnds = {})`——传入排除集时只跳过集合内的自身窗口（仍跳过外来进程不可选等原有规则）；`CaptureService::setExcludedWindowHwnds()` 保存集合，`refreshWindows()` 传入。`ShellController::captureExcludedWindowHwnds()` 在 `requestCapture()` 前构建：允许列表 = `m_pageWindow`、`m_unlockWindow`、`m_pickerWindow`、`m_transferWindow`、全部 `m_fileWindows[].window`；其余 `m_engine->rootObjects()` 的 QQuickWindow（任务栏、桌面层、遮罩、Flyout/TrayMenu/NotificationToast/NotificationCenter/RunWindow/Charms/Switcher/SnapAssist/SnapPreview/DragOverlay/VoiceHud/LockOverlay/StartScreen）全进排除集。`--capture-window-list` CLI 不传排除集，保持旧行为（跨进程列出所有）。
- 验证：scratch `--show-page settings --capture-rebegin-ms 2500 --capture-probe-file`，`windowTitles` 中新增自身的 `Tender.exe|Tender`（设置页），任务栏/桌面层/遮罩未入列；窗口模式点击屏幕中心选中设置页（selection 2240×1400）→ 进入 editing → S 保存得到 2240×1400 PNG，内容为 Tender 设置页（无遮罩/黑图）。

## 22. R27 保存/另存同时写剪贴板（2026-12-22）

- 需求口径：保存 / 另存 / 仅复制三者成功后都把「选区 + 标注合成位图」写入 `QClipboard::setImage`；「仅复制」的「仅」= 不写文件，复制为三者共有。
- 实现：`CaptureService` 新增静态 helper `setClipboardImage(const QImage&)`；`save()` / `saveToPath()` 在 `writeImage` 成功后调用（写盘失败不改剪贴板）；`copyOnly()` 复用同一 helper。通知文案不变（保存/另存仍「截图已保存」，仅复制仍「已复制到剪贴板」）。
- 验证：构建 `Tender` + `TenderTests`；单测；探针/脚本断言 保存、另存、仅复制三种路径后 `QClipboard::image()` 与合成图一致、写盘失败路径剪贴板不变。

## 23. 2026-12-23 用户反馈修复（R28 选区态复位 + R29 capture toast 渐显）

- **R28 选过标注工具后回到选区移动/缩放态**：
  - 根因：entering editing 后选任何标注工具会隐藏选区把手（`showHandles` 要求 `activeTool === "none"`）并把拖动/拖动把手事件交给标注工具；此时 Esc 直接走 `CaptureService::escape()` 的 `editing → discard()` 丢弃整张截图；键盘快捷键 `T/P/A/E/R/Q` 再按同键只 `setTool()` 早退，没有「选择/移动」态入口；OCR 返回编辑也没有复位工具。
  - 修法：`CaptureEscape::LayerState` 增加 `toolActive`、`Action::ExitTool`（editing 仍优先于 `DiscardEditing`）；`CaptureService::escape()` 在 editing 且 `m_activeTool != "none"` 时 `setTool("none")` 并返回（第二次 Esc 才丢弃）；`startOcrFromEditor()` 先 `setTool("none")`，OCR 返回编辑落在选区态；`CaptureOverlay.qml` 工具组新增「选择」按钮（`activeTool === "none"` 高亮，点击 `setTool("none")` + `resetToolDrag()`），快捷键 T/P/A/E/R/Q 改为再按同键切回 none，并新增 V → 选区态；工具条按钮再次点击当前工具仍切换回 none。
  - 验证（进程内合成 QKeyEvent 探针 `--capture-preview-key`，不走系统输入）：`--capture-preview-tool pen|text` + Escape → `state=editing / activeTool=none / selection 保留 / overlay 仍可见`；无工具时 Escape → `state=idle / selection 清空 / overlay 隐藏`（原丢弃行为不变）；pen + P → none；pen + V → none；none + P → pen；pen + T → text。单测 `captureEscapeLayering` 补 `ExitTool` 断言，`core` / `tokens` ctest 通过。
- **R29 capture toast 渐显**：
  - 根因：`NotificationToast.qml` delegate `Component.onCompleted: appearAnim.start()` 在窗口真正显示/出首帧之前就启动 180ms 动画；窗口映射（show→首帧）本身可能耗时 100–180ms，动画在不可见期间就跑完，用户看到卡片直接全亮（只有淡出可见）。
  - 修法：delegate 增加 `appearStarted` + `startAppear()`；窗口已可见时 `Qt.callLater(card.startAppear)`，否则等 `win.frameSwapped` 首帧呈现后再启动；`fadeOut()` 标记 `appearStarted=true` 防止淡出中重启渐显。C++ 淡出链不变。
  - 验证（scratch 副本人 `app/Tender.exe`，`--capture-preview-key S` 进程内触发保存，`PrintWindow(PW_RENDERFULLCONTENT)` 逐帧读卡片亮度，不抢焦点）：渐显 `0 → 72.5 → 144.7 → 150.8`（约 220ms 后到满亮）；2.5s 后淡出 `74.7 → 10.4 → 0`，约 2.74s 窗口隐藏；写出 PNG 落在 scratch `shots/`，`toastText=截图已保存`。
  - 探针新增：`--capture-probe-file` 增加 `activeTool`；新增 `--capture-preview-key <Escape|Return|Tab|A-Z>` 与 `--capture-preview-key-delay <ms>`（进程内向 capture overlay 发送合成 QKeyEvent，用于无鼠标/无抢焦点验证）。

## 24. 滚动截屏（长截图，2026-12-25）

- **入口**：顶部选择胶囊的模式切换由 3 段文字改为 **4 段图标**（`DropletBar` 支持 `glyphs` / `badges` + 悬停提示「截屏 / 录屏 / OCR / 滚动截屏」）：
  - 截屏 `\uE7A8`（裁剪框）、录屏 `\uE7C8`（录制圆点）、OCR `\uE8D2`（AA）、滚动截屏 `\uE7C3` 页面 + `\uE70D` 下箭头徽标。
  - 编辑工具条**不新增按钮**；模式 `Capture.mode === "scroll"`，Tab 循环顺序 `screenshot → record → ocr → scroll`，`capture.lastMode` 照旧持久化。
- **流程**：滚动模式下发选区（矩形拖拽后顶部按钮变「开始滚动」，Enter 等效；窗口模式点窗口直接开始）→ `CaptureService::confirmSelection()` 分支 `startScrollCapture()`。
  - 目标窗口：窗口模式用 `m_selectedHwnd`；矩形模式取 `CaptureWindowList::enumerate(excludedOwn)` 中第一个包含选区中心的窗口（排除自身/桌面/任务栏，自动忽略覆盖全屏的截屏遮罩）。
  - 选区高度 < 120px 或找不到窗口：toast 报错并留在 selecting。
- **循环**（`CaptureService::onScrollTimer`，QTimer 单步状态机 `Initial → Idle → WaitFirst → Polling`，不阻塞主线程）：
  1. `raiseWindowForCapture(target)` 提前台，overlay 缩成顶部进度条（`ScrollPhase::Initial` 等 280ms，QML `fitToScrollBar` 同录屏 `fitToRecordingBar` 思路；`WDA_EXCLUDEFROMCAPTURE` 保证 BitBlt 抓不到它）；
  2. 光标移到选区中心，`SendInput(MOUSEEVENTF_WHEEL, -120)` 一格；
  3. 等停稳：170ms 后每 55ms 抓一次 `ScreenSnapshot::capturePhysicalRegion(selection)`，与上一帧近似相同且有位移（或 16 次轮询超时）后处理该帧；
  4. 前景不是目标窗口（用户点到别处）时最多 3 次重新 `raiseWindowForCapture`，仍失败则结束。
- **算法**（`src/core/ScrollCapture.{h,cpp}`，纯 QImage、可单测）：
  - `framesSimilar()`：96×64 采样，差异像素（任一通道 >12）≤1% 即视为同一帧（容忍光标闪烁/小动画；滚动本身差异远大于 1%）。
  - `detectShift()`：候选位移 1..H-16，32 行 × ≤40 列采样（排除左右边缘滚动条/边框），先算**固定行掩码**（prev/cur 同一 y 采样差 ≤3 视为 sticky 顶栏/底栏或空白行，跳过不参与比较），取行差中位数 ≤8 且合格行占比 ≥55%，并列时取覆盖率高的；覆盖固定顶栏/底栏与小块动画。
  - `staticBottomBand()`：从底部向上连续固定行（上限 min(H/3, H-shift-minOverlap)）；首次追加时同时从首帧裁掉该带（不保留在长图中），每次追加只取新帧 `[H-bottom-shift, H-bottom)` 的 shift 行。
  - 上限：25 屏 / 16000 px；`Unchanged`（到底/不可滚）与 `NoOverlap`（变化过大）结束，保留已拼部分。
- **结束**：
  - 已拼 ≥2 帧：`ScrollCapture::result()` 合成，写 `Screenshot_yyyyMMdd_HHmmss.png` 到截图目录 + 写剪贴板 + toast「长截图已保存」，`finishSession()` 退出；`result()` 在追加前不进编辑态（长图高 ≠ 选区高，现有编辑器按选区尺寸渲染）。
  - 一帧未滚（`none`）/输入失败/目标丢失：toast 原因，`setState("editing")` + QML `restoreFromScrollBar()` 恢复全屏 overlay，原单帧截图可继续保存/复制。
  - 进度条「停止」= `Capture.stopScrollCapture()` 保留已拼部分并保存；「取消」/ Esc = `discard()`/`abortCapture()` 丢弃并回收光标位置。结束时恢复原光标位置（不恢复页面滚动位置）。
- **已知边界（v1）**：仅向下滚、仅竖向；管理员窗口被 UIPI 挡 SendInput（报「目标窗口可能以管理员身份运行」）；独占全屏/DRM 不支持；滚动条滑块在长图中会随每段出现（匹配时已排除右缘）；非整行的悬浮按钮/小动画贴片会随段重复；页面持续无限加载由 25 屏/16000px 上限与「停止」兜底。
- **探针/验证**：`--capture-probe-file` 增 `scrollStep / scrollHeight / scrollBar{x,y,w,h,visible} / scrollShrunk`，并连 `scrollChanged`；新增 `--capture-scroll-rect x,y,w,h`（等 overlay 进 selecting 后自动 `setMode("scroll")` + `rectPicked` + `confirmSelection`）；单测 `scrollCaptureStitchAndBands`（合成 320×300 视口：精确位移拼接、Unchanged、NoOverlap、帧数/高度上限、sticky 顶 50 + 底 30 带精确还原、小块动画容忍）。四图标胶囊用 `--capture-preview screenshot --capture-preview-state selecting` + `--grab-window captureOverlayWindow` 验收。
