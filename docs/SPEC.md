# Tender — Windows 11 桌面外壳（原 Wag）

Tender 在原有外壳能力上集成了铜雀应用锁（开始屏卡片）、动态壁纸与文件解锁（设置页子选项）。

- 状态：v0.2（2026-12-14，已定范围）
- 名称：**Tender**（原 Wag；CMake 项目名 `Tender`，可执行文件 `Tender.exe`）
- 当前落点：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender\`（用户自建仓库）
- 设计规格唯一来源：`C:\Users\37549\Desktop\Vibe Coding\useful\Design\Metro.css`（`shared/tokens.css` + `skills/metro-design/SKILL.md`）
- 技术栈：C++20 + Qt 6（Qt Quick / QML）+ Win32 + CMake + Ninja + MSVC 2022 Build Tools
- 平台：Windows 11（本机 10.0.26300，x64）
- 集成深度：**覆盖层起步**（不注入 explorer / 第三方进程、不改系统文件、不需要管理员权限）

---

## 1. 一句话目标

一个原生 C++/Qt 6 常驻应用，把 Windows 11 上用户直接看到的外壳表面按 Windows 8 Metro 语言重画：
**Win 键全屏 Start 屏、右侧 charms、Alt+Tab / Win+Tab 切换器、Metro 任务栏（opt-in）、内置页面**。
Metro.css 只作为设计规格（token 数值、组件外形、反模式清单），不是运行时依赖。

## 2. 设计纪律（不可协商）

继承 `metro-design` 的三条铁律：

1. **直角**：全应用零 `border-radius`；唯一圆形是五点环圆点、头像、图标本身。
2. **无阴影、无渐变、无玻璃**：层级只靠纯色、分隔线、留白。
3. **排版即层级**：主次只靠字号与字重。

Token（从 `shared/tokens.css` 取值，全部收进 `qml/Metro.qml` 单例，不允许在页面里写字面值）：

| 类别 | 值 |
|---|---|
| Accent 20 色 | amber `#FFB900` · brown `#825A2C` · cobalt `#0050EF` · crimson `#A20025` · cyan `#1BA1E2` · emerald `#008A00` · green `#60A917` · indigo `#6A00FF` · lime `#A4C400` · magenta `#D80073` · mauve `#76608A` · olive `#6D8764` · orange `#FA6800` · pink `#F472D0` · purple `#7A3B7E` · red `#E51400` · sienna `#A0522D` · steel `#647687` · teal `#00ABA9` · violet `#AA00FF` |
| on-accent | amber / lime / cyan / teal 用 `#000`，其余 `#FFF` |
| 中性色 | ink `#000` · paper `#FFF` · chrome `#1F1F1F` · chrome2 `#2B2B2B` · line `#D6D6D6` · muted `#6E6E6E` · hover `rgba(0,0,0,.06)` · press `rgba(0,0,0,.12)` · scrim `rgba(0,0,0,.55)` |
| 字体 | `"Segoe UI Light"`（标题）/ `"Segoe UI"`（正文）+ 中文回退 `"Microsoft YaHei"` |
| Type ramp | Display 56/64 w200 · Title 34/40 w300 · Subtitle 24/30 w300 · Body 15/20 w400 · Caption 12/16 w400 |
| 网格 | 基线 20 · 磁贴 120 · 缝 12 · 宽/大磁贴 252 · 页边距 24（桌面 48） |
| 动效 | quick 167 · fast 250 · normal 350 · slow 500 · flip 600（ms）；主曲线 `cubic-bezier(.1,.9,.2,1)`；out `(0,0,.2,1)`；in `(.4,0,1,1)`；reduced-motion → 1ms |
| 反模式 | 圆角卡片、阴影、悬停放大几何、红点徽标、按钮横排、药丸开关、SVG 圆环、渐变 |

组件数值（来自 `metro-design` §3）：

| 组件 | 规格 |
|---|---|
| 磁贴 | 120/252 见方，缝 12，内边距 12，按压 `scale(.975)`，徽标 20px 半透明黑方块 |
| 页头 | 标题 42/300，返回箭头 13px 方框转 45°，副标题 15px 灰 |
| 应用栏 | 高 88，按钮 88×64，图标 20 + 文字 12，黑底 `#1F1F1F`，250ms 上滑 |
| Charms | 宽 86，5 个动作，按钮宽 66，黑底，250ms 左滑 |
| 按钮 | 高 32，min-width 88，2px 边框；标准 `#CCC` / 主操作 accent / 描边黑 / 文字无底 |
| 开关 | 44×20 矩形轨道，2px 描边，12px 方块滑块，167ms |
| 搜索 | 底线 2px，聚焦换 accent，纯几何放大镜，建议复用 56px 列表行 |
| 五点环 | 5 个 9px 圆点 72° 分布，容器 5.5s/圈，每点 1.6s 脉冲 |
| 线性进度 | 高 4，不确定块宽 38% 滑 2.6s，确定态 `v` 控宽 |
| 列表 | 行高 56，分组标题 15px accent，通栏 1px 分隔线，选中整行填色 |
| 对话框 | 宽 460，右侧 140px 竖排按钮，遮罩 55% 黑，入场 12px 上移 |

## 3. 范围（已定）

### 3.1 要重写（in scope）

| 表面 | 内容 | 里程碑 |
|---|---|---|
| Start 屏 | Win 键唤起全屏磁贴网格（小/宽/大、按压、翻面 API、徽标）、页头、搜索框、键盘导航、应用启动 | M2 |
| Charms | 右侧 86px 系统动作条：搜索 / 共享 / 开始 / 设备 / 设置；`Win+C` 默认拦截 | M3 |
| 内置页面 | Settings（accent 选择、行为开关、关于）、全屏搜索/结果、全部应用列表（launcher） | M3 |
| Metro 任务栏 | 开始按钮 + 运行中窗口按钮（图标+标题）+ 时钟；AppBar 占底边；隐藏原生任务栏；opt-in | M4 |
| 切换器 | **Alt+Tab**（按住 Alt 循环、Shift 反向、Esc 取消、左侧竖排卡片 + DWM 实时缩略图）与 **Win+Tab**（全屏磁贴应用切换器） | M5 |
| 通用控件 | Tile / PageHeader / AppBar / Charms / Button / Toggle / SearchBox / ListRow / Dialog / 五点环 / 线性进度 | M1 |

### 3.2 明确不做（non-goals）

- 第三方应用窗口边框/标题栏：**DWM 属性改色、跨进程去边框贴片、DLL 注入重画三条路线都不做**（Win8 自身也没改桌面应用边框）。
- 虚拟桌面管理/切换（Win+Ctrl+←/→ 保持原生；Win+Tab 只做应用切换）。
- 独占全屏游戏与安全桌面（UAC / Ctrl+Alt+Del）上的覆盖层/切换器：放行给系统。
- 文件对话框（沿用原生）。
- 动态壁纸层、桌面图标层。
- 系统托盘第三方图标**改为新增需求 M-T（见 `docs/SPEC-TRAY.md`，UIA 镜像路线，待确认范围）**；通知中心、锁屏、登录界面仍不做。
- Linux / macOS。
- Start 屏头像/锁屏背景（已确认不要）。

### 3.3 任务栏与覆盖层的关系

用户选的范围包含任务栏，但起步深度是**覆盖层**。规格按两阶段落：

- **默认**（`taskbar.mode = native`）：保留 Win11 原生任务栏，Tender 只做 Start 屏 / charms / 内置页 / 切换器。
- **可选**（`taskbar.mode = metro`）：隐藏 `Shell_TrayWnd`（及多屏 `Shell_SecondaryTrayWnd`），自绘 Metro 任务栏并用 `SHAppBarMessage` 占底边。本质是「组件替代」，放在 M4，带一键回退（退出/崩溃/`--restore-taskbar` 都恢复原生任务栏）。

## 4. 架构

### 4.1 进程模型

单进程；不注入任何目标进程；全部用户态、当前用户权限（UAC 不要求）。常驻托盘（`QSystemTrayIcon`：打开设置、退出）。

```
                 +---------------------- Tender.exe (单进程, C++20 + Qt6) ----------------------+
  Win / Win+C -->| HotkeyHook (WH_KEYBOARD_LL, 主线程消息泵)                                  |
  Alt+Tab       |      │ Start / charms / Alt+Tab / Win+Tab 状态机                             |
  Win+Tab       |      v                                                                     |
                 | ShellController ───► StartScreen.qml (全屏覆盖层, Qt.Tool)                  |
                 |      │            ├──► Charms.qml (右侧滑出)                               |
                 |      │            ├──► Switcher.qml (Alt+Tab 竖排 / Win+Tab 全屏)           |
                 |      │            ├──► pages/SettingsPage.qml                              |
                 |      │            ├──► pages/AppListPage.qml（全部应用）                    |
                 |      │            └──► Taskbar.qml (AppBar 窗口, opt-in)                   |
                 | AppRegistry (IShellLinkW + AppsFolder + 图标)   SearchService               |
                 | EverythingSearch (Everything IPC2: 全机文件/文件夹, 异步 + 超时)            |
                 | WindowTracker (EnumWindows + SetWinEventHook + UWP 归并)                    |
                 | SwitcherController (列表、选中、DWM 缩略图注册、激活)                        |
                 +------------------------------│---------------------------------------------+
                                                ▼
                       Win32: ShellExecuteW / IApplicationActivationManager /
                              SHAppBarMessage / FindWindow(Shell_TrayWnd) /
                              DwmSetWindowAttribute / DwmRegisterThumbnail /
                              SetForegroundWindow / HKCU\...\Run
```

### 4.2 目录结构

```
C:\Users\37549\Desktop\Vibe Coding\useful\Tender\
├─ SPEC.md                      本文件
├─ CMakeLists.txt
├─ CMakePresets.json            windows-msvc-debug / windows-msvc-release
├─ src/
│  ├─ main.cpp                  QApplication + QQmlApplicationEngine + 单实例 + CLI
│  ├─ core/
│  │  ├─ Settings.{h,cpp}       QSettings(ini) 配置读写 + 默认值
│  │  ├─ AppRegistry.{h,cpp}    开始菜单 .lnk + UWP AppsFolder 枚举、图标、启动
│  │  ├─ SearchService.{h,cpp}  名称匹配/排序
│  │  └─ WindowTracker.{h,cpp}  顶层窗口枚举/事件/过滤/UWP 归并/全屏判定
│  └─ shell/
│     ├─ HotkeyHook.{h,cpp}     WH_KEYBOARD_LL：Win 单击、Win+C、Alt+Tab、Win+Tab 状态机
│     ├─ ShellController.{h,cpp} 窗口显隐、焦点、页面路由、配置、切换器协调
│     ├─ NativeTaskbar.{h,cpp}  隐藏/恢复 Shell_TrayWnd + 守护定时器
│     ├─ AppBar.{h,cpp}         SHAppBarMessage 注册/定位/移除 + nativeEvent
│     ├─ SwitcherController.{h,cpp} 切换列表、选中、缩略图、激活、取消
│     ├─ Tray.{h,cpp}           QSystemTrayIcon
│     └─ UwpActivator.{h,cpp}   IApplicationActivationManager
├─ qml/
│  ├─ Metro.qml                 pragma Singleton：全部 token（颜色/字号/网格/动效）
│  ├─ Main.qml                  顶层窗口（StartScreen + Charms + Switcher + Taskbar + 页面）
│  ├─ StartScreen.qml
│  ├─ Charms.qml
│  ├─ Switcher.qml              Alt+Tab 竖排 / Win+Tab 全屏，同文件两模式
│  ├─ Taskbar.qml               M4
│  ├─ components/               Tile / TileGrid / PageHeader / AppBar / Button /
│  │                            Toggle / SearchBox / ListRow / Dialog /
│  │                            ProgressRing5 / ProgressBar / Badge
│  └─ pages/                    SettingsPage.qml / AppListPage.qml
├─ tools/
│  ├─ gen_metro_qml.py          tokens.css → Metro.qml（生成，防漂移）
│  └─ check_tokens.py           校验生成物与 Metro.css 同步
├─ tests/                       Qt Test：Settings / SearchService / 窗口过滤 / token 同步
└─ resources.qrc / qt_add_qml_module
```

### 4.3 关键实现约束

- 所有像素值走 `Metro.qml`；`border-radius` 仅出现在五点环圆点/头像/图标位。
- QML 全部自绘（`Rectangle` / `Text` / `TextInput` / `Image` / `Shape`），不依赖 `QtQuick.Controls` 的默认皮肤；不引入 WebView/Electron。
- 窗口：`Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool`（不进任务栏/Alt+Tab），`QQuickWindow` 由 C++ 持有并负责 HWND 互操作。
- 高 DPI：Qt 6 默认按显示器缩放；验收覆盖 150%（本机）与 200%。
- 文本与输入：`TextInput` 走系统 IME，**中文输入法组合必须实测**（风险 R2）。
- 线程：钩子回调与 `nativeEvent` 在主线程做最小工作；AppRegistry 枚举与图标提取放 worker 线程，结果回投主线程。

## 5. 界面与行为规格

### 5.1 Start 屏（M2）

- 唤起：单击 Win 键（按下后 250ms 内无其他键且抬起）→ 显示；再单击 / `Esc` / 启动应用后（可配置）→ 隐藏。Win+任意组合键放行给系统（含 Win+Tab 走切换器）。
- 形态：覆盖主显示器全屏，背景纯 accent 色（无渐变、无图）；`Qt.Tool` 不进 Alt+Tab。
- 布局：页边距 48（桌面档）；左上 `PageHeader` 标题「开始」42px Light；右上一个 `SearchBox`（360px）；下方磁贴网格。
- 磁贴：`GridLayout` 固定 120 列宽 + 12 缝（宽/大用 `columnSpan`/`rowSpan`）；`scale(.975)` 按压 167ms；hover 只改亮度；翻面 600ms（实现 API + 2 个示例磁贴：显示当前日期/时间的时钟磁贴、显示器信息磁贴）。
- 数据源：用户 + 公共开始菜单 `.lnk` + `shell:AppsFolder` 带 AUMID 的 UWP 应用；按文件夹分组，组名 15px accent。
- 固定/置顶：磁贴区上方显示「已置顶」区（来自 `start.pinned`，与任务栏 `taskbar.pinned` 分开）；已置顶应用从下方原应用分组中移除（不重复显示）；右键任意应用磁贴/搜索结果/全部应用弹出菜单：打开文件位置（仅 .lnk）、置顶到启动页↔取消置顶、固定到任务栏↔从任务栏取消固定（菜单文字按当前固定状态实时切换）。
- 启动：Win32 快捷方式 `ShellExecuteW`；UWP 用 `IApplicationActivationManager::ActivateApplication`；失败时在屏内显示错误行（Caption + `red` token）。
- 导航：方向键/`WASD` 在磁贴间移动，`Enter` 启动，`Esc` 关闭；在 Start 屏直接键入可打印字符 → 焦点跳入搜索框；`Tab` 在搜索框与网格间切换。
- 搜索：即时过滤应用名（不区分大小写、前缀优先 + 子串）+ 经本机 Everything IPC 搜索全机文件与文件夹（异步、120ms 防抖、250ms IPC 超时；「应用」与「文件与文件夹」分区显示，目录带文件夹字形图标，点击打开、右键在资源管理器中定位）；结果显示为 56px 行（图标 + 名称 + 路径/发布者 Caption）；底部常驻「在互联网搜索」Bing 行；`Enter` 启动首个应用、否则打开首个文件、否则打开互联网搜索；无结果时显示空态标题（Subtitle）；Everything 未运行时 Tender 自动以 `-startup` 托盘方式拉起本机安装的 Everything 并等待索引就绪，未安装时给出状态提示；`Esc` 关闭。
- 唤起延迟目标：从钩子收到 Win 抬起到窗口可见 ≤ 100ms（窗口常驻隐藏预热，不在唤起时创建）。

### 5.2 Charms（M3）

- 形态：右侧 86px 宽，纯 chrome 黑底，5 个动作（宽 66，图标 20 + 文字 12，竖排）：搜索、共享、开始、设备、设置；250ms 左滑入，再按 `Win+C` / `Esc` / 点外部关闭。
- 触发：`Win+C`（本机实测无系统响应，**默认拦截**），或从 Tender 自己的窗口内打开。
- 动作（全部真实调用，不做占位）：
  - 搜索 → 打开 Start 屏并聚焦搜索框。
  - 开始 → 切换 Start 屏。
  - 设置 → 打开 `SettingsPage`。
  - 共享 → `DataTransferManagerInterop::GetForWindow(hwnd)` + `ShowShareUIForWindow(hwnd)`（系统共享 UI）。
  - 设备 → 打开系统设备设置（`ShellExecuteW("ms-settings:bluetooth")`）。

### 5.3 内置页面（M3）

所有 Tender 自己的窗口遵守 Metro「无窗口容器」：无边框、无标题栏，用 `PageHeader` 的返回箭头返回；`Esc` 返回/关闭。

- **SettingsPage**：
  - 外观：20 色 accent 色板（点击切换，立即生效并持久化）；减少动效开关（reduced motion 时所有时长→1ms）。
  - 外壳：Start 热键开关、charms 热键开关、Alt+Tab 切换器开关、Win+Tab 切换器开关、缩略图开关、任务栏模式（native / metro，切换需确认对话框）、开机自启。
  - 关于：版本、许可（LGPLv3 声明 + Metro.css MIT 出处）。
  - 控件：Toggle（矩形开关）、Button 四角色、Dialog（确认/提示）、ListRow。
- **AppListPage**（全部应用/启动器）：全屏列表，`listview` 分组，行高 56，点击启动，返回 Start。
- **搜索**：与 Start 屏搜索共用组件；从 charms 进入时直接聚焦输入框。

### 5.4 Metro 任务栏（M4，opt-in，默认关闭）

- 开启后：隐藏 `Shell_TrayWnd` 与每个显示器的 `Shell_SecondaryTrayWnd`；本窗口用 `SHAppBarMessage` `ABM_NEW`/`ABM_QUERYPOS`/`ABM_SETPOS`（`ABE_BOTTOM`，高 40 逻辑像素）占住底边；1s 定时器守护（explorer 重启后重新隐藏），收到 `ABN_POSCHANGED` 重新布局。
- 内容：左 Start 按钮（4 方块 Windows 标记，点击切 Start 屏）；运行窗口按钮（图标 + 标题截断；当前前台窗口 accent 下划线）；右时钟（HH:mm，`Caption` 日期 tooltip）。
- 窗口列表：`EnumWindows` + 可见 + 非 cloaked（`DwmGetWindowAttribute(DWMWA_CLOAKED)`）+ 有标题 + 非 toolwindow；事件驱动 `SetWinEventHook(EVENT_SYSTEM_FOREGROUND / EVENT_OBJECT_CREATE / DESTROY / NAMECHANGE)` + 500ms 兜底轮询。
- 交互：点击窗口按钮 → `SetForegroundWindow`（失败时 `AttachThreadInput` 兜底）；点击当前活动按钮 → 最小化。
- 多显示器：v1 仅主屏任务栏。
- 退出/崩溃恢复：退出时 `ShowWindow(native, SW_SHOW)` + `ABM_REMOVE`；提供 `Tender.exe --restore-taskbar` 无条件恢复。

### 5.5 切换器（M5）

**触发与状态机（都在 HotkeyHook，LL 钩子）**

- **Alt+Tab**：Alt 按下期间按 Tab（允许 Shift 反向）→ 吞掉 Tab，发 `switcher.show(backward)`；按住 Tab 重复 → 循环下一项；松开 Alt → `switcher.commit`（激活选中）；`Esc` → `switcher.cancel`。只在「Alt 单独 + Tab / Shift」时吞键；`Alt+F4`、`Alt+Space`、`Alt+Esc` 等其他组合全部放行。Alt 本身按下/抬起在组合成立时一并吞掉，避免前台应用进入菜单激活状态。
- **Win+Tab**：Win 按下期间按 Tab → 吞掉 Tab 并进入全屏切换器（语义同 Win8/Win11：Win 抬起后界面保留，用方向键/鼠标移动选中，`Enter`/点击激活，`Esc` 取消）。Win 抬起时若本次会话出现过 Tab，**不再触发 Start 屏切换**。
- 钩子回调只做状态判定 + `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`，不建窗口、不阻塞；UI 在 Qt 主线程。
- 前台是独占全屏窗口（覆盖整块显示器的无边框窗口）时，Alt+Tab / Win+Tab 放行给系统（我们的覆盖层画不上去）；安全桌面（UAC/Ctrl+Alt+Del）钩子天然收不到，由系统处理。
- 进程退出/崩溃时钩子自动移除，系统切换器自动恢复。

**窗口列表（复用 WindowTracker）**

- 候选：可见、非 cloaked、有标题、非 toolwindow、非 Tender 自己的窗口；排除「无 app 资格」窗口。
- UWP 归并：`ApplicationFrameHost.exe` 的空壳窗口替换为其实际内容窗口，取真实标题与图标（按进程/AUMID）。
- 每个顶层窗口一项；稳定的 z 序（最近使用在前：前台窗口放首项，其余按 z 序）。

**Alt+Tab 竖排卡片（左边缘）**

- 左侧竖排卡片，最多同屏 8 项（超出滚动）；卡片含 DWM 实时缩略图（`DwmRegisterThumbnail`，可关）、应用图标 20、标题 15px。
- 选中项：整行 accent 填充 + 白/黑按 on-accent 规则；进入 167ms 显示动画；隐藏时注销缩略图。
- 松开 Alt 激活并关闭；Esc 取消不切换。

**Win+Tab 全屏应用切换器**

- 全屏覆盖层，背景 55% 黑 scrim + 应用磁贴网格（120/252 规格，图标 + 标题 Caption）；方向键/鼠标选中，Enter/点击激活，Esc 关闭。
- 不实现虚拟桌面管理/切换（`Win+Ctrl+←/→` 放行原生）。

**激活**

- `SetForegroundWindow`（必要时 `ShowWindow(SW_RESTORE)` + `AttachThreadInput` 兜底）；失败记日志并保留选择器，不静默丢键。

### 5.6 配置（`%APPDATA%\Tender\config.ini`，QSettings IniFormat）

| key | 默认 | 说明 |
|---|---|---|
| `accent` | `cobalt` | 20 色之一 |
| `motion.reduced` | `false` | 减少动效 |
| `hotkey.start` | `win` | Start 热键；`off` 关闭 |
| `hotkey.charms` | `win+c` | charms 热键（本机默认开）；`off` 关闭 |
| `taskbar.mode` | `native` | `native` / `metro` |
| `autostart` | `false` | 写入 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` |
| `start.closeOnLaunch` | `true` | 启动应用后收起 Start 屏 |
| `start.showAllApps` | `true` | 显示「全部应用」入口 |
| `switcher.altTab` | `true` | Alt+Tab 由 Tender 接管 |
| `switcher.winTab` | `true` | Win+Tab 由 Tender 接管 |
| `switcher.thumbnails` | `true` | Alt+Tab 卡片显示 DWM 实时缩略图 |

### 5.7 快捷键总表

| 键 | 行为 | 拦截级别 |
|---|---|---|
| Win 单击 | 切换 Start 屏 | LL 钩子（组合键放行；Win+Tab 会话不触发） |
| Win+C | 切换 charms | LL 钩子（默认开） |
| Alt+Tab / Alt+Shift+Tab | 切换器循环 / 反向 | LL 钩子（只吞该组合） |
| Win+Tab | 全屏切换器 | LL 钩子 |
| Esc | 关闭当前层（搜索框 → charms → Start / 切换器取消） | 应用内 / 钩子 |
| 方向键 / Enter | 磁贴与切换器导航 / 激活 | 应用内 |
| 可打印字符 | Start 屏中聚焦搜索 | 应用内 |

## 6. Win32 集成清单

| 能力 | API | 风险 / 降级 |
|---|---|---|
| 全屏覆盖层 & 焦点 | `SetForegroundWindow` / `AttachThreadInput` / `HWND_TOPMOST` | 前台锁可能拒绝；降级为置顶 `ShowWindow` |
| 键钩子（Win/Win+C/Alt+Tab/Win+Tab） | `SetWindowsHookExW(WH_KEYBOARD_LL)`，主线程消息泵 | 杀软误报、钩子超时、RDP/布局差异；提供逐项开关 |
| 切换器激活窗口 | `SetForegroundWindow` + `ShowWindow(SW_RESTORE)` + `AttachThreadInput` | 失败记日志、保留界面 |
| 切换器缩略图 | `DwmRegisterThumbnail` / `DwmUnregisterThumbnail` + `DwmUpdateThumbnailProperties` | 目标关闭 → 自动清理并重排 |
| 枚举快捷方式 | `IShellLinkW` + `IPersistFile`（COM STA） | 损坏 .lnk 跳过并记日志 |
| UWP 枚举 | `FOLDERID_AppsFolder` → `IShellItem`/AUMID | 版本差异；失败则只列 Win32 应用 |
| 启动 UWP | `CoCreateInstance(CLSID_ApplicationActivationManager)` → `ActivateApplication` | 被拒时退 `explorer.exe shell:AppsFolder\<AUMID>` |
| 窗口列表 | `EnumWindows` + `DwmGetWindowAttribute` + `GetWindowLongPtr` | UWP 归并 `ApplicationFrameHost`；过滤误伤需单测覆盖谓词 |
| 隐藏原生任务栏 | `FindWindowW(L"Shell_TrayWnd")` / `Shell_SecondaryTrayWnd` + `ShowWindow` | explorer 重启恢复 → 守护重隐藏；退出必恢复 |
| AppBar | `SHAppBarMessage(ABM_NEW/QUERYPOS/SETPOS/REMOVE)` | 需非提权；`ABN_POSCHANGED` 走 `nativeEventFilter` |
| 自启动 | `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` | 用户可关 |
| 单实例 | 命名互斥体 `Local\Tender.SingleInstance` + `QLocalServer` 转发 | 第二实例仅唤起并退出 |

## 7. Token → QML 映射（Metro.qml）

- 由 `tools/gen_metro_qml.py` 从 `Metro.css/shared/tokens.css` 生成（`pragma Singleton`），`tools/check_tokens.py` 校验两者一致。
- 生成属性：`accent` 字典（20 色）、`onAccent` 映射、中性色常量、`type`（display/title/subtitle/body/caption 的字号/行高/字重）、`grid`（unit/gutter/tile/tileWide/margin）、`motion`（quick/fast/normal/slow/flip + 三条曲线）以及 `reducedMotion` 运行时开关（读 Settings）。
- 页面禁止写颜色/时长字面量；代码评审按 `metro-design` §6 验收清单逐条核对。

## 8. 里程碑与验收

| 里程碑 | 交付物 | 验收 |
|---|---|---|
| M0 工具链 | 装 Qt 6.x（MSVC 2022 64-bit）+ CMake；CMakePresets；空 QML 窗口可跑 | `cmake --preset windows-msvc-release && cmake --build --preset windows-msvc-release` 成功；`Tender.exe` 起窗不崩 |
| M1 Token + 控件 | `Metro.qml`（生成）+ 全部通用控件 + 控件画廊窗口 | `check_tokens.py` 通过；截图对照 Metro.css 组件 demo 逐组件复核；IME 中文输入实测记录 |
| M2 Start 屏 | 覆盖层 + Win 键钩子 + 快捷方式/UWP 枚举 + 搜索 + 启动 | 真机：单击 Win 显/隐、组合键不劫持、搜索启动真实应用、Esc 关闭；记录唤起延迟 |
| M3 Charms + 页面 | charms 5 动作 + SettingsPage + AppListPage | 逐动作真机触发；accent 切换持久化；重启后配置生效 |
| M4 任务栏 | 任务栏窗口 + AppBar + 隐藏/守护/恢复 + 窗口列表 | 切换 `metro` 模式后原生任务栏隐藏、底边占位；点击切窗；杀进程/重启 explorer 后原生任务栏恢复或自动重隐 |
| M5 切换器 | Alt+Tab 竖排缩略图 + Win+Tab 全屏磁贴 + 钩子状态机 | 真机：Alt+Tab 循环/反向/取消/激活；Win+Tab 进入/选择/Esc；Alt+F4 等组合不受影响；Win+Tab 后 Win 抬起不弹 Start；独占全屏放行给系统 |
| M6 打包打磨 | 开机自启、单实例、`--restore-taskbar`、windeployqt 打包、README、许可 | 打包目录冷启动跑通；退出/卸载后系统无残留 |

每个里程碑完成后按主题分批提交（本地 git；用户自建远端仓）。

## 9. 验证策略

- **静态/单元**：Qt Test（Settings 默认值与持久化、搜索排序、窗口过滤谓词、钩子状态机纯逻辑、token 同步）；`tools/check_tokens.py`。
- **构建门禁**：Debug + Release 各构建一次；`windeployqt` 产物冷启动。
- **真机 UI**：截图验收（本机 2240×1400 @150%，另测 1280 宽与 200% 缩放）对照 Metro.css demo；逐里程碑截图入库 `docs/shots/`。
- **行为探针**：`--hook-probe` 写日志核对 Win 单击/组合键/Alt+Tab 放行与吞噬；任务栏守护做“杀 explorer / 重启 explorer”演练并断言恢复；覆盖层唤起延迟与常驻内存各测一次并记录。
- **不做**：不跑全盘杀毒/安全测试；不承诺“防绕过”。

## 10. 风险与开放问题

| # | 风险 | 应对 |
|---|---|---|
| R1 | 本机无 Qt 6、无 CMake | M0 先装：aqtinstall 或在线安装器 + CMake（pip/winget/Qt 附带）；网络经代理/镜像 |
| R2 | QML `TextInput` 在 Windows 的中文 IME 组合体验 | M1 第一件事实测；不合格则自建输入框（原生 HWND 覆盖层）或使用 Controls TextField 改皮 |
| R3 | 低级键盘钩子被 Defender/其他软件标记、钩子超时 | 只做用户态钩子、不注入、不写系统目录；回调零阻塞；提供逐项开关 |
| R4 | 隐藏原生任务栏在 explorer 重启/系统更新后复原或冲突 | 守护定时器 + 退出/`--restore-taskbar` 恢复；默认不开启 |
| R5 | 前台锁导致覆盖层拿不到焦点 | 预热常驻窗口 + `AttachThreadInput` 兜底；记录唤起延迟 |
| R6 | 无障碍/UIA：QML 自绘控件的 UIA 桥弱 | 关键控件加 `Accessible.name/role`；v1 不把读屏作为门禁 |
| R7 | LGPLv3（Qt）许可义务 | 动态链接 Qt 库并在关于页/README 声明；附带 Qt 许可与可替换说明 |
| R8 | 多显示器/混合 DPI | v1 主屏；后续阶段处理副屏与 AppBar |
| R9 | Alt 状态残留/切换器误吞其他 Alt 组合 | 严格状态机 + 单元测试 + `--hook-probe` 实测；退出时释放修饰键状态 |
| R10 | 独占全屏/安全桌面覆盖层不可见 | 全屏前台放行给系统；安全桌面由系统处理 |

**已定决策**：默认 accent `cobalt`（设置页可改）；Win+C 默认拦截；无头像/锁屏背景；不做第三方窗口 chrome；仓库由用户自建。
