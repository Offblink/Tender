# 11To8

用 Windows 8 Metro（Microsoft Design Language）重写 Windows 11 外壳的桌面实验。
原生 **C++20 + Qt 6（Qt Quick / QML）+ Win32**，不注入任何进程、不改系统文件、不需要管理员权限。

![开始屏幕](docs/shots/start.png)

## 功能

- **开始屏幕（Win 键）**：全屏磁贴网格（120/252、缝 12、按压 `.975`、可翻面时钟/显示器磁贴）、开始菜单 `.lnk` + UWP 应用（`shell:AppsFolder`）枚举、搜索（前缀/词首/子串/组名）、方向键/WASD/Enter/Esc、全部应用入口。
- **Charms（Win+C）**：右侧 86px 系统动作条（搜索/共享/开始/设备/设置）。搜索 → 聚焦开始搜索；共享 → `IDataTransferManagerInterop::ShowShareUIForWindow`；设备 → `ms-settings:bluetooth`；设置 → 设置页。
- **Alt+Tab / Win+Tab 切换器**：Alt+Tab 左侧竖排卡片 + `DwmRegisterThumbnail` 实时缩略图（按住 Alt 循环、Shift 反向、Esc 取消、松开 Alt 激活）；Win+Tab 全屏应用切换器（方向键 / 回车 / Esc）。不接管虚拟桌面（Win+Ctrl+←/→ 保持原生）。
- **Metro 任务栏（可选，默认关）**：设置页或 `taskbar.mode=metro` 开启后，隐藏原生 `Shell_TrayWnd` / `Shell_SecondaryTrayWnd`，用 `SHAppBarMessage` 占底边，显示开始按钮、运行窗口按钮和时钟；退出 / 崩溃 / `--restore-taskbar` 恢复原生任务栏。
- **内置页面**：设置（20 色强调色、减少动效、热键/切换器/任务栏开关、开机自启、关于）、全部应用列表、搜索。
- **键盘钩子**：`WH_KEYBOARD_LL` 吞掉 Win/Alt，需要系统组合时用 `SendInput` 合成（Win+E / Win+R 等原生命令不受影响）；所有开关可在设置页关闭或改为放行原生行为。

## 设计规格

设计数值来自本机仓库 `Metro.css`（`shared/tokens.css` + `skills/metro-design/SKILL.md`）。
`tools/gen_metro_qml.py` 将其生成到：

- `qml/Metro.qml`（QML token 单例）
- `src/core/MetroTokens.h`（C++ accent 表）

`python tools/check_tokens.py` 校验生成物与 tokens.css 一致（已接入 CTest）。

## 构建

前置：Windows 11 x64、MSVC 2022 Build Tools、Qt 6.8.3（msvc2022_64，本机在 `C:/Qt/6.8.3/msvc2022_64`）、CMake ≥ 3.21、Python 3。

```bash
python tools/gen_metro_qml.py
cmake --preset windows-msvc-release
cmake --build --preset windows-msvc-release --parallel 8
ctest --preset windows-msvc-release --output-on-failure
powershell -NoProfile -File tools/package.ps1
```

打包产物在 `dist/`（windeployqt 复制 Qt 运行时与 QML 插件），直接运行 `dist\11To8.exe`。

## 运行与命令行

无参数时：托盘常驻 + 键盘钩子生效；按 **Win** 打开开始屏幕、**Win+C** 打开 charms、**Alt+Tab / Win+Tab** 使用切换器。

| 选项 | 说明 |
|---|---|
| `--restore-taskbar` | 恢复原生任务栏并退出 |
| `--gallery` | 打开 Metro 组件画廊（视觉验收用） |
| `--show-start` / `--show-charms` | 启动时显示开始屏幕 / charms |
| `--show-switcher alt\|win` | 启动时显示切换器 |
| `--show-page settings\|applist` | 启动时打开设置 / 全部应用页 |
| `--hook-probe <file>` | 把钩子判定逐行写入日志（含 swallow/action/inject） |
| `--no-hook` | 不装键盘钩子（纯 UI 冒烟） |
| `--quit-after <ms>` | 指定毫秒后退出 |
| `--grab-window <objectName> --grab-file <png> [--grab-delay ms]` | 抓取指定 QML 窗口内容保存 PNG 后退出 |
| `--allow-multiple` | 跳过多实例保护 |
| `--help` / `--version` | 帮助 / 版本 |

## 配置

`%APPDATA%\11To8\config.ini`（可用环境变量 `ELEVENTOEIGHT_CONFIG_DIR` 覆盖目录）。QSettings INI 键：

| key | 默认 | 说明 |
|---|---|---|
| `accent` | `cobalt` | 20 色之一 |
| `motion.reduced` | `false` | 减少动效 |
| `hotkey.start` | `win` | 开始屏幕热键；`off` 放行原生 |
| `hotkey.charms` | `win+c` | charms 热键；`off` 放行原生 |
| `taskbar.mode` | `native` | `native` / `metro` |
| `autostart` | `false` | 写入 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` |
| `start.closeOnLaunch` | `true` | 启动应用后收起开始屏幕 |
| `start.showAllApps` | `true` | 开始屏幕显示「全部应用」磁贴 |
| `switcher.altTab` | `true` | 接管 Alt+Tab |
| `switcher.winTab` | `true` | 接管 Win+Tab |
| `switcher.thumbnails` | `true` | Alt+Tab 卡片显示实时缩略图 |

## 截图

| 开始屏幕 | 搜索 |
|---|---|
| ![开始](docs/shots/start.png) | ![搜索](docs/shots/search.png) |

| 设置 | 全部应用 |
|---|---|
| ![设置](docs/shots/settings.png) | ![全部应用](docs/shots/applist.png) |

| Charms | Metro 任务栏 |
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
- 独占全屏与安全桌面（UAC / Ctrl+Alt+Del）上的切换器/覆盖层放行给系统。
- 不重写第三方应用窗口边框/标题栏；不接管虚拟桌面。
- Charms 的「共享」「设备」动作已实现系统调用，未做逐项界面验收截图。
- QML `TextInput` 的中文输入法组合输入未做自动化实测（基础 Unicode 文本输入已验证）。

## 许可

- 本项目：MIT。
- Qt 6：LGPLv3（动态链接，`dist/` 内为 Qt 运行时 DLL；如再分发请保留 Qt 许可声明与可替换说明）。
- 设计规格：Metro.css（MIT）。
