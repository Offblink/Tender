# Tender 鼠标层（自绘光标图标）SPEC

- 日期：2026-12-24（更新：整体删除摇晃定位；图标二次重画为 Glass / Neon 细边半透明风格并整体缩小）
- 状态：**已实现并部署**：`src/core/CursorService.{h,cpp}`、`tools/gen_cursors.py` + `assets/cursors/`、`Settings.cursorCustom` 与设置页「鼠标」区、CLI `--cursor-probe` / `--restore-cursors` / `--cursor-apply-test` / `--no-cursor-layer` 已落地；构建 + ctest（core/tokens 2/2）通过；`dist/Tender.exe` 与 `dist/cursors/` 已更新。真机 UI 细项（WGC 录屏光标、UAC/锁屏、独占全屏、混合 DPI）仍待人工验收。
- 已删除：摇晃找鼠标 / 摇晃定位（`CursorShakeDetector`、Raw Input 线程、`qml/CursorLocateOverlay.qml`、`Ctrl+Alt+F` 定位热键、`cursor.locate.shake` / `cursor.locate.hotkey`、`--cursor-locate`、相关测试与 QRC）。用户明确「这个功能整体不要」——不是关闭开关。
- 范围：替换当前会话的 Windows 系统光标为 Tender 自绘光标（覆盖全部可替换状态），按用户开关应用/恢复。
- 非范围：软件光标（隐藏系统指针后自绘跟随层）、移动真实鼠标热点、注入/修改第三方进程、修改注册表光标方案、鼠标定位/找回效果。

---

## 1. 可行性评估

**总体结论：可行，走 Route A（系统级图标替换）。**

```
┌─ Route A1：光标图标（系统级） ─────────────────────────────┐
│ SetSystemCursor(自绘 .cur/.ani) 替换当前会话 13 个系统光标 │
│ 原生硬件光标绘制：零延迟、全应用生效、UAC/锁屏/独占全屏安全 │
└──────────────────────────────────────────────────────────┘
```

| 能力 | 判定 | 实现基座 | 主要风险 / 边界 |
|---|---|---|---|
| 13 个系统状态换自绘图标 | 可行，低风险 | `SetSystemCursor`（user32，当前会话、无需管理员） | 官方只支持 13 个 `OCR_*`；`HELP`/`PIN`/`PERSON` 不在文档列表，只能探测后尽力替换，失败回原生；应用自带自定义光标不受影响 |
| 图标零延迟 / 全应用生效 | 可行 | 系统仍用硬件光标路径绘制 | 需要 `SetSystemCursor` 在退出/崩溃后正确恢复（见 §4） |
| 多显示器 / 150%–200% DPI | 可行 | 系统光标由 Windows 缩放；多尺寸 `.cur` 取对应帧 | 混合 DPI 下大小与热点需真机复核 |
| 录屏 / 截屏 | 待人工验收 | 系统光标本身按系统/WGC 规则捕获 | WGC 光标捕获是否采用自定义位图需实测 |
| 退出/崩溃恢复 | 可行，低风险 | 正常退出 `SPI_SETSCURSORS`；崩溃后图标仍是**可见的自绘光标**，下次启动/`--restore-cursors` 恢复 | 纯软件光标崩溃会把指针变透明，故不采用 |
| 性能 / 电量 | 可行 | 图标替换一次性，无轮询、无 Raw Input、无常驻鼠标钩子 | 空闲 CPU 增量 ≈ 0 |

### 1.1 硬约束与实测事实

- `SetSystemCursor(hcur, id)` **销毁 hcur**：每个 ID 独立 `LoadImageW(path, IMAGE_CURSOR, 0, 0, LR_LOADFROMFILE | LR_DEFAULTSIZE)`。本机 144 DPI 下 `LR_DEFAULTSIZE` 取 48px 并正确缩放热点；不带会取 128px 最大帧。
- 恢复唯一正确做法：`SystemParametersInfoW(SPI_SETSCURSORS, 0, nullptr, SPIF_SENDCHANGE)`；不能存旧句柄再 Set 回去。
- 不在资源缺失时自动 `setCursorCustom(false)`（`8ac9c28`）：半完成部署/临时缺 `cursors/` 不能把偏好永久关掉；记日志、保留设置、下次启动/设置变化重试。
- 不加常驻 `WH_MOUSE_LL`。
- 全屏判定、Tender 自身窗口与其它覆盖层约定不变；本层不新增任何覆盖层窗口。

---

## 2. 目标与非目标

### 2.1 目标

1. 提供 Tender 自有光标图标集，覆盖 Windows 官方可替换的 13 个系统光标状态（+ `HELP`/`PIN`/`PERSON` 实测可用则补上）。
2. 在任意应用（不注入）显示自绘光标；退出/关闭开关/`--restore-cursors` 后恢复用户原光标方案。
3. 风格统一为 Tender 几何语言（直线、锐角、干净轮廓、双色高对比），`hand` 明确是「链接/可点击」而非竖中指；整体视觉比上一版略小（围绕各状态热点统一缩到 88%）。
4. 完整设置项、CLI 探针与验收路径。

### 2.2 非目标

- 纯软件光标 / 隐藏系统指针 / 移动真实光标位置（`SetCursorPos`）。
- 摇晃找回车标 / 定位动画 / 定位快捷键 / 定位覆盖层（本轮已整体删除）。
- 替换第三方应用自己创建的光标（CSS `cursor: url()`、游戏自绘、Qt 内置 `OpenHand/ClosedHand`）。
- 修改/持久化 Windows 光标方案（不写 `HKCU\Control Panel\Cursors`）。
- 接管鼠标按键/滚轮/拖放语义。

---

## 3. 架构与落点

```
Tender.exe
├─ CursorService (src/core/CursorService.{h,cpp})
│   ├─ 状态映射表（13 个 OCR ID + help/pin/person ↔ 资源文件 / hotspot）
│   ├─ applyNow() / restoreSystemCursors()
│   ├─ 单实例所有权（命名互斥体 Local\Tender.CursorLayer）
│   ├─ 崩溃恢复标记 %APPDATA%\Tender\cursor-layer.state
│   └─ WM_SETTINGCHANGE 250ms 去抖重应用
├─ Settings                                               ← cursor.custom
├─ ShellController                                        ← 设置代理、WM_SETTINGCHANGE 转发
└─ assets/cursors/*.cur|*.ani + tools/gen_cursors.py      ← 图标资源与生成脚本
```

- 资源：`assets/cursors/` 放生成好的 `.cur` / `.ani`（按状态命名），`assets/cursors/preview/*.png` 为设计审查预览（不再进 QRC）；`tools/gen_cursors.py` 是可复现生成器（不引入运行期 Python 依赖）。CMake POST_BUILD 与 `tools/package.ps1` 把 `assets/cursors/` 复制到 exe 目录/`dist/cursors/`；运行时按 `QCoreApplication::applicationDirPath()/cursors` 查找。
- 服务：`ShellController` 构造时创建 `CursorService`，`start()` 时按 `!noCursorLayer` / `cursor.custom` 应用；`shutdown()` 恢复原生。
- 线程：无独立线程、无 Raw Input、无定时轮询；仅 250ms 去抖 `QTimer` 用于系统设置变化后的重应用。

### 3.1 生命周期（启用/恢复）

1. 启动：`cursor.custom` 为 true 且非 `--no-hook` / `--allow-multiple` → 若崩溃标记存在（我们已拿到互斥体），先 `SPI_SETSCURSORS` 恢复原生；再应用自绘光标并写标记（含当前 pid）。
2. 关闭开关 / 正常退出：`SPI_SETSCURSORS` 恢复用户方案，删除标记，释放互斥体。
3. `--restore-cursors`：无条件恢复并退出（**不**受单实例/设置影响），供安装包卸载/应急使用。
4. 崩溃：自绘光标仍可见可用（不透明）；下一次 Tender 启动按标记先恢复再应用；`tools/install.ps1` 升级/卸载时调用 `--restore-cursors`。
5. 系统事件：监听 `WM_SETTINGCHANGE`（光标方案/大小/高对比度变化）→ 若仍启用，去抖 250ms 后重应用（避免 Windows 设置把自定义覆盖掉）；自身调用期间设重入标志，防止自触发循环。

### 3.2 多实例 / 测试隔离

- 使用命名互斥体 `Local\Tender.CursorLayer` 保证只有一个进程应用光标。
- 默认：`--allow-multiple`、`--no-hook` 的验证实例**不**自动应用；只有显式 `--cursor-apply-test`（且带 `--allow-multiple`）才允许。
- 单元测试只测纯逻辑（映射表、设置持久化、只读探针），不调用 `SetSystemCursor`。

---

## 4. 光标图标集

### 4.1 状态映射表（与 `CursorService::stateSpecs()` / `tools/gen_cursors.py::HOTSPOTS` 一致）

| Tender 状态 | `SetSystemCursor` id | 值 | 典型触发 | 热点（32px 基准） | 资源 |
|---|---|---:|---|---|---|
| arrow | `OCR_NORMAL` | 32512 | 默认指针 | (2, 2) 尖端 | `arrow.cur` |
| ibeam | `OCR_IBEAM` | 32513 | 文本输入 | (16, 16) 中心 | `ibeam.cur` |
| wait | `OCR_WAIT` | 32514 | 忙碌 | (16, 16) 中心 | `wait.ani`（循环） |
| appStarting | `OCR_APPSTARTING` | 32650 | 后台启动中 | (2, 2) 箭头尖端 | `appstarting.ani`（循环） |
| cross | `OCR_CROSS` | 32515 | 精确选择/十字 | (16, 16) 中心 | `cross.cur` |
| up | `OCR_UP` | 32516 | 备选选择 | (16, 3) 箭头尖端 | `up.cur` |
| hand | `OCR_HAND` | 32649 | 链接/可点击 | (13, 3) 食指尖端 | `hand.cur` |
| no | `OCR_NO` | 32648 | 禁止 | (16, 16) 中心 | `no.cur` |
| sizeAll | `OCR_SIZEALL` | 32646 | 移动 | (16, 16) 中心 | `sizeall.cur` |
| sizeNS | `OCR_SIZENS` | 32645 | 垂直缩放 | (16, 16) 中心 | `sizens.cur` |
| sizeWE | `OCR_SIZEWE` | 32644 | 水平缩放 | (16, 16) 中心 | `sizewe.cur` |
| sizeNWSE | `OCR_SIZENWSE` | 32642 | 对角缩放 | (16, 16) 中心 | `sizenwse.cur` |
| sizeNESW | `OCR_SIZENESW` | 32643 | 对角缩放 | (16, 16) 中心 | `sizenesw.cur` |

探测性补充（失败回退原生，不影响 13 项验收）：

| Tender 状态 | id | 说明 |
|---|---:|---|
| help | 32651 (`IDC_HELP`) | 箭头 + 问号圆徽，热点 (2, 2) |
| pin | 32671 (`IDC_PIN`) | 定位针形，热点 (16, 28) |
| person | 32672 (`IDC_PERSON`) | 头肩人形，热点 (16, 16) |

### 4.2 图标设计规范（2026-12-24 二次重画：Glass / Neon）

彻底摒弃旧版「白填充 + 粗黑描边」规范，改为 Tender 的 glass / neon 语言：

- 基准画布 32×32 @100%（生成器 4× 超采样后下采样），热点按上表；多尺寸 `.cur`（128/96/64/48/32）随系统光标大小取帧；全部状态围绕自身热点缩放到 88%（`SHRINK = 0.88`，热点不动）。
- **细边界**：外描边降为 0.95px（32px 基准，深靛蓝 `#06091A`、alpha 246），不再是 1.4px 纯黑粗框；随尺寸等比。
- **半透明玻璃填充**：白色 → 冷钴蓝的竖向渐变 + alpha 236→182（约 72–93% 不透明），深浅背景均可见且能透出桌面；强调色用 Tender cobalt `#6CA0FF → #0050EF`（alpha 240→222）。
- 形态语言（激进版）：
  - `arrow`：修长尖锐的玻璃指针（热点 (2,2)）；
  - `hand`：**不再是解剖手，也不加点击徽标**（UI 自带 hover 反馈）——一颗钴蓝染色的玻璃指针（尖端 (13,3)，scale 0.86），与默认白色箭头区分；
  - `wait`：旋转彗星环（半径 7.4、宽 3.2、扫角 280°，白蓝头 → 深钴尾，尾 alpha 175），15 帧 × 5 jiffies（24°/帧、无缝循环）；`appstarting` 为玻璃箭头 + 右下迷你彗星环；
  - `cross`：细长断口十字 + 中心 cobalt 菱形毂；`no`：半透明红晕圆 + 红环斜杠；`pin`：玻璃定位针 + cobalt 核心（不是空洞）；`person`：玻璃头肩；`help`：玻璃箭头 + cobalt 圆徽 + 白色问号；
  - 缩放/移动：2.0 细杆 + 锐角箭头，白→浅蓝渐变；`sizeall` 窄头四向 + cobalt 中心毂。
- 生成器：`tools/gen_cursors.py`（Pillow，SS=4；跑一次约 17s）。改图改脚本后重跑，不手改二进制；`assets/cursors/preview/*.png` 为 64px 灰底预览供审查（自查另看白/浅灰/深色背景 32px 条与动画帧）。

---

## 5. 系统应用 / 恢复细节

### 5.1 应用流程

```
applyNow():
  if 已有其它 Tender 实例持锁: return false
  if 陈旧 marker 存在: SPI_SETSCURSORS 先恢复
  for each state in stateSpecs():
      hcur = LoadImageW(nullptr, path, IMAGE_CURSOR, 0, 0, LR_LOADFROMFILE | LR_DEFAULTSIZE)
      if !hcur: log; continue
      // SetSystemCursor 接管并销毁 hcur；每个 ID 独立加载，禁止复用
      if !SetSystemCursor(hcur, ocrId): DestroyCursor(hcur); log
  applied == 0: 记日志、保留偏好、释放互斥体（不自动关闭设置）
  write marker {pid, startedAt, states}
```

- 不改注册表、不写用户光标方案、不调用 `SPI_SETSCURSORS` 应用（那是恢复用）。
- 应用后若 `WM_SETTINGCHANGE` 来自用户改方案：去抖后重新 apply。

### 5.2 恢复流程

- `restoreSystemCursors()`：`SystemParametersInfoW(SPI_SETSCURSORS, 0, nullptr, SPIF_SENDCHANGE)`；删标记；释放互斥体。
- 覆盖：设置关闭、正常退出（`aboutToQuit`）、`--restore-cursors`、启动时发现陈旧标记、安装/卸载脚本。
- `--restore-cursors` 在单实例守卫之前处理，直接恢复并退出。

### 5.3 与其他功能的关系

- **光标大小/高对比度**：跟随系统尺寸（`SM_CXCURSOR`）；高对比度下仍用黑白双色图标。
- **鼠标轨迹/声呐**：不修改系统设置；声呐可能叠加系统效果，文档注明。
- **Tender 待机 `StandbyWindow`**：系统光标按 `BlankCursor` 隐藏，与图标层无关。
- **Tender 应用锁 `LockOverlay`**：图标层照常生效，不涉及覆盖层。
- **其它自定义指针工具**：不主动竞争；对方后调用者生效，我们只在自身启用/系统设置变化时重应用。

---

## 6. Qt 内置自定义形状（`OpenHand/ClosedHand`）处理

`Qt.OpenHandCursor` / `Qt.ClosedHandCursor` 是 Qt 自己绘制的位图光标，不经过系统 `OCR_*` 句柄，`SetSystemCursor` 无法替换。Tender 自身窗口的拖动/平移（`CaptureOverlay`、`DynSettingsPage`、`FeelPage` 等 10 处）统一改为 `Qt.SizeAllCursor`（使用自绘 sizeAll 图标）；`StandbyWindow` 的 `BlankCursor` 保持隐藏。

---

## 7. 配置与设置页

### 7.1 配置键（`%APPDATA%\Tender\config.ini`，QSettings）

| key | 默认 | 说明 |
|---|---|---|
| `cursor.custom` | `true` | 应用 Tender 自绘光标图标（13 个系统状态 + help/pin/person） |

旧的 `cursor.locate.shake` / `cursor.locate.hotkey` 键已不再读取（残留值无害，可忽略）。

### 7.2 设置页

`qml/pages/SettingsPage.qml`「鼠标」小节：

- ToggleRow「使用 Tender 鼠标图标（替换当前会话系统光标）」：`App.cursorCustomEnabled` / `setCursorCustomEnabled`。
- 按钮「恢复 Windows 光标」：`App.restoreSystemCursors()`（恢复并关闭 `cursor.custom`）。
- 说明文案：覆盖的系统状态、应用自带光标不变、随系统大小缩放、不修改 Windows 光标方案。

---

## 8. CLI、探针与验收

### 8.1 CLI（`src/main.cpp`）

| 选项 | 行为 |
|---|---|
| `--restore-cursors` | 调 `SPI_SETSCURSORS` 恢复用户光标方案并退出；在单实例守卫之前处理 |
| `--cursor-probe <file.json>` | 只读探针：输出 `{cursorWidth,cursorHeight,systemDpi,currentState,hCursor,states:[{name,id,file,official,animated,exists,matched}],marker:{exists,pid,alive},ownerActive,settings:{custom}}`；不修改光标，可与运行实例并存 |
| `--cursor-apply-test` | 仅在 `--allow-multiple` 时用于 scratch 应用 + 写标记（配合验收恢复） |
| `--no-cursor-layer` | 本次进程不应用自定义光标（除 `--allow-multiple` 外的显式关闭开关） |

### 8.2 单测（`tests/test_core.cpp`）

- `cursorStateMapping`：16 个状态映射表（ID/文件名/热点/动画标记/official=13）与查表。
- `cursorSettingsAndProbe`：`cursor.custom` 默认值/持久化/信号；只读 `probeObject()` 输出 16 状态。
- 不调用任何真实 `SetSystemCursor`。

### 8.3 验收清单

1. 16 个状态资源存在（`--cursor-probe` 全部 `exists=true`），热点与 `stateSpecs()` 一致。
2. 应用/识别：Tender 内按钮 hand、输入框 I-beam、窗口缩放、移动、十字；Explorer/记事本/Edge 等显示自绘图标。
3. 恢复：设置关闭、正常退出、`--restore-cursors`、强杀后重启、卸载脚本后回到用户原 Aero 方案。
4. 系统设置交互：Windows 设置里改光标大小/方案/高对比度后，启用状态下自动重应用；关闭状态下保持用户设置。
5. 多实例隔离：真实实例运行时启动 `--allow-multiple --no-hook` scratch 实例，不抢改光标。
6. 人工确认：实际指针大小/手型/点击态清晰、不像竖中指、整体比上一版小；WGC 录屏光标、UAC/锁屏、独占全屏、混合 DPI 多屏待人工验收。

---

## 9. 风险与已知限制

1. **应用自定义光标不受控**：CSS `cursor:url()`、游戏自绘、Qt `OpenHand/ClosedHand` 等无法替换。
2. **`HELP` / `PIN` / `PERSON` 非官方支持**：可能替换失败，回退原生；不计入 13 项失败。
3. **独占全屏/安全桌面**：系统光标保持原生/自绘可见，不会丢指针。
4. **其它光标软件竞争**：后调用者生效；本功能不持续抢占。
5. **WGC 录屏光标**：若录屏不带自绘光标或显示旧图标，记录为已知限制。
6. **系统方案被短暂覆盖的感知**：开启期间 Windows 设置页显示的是用户方案文本，实际运行时光标是 Tender 自绘；关闭/`--restore-cursors` 立即还原。
