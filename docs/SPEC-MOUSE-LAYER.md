# Tender 鼠标层（自绘光标图标 + 摇晃定位）SPEC

- 日期：2026-12-24
- 状态：**已实现并部署（M0–M2，2026-12-24）**：`src/core/CursorService.{h,cpp}`、`qml/CursorLocateOverlay.qml`、`tools/gen_cursors.py` + `assets/cursors/`、`Settings` 三键与设置页「鼠标」区、`HotkeyState` Ctrl+Alt+F、CLI `--cursor-probe` / `--restore-cursors` / `--cursor-apply-test` / `--cursor-locate` 已落地；构建 + ctest（core/tokens 2/2）通过；`dist/Tender.exe` 已更新并随 `dist/cursors/` 部署，只读探针确认 `ownerActive=true`、marker pid 存活、16 状态已应用。真机 UI 细项（WGC 录屏光标、UAC/锁屏、独占全屏、混合 DPI、真实摇晃对齐）仍待人工验收。
- 范围：替换当前会话的 Windows 系统光标为 Tender 自绘光标（覆盖全部可替换状态）；新增「摇晃鼠标 / 快捷键」定位效果，帮助找回鼠标。
- 非范围：软件光标（隐藏系统指针后自绘跟随层）、移动真实鼠标热点、注入/修改第三方进程、修改注册表光标方案。

---

## 1. 可行性评估（结论先行）

**总体结论：可行，但必须走混合方案（Route A），不能做纯软件光标（Route B）。**

推荐架构：

```
┌─ Route A1：光标图标（系统级） ─────────────────────────────┐
│ SetSystemCursor(自绘 .cur/.ani) 替换当前会话 13 个系统光标 │
│ 原生硬件光标绘制：零延迟、全应用生效、UAC/锁屏/独占全屏安全 │
└──────────────────────────────────────────────────────────┘
┌─ Route A2：摇晃定位（覆盖层） ─────────────────────────────┐
│ Raw Input 后台线程检测「快速左右摇晃」/ 快捷键触发         │
│ 置顶点击穿透覆盖层：在真实光标位置画「光标回声 + 光环」并摇晃│
│ 不改真实指针位置、不改热点、不隐藏原生指针                 │
└──────────────────────────────────────────────────────────┘
```

| 能力 | 判定 | 实现基座 | 主要风险 / 边界 |
|---|---|---|---|
| 13 个系统状态换自绘图标 | 可行，低风险 | `SetSystemCursor`（user32，当前会话、无需管理员） | 官方只支持 13 个 `OCR_*`；`HELP`/`PIN`/`PERSON` 不在文档列表，只能探测后尽力替换，失败回原生；应用自带自定义光标不受影响 |
| 图标零延迟 / 全应用生效 | 可行 | 系统仍用硬件光标路径绘制 | 需要 `SetSystemCursor` 在退出/崩溃后正确恢复（见 §5） |
| 摇晃定位（光标找回） | 可行，低风险 | 顶层点击穿透 QML 窗口（已有 `DragOverlay` 模板）+ Raw Input | 覆盖层不能在独占全屏/安全桌面显示（与 Tender 其它覆盖层同一限制）；摇晃的是「回声 + 光环」，不是移动真实热点 |
| 真实光标本体摇晃 | 可行但不推荐 | 需隐藏系统指针 + 软件光标，或定位期间临时隐藏原生指针 | 常驻软件光标有 1–2 帧延迟、崩溃后隐藏光标不可用、UAC/独占全屏风险；临时隐藏仍有崩溃窗口期。v1 不做 |
| 摇晃手势触发 | 可行，低风险 | `RegisterRawInputDevices`（`RIDEV_INPUTSINK`，独立消息线程） | 不新增常驻 `WH_MOUSE_LL`（见 §1.1 代码现状）；阈值需防误触（拖动/画图/游戏） |
| 快捷键触发 | 可行，低风险 | 现有 `HotkeyHook` / `HotkeyState`（已有 Ctrl/Alt 状态与 F 键常量） | 全局冲突需可关闭 |
| 多显示器 / 150%–200% DPI | 可行，中风险 | 系统光标由 Windows 缩放；覆盖层按物理坐标/每屏 DPI 定位 | 混合 DPI 下回声图标大小与热点偏移需 M0 真机校准 |
| 录屏 / 截屏 | 需 M0 验证 | Tender Capture 自身工具窗已用 `WDA_EXCLUDEFROMCAPTURE` | WGC 光标捕获是否采用 `SetSystemCursor` 后的自定义位图需实测；定位覆盖层按 Tender 惯例排除在录制之外 |
| 退出/崩溃恢复 | 可行，低风险 | 正常退出 `SPI_SETSCURSORS`；崩溃后图标仍是**可见的自绘光标**，下次启动/`--restore-cursors` 恢复 | 相比之下纯软件光标方案崩溃会把指针变透明，故不采用 |
| 性能 / 电量 | 可行 | 图标替换一次性；Raw Input 事件驱动；定位动画仅约 0.9 秒 | 定位窗口只在动画期间显示；需验空闲 CPU 增量 ≈ 0 |
| 系统原生「鼠标声呐」/ PowerToys Find My Mouse | 共存 | 不修改系统 `SPI_SETMOUSESONAR` | 同时开启会叠加效果，设置页给提示即可 |

### 1.1 代码现状（取证）

- 约束：`docs/SPEC.md` §3.2 明确「不注入 explorer / 第三方进程、不改系统文件、不需要管理员权限」「独占全屏与安全桌面放行给系统」；本方案不新增任何注入/HKLM/管理员操作。`SetSystemCursor` 是当前用户会话级运行时调用，不写注册表（恢复由 `SPI_SETSCURSORS` 从用户方案重载）。
- 既有「跟随光标顶层小窗」模板：`qml/DragOverlay.qml`（Frameless + StaysOnTop + Tool + DoesNotAcceptFocus + TransparentForInput），`src/shell/ShellController.cpp:3708-3763` 负责 `WS_EX_LAYERED|TRANSPARENT|NOACTIVATE|TOOLWINDOW|TOPMOST` 与逐帧定位，`:421-428` 用 16ms 定时器跟随光标。定位覆盖层直接复用同一形状，不发明第二套约定。
- 鼠标钩子纪律：`src/shell/ShellController.cpp:1079-1081` 与 `:6990-7007` 只在飞窗/托盘菜单/通知中心可见时安装 `WH_MOUSE_LL`，注释明确「idle 时不装，避免鼠标输入等待 Qt 主线程」。因此摇晃手势**不加**常驻低级鼠标钩子，改用 Raw Input 独立线程。
- 键盘钩子已有独立消息泵线程（`src/shell/HotkeyHook.cpp:22-37`），`HotkeyState` 已跟踪 Ctrl/Alt/Shift 与 `KeyF`（`src/shell/HotkeyState.h:26,42-47`），可低成本加一个组合键动作。
- 全屏判定：`ShellController.cpp:191-228` `isFullscreenOnMonitor()`（排除自身与桌壳窗口）。
- 录屏/截屏排除：`ShellController.cpp:1326,1352,1420` 已对 Capture overlay/控制条调用 `SetWindowDisplayAffinity(hWnd, WDA_EXCLUDEFROMCAPTURE)`。
- 待机：`qml/StandbyWindow.qml:75` 用 `Qt.BlankCursor` 主动隐藏指针，定位效果必须在该状态抑制。
- 窗口注册与 CLI：`src/main.cpp:1659` 的 `loadFromModule` 列表加载全部顶层 QML 窗口；`:285-289` 已有 `--grab-window / --grab-file / --grab-delay` 截图验收入口。
- 设置模式：`src/core/Settings.{h,cpp}`（如 `capture.prtsc`，`Settings.cpp:934-943`）+ `ShellController` 的 `Q_PROPERTY` 代理 + `qml/pages/SettingsPage.qml` 的 `ToggleRow`（`:493-593` 截屏区块、`:818` 扩展工具）。
- **QML 光标形状盘点（grep 全仓 26 个文件）**：

| Qt cursorShape | 次数 | 对应系统状态 | `SetSystemCursor` 是否覆盖 |
|---|---:|---|---|
| `PointingHandCursor` | 87 | `OCR_HAND` / `IDC_HAND` | ✅ |
| `IBeamCursor` | 13 | `OCR_IBEAM` | ✅ |
| `ArrowCursor` | 13 | `OCR_NORMAL` | ✅ |
| `SizeHorCursor` | 10 | `OCR_SIZEWE` | ✅ |
| `SizeVerCursor` | 7 | `OCR_SIZENS` | ✅ |
| `SizeFDiagCursor` | 7 | `OCR_SIZENWSE` | ✅ |
| `SizeBDiagCursor` | 7 | `OCR_SIZENESW` | ✅ |
| `SizeAllCursor` | 3 | `OCR_SIZEALL` | ✅ |
| `CrossCursor` | 3 | `OCR_CROSS` | ✅ |
| `OpenHandCursor` | 3 | 无对应 OCR（Qt 内置位图光标） | ❌ 见 §4.4 |
| `ClosedHandCursor` | 7 | 无对应 OCR（Qt 内置位图光标） | ❌ 见 §4.4 |
| `BlankCursor` | 1 | 主动隐藏（StandbyWindow） | 保持隐藏，不绘画 |

### 1.2 为什么不做纯软件光标（Route B，否决）

| 维度 | 纯软件光标（隐藏系统指针 + 自绘跟随） |
|---|---|
| 延迟 | 每帧经过「Raw/Hook → 消息线程 → 渲染 → DWM 合成」，相对硬件光标固有 1–2 帧滞后，指针手感明显变软 |
| 崩溃后果 | 进程崩溃后系统光标仍是透明句柄 → 用户**看不到鼠标**，直到重启 Tender/手工恢复 |
| 安全桌面 / 锁屏 / UAC | 覆盖层不在 Winlogon 桌面，隐藏的是会话级系统光标 → 风险为安全桌面无指针 |
| 独占全屏 / 游戏 | 覆盖层画不到独占全屏表面，系统光标若被替换为透明 → 游戏内丢指针 |
| 应用自定义光标 | 无法隐藏（应用 `SetCursor` 句柄），会与原光标同时出现重影 |
| 其他 | 录屏/截图/放大镜/拖放反馈/输入法候选、CPU 常驻刷新 |

因此本 spec 把 Route B 列为**明确非目标**；如以后确实要「真实光标本体摇晃」，另开独立 spec 并在 M0 证明安全桌面/独占全屏/崩溃恢复全部可控后再做。

### 1.3 待 M0 实测确认的未知项

1. `SetSystemCursor` 传入 `IDC_HELP=32651`、`IDC_PIN=32671`、`IDC_PERSON=32672` 是否生效（文档列表不含），失败即回退原生。
2. Tender Qt 窗口缓存的系统光标句柄是否随 `SetSystemCursor` 立即换图（Qt 是否 `CopyCursor`）。
3. 系统光标大小（`SM_CXCURSOR` / `HKCU\Control Panel\Cursors\CursorBaseSize`）与 150%/200% DPI 下，光标文件的取图/缩放规则（决定资源是否按尺寸出多套）。
4. WGC 录屏（`IsCursorCaptureEnabled(true)`）与 Tender `CaptureService` 截屏是否带出自绘光标；定位覆盖层加 `WDA_EXCLUDEFROMCAPTURE` 后确认不进视频。
5. 安全桌面（UAC/锁屏）上系统光标是否仍可见（即便是原生或自绘），确保不会出现无指针。
6. 用户在设置里改光标方案/大小后，`WM_SETTINGCHANGE` 的通知形状（`SPI_SETCURSORS` / lParam 路径），用于重应用。
7. Qt 内置 `OpenHandCursor/ClosedHandCursor` 句柄无法按系统 ID 替换（预期确认）。

---

## 2. 目标与非目标

### 2.1 目标

1. 提供 Tender 自有光标图标集，覆盖 Windows 官方可替换的 13 个系统光标状态（+ `HELP` 等实测可用则补上）。
2. 在任意应用（不注入）显示自绘光标；退出/关闭开关/`--restore-cursors` 后恢复用户原光标方案。
3. 提供「摇晃定位」：用鼠标快速左右摇动（或快捷键）时，在当前真实光标位置显示 Tender 风格的回声 + 光环摇晃效果，约 0.9 秒自动结束，不改变真实指针位置与点击热点。
4. 尊重减少动效、光标大小/DPI、待机/锁屏/截屏状态；不增加常驻鼠标输入延迟。
5. 完整设置项、CLI 探针与验收路径。

### 2.2 非目标（v1）

- 纯软件光标 / 隐藏系统指针 / 移动真实光标位置（`SetCursorPos`）制造摇晃。
- 替换第三方应用自己创建的光标（CSS `cursor: url()`、游戏自绘、Qt 内置 `OpenHand/ClosedHand`）。
- 修改/持久化 Windows 光标方案（不写 `HKCU\Control Panel\Cursors`）。
- 接管鼠标按键/滚轮/拖放语义；不改鼠标指针轨迹/声呐系统设置。
- UAC/锁屏安全桌面、独占全屏游戏内显示定位覆盖层。
- 让原生光标自身图标本体摇晃（仅定位层摇晃；见 §1.2）。

---

## 3. 架构与落点

```
Tender.exe
├─ CursorService (src/core/CursorService.{h,cpp})        ← 新，QObject
│   ├─ 状态映射表（13 个 OCR ID ↔ 资源文件 / hotspot）
│   ├─ applySystemCursors() / restoreSystemCursors()
│   ├─ 单实例所有权（命名互斥体 Local\Tender.CursorLayer）
│   ├─ 崩溃恢复标记 %APPDATA%\Tender\cursor-layer.state
│   └─ CursorShakeDetector: 独立线程 + 隐藏消息窗 + Raw Input
├─ CursorLocateOverlay (qml/CursorLocateOverlay.qml)      ← 新顶层窗口
│   └─ objectName "cursorLocateOverlay"，隐藏常驻，仅定位时显示
├─ HotkeyState / HotkeyHook                               ← 加一个组合键动作
├─ ShellController                                        ← 窗口显隐/坐标/抑制条件/设置代理
├─ Settings                                               ← 新增 cursor.* 键
└─ assets/cursors/*.cur|*.ani + tools/gen_cursors.py      ← 图标资源与生成脚本
```

- 资源：`assets/cursors/` 放生成好的 `.cur` / `.ani`（按状态命名），`tools/gen_cursors.py` 是可复现生成器（不引入运行期 Python 依赖）；CMake 构建/打包时随 `dist` 目录分发 `cursors/`。
- QML：`CursorLocateOverlay.qml` 加入 `CMakeLists.txt` 的 `QML_FILES` 与 `src/main.cpp:1659` 的 `loadFromModule` 列表。
- 服务：`ShellController` 构造时创建 `CursorService`（惰性：未启用不安装 Raw Input、不申请互斥体），并注册到 `main.cpp` 根 context（如需要 QML 直接读取探针/状态）；设置读写走 `Settings`，QML 通过 `ShellController` 的 `Q_PROPERTY`/`Q_INVOKABLE` 使用（与 `capturePrtscEnabled` 同款）。
- 线程：Raw Input 跑独立消息泵线程（参照 `HotkeyHook.cpp:22-37` 的 hook 线程模式）；位置/窗口/动画仍在 Qt 主线程；两者之间只发 queued signal，回调里不做渲染/文件 IO。

### 3.1 生命周期（启用/恢复）

1. 启动：`Settings.cursorCustom` 为 true 且非 `--no-hook` / `--allow-multiple`（见 §3.2）→ 若崩溃标记存在且旧 pid 不存活，先 `SPI_SETSCURSORS` 恢复原生；再应用自绘光标并写标记（含当前 pid）。
2. 关闭开关 / 正常退出：`SystemParametersInfoW(SPI_SETSCURSORS, 0, nullptr, 0)` 恢复用户方案，删除标记。
3. `--restore-cursors`：无条件恢复并退出（**不**受单实例/设置影响），供安装包卸载/应急使用。
4. 崩溃：自绘光标仍可见可用（不透明）；下一次 Tender 启动按标记先恢复再应用；`tools/install.ps1` 升级/卸载时调用 `--restore-cursors`。
5. 系统事件：监听 `WM_SETTINGCHANGE`（光标方案/大小/高对比度变化）→ 若仍启用，去抖 200ms 后重应用（避免 Windows 设置把自定义覆盖掉）；应用/恢复自身调用期间设重入标志，防止自触发循环。
6. 恢复不要用"保存旧 HCURSOR 再 Set 回去"——`SetSystemCursor` 会销毁传入句柄；唯一正确恢复是 `SPI_SETSCURSORS` 从用户方案重载。应用时必须为每个 ID 重新 `LoadImageW(..., IMAGE_CURSOR, ..., LR_LOADFROMFILE)` 加载独立句柄（不能复用 `LoadCursor` 共享句柄，也不能重复使用同一句柄，调用后系统会接管并销毁）。

### 3.2 多实例 / 测试隔离（重要）

- 用户机可能同时跑真实 `dist\Tender.exe` 和 scratch 验证实例；后者绝不能抢改系统光标。
- 使用命名互斥体 `Local\Tender.CursorLayer` 保证只有一个进程应用光标。
- 默认：`--allow-multiple`、`--no-hook` 的验证实例**不**自动应用；只有显式 `--cursor-apply-test` 才允许（必须在 `--cursor-restore-test` / 退出时恢复）。
- 单元测试只测纯逻辑（映射表、手势判定、动画包络），不调用 `SetSystemCursor`。

---

## 4. 光标图标集

### 4.1 状态映射表（官方可替换 13 个）

| Tender 状态 | `SetSystemCursor` id | 值 | 典型触发 | 热点（32px 基准） | 资源 |
|---|---|---:|---|---|---|
| arrow | `OCR_NORMAL` | 32512 | 默认指针 | (2, 2) 尖端 | `arrow.cur` |
| ibeam | `OCR_IBEAM` | 32513 | 文本输入 | (16, 16) 中心 | `ibeam.cur` |
| wait | `OCR_WAIT` | 32514 | 忙碌 | (16, 16) 中心 | `wait.ani`（循环） |
| appStarting | `OCR_APPSTARTING` | 32650 | 后台启动中 | (2, 2) 箭头尖端 | `appstarting.ani`（循环） |
| cross | `OCR_CROSS` | 32515 | 精确选择/十字 | (16, 16) 中心 | `cross.cur` |
| up | `OCR_UP` | 32516 | 备选选择 | (16, 2) 箭头尖端 | `up.cur` |
| hand | `OCR_HAND` | 32649 | 链接/可点击 | (9, 2) 食指尖端 | `hand.cur` |
| no | `OCR_NO` | 32648 | 禁止 | (16, 16) 中心 | `no.cur` |
| sizeAll | `OCR_SIZEALL` | 32646 | 移动 | (16, 16) 中心 | `sizeall.cur` |
| sizeNS | `OCR_SIZENS` | 32645 | 垂直缩放 | (16, 16) 中心 | `sizens.cur` |
| sizeWE | `OCR_SIZEWE` | 32644 | 水平缩放 | (16, 16) 中心 | `sizewe.cur` |
| sizeNWSE | `OCR_SIZENWSE` | 32642 | 对角缩放 | (16, 16) 中心 | `sizenwse.cur` |
| sizeNESW | `OCR_SIZENESW` | 32643 | 对角缩放 | (16, 16) 中心 | `sizenesw.cur` |

**探测性补充（M0 决定，失败回退原生，不影响 13 项验收）**：

| Tender 状态 | id | 说明 |
|---|---:|---|
| help | 32651 (`IDC_HELP`) | 文档未列，若 `SetSystemCursor` 成功则用 `help.cur`（箭头+问号角标，热点 (2,2)） |
| pin | 32671 (`IDC_PIN`) | Windows 11 触摸/笔用，未能替换则忽略 |
| person | 32672 (`IDC_PERSON`) | 同上 |

### 4.2 图标设计规范

- 基准画布 32×32 @100%（生成器 4× 超采样后下采样），热点按上表；实际尺寸跟随系统光标大小（`GetSystemMetrics(SM_CXCURSOR)` / 每屏 DPI），M0 确认取图规则后按需输出 32/48/64/96/128/256 多套。
- 双色高对比：内部 `#FFFFFF` 填充，外描边 `#000000`（32px 下约 1.5px；随尺寸等比），保证深浅背景及高对比主题都可辨认；不加阴影/发光（系统自带指针阴影由 `SPI_GETCURSORSHADOW` 决定）。
- 形态语言：Tender 的直线、锐角、无圆角装饰（Metro 纪律）；箭头尖锐收尾；缩放/移动用对称双箭头或四向箭头；`no` 用圆环斜杠（Windows 约定优先，保证用户识别）。
- 品牌点：`wait` 用 Tender 五点环（`ProgressRing5` 语义）旋转；`appStarting` 为箭头 + 右下 mini 五点环；其余状态保持中性、不写文字。
- 动画：`wait.ani`、`appstarting.ani` 12 帧 × 80ms（约 1s/圈），jiffies 按 `jiffies=16ms` 写入；循环无首尾跳变。`reducedMotion` 不修改系统 `.ani`（系统光标动画由 Windows 管理）；定位覆盖层的动画另按 §6 处理。
- 热点必须与旧光标一致，尤其 `ibeam` 中心、`hand` 指尖、缩放中心；M0 用 `GetIconInfo` 校验生成文件的 hotspot。

### 4.3 资源生成与分发

- `tools/gen_cursors.py`（Pillow 或纯字节写入 `.cur`/`.ani` 容器）：从同一组几何/颜色定义生成全部 `.cur`/`.ani`，输出到 `assets/cursors/`；生成脚本与产物一并提交，评审可直接查看 PNG 预览（`assets/cursors/preview/*.png` 可选）。
- CMake post-build / `tools/package.ps1` 将 `assets/cursors/` 复制到 `build/release/Release/cursors/` 与 `dist/cursors/`；运行时按 exe 同目录/`QCoreApplication::applicationDirPath()/cursors` 查找（兼容 scratch 拷贝 dist 的验证方式）。
- 加载失败（文件缺失/损坏）：该状态跳过替换并记入日志，其余状态继续；全部失败则恢复原生并给出状态。

### 4.4 Qt 内置自定义形状（`OpenHand/ClosedHand`）处理

`Qt.OpenHandCursor` / `Qt.ClosedHandCursor` 是 Qt 自己绘制的位图光标，不经过系统 `OCR_*` 句柄，`SetSystemCursor` 无法替换。全仓 10 处（`CaptureOverlay.qml` 4、`DynSettingsPage.qml` 1、`FeelPage.qml` 4，另 `StandbyWindow` 的 `BlankCursor` 保持隐藏）：

- **v1 决策**：Tender 自身窗口不再出现异形 Qt 手型光标——将这 10 处替换为系统可映射状态：
  - 拖动/平移/抓取（`OpenHand/ClosedHand`）→ `Qt.SizeAllCursor`（使用我们的 sizeAll 图标）；
  - 拖拽录制控制条 → `Qt.SizeAllCursor`；
  - 其余保持对应语义（十字、箭头等）。
- 效果：Tender 内部 100% 只出现自绘光标；第三方应用里的 Qt 手型（若有）属应用自定义光标，按 §6.3 回退只画光环。
- 若用户希望保留「抓手」语义，后续可给 Tender 窗口加 C++ `QWindow::setCursor(QCursor)` 专用抓取图标；v1 不做。

---

## 5. 系统应用 / 恢复细节

### 5.1 应用流程

```
applySystemCursors():
  if 已有其它 Tender 实例持锁: return skipped
  for each state in MAPPING:
      hcur = LoadImageW(nullptr, path, IMAGE_CURSOR, cx, cy, LR_LOADFROMFILE)
      if !hcur: log; continue
      // SetSystemCursor 接管并销毁 hcur；每个 ID 独立加载，禁止复用
      if !SetSystemCursor(hcur, ocrId): DestroyCursor(hcur); log
  write marker {pid, startedAt, states}
  verify via GetCursorInfo / LoadCursor handle comparison (--cursor-probe)
```

- 替换在所有显示器、所有应用（使用系统光标者）立即生效。
- 不改注册表、不写用户光标方案、不调用 `SPI_SETCURSORS` 应用（那是恢复用）。
- 应用后若 `WM_SETTINGCHANGE` 来自用户改方案：去抖后重新 apply。

### 5.2 恢复流程

- `restoreSystemCursors()`：`SystemParametersInfoW(SPI_SETSCURSORS, 0, nullptr, 0)`；删标记；释放互斥体；停止/忽略后续重应用。
- 必须覆盖：设置关闭、正常退出（`aboutToQuit`）、`--restore-cursors`、启动时发现陈旧标记、安装/卸载脚本。
- 若恢复失败：记录错误并保留标记，下次启动/CLI 再试；不静默。
- `--restore-cursors` 在单实例守卫之前处理，直接恢复并退出（参照 `--restore-taskbar` 的独立入口语义）。

### 5.3 与其他系统功能的关系

- **光标大小/高对比度**：跟随系统尺寸（应用时取当前 `SM_CXCURSOR`）；高对比度下仍用黑白双色图标；M0 确认大尺寸清晰度。
- **鼠标轨迹（Mouse Trails）/ 声呐（Sonar）**：不修改系统设置；轨迹是系统复用光标位图，自绘图标会跟随轨迹；声呐光圈可能叠加提示，文档注明。
- **Tender 待机 `StandbyWindow`**：系统光标仍按 `BlankCursor` 隐藏；定位覆盖层在待机期间强制隐藏（§6.4）。
- **Tender 应用锁 `LockOverlay`**：覆盖层仍在默认桌面正常显示；锁定时定位效果允许/禁止见 §6.4（决定：锁定时抑制定位，避免干扰 PIN 输入界面）。
- **PowerToys / 其它自定义指针工具**：不主动竞争；若对方随后调用 `SetSystemCursor`/`SPI_SETSCURSORS`，以最后一次调用为准；用户改设置后我们按 §3.1 重应用一次。

---

## 6. 摇晃定位效果（Locate）

### 6.1 触发方式

**A. 摇晃鼠标（默认开启）**

- 后台 `CursorService` 线程用 `RegisterRawInputDevices`（Usage Page 0x01 / Usage 0x02，`RIDEV_INPUTSINK`，目标为本线程创建的 message-only 窗口）接收 `WM_INPUT`；不安装 `WH_MOUSE_LL`，避免输入延迟与 hook 超时。
- 手势判定（相对鼠标移动 `lLastX/lLastY`，600ms 滑动窗口）：
  - 至少 3 次明确左右反向（方向翻转时前一段水平位移 ≥ 40 物理像素）；
  - 窗口内水平总行程 ≥ 240 物理像素，且水平行程占主（横向 ≥ 1.5 × 纵向）；
  - 判定时任意鼠标键按下 → 不触发（拖放/画图/框选不误触）；
  - 触发后冷却 1000ms，清空窗口样本。
- 阈值定为常量并单测覆盖；如实测误触率高，可加 `cursor.locate.sensitivity`（low/normal/high），v1 默认不暴露。
- Raw Input 注册失败（远端会话/受限环境）→ 降级为 16ms `GetCursorPos` 轮询检测（仅在 `cursor.locate.shake` 开启时），再失败只保留快捷键。

**B. 快捷键（默认开启，可关）**

- `Ctrl+Alt+F`：`HotkeyState` 在确认 Ctrl+Alt 按下且 F key-down、无 Win/Shift 时吞掉并发出 `locateCursor` 动作；key-up 吞掉；不影响其它组合键放行路径。
- 配置 `cursor.locate.hotkey`：`ctrl+alt+f`（默认）/ `off`；设置页 ToggleRow「Ctrl+Alt+F 定位鼠标」。与现有 Win 系热键同一开关体系，`HotkeyHook::updateEnabled()` 传入。
- 不采用「双击 Ctrl」（与大量 Ctrl 快捷键冲突且系统 Mouse Sonar 已用 Ctrl）。

### 6.2 视觉与动画（真实热点不动）

- 触发瞬间：`GetCursorPos` 取真实坐标；`GetCursorInfo` 取当前光标状态/句柄：
  - 命中 13 个系统状态之一（与 `LoadCursor(NULL, IDC_*)` 比较）→ 回声绘制该状态的自绘图标（用同一份矢量路径/PNG 渲染，不用系统句柄）；
  - 未命中（应用自定义光标）→ 只画光环，不画可能不符形状的箭头。
- 动画时间轴（总长 900ms，`reducedMotion` 见下）：
  - 回声（2 份，透明度 0.45 / 0.22，尺寸与系统光标一致）：在真实光标位置左右对称偏移 ±`A(t)`，`A(t) = 14px × (1 - t/T) × sin(2π × 3t/T)`（3 个来回，逐渐收敛；物理像素乘当前屏 DPI 缩放）；一份相位略滞后 60ms 形成拖尾感；
  - 光环：以热点为圆心的细环（accent 色，2px），半径 20→34→26px，透明度 0.8→0，2 次脉冲；
  - 真实光标本身保持原位与可见，热点不移动，不拦截输入。
- 结束/提前消失：900ms 到期；或真实指针离开触发点 > 80 物理像素（用户已找到）；或任意鼠标键按下/任意键按下；或状态切换到 `wait` 等；或覆盖层被隐藏（待机/锁/截屏）。
- 减少动效（`App.reducedMotion` 或 `SPI_GETCLIENTAREAANIMATION=FALSE`）：不摇晃；显示静态光环 600ms（透明度 0.9→0 单次淡出），仍能定位。
- 动画用 `QElapsedTimer` + 16ms 帧定时器驱动覆盖层位置/相位；窗口大小约 120×120 逻辑像素（含光环与回声偏移余量 + 边缘 clamp），仅动画期间显示。

### 6.3 覆盖层窗口

- 新建 `qml/CursorLocateOverlay.qml`：`objectName: "cursorLocateOverlay"`，flags 与 `DragOverlay.qml` 一致（Frameless | StaysOnTop | Tool | DoesNotAcceptFocus | TransparentForInput）；`color: "transparent"`；初始 Hidden、位置 `-10000,-10000`。
- C++ 在显示时设置 `WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_TRANSPARENT`，`SetWindowPos(HWND_TOPMOST, SWP_SHOWWINDOW)`（同 `DragOverlay`），不抢焦点、不进入 Alt+Tab。
- 定位：物理光标坐标 → 当前屏（`QGuiApplication::screenAt` / `MonitorFromPoint`）；按屏 DPR 计算逻辑窗口位置与尺寸；回声图标按每屏 DPI 渲染；跨屏边界时窗口可部分离屏（不裁剪热点对齐）。
- 捕获排除：`SetWindowDisplayAffinity(hWnd, WDA_EXCLUDEFROMCAPTURE)`，Tender 截屏/录屏不带定位动画；系统光标本身仍按系统/WGC 规则捕获（M0 验证）。
- 顶层 z 序：显示瞬间置顶并 `SetWindowPos`；如被其它 topmost 窗口（如 Tender 开始屏、通知）压住，在显示时重新置顶一次即可（动画仅 0.9 秒，不做持续抢占）。

### 6.4 抑制条件

定位触发/显示在以下任一状态被忽略或立即结束：

- Tender 待机（`m_standbyVisible`）、应用锁遮罩（`lockActive()`）、截屏/录屏遮罩（`capture->hasActiveOverlay()`）；
- 鼠标未显示（`GetCursorInfo` 无 `CURSOR_SHOWING`）、屏幕锁定/无输入桌面；
- 任意鼠标键按下（拖拽中）、`DragOverlay` 进行中的文件拖放；
- 系统正在 UAC 安全桌面 / 独占全屏：覆盖层天然不可见，不特殊处理（不报错，不阻塞）。
- 快速连续触发：冷却期内忽略；动画中再次触发忽略（不叠加）。

### 6.5 与系统/第三方自带寻找功能的关系

- 不读写 `SPI_SETMOUSESONAR`（Windows 鼠标声呐）或「鼠标指针消失」设置；若系统开启声呐，按 Ctrl 会有系统同心圆，与本功能互不影响。
- PowerToys Find My Mouse（双击 Ctrl / 摇鼠标聚光）同时开启时可能叠加；设置页说明文案提示「可与系统/PowerToys 同时存在，建议只保留一种」。
- 本效果不依赖系统「鼠标声呐」；Windows 11 设置里的原生寻找开关不读取、不修改。

---

## 7. 配置与设置页

### 7.1 配置键（`%APPDATA%\Tender\config.ini`，QSettings）

| key | 默认 | 说明 |
|---|---|---|
| `cursor.custom` | `true` | 应用 Tender 自绘光标图标（13 个系统状态） |
| `cursor.locate.shake` | `true` | 快速左右摇晃鼠标触发定位 |
| `cursor.locate.hotkey` | `ctrl+alt+f` | 定位快捷键；`off` 关闭 |

（`cursor.locate.sensitivity` 仅在 M0 实测误触严重时才增加，规格暂不列出。）

`Settings` 增加对应 getter/setter 与变更信号（参考 `capture.prtsc`，`Settings.cpp:934-943`）；`ShellController` 增加 Q_PROPERTY/Q_INVOKABLE 代理给 QML（`cursorCustomEnabled`、`cursorShakeLocateEnabled`、`cursorLocateHotkeyEnabled`、`setCursorCustomEnabled`、`setCursorShakeLocateEnabled`、`setCursorLocateHotkeyEnabled`、`restoreSystemCursors`）。

### 7.2 设置页

- 位置：`qml/pages/SettingsPage.qml`「扩展工具」区块后新增「鼠标」小节（或扩展工具内独立子区，保持现有 ToggleRow 样式）：
  - ToggleRow「使用 Tender 鼠标图标」：开/关；副标题说明「替换当前会话的系统光标图标；不影响应用自带光标；关闭/退出时恢复 Windows 方案」。
  - ToggleRow「摇晃鼠标找回指针」：开/关；副标题「快速左右摇晃鼠标（或按 Ctrl+Alt+F）时在指针位置显示摇晃回声与光环」。
  - ToggleRow「Ctrl+Alt+F 定位鼠标」（与上一项独立，可关）。
  - 按钮「恢复 Windows 光标」（危险/次级按钮）：调用 `App.restoreSystemCursors()` 并关闭 `cursor.custom`；给出操作结果状态行（成功/失败）。
  - 提示行：与 Windows「鼠标声呐」/PowerToys Find My Mouse 叠加说明。
- 所有控件复用现有 `ToggleRow`/`Button` 与 `Expressive` token，无新页面、无开始屏卡片、不改导航。

### 7.3 默认值与首启

- `cursor.custom` 默认 `true`（用户本需求）；首次应用成功写标记；若资源缺失/全部加载失败，记日志并保留设置（不弹窗、不自动改 `false`，下次启动/设置变化重试——避免半完成部署等瞬时状态把功能永久关掉）。
- 不做一次性迁移/提示弹窗；设置页按钮可一键恢复。

---

## 8. CLI、探针与验收

### 8.1 CLI（`src/main.cpp`）

| 选项 | 行为 |
|---|---|
| `--restore-cursors` | 调 `SPI_SETSCURSORS` 恢复用户光标方案并退出；在单实例守卫之前处理 |
| `--cursor-probe <file.json>` | 只读探针：输出 `{cursorWidth,cursorHeight,dpi,currentState,hCursorMatchesState,states:[{name,id,applied,path}],rawInput:{ok},rawInputBackend,marker:{exists,pid},ownerPid,hotkey}`；不修改光标，可与运行实例并存 |
| `--cursor-apply-test` | 仅在 `--allow-multiple` 时用于 scratch 应用 + 写标记（配合验收恢复） |
| `--cursor-locate` | 启动后在光标位置触发一次定位动画（配合 `--grab-window cursorLocateOverlay --grab-delay` 截图验收） |
| `--no-cursor-layer` | 本次进程不应用自定义光标（除 `--allow-multiple` 外的显式关闭开关） |

### 8.2 单测（`tests/test_core.cpp`）

- 状态映射表：13 个 OCR ID 与资源/热点一一对应；重复/缺失检测。
- 手势检测：直线滑动、圆弧、缓慢移动不触发；3 次反向 + 幅度阈值触发；按键按下不触发；冷却生效；抖动噪声不触发。
- 动画包络：`A(t)` 首尾为 0、峰值 ≤ 14px、3 周期；减少动效分支无位移。
- 设置键默认值与持久化（`cursor.custom` / `cursor.locate.shake` / `cursor.locate.hotkey`）。
- 标记/恢复决策纯逻辑（旧 pid 存活判断、陈旧标记先恢复）。
- 不调用任何真实 `SetSystemCursor`。

### 8.3 真机验收矩阵（M0–M3 逐项勾选）

1. **应用与识别**：开启后 Tender 内部（按钮 hand、输入框 I-beam、窗口缩放四角/边、十字、移动）、Explorer、记事本、Edge（链接手型/文本 I-beam）、Notepad++/VS Code 窗口缩放均显示自绘图标；热点位置与原生一致（点击精确目标验证）。
2. **状态完整**：逐项制造 wait/appStarting（慢加载应用）、help（若有）、no（禁拖放）、cross、up 等状态，确认图标正确；未替换的 help/pin/person 记录为原生回退。
3. **Qt 自定义形状**：全仓搜索无 `OpenHandCursor/ClosedHandCursor` 残留；Feel 平移/裁剪拖动/录制条拖动显示 SizeAll 自绘图标。
4. **恢复**：设置关闭、正常退出、`--restore-cursors`、`taskkill -Force` 后重启、卸载脚本后，`GetCursorInfo` 与桌面截图均回到用户原 Aero 方案；不留下 Tender 图标。
5. **摇晃触发**：在记事本/桌面抖动鼠标 3 个来回触发；拖拽文件/框选时不触发；圆弧/直线不触发；冷却正常；`--cursor-locate` 与 Ctrl+Alt+F 触发一致。
6. **动画与定位**：回声+光环在真实光标处对齐（热点不偏移），900ms 结束；移动鼠标/点击键提前结束；`reducedMotion` 为静态光环；多屏/150%/200% DPI 下大小与热点准确；贴边不跑偏。
7. **安全边界**：UAC 弹窗（触发一次 UAC 观察）、Win+L 锁屏、独占全屏视频/游戏内：原生光标始终可见；定位覆盖层不显示且不抢焦点；退出全屏/解锁后正常。
8. **录屏/截屏**：Tender PrtSc 截屏与 WGC 录屏中定位动画不出现；录屏光标捕获显示自绘光标（M0 实测后定稿）；不出现双光标。
9. **性能**：空闲 CPU 增量 ≈ 0（Raw Input 事件驱动、无轮询）；定位 0.9s 内动画 ≥ 55fps、CPU 可接受；无内存/句柄泄漏（重复 20 次触发后句柄数稳定）。
10. **系统设置交互**：Windows 设置里改光标大小/方案/高对比度后，启用状态下自动重应用且尺寸正确；关闭状态下保持用户设置；鼠标轨迹/声呐开关不冲突。
11. **多实例隔离**：真实实例运行时启动 `--allow-multiple --no-hook` scratch 实例，不抢改光标；`--restore-cursors` 仍可恢复（明确提示会关闭真实实例的自定义光标，下次事件重应用或用户重新开启）。
12. **日志与探针**：失败均有 `qWarning`；`--cursor-probe` 输出与实际 UI 一致。

---

## 9. 里程碑

| 里程碑 | 交付物 | 验收 |
|---|---|---|
| **M0 探针与素材** | `tools/gen_cursors.py` + `assets/cursors/` 初版；独立 scratch 探针验证 §1.3 的 7 项未知（`SetSystemCursor` 资源/ID/恢复、尺寸取图、WGC 光标捕获、Qt 句柄缓存、`WM_SETTINGCHANGE`、`IDC_HELP`） | 7 项逐条有实测结论与日志；生成器产出 13 状态可加载、热点经 `GetIconInfo` 验证；用户光标方案可 100% 恢复 |
| **M1 光标图标层** | `CursorService`（apply/restore/标记/互斥体/重应用）、Settings 三键、SettingsPage 鼠标区、`--restore-cursors` / `--cursor-probe`、`loadFromModule`/CMake/资产分发 | 真机验收 1、2、4、10、11 通过；单测绿；退出/崩溃恢复验证 |
| **M2 摇晃定位** | Raw Input 手势线程 + 检测单测、`HotkeyState` 定位动作、`CursorLocateOverlay.qml`、ShellController 抑制与定位、`--cursor-locate`、减少动效与多屏 DPI | 验收 3、5、6、7、8、9、12 通过；空闲 CPU 增量达标；截图与 `--cursor-probe` 留证 |
| **M3 打磨与发布** | 真机全矩阵复验、README/帮助页文案（若有）、自动部署 `dist`、提交推送（`--restore-cursors` 入安装脚本） | §8.3 全部勾选；部署后 `dist/Tender.exe` 与 build sha 一致、真实实例重启后正常 |

---

## 10. 风险与已知限制（写进验收报告）

1. **应用自定义光标不受控**：CSS `cursor:url()`、游戏自绘、Qt `OpenHand/ClosedHand` 等由应用自己 `SetCursor` 的句柄无法替换；`GetCursorInfo` 不匹配系统 ID 时定位只画光环（不画错误形状）。
2. **`HELP` / `PIN` / `PERSON` 非官方支持**：可能替换失败，回退原生；不计入「全部状态」失败。
3. **独占全屏/安全桌面**：定位覆盖层不可见（与 Tender 其它覆盖层一致）；系统光标保持原生/自绘可见，不会丢指针。
4. **其它光标软件竞争**：PowerToys 自定义指针等后调用者生效；本功能不持续抢占，只在自身启用/系统设置变化时重应用。
5. **WGC 录屏光标**：若 M0 证明录屏不带自绘光标或显示旧图标，记录为已知限制并在帮助文案说明（不改录屏链路强行合成光标）。
6. **系统方案被短暂覆盖的感知**：开启期间 Windows 设置页显示光标可能仍是用户方案文本，实际运行时光标是 Tender 自绘；关闭/`--restore-cursors` 立即还原。
7. **快捷键冲突**：`Ctrl+Alt+F` 可能被个别应用占用；可关闭/改 `off`；摇晃手势不受影响。
8. **摇晃动画不等于真实指针移动**：热点始终停在原位，点击精确性不受影响；视觉上为回声+光环摇晃（产品预期，非缺陷）。

---

## 11. 决策点（已按推荐写入，待实现时可复核）

1. **摇摆表现**：采用「回声 + 光环」而非真实指针本体摇晃（理由见 §1.2/§1.3）；如用户坚持图标本体摇晃，需另立软件光标/临时隐藏方案并接受 §1.2 风险。
2. **快捷键默认**：`Ctrl+Alt+F` 默认开启（可在设置关闭）；若用户希望默认关闭，仅改默认值即可。
3. **抓起态光标**：Tender 内 `OpenHand/ClosedHand` 10 处统一改 `SizeAllCursor`（使用自绘 sizeAll 图标）；不保留 Qt 手型异形光标。
