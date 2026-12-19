# Tender 托盘接管（M-T）SPEC（草案 2026-12-18，待确认范围）

- 状态：用户新增需求「再补一个：托盘接管」，替代 `docs/SPEC.md` §3.2 中「系统托盘第三方图标不做」的旧口径。
- 硬前提不变：**零 HKLM、零管理员、零注入、不改系统文件**；Windows 更新不能把接管刷掉。

## 1. 现状（代码事实）

- 原生任务栏 `Shell_TrayWnd` 由 Tender 的 AppBar 隐藏；Tender 任务栏（`qml/Taskbar.qml`）自绘：开始、固定/窗口按钮、自有托盘状态图标（网络/音量/电池/时钟等，`ShellController` 的 `trayOrder` 可排序）。
- 第三方托盘图标目前**不显示**在 Tender 自己界面里：点击 Tender 托盘 chevron 时，`ShellController::toggleTrayOverflow()` 用 UIA 在隐藏的 `Shell_TrayWnd` 树上找「隐藏的图标 / hidden icon / SystemTrayIcon」并 `InvokePattern::Invoke()`（`invokeTrayChevron`），弹出 Windows 原生的溢出岛 `TopLevelWindowForOverflowXamlIsland`；失败则直接 `ShowWindow(overflow, SW_SHOW)`。本质是「原生溢出窗浮出来」，不是自绘接管。

## 2. 可行性与路线（结论）

在没有注入/没有管理员/不修改系统文件的前提下：

- **Route A（推荐，可行）· UIA 镜像 + 原生交互转发**
  - 只读 `IUIAutomation`（`Shell_TrayWnd` 的常驻区与溢出岛 `TopLevelWindowForOverflowXamlIsland`；Tender 已用 UIA 做 chevron，依赖面已知），枚举托盘项：`Name` / `AutomationId` / `BoundingRectangle` / 支持的模式（Invoke / Toggle / ExpandCollapse / LegacyIAccessible）。
  - Tender 自绘托盘溢出面板（M3，与任务栏/Charms 同一设计语言）：每项显示名称 + 自绘占位 glyph（或按进程/应用图标映射得到的 16–24px 位图，仅作候选，不保证与原托盘一致）。
  - 左键：优先 `InvokePattern::Invoke()`；否则对对应原生元素 bounds 走一次受控左键坐标点击（原生窗口仍存在，即使被 AppBar 布局隐藏）。
  - 右键：UIA 无右键语义，必须走原生上下文菜单：把原生托盘/溢出岛定位到可点击位置并发出右键（或保留现存「弹出原生溢出岛」作为「更多选项」），菜单本身仍是 Windows 原生菜单；自绘统一菜单在 M2 `ContextMenuHost` 之后才考虑。
  - 失败/OS 内部 UI 变化：能力探测失败 → 自动回退到现有 `toggleTrayOverflow` 原生溢出岛（永不阻断任务栏）。
  - 局限（如实告知）：图标位图与右键菜单是原生依赖；不同 Win11 build 的 XAML/UIA 树可能变，需要按 build 做适配与降级；无法保证逐像素复刻原生托盘。
- **Route B（拒绝）· 跨进程读 explorer 内存 / `ToolbarWindow32` `TB_GETBUTTON` / 消息 hook / 注入**
  - 违反零注入契约；随 Windows 更新、Shell 重构极易碎；杀软误报；不做。

**更新免疫判定**：Route A 全部是运行期只读 UIA + 自有窗口绘制，不写 HKLM/系统文件，Windows 更新不会「重置」任何东西；唯一风险是 Shell 内部 UIA 树/类名变动 → 通过启动/定时能力探测 + 自动降级 + `--tray-probe` 可诊断覆盖。

## 3. 里程碑

- **M-T1 探测**：`--tray-probe <file.json>` 输出常驻区与溢出岛的 UIA 项（name/automationId/bounds/patterns/是否可 Invoke）+ 当前能力结论（ok/degraded/native-fallback）；单测覆盖解析/去重。
- **M-T2 自绘托盘溢出面板**：Tender 托盘 chevron 打开自绘面板（M3 渐显/磁吸/键盘导航）；点击走 UIA Invoke 或坐标点击；右键/「更多选项」回退原生溢出岛；失败自动降级。
- **M-T3 更新免疫与验收**：能力探测（Tender 版本、Windows build、UIA 树形状）缓存 + 变更时重新探测；原生溢出岛回退；与 `trayOrder` 托盘排序兼容（自有图标仍按 `trayOrder`，第三方按 UIA 顺序）；真机验收：原生溢出可打开、左键可触发、右键菜单可弹、无 HKLM/注入改动、重启后仍可用。

## 4. 待用户确认（已确认 2026-12-19：用户回复「A」）

1. **范围**：已确认 **Route A** ——「Tender 自绘溢出面板承载第三方托盘项 + UIA Invoke/坐标点击 + 原生右键/回退」。不做完全自绘右键菜单，不碰 Route B（注入 explorer）。
2. **第三方托盘图标**：已确认**允许占位自绘 glyph / 进程图标映射**（不保证与原托盘图标逐像素一致）；不要求抓取原生图标位图，稳定优先。

## 5. 实现状态（2026-12-19 第八轮，Route A 已落地）

- **M-T1/M-T2/M-T3 全部实现**，落点：`src/core/TrayProbe.{h,cpp}`、`qml/TrayOverflowPanel.qml`、`src/shell/ShellController.{h,cpp}`、`src/core/Settings.{h,cpp}`（`tray.capability` / `tray.capabilitySignature`）、`src/main.cpp`（`--tray-probe`、`--tray-action-probe`、加载 `TrayOverflowPanel`）。
- 行为：点击 Tender 任务栏托盘箭头 → UIA 读取原生溢出岛 `NotifyItemIcon` 项（短暂打开后关闭）→ 显示 Tender 自绘溢出面板（首字符 glyph + 名称）；左键 `InvokePattern::Invoke`（另保留坐标左键 `leftClickOverflowItem`），右键重新打开原生岛并在项中心 `SendInput` 右键（原生上下文菜单），底部「更多选项（原生托盘）」/任何失败均回退 `toggleNativeOverflow()`；面板在点击外部/失焦/Esc/锁屏/全屏抑制时关闭。
- 缓存：`tray.capabilitySignature` = md5(Tender 版本 + Windows build + 排序后的常驻 UIA 形状)；启动（hook 开启）只探测常驻区并更新缓存，不开溢出面；版本/build/形状变化会重写签名；溢出项每次打开实时收集（UIA 顺序），Taskbar 自有状态图标仍按 `trayOrder`。
- 验收证据见 `docs/SPEC-FILE-MANAGER.md` §25.3：`--tray-probe`（ok / 7 overflow / valid bounds / 岛自动关闭）、`--tray-action-probe` invoke/left/context 真机通过、`--show-tray-overflow` 截图与无 QML 错误、缓存写入 scratch config。
- 已知边界：第三方图标使用首字符占位 glyph（用户已确认不要求原生位图）；右键经原生岛；Windows build 改变导致 UIA 树变化时靠 capability 降级到原生溢出岛。

## 6. 变更（2026-12-19 第九轮）：用户要求托盘恢复原生

- 用户指示「托盘还是恢复原生的吧」：**自绘溢出面板（M-T2 的 Tender 面板）已移除**（删除 `qml/TrayOverflowPanel.qml` 与 ShellController/Settings 中的面板接线与能力缓存），`toggleTrayOverflow()` 改回通过 `TrayProbe::toggleNativeOverflow()` 打开/关闭 Windows 原生溢出岛（UIA Invoke 常驻区箭头；隐藏直接 `ShowWindow(SW_HIDE)`；失败时对已存在隐藏岛 `ShowWindow(SW_SHOW)` 兜底）。
- `src/core/TrayProbe.{h,cpp}` 与 CLI `--tray-probe` / `--tray-action-probe` 保留为只读诊断与探针工具，不再承载 Tender 托盘界面。
- 详见 `docs/SPEC-FILE-MANAGER.md` §26。

## 7. 下轮灵感（2026-12-19，仅记录：托盘收回动效）

- 用户反馈：「现在的托盘，弹出有动效，但是收回没有；如果收回能有动效，遗憾会少一点」。
- 现状：原生溢出岛 `TopLevelWindowForOverflowXamlIsland` 弹出由系统动画，收回为 `ShowWindow(SW_HIDE)` 瞬时隐藏；Tender 无法给 explorer 原生窗的隐藏过程加动画。
- 若要收回动效需回到自绘面板路线（方案 A：恢复第八轮 `TrayOverflowPanel.qml` 思路并做弹出/收回双向 M3 动画，保留原生回退与右键；`reducedMotion` → 1ms）；或维持原生无收回动效（方案 B）。需用户拍板，本轮不改代码。详见 `docs/SPEC-FILE-MANAGER.md` §27.2。

## 8. 决定（2026-12-19 晚）：托盘收回动效选方案 B

- 用户确认「好，那接受 B」：保持原生托盘溢出岛，不做收回动效（§7 关闭）；不重新引入自绘托盘面板。详见 `docs/SPEC-FILE-MANAGER.md` §28。

## 9. 2026-12-19 用户反馈（仅记录，不实现）：QQ 来信悬停左上角闪现窗口

- 现象：QQ 来信后鼠标悬停 QQ 图标，左上角先闪现一个窗口，随后在正确位置显示 QQ 浮层；详见 `docs/SPEC-FILE-MANAGER.md` §39.6 诊断（候选：Tender `Taskbar.qml` `tipWindow` 在窗口列表因 attention 刷新/重建时先显示后定位；或 QQ/原生溢出岛自身的悬停浮层）。
- 待实现：先用 WinEvent/EnumWindows 探针确认闪现 HWND 归属（Tender vs QQ/explorer）；若为 Tender `tipWindow`，改为先定位后显示 + delegate 重建时 `hideTip()` + 取消 timer + hover 项有效性守卫；同时检查 `NotificationToast` 预定位。本轮不实现。
