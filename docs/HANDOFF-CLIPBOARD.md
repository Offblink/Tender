# Handoff：Tender 模块化拆分 + Win+V 剪贴板历史（2026-12-27）

## 1. 巨型单文件模块化（行为不变）

### ShellController.cpp（8080 行 → 8 个 .cpp + support）
- `src/shell/ShellController.cpp`：核心（构造/析构、属性、窗口发现、initWindows、几何/前景、start/shutdown/第二实例、锁窗口状态）
- `ShellControllerCapture.cpp`：截屏/录屏/OCR 窗口编排 + 光标/放大镜设置
- `ShellControllerOverlays.cpp`：开始屏、Charms、通知中心、切换器、SnapAssist、热键处理、Show Desktop
- `ShellControllerPages.cpp`：解锁窗、Picker、外部对话框接管、传输窗、Feel/页面路由
- `ShellControllerFiles.cpp`：文件窗口、桌面层、关联接管、拖放/几何动画
- `ShellControllerState.cpp`：设置 setter、主题、运行框、任务管理器、状态/提醒、通知、电池
- `ShellControllerTaskbar.cpp`：任务栏窗口按钮、固定应用、Flyout/右键菜单、任务栏模式
- `ShellControllerSystem.cpp`：托盘/窗口图标、屏保、待机/闲置锁屏、click-away 鼠标钩子
- `ShellControllerClipboard.cpp`：剪贴板面板显隐/粘贴（本次新增）
- `ShellControllerSupport.{h,cpp}`：原匿名命名空间 6 个共享 helper（`tendershell` 命名空间）；`TenderNativeEventFilter` 留在 core。
- 函数按名字/行号整体搬移，不改逻辑；`--hook-probe` 等既有探针行为不变。

### LockService.cpp（2929 行 → 5 个 .cpp）
- `LockService.cpp`（配置/规则/生命周期/前台解析）
- `LockServiceOverlay.cpp`（遮罩、前景监听、tick、关进程）
- `LockServiceAuth.cpp`（PIN/密保/恢复码/规则 PIN/模拟输入）
- `LockServiceBiometric.cpp`（人脸 + 指纹）
- `LockServiceIdle.cpp`（闲置锁屏/背景）
- `LockServiceInternal.h`：共享常量与 `guardKeyForRule` / `isAsciiAlnum` / `normalizePathKey`（`lockservice` 命名空间）。

### QML
- `StartScreen.qml` 4973 → ~2983 行：9 张顶部卡片抽出为 `qml/components/Start*Card.qml`（`dragRoot` = startCards、`host` = StartScreen Window），`CardHoverTint.qml` 独立；原顶部卡片内 `win.` → `host.`、`startCards.` → `dragRoot.`。
- `FileWindow.qml` 2772 → ~2180 行：抽出 `FileTitleBar.qml`、`FileSidebar.qml`、`FileSideRow.qml`、`FileStatusBar.qml`、`FileHoverTip.qml`（悬停计时器通过 `stopTimer()/restartTimer()` 代理，侧栏快捷访问拖动通过 `cancelQuickDrag()` 代理）。
- 新增组件均已加入 `CMakeLists.txt` 的 `QML_FILES`。

## 2. Win+V 剪贴板历史（`src/core/ClipboardService.{h,cpp}`、`qml/ClipboardPanel.qml`）
- **接管**：`HotkeyState` 新增 `KeyV` / `clipboardEnabled` / `clipboardKeyDown`；Win+V（无 Ctrl/Alt/Shift）吞键并发 action `clipboard`（`m_winCombo=true`，松 Win 不弹开始屏）；`HotkeyHook` 新信号 `clipboardTapped()`；设置键 `hotkey.clipboard`（默认 `win+v`，`off` 放行原生且停止记录）；设置页「Win+V 打开 Tender 剪贴板历史」开关。
- **记录**：隐藏 message-only 窗口 `AddClipboardFormatListener` + `WM_CLIPBOARDUPDATE`（另有 900ms `GetClipboardSequenceNumber` 兜底轮询）；读取顺序 `CF_HDROP` → `CF_UNICODETEXT` → `PNG`/`CF_DIB`/`CF_DIBV5`（DIB 包 BMP 头再交给 QImage）；尊重 `ExcludeClipboardContentFromMonitorProcessing` 与 `CanIncludeInClipboardHistory`（DWORD=0 跳过）。
- **持久化**：`%APPDATA%\Tender\clipboard\history.json` + `<id>.png`；最多 40 条；文本上限 200k 字符；图片上限 40MP / 32MB；同内容去重移到顶部。
- **显示**：`ClipboardPanel.qml`（`clipboardWindow`，420×540，右下角贴可用区域）；文本四行预览；图片项 `image://icon/clipimg:<id>` 缩略图 + 尺寸；文件项显示每条路径 + 图标（`clipfile:<id>:<idx>`），**图片文件用 Shell 缩略图替代图标**；↑/↓ 选择、Enter 粘贴、Del 删单条、Esc 关闭、清空全部、失焦自动淡出。
- **文件夹 / 文件夹快捷方式（2026-12-27 修复）**：`FileManagerService::shellFileTypeIcon(path, "", true)` 对目录返回空（`winutil::shellIcon` 在 `useFileAttributes && extension.isEmpty()` 时直接 `{}`），`.lnk` 走 per-file Shell 图标得到原生黄色文件夹——两者都不对。现在 `ClipboardService::ensureVisuals` 对目录与「目标为目录的 `.lnk`」不生成 Shell 图标；`itemToVariant` 为每个文件附带 `glyph`（`FileIconTheme::kindFor`，目录/目录快捷方式为 `folder`）、`isLnk`、`isDirShortcut`、`isDir`，`iconKey` 仅在 IconStore 确有图像时非空。`ClipboardPanel` 文件行：有 `iconKey` 显示 Image（Image.Error 时回落 FileGlyph），否则显示 `FileGlyph { kind: glyph }`，`.lnk` 叠 FileCard 同款左下 ↗ 角标；非目录快捷方式仍用 Shell 应用图标 + 角标。实测两条桌面路径 `Big3-A-Review` 与 `屏幕截图.lnk` 分别显示 Tender 文件夹图标与文件夹图标+角标。
- **粘贴**：`ShellController::pasteClipboardItem` → `ClipboardService::activateItem`（写回 CF_UNICODETEXT / CF_DIB+PNG / CF_HDROP，并移到顶部）→ 隐藏面板、`WindowTracker::activateWindow(原前台)`、90ms 后 `HotkeyHook::synthesizeCtrlV()`（带 `kInjectedTag` 的 Ctrl+V，钩子视为注入放行）。
- **CLI**：`--show-clipboard`、`--clipboard-capture`（强制收当前剪贴板进历史，探针）、`--clipboard-probe <file>`；`--grab-window clipboardWindow` 可截图。
- 坑：
  - 后台构建管道 `| tail` 会掩盖 MSBuild 失败退出码 → 必须 `set -o pipefail` 或看 `BUILD_RC=${PIPESTATUS[0]}`。
  - `--clipboard-capture` 需要 `captureCurrent(true)`：构造时 `m_lastSeq` 已等于当前序列号，不 force 会直接 return 0。
  - `DROPFILES`：每条路径自带一个 NUL，全部路径结束后再加**一个**宽 NUL；每条后加两个会只剩第一个文件。
  - QML `Image.sourceSize` 必须写 `sourceSize.width/height`，不能赋整数；自定义 `ScrollBar` 不是 `QtQuick.Controls` 的 attached 属性，单独放 `ScrollBar { target: list }`。
  - `ClipboardService` 构造默认 `m_enabled=true`，`setEnabled(true)` 不能因“状态相同”早退而不装监听 → 现在 enabled 且未 listening 时总会 `start()`。
  - 少量应用（如浏览器/其它剪贴板工具）短暂占用剪贴板会让 PowerShell `Set-Clipboard` 偶发失败，重试即可。

## 3. 验证记录（2026-12-27）
- 构建：`cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8`（BUILD_RC=0）。
- 测试：`ctest --preset windows-msvc-release -R "core|tokens"` → core passed（含新增 `hotkeyWinV`）/ tokens passed。
- 探针（scratch `TENDER_CONFIG_DIR`）：文本 / 2 文件（`isImage=true` + `iconKey=clipfile:...`）/ 320×180 图片 均正确落盘与输出；`--clipboard-probe` 显示 image/files/text 三条。
- 面板截图：`--show-clipboard --grab-window clipboardWindow` → 图片缩略图 + 文件路径/图标（png 为缩略图）+ 文本预览，无 QML 报错。
- 端到端：scratch 实例开钩子 `--hook-probe`，`keybd_event` 发 Win+V → hook.log `vk=0x56 down=1 swallow=1 action=clipboard`、面板打开、无启动屏；Enter 后注入 Ctrl+V（log `inj=1`）、焦点回到 tkinter 文本窗、`tkout.txt` 出现文本。图片项 Enter 后剪贴板为 320×180 图像；文件项 Enter 后 `GetFileDropList()` 两路径齐全、历史顺序 files→image→text。
- 部署：`dist\Tender.exe` = build = `%LOCALAPPDATA%\Programs\Tender\Tender.exe`，SHA256 `CA1CA14E9BD8E4629D95F8ADB4B09EB9E7F044861E79130ACD303A62F65F5FCC`，pid 26636 Responding=True。
- 真机（部署后真实实例）：`Set-Clipboard` 后 `dist/Tender.exe --clipboard-probe` count=1（text 预览正确，说明 listener 生效）；发送 Win+V 前台切到 `Tender` 面板，Esc 后恢复原前台窗口。
