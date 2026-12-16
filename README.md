# Wag

Wag（Windows + Apple + Google）—— 自己的 Windows 11 外壳实验：M3 Expressive（弹簧 / 形状 / 圆角 / 玻璃）。
原生 **C++20 + Qt 6（Qt Quick / QML）+ Win32**，不注入任何进程、不改系统文件、不需要管理员权限；不引入 WebView。

![开始屏幕](docs/shots/start.png)

## 功能

- **开始屏幕（Win 键）**：半透明 M3 Expressive 磁贴网格（圆角 20/28、按压弹簧、可翻面时钟/显示器磁贴、**天气卡片**：通过 whereami 的 Wi-Fi 定位 + 上知数据源 `t.weather.itboy.net` 显示当前城市、温度、高低温、空气质量、湿度、风力风向、定位来源与刷新），高度避开任务栏（打开时仍可点击任务栏开始键收起）；右上角电源菜单提供「关机 / 重启」（带确认对话框）、开始屏幕顶部**已置顶**区（`start.pinned` 列表，已置顶应用不再在下方原分组重复显示；右键应用弹出菜单随状态切换：打开文件位置 / 置顶到启动页↔取消置顶 / 固定到任务栏↔从任务栏取消固定，与任务栏 `taskbar.pinned` 分开）、开始菜单 `.lnk` + UWP 应用（`shell:AppsFolder`）枚举、搜索（应用按前缀/词首/子串/组名/拼音排序；支持拼音匹配，忘了切换输入法也能搜到：`xiangji` / `xj` / `xiang ji` → 相机；**全机文件与文件夹**通过本机 Everything 的 IPC 检索，结果与应用分区显示，目录带文件夹图标，点击打开、右键在资源管理器中定位；结果下方常驻「在互联网搜索」用默认浏览器打开 Bing；文件搜索不可用时给出提示）、方向键/WASD/Enter/Esc、全部应用入口。
- **Charms（Win+C）**：右侧 86px 系统动作条（搜索/共享/开始/设备/设置）。搜索 → 聚焦开始搜索；共享 → `IDataTransferManagerInterop::ShowShareUIForWindow`；设备 → `ms-settings:bluetooth`；设置 → 设置页。
- **Alt+Tab / Win+Tab 切换器**：Alt+Tab 浮动玻璃面板 + 竖排卡片；Win+Tab 半透明遮罩 + 居中 M3 Expressive 玻璃卡片网格（粘性面板：首次 Win+Tab 打开、再次 Win+Tab 关闭；方向键/Tab 选择、回车或点击提交、Esc 取消）。两者都支持 `DwmRegisterThumbnail` 实时缩略图，统一由 `switcher.thumbnails` 开关控制（关闭时显示应用图标）。不接管虚拟桌面（Win+Ctrl+←/→ 保持原生）。
- **Charms（Win+C）**：贴右缘的浮动玻璃导轨，顶部/底部留白且始终位于任务栏之上；Win+C 再次按下关闭（交替开关），Esc 关闭。
- **替代任务栏（可选，默认关）**：设置页或 `taskbar.mode=metro` 开启后，隐藏原生 `Shell_TrayWnd` / `Shell_SecondaryTrayWnd`，贴底显示玻璃任务栏并预留工作区：
  - 开始按钮（左键开始屏，右键任务栏菜单）、**固定应用**（右键开始屏 / 搜索结果 / 全部应用可固定或取消固定；**拖动可重排，相邻图标会像磁铁一样让位**）、运行窗口按钮（图标 + 点击最小化/激活 + 滚轮交替切换 + 右键菜单 + **拖动可重排，相邻按钮磁吸让位**）；
  - 右侧托盘按模块分组：**系统托盘**（溢出箭头直接调用原生通知区溢出面板）、**通讯模块**（一个图标打开菜单：Wi-Fi / 蓝牙 / 移动热点，点击任一项直接打开对应面板：Wi-Fi 候选网络列表 + 开关、蓝牙已配对设备列表 + 开关、移动热点开关 + 热点名/密码/连接数）、**音量 / 亮度**（悬停滚轮直接调节并弹出滑块面板，约 1.8 秒后自动收起，左键打开面板、右键菜单）、**电源**（电池图标 + 充电时显示闪电与强调色电量，电池面板与电源设置）、**时间日期**；点击面板外的任意位置（含任务栏空白处）都会关闭当前弹出的面板/菜单；
  - 前台出现覆盖任务栏所在显示器的全屏窗口（浏览器视频全屏、本地播放器等）时自动隐藏任务栏，退出全屏后恢复；开始屏幕打开时任务栏仍显示。
  - 退出 / 崩溃 / `--restore-taskbar` 恢复原生任务栏。
- **系统通知接管（可选）**：设置页开启后，Wag 关闭各应用的原生通知横幅（逐应用 `ShowBanner=0`），通过 Windows 通知监听接口轮询捕获通知，并在右下角弹出 Wag 自绘卡片；点击卡片打开来源应用，底部 `Get It` 收起通知并从 Windows 通知中心移除该条；卡片默认 5 秒后自动收起，通知仍保留在 Win+N 通知中心。可开启通知提示音（播放 Windows 系统通知音，默认开启）。退出 Wag 或关闭开关会恢复原生横幅。需要 Windows 通知访问权限。
- **Win+R 运行框**：设置页可关闭接管（默认开启）。玻璃单行命令行，打开时默认填入上次输入并全选；`Enter` 按原生语义执行输入原文；候选直接内联显示在命令行上：前缀补全用灰色显示未输入部分，模糊匹配显示「输入 ➡ 候选」（如 `powre ➡ powershell`）；`Tab` 执行内联候选，`↑/↓` 像命令行一样调出历史记录（只填入输入框，不显示列表），`Ctrl+Shift+Enter` 以管理员身份运行，`Esc` 关闭；不做浏览按钮、Everything 或网页搜索。
- **主题**：`system`（默认，跟随 Windows 应用主题）/ `light` / `dark`，设置页可切换；`Expressive.qml` 全部颜色角色与玻璃配方随主题实时联动。
- **内置页面**：设置（20 色强调色、减少动效、热键/切换器/任务栏开关、开机自启、关于）、全部应用列表、搜索。
- **键盘钩子**：`WH_KEYBOARD_LL` 吞掉 Win/Alt，需要系统组合时用 `SendInput` 合成（Win+E 等原生命令不受影响）；`Win+R` 默认由 Wag 运行框接管（可在设置页关闭恢复原生）；所有开关可在设置页关闭或改为放行原生行为。

## 设计规格

视觉主体采用 **Mobile-Design 的 M3 Expressive**（弹簧 / 形状 / 圆角 / 玻璃）：

- `qml/Expressive.qml`：M3 形状 10 级圆角、暗/亮色角色、Expressive 弹簧时长（350/500/650 ms）、类型阶、玻璃配方（35% 压暗、70% 玻璃底、边缘高光）。
- 强调色盘（20 色）仍来自本机仓库 `Metro.css`，`tools/gen_metro_qml.py` 生成 `qml/Metro.qml` 与 `src/core/MetroTokens.h`；`python tools/check_tokens.py` 校验（已接入 CTest）。
- 全程原生 Qt Quick/QML，不引入 WebView。

## 参考项目

| 项目 | 在本项目中的用途 |
|---|---|
| [Metro.css](https://github.com/Offblink/Metro.css) | 设计 token 与强调色盘来源；`tools/gen_metro_qml.py` 从 `shared/tokens.css` 生成 `qml/Metro.qml` 与 `src/core/MetroTokens.h`，`tools/check_tokens.py` 校验同步 |
| [Gasp-Design](https://github.com/Offblink/Gasp-Design) | 交互动效参考：任务栏 / 开始屏拖动重排的磁吸让位等动效设计 |
| [whereami](https://github.com/Offblink/whereami) | Wi-Fi 定位：扫描周边 BSSID 查询 Apple 定位服务并取坐标中位数，用于天气卡片的城市定位 |
| [Stratos（上知）](https://github.com/Offblink/Stratos) | 天气数据源：`t.weather.itboy.net` 接口与城市代码 |
| [pinyin-data](https://github.com/mozillazg/pinyin-data) | 开始屏中文应用与文件名的离线拼音匹配：`tools/gen_pinyin_data.py` 从 `pinyin.txt` 生成 `src/core/PinyinData.inc`（MIT） |

## 构建

前置：Windows 11 x64、MSVC 2022 Build Tools、Qt 6.8.3（msvc2022_64，本机在 `C:/Qt/6.8.3/msvc2022_64`）、CMake ≥ 3.21、Python 3。

```bash
python tools/gen_metro_qml.py
cmake --preset windows-msvc-release
cmake --build --preset windows-msvc-release --parallel 8
ctest --preset windows-msvc-release --output-on-failure
powershell -NoProfile -File tools/package.ps1
```

打包产物在 `dist/`（windeployqt 复制 Qt 运行时与 QML 插件），直接运行 `dist\Wag.exe`。

## 运行与命令行

无参数时：托盘常驻 + 键盘钩子生效；按 **Win** 打开开始屏幕、**Win+C** 打开 charms、**Alt+Tab / Win+Tab** 使用切换器。

| 选项 | 说明 |
|---|---|
| `--restore-taskbar` | 恢复原生任务栏并退出 |
| `--restore-notifications` | 恢复原生通知横幅并退出 |
| `--notification-probe <file>` | 读取当前 Windows 通知，写出 JSON 后退出 |
| `--show-notification` | 启动时显示一条示例通知卡片（验收用） |
| `--show-run` | 启动时显示 Win+R 运行框（验收用） |
| `--run-query <q>` | `--show-run` 的初始输入 / `--run-probe` 的查询词 |
| `--run-probe <file>` | 写出 Win+R 候选匹配 JSON 后退出 |
| `--run-execute <command>` | 按运行框规则执行一条命令后退出（验收用，成功 0 / 失败 1） |
| `--gallery` | 打开组件画廊（视觉验收用） |
| `--show-start` / `--show-charms` | 启动时显示开始屏幕 / charms |
| `--show-switcher alt\|win` | 启动时显示切换器 |
| `--show-page settings\|applist` | 启动时打开设置 / 全部应用页 |
| `--show-flyout wifi\|bluetooth\|hotspot\|battery\|volume\|brightness\|weather` | 启动时打开对应系统面板（验收用） |
| `--show-menu connectivity\|wifi\|bluetooth\|hotspot\|battery\|volume\|brightness\|start` | 启动时打开托盘菜单（验收用） |
| `--show-tray-overflow` | 启动时打开原生通知区溢出面板（验收用） |
| `--status-probe <file>` | 写出 Wi-Fi / 蓝牙 / 电池 / 移动热点状态 JSON 后退出 |
| `--weather-probe <file>` | 用 whereami 定位并拉取天气，写出 JSON 后退出 |
| `--search-probe <file> --search-query <q>` | 通过 Everything 搜索文件与文件夹，写出 JSON 后退出 |
| `--hook-probe <file>` | 把钩子判定逐行写入日志（含 swallow/action/inject） |
| `--no-hook` | 不装键盘钩子（纯 UI 冒烟） |
| `--quit-after <ms>` | 指定毫秒后退出 |
| `--grab-window <objectName> --grab-file <png> [--grab-delay ms]` | 抓取指定 QML 窗口内容保存 PNG 后退出 |
| `--allow-multiple` | 跳过多实例保护 |
| `--help` / `--version` | 帮助 / 版本 |

## 配置

`%APPDATA%\Wag\config.ini`（可用环境变量 `WAG_CONFIG_DIR` 覆盖目录）。QSettings INI 键：

| key | 默认 | 说明 |
|---|---|---|
| `accent` | `cobalt` | 20 色之一 |
| `theme.mode` | `system` | `system` / `light` / `dark` |
| `taskbar.pinned` | 自动探测 3–4 个（资源管理器 / Edge / 设置 / 记事本） | 固定在任务栏的应用 appId 列表 |
| `start.pinned` | 空 | 置顶到开始屏幕「已置顶」区的应用 appId 列表（与任务栏分开） |
| `motion.reduced` | `false` | 减少动效 |
| `hotkey.start` | `win` | 开始屏幕热键；`off` 放行原生 |
| `hotkey.charms` | `win+c` | charms 热键；`off` 放行原生 |
| `hotkey.run` | `win+r` | Win+R 打开 Wag 运行框；`off` 恢复原生 Win+R |
| `taskbar.mode` | `native` | `native` / `metro` |
| `autostart` | `false` | 写入 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` |
| `start.closeOnLaunch` | `true` | 启动应用后收起开始屏幕 |
| `start.showAllApps` | `true` | 开始屏幕显示「全部应用」磁贴 |
| `switcher.altTab` | `true` | 接管 Alt+Tab |
| `switcher.winTab` | `true` | 接管 Win+Tab |
| `weather.city` | 空（自动 whereami 定位） | 手动指定城市名（如 `天津`）或 9 位城市代码 |
| `weather.last` | 自动记录 | 上次成功的 `代码\|城市`，定位失败时兜底 |
| `switcher.thumbnails` | `true` | Alt+Tab 卡片显示实时缩略图 |
| `notify.takeover` | `false` | 接管系统通知：隐藏原生横幅并由 Wag 自绘通知卡片 |
| `notify.sound` | `true` | 新通知卡片出现时播放 Windows 系统通知音 |
| `run.history` | 空（自动记录） | Wag 运行框自己的历史命令列表（最多 20 条） |
| `run.last` | 空（自动记录） | 上次输入，打开运行框时默认填入 |

## 截图

| 开始屏幕 | 搜索 |
|---|---|
| ![开始](docs/shots/start.png) | ![搜索](docs/shots/search.png) |

| 设置 | 全部应用 |
|---|---|
| ![设置](docs/shots/settings.png) | ![全部应用](docs/shots/applist.png) |

| Charms | 替代任务栏 |
|---|---|
| ![Charms](docs/shots/charms.png) | ![任务栏](docs/shots/taskbar.png) |

| Alt+Tab | Win+Tab |
|---|---|
| ![Alt+Tab](docs/shots/switcher_alt.png) | ![Win+Tab](docs/shots/switcher_win.png) |

![组件画廊](docs/shots/gallery.png)

## 验证记录（本机实测，2026-12-14）

- Release 构建成功；`ctest --preset windows-msvc-release`：core 单元测试通过 + tokens 同步检查通过。
- 2240×1400 @150%：Win 键唤起开始屏幕（钩子探针 `action=start`）、Win+C 打开 charms、Win+R 经合成转发打开运行框、Win+Tab 全屏切换器、Alt+Tab 竖排缩略图并松开提交（`altTabCommit`）。
- 搜索输入 `edge` 过滤出 Microsoft Edge；全部应用页显示 279 个应用（图标并行加载）。
- `taskbar.mode=metro`：运行中 `IsWindowVisible(Shell_TrayWnd) == false`，退出后恢复为 `true`；截图见 `docs/shots/taskbar.png`。
- 界面截图见 `docs/shots/`（全部由程序自身的窗口抓取或屏幕截图产生）。

## 已知限制

- 仅支持主显示器（副屏 AppBar / 多屏切换器未做）。
- 全机文件/文件夹搜索依赖本机安装 Everything（1.4.1+）；Wag 直接通过 Everything IPC 查询（不启动 `es.exe`、不捆绑 DLL），带超时保护。Everything 未运行时 Wag 会自动以 `-startup` 托盘方式拉起本机安装的 Everything（不抢焦点）并等待索引就绪；未安装时只显示应用与互联网搜索结果并给出提示。
- 独占全屏与安全桌面（UAC / Ctrl+Alt+Del）上的切换器/覆盖层放行给系统。
- 不重写第三方应用窗口边框/标题栏；不接管虚拟桌面。
- Charms 的「共享」「设备」动作已实现系统调用，未做逐项界面验收截图。
- 系统通知接管仅作用于主显示器；通知监听接口拿不到原通知的按钮与启动参数，点击卡片只能打开来源应用，`Get It` 会从 Windows 通知中心移除该条。
- Win+R 运行框仅对 PATH 可执行文件、App Paths 与 RunMRU 历史做候选匹配；不提供浏览按钮、Everything 文件搜索或网页搜索，`Tab` 执行选中的候选，`Enter` 始终按原生语义执行输入原文。
- QML `TextInput` 的中文输入法组合输入未做自动化实测（基础 Unicode 文本输入已验证）。
- 替代任务栏隐藏原生任务栏时保留其透明（`WS_EX_LAYERED` alpha=0 + 穿透）窗口，以维持 Win11 XAML 托盘树，溢出面板通过 UI Automation 唤起原生 `TopLevelWindowForOverflowXamlIsland`。

## 许可

- 本项目：MIT。
- Qt 6：LGPLv3（动态链接，`dist/` 内为 Qt 运行时 DLL；如再分发请保留 Qt 许可声明与可替换说明）。
- 设计规格：Mobile-Design · M3 Expressive（MIT）；强调色盘数值取自 Metro.css（MIT）。
- 拼音数据：[pinyin-data](https://github.com/mozillazg/pinyin-data)（MIT，Copyright (c) 2016 mozillazg），用于 `src/core/PinyinData.inc`。
