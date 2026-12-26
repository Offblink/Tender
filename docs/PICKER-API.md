# Tender Picker IPC API（v1）

给外部同用户进程（参考实现：Breezer）调用 Tender 文件/文件夹选择器的本机 RPC 接口。

- 实现：Tender `src/core/PickerIpcService.{h,cpp}`、`src/core/FilePickerService.{h,cpp}`、`src/shell/ShellController.cpp`
- 参考客户端：Breezer `src/core/TenderPickerClient.{h,cpp}`、`src/shell/ShellController.cpp`
- 范围：只覆盖调用方自己的选择器调用；**不支持 WebView2 网页 `<input type=file>` 等系统/WebView 自带选择器**。
- 版本：`v = 1`。`open` 模式支持多选（`multi:true`，最多 100 个路径）；`save` / `folder` 仍为单选。

## 1. 传输与端点

| 项 | 值 |
|---|---|
| 传输 | Qt `QLocalServer` / `QLocalSocket` |
| 默认端点名 | `Tender.Picker.v1`（Windows 上即命名管道 `\\.\pipe\Tender.Picker.v1`） |
| 权限 | `QLocalServer::UserAccessOption`，仅同用户可连 |
| 帧格式 | **换行分隔 JSON**：每条请求一行 JSON（UTF-8）+ `\n`；响应同样一行 JSON + `\n` |
| 连接模型 | **一个连接一个请求**；服务端发完响应后关闭连接；客户端每次请求新建连接 |
| 并发 | 全局单请求串行；已有进行中的请求时新连接立即收到 `busy` |
| 最大请求体 | 64 KiB（65536 字节）；超过立即 `error` |
| 认证 | 除同用户管道外无额外认证；不要经此传敏感信息，只用于取用户选择的路径 |

### 端点何时存在

- 正常启动的 Tender 主实例（未传 `--allow-multiple` / `--gallery`）在启动完成后自动监听 `Tender.Picker.v1`。
- 以 `--allow-multiple`（或 `--gallery`）启动的 scratch 实例**默认不监听**；必须显式传 `--picker-ipc-name <name>`。
- 自定义端点名（测试/并行实例）：
  - Tender：`Tender.exe --picker-ipc-name <name>`
  - 参考客户端 Breezer：`Breezer.exe --tender-picker-ipc <name>` 或环境变量 `BREEZER_TENDER_PICKER_IPC=<name>`
- Tender 未运行或端点不存在时，连接失败；客户端应快速失败并回退到本地方案（见 §7）。

> 不要用旧的 `Tender.SingleInstance`（单向文本、无返回值）或 `--show-picker`（已有实例运行时走不到）当 API。

## 2. 请求

请求是一个 JSON 对象，字段如下：

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `v` | number | 是 | 协议版本，必须为数字 `1`（字符串 `"1"` 无效） |
| `id` | string | 是 | 调用方生成的唯一 ID（建议 UUID，去掉花括号），trim 后 1..128 字符；响应原样带回 |
| `mode` | string | 是 | `open` / `save` / `folder`；兼容别名 `openFile` / `saveFile` / `pickFolder`（大小写不敏感） |
| `title` | string | 否 | 选择器窗口标题；最长 200；空/省略时用默认标题（`选择文件` / `选择文件夹` / `保存文件`） |
| `filter` | string | 否 | 扩展名过滤；最长 500；语义见 §2.1 |
| `startDir` | string | 否 | 起始目录；最长 1024；必须是已存在的目录，否则回退到 Tender 上次选择目录 / 用户主目录 |
| `suggestedName` | string | 否 | **仅 `save` 模式**：文件名输入框的预填值；最长 260；建议带扩展名（如 `pic.png`） |
| `defaultExt` | string | 否 | **仅 `save` 模式**：文件名缺扩展名时补的扩展名（不带点，如 `png`）；最长 32 |
| `multi` | bool | 否 | 仅 `mode=open` 支持 `true`（多选，最多 100 个）；`save` / `folder` 传 `true` 返回 `error`（`multi-select is only supported in open mode`）；非 bool 返回 `error`（`invalid field type`）；默认 `false` |
| `requester` | string | 否 | 调用方标识（诊断用，如 `breezer`）；最长 128 |
| `ownerHwnd` | string 或 number | 否 | 调用方主窗口 HWND；**推荐用十进制字符串**（避免 JSON number 精度问题）；仅用于完成后 `SetForegroundWindow` 归还前台，不改变模态性 |
| `ownerRect` | array[4] | 否 | `[x, y, w, h]`，调用方窗口的 **Qt 逻辑坐标**（不是物理像素；150% DPI 下逻辑 ×1.5 = 物理）；`w>0 && h>0` 才生效；用于选屏 + 以调用方窗口中心居中 + clamp 到该屏 `availableGeometry`；省略则居中主屏 |

未知字段会被忽略。字段类型错误（字符串字段传非字符串）或超长会返回 `error`（`invalid or overly long string field`）。

### 2.1 `filter` 语义

- 分隔符：`;`、`,`、`|` 或空白。
- 每个 token 去空白、转小写：
  - 去掉前缀 `*.`、`.` 或 `*`，得到扩展名（`*.csv` / `csv` / `.csv` 等价）；
  - 任意 token 为 `*`、`*.*` 或 `*.` 时，视为 **“所有文件”**，整个 filter 不限制（例如 `*.html;*.htm;*.mht;*.*` 显示全部文件）。
- 空 filter：`open` 显示所有文件；`save` 默认只允许 `png/jpg/jpeg`。
- 匹配按扩展名大小写不敏感；有扩展名限制时，**无扩展名文件被隐藏**；目录始终显示且可进入。
- 常见示例：`*.csv`、`*.txt;*.cookies`、`*.html;*.htm;*.mht;*.*`、`*.png`。

### 2.2 三种 `mode` 的行为

| mode | 默认标题 | 确认按钮 | 结果 `paths` |
|---|---|---|---|
| `open` | 选择文件 | 打开（多选时「打开 N 项」） | 用户选中的文件完整路径；`multi:true` 时为 1..N 个 |
| `folder` | 选择文件夹 | 选择此文件夹 | 选中的子文件夹；未选子项则为当前浏览目录 |
| `save` | 保存文件 | 保存 | 当前目录 + 文件名（缺扩展名时按规则补 `defaultExt`） |

**`multi:true`（仅 `open`）细则**

- 选择器支持 Ctrl 点击切换、Shift 点击范围选择、Ctrl+A 全选（仅当前目录中通过 `filter` 的文件）。
- 响应 `paths` 按界面列表顺序（名称排序/当前目录显示顺序）返回，长度 1..N；超过 100 个返回 `error`（`too many files`）。
- `save` / `folder` 模式忽略多选请求并返回 `error: multi-select is only supported in open mode`。
- `multi:false` 或省略时行为与 v1 单选完全一致。

**`save` 模式细则**

- 允许扩展名来自 `filter`（同 §2.1 解析）；`filter` 为空时默认 `png/jpg/jpeg`；`filter` 含 `*` / `*.*` 时允许任意扩展名。
- 默认扩展名：`defaultExt` 非空则用它；否则用允许扩展名的第一个（空 filter 时为 `png`）；若 `filter` 是 `*`/`*.*` 且未给 `defaultExt`，则缺失扩展名时**不补**扩展名。
- 文件名校验（不通过时确认按钮禁用）：Windows 非法字符 `<>:"/\|?*` 与控制字符、结尾点/空格、`.`/`..`、保留设备名 `CON/PRN/AUX/NUL/COM1..9/LPT1..9`；以及扩展名必须在允许列表内（若有列表）。
- **Tender 不做覆盖确认、也不自动改名**：目标文件已存在时只在状态栏显示“文件已存在，保存将覆盖”，用户确认后原样返回该路径。同名唯一化（如 `name (2).ext`）或覆盖决策由调用方执行。
- 在 `save` 模式下双击已有文件会把文件名填入并直接接受；这是选择器当前行为，调用方仍应做覆盖/唯一化策略。

## 3. 响应

成功/失败统一返回一行 JSON：

```json
{"v":1,"id":"...","result":"ok","paths":["C:\\Users\\me\\file.csv"],"error":""}
```

| 字段 | 类型 | 说明 |
|---|---|---|
| `v` | number | 恒为 `1` |
| `id` | string | 对应请求的 `id`；请求 JSON 畸形/过大时可能为空字符串 |
| `result` | string | `ok` / `cancelled` / `busy` / `locked` / `error` |
| `paths` | string[] | `result=ok` 时长度为 1..N（`multi:true` 的 `open` 可多元素；单选/save/folder 为 1），Windows 原生反斜杠路径；其他结果为空数组 |
| `error` | string | 错误说明；成功/取消为空字符串 |

### 3.1 `result` 取值

| result | 含义 | 调用方建议处理 |
|---|---|---|
| `ok` | 用户确认选择/保存 | 取 `paths`（多选时全部）；`open`/`folder` 使用前可再校验存在性；`save` 自行做覆盖/唯一化 |
| `cancelled` | 用户按 Esc/取消/关窗；或请求进行中 Tender 被锁屏等导致选择器取消 | 当作“用户取消”，**不要**再弹出回退选择器 |
| `busy` | 已有选择器请求/外部对话框接管占用，或前一个选择器窗口尚未消失 | 可提示“选择器正忙”或回退到本地方案 |
| `locked` | Tender 应用锁遮罩处于活动状态 | 不弹选择器；回退或提示 |
| `error` | 请求/协议错误、选择器不可用、Tender 正在退出等；原因见 `error` | 回退到本地方案或报错 |

### 3.2 当前 `error` 文本（供诊断，不要依赖精确文案做逻辑）

- `invalid JSON`
- `request too large`
- `unsupported protocol version`
- `missing or invalid id`
- `unsupported mode`
- `multi-select is only supported in open mode`
- `invalid field type`
- `too many files`
- `invalid or overly long string field`
- `picker unavailable`
- `Tender is locked`
- `picker busy`
- `Tender is shutting down`

### 3.3 生命周期与取消语义

- 请求通过校验后，服务端立即打开选择器窗口；**在用户操作期间连接必须保持打开**。
- **取消 = 客户端关闭连接**：没有单独的 cancel 消息。客户端断开后，Tender 会取消当前 picker 并释放占用（窗口淡出，短暂可能仍返回 `busy`）。
- 服务端在正常响应后主动关闭连接；客户端读到换行后即可关闭本地 socket。
- 请求发出后没有服务端超时（用户可能浏览很久）；**连接超时只用于连接阶段**（建议 300–500 ms）。连接建立后应等待直到收到响应、连接断开或应用退出。
- Tender 退出时若请求仍活跃，会尽力回 `error`（`Tender is shutting down`）后关闭连接；客户端必须把“未收到响应即断开”视为错误/不可用。
- Tender 在选择器打开期间被应用锁锁定：选择器 `cancel()`，活跃请求收到 `cancelled`（不是 `locked`；`locked` 仅用于请求到达时已锁定）。
- `ok`/`cancelled` 后 Tender 会对有效的 `ownerHwnd` 调用 `SetForegroundWindow`；不能保证跨进程一定成功，客户端可在收到结果后自行激活主窗。

## 4. 示例

### 4.1 打开 CSV 文件

请求：

```json
{"v":1,"id":"7c1e3a2b-4f5d-4a6b-9c8d-0e1f2a3b4c5d","mode":"open","title":"导入密码 CSV","filter":"*.csv","startDir":"C:\\Users\\me\\Downloads","multi":false,"requester":"my-app","ownerHwnd":"123456","ownerRect":[100,80,1280,820]}
```

成功响应：

```json
{"v":1,"id":"7c1e3a2b-4f5d-4a6b-9c8d-0e1f2a3b4c5d","result":"ok","paths":["C:\\Users\\me\\Downloads\\passwords.csv"],"error":""}
```

取消响应：

```json
{"v":1,"id":"7c1e3a2b-4f5d-4a6b-9c8d-0e1f2a3b4c5d","result":"cancelled","paths":[],"error":""}
```

### 4.2 选择文件夹

```json
{"v":1,"id":"f-1","mode":"folder","title":"选择站点目录","filter":"","startDir":"C:\\Projects","multi":false,"requester":"my-app"}
```

```json
{"v":1,"id":"f-1","result":"ok","paths":["C:\\Projects\\site"],"error":""}
```

### 4.3 另存图片（调用方自己做唯一化）

```json
{"v":1,"id":"s-1","mode":"save","title":"另存到","filter":"*.png","startDir":"C:\\Users\\me\\Pictures","suggestedName":"pic.png","defaultExt":"png","multi":false,"requester":"my-app"}
```

```json
{"v":1,"id":"s-1","result":"ok","paths":["C:\\Users\\me\\Pictures\\pic.png"],"error":""}
```

调用方拿到路径后自行判断存在性并改名为 `pic (2).png` 等（参考 Breezer `saveDialogConfirm`）。

### 4.4 忙/锁/错误

```json
{"v":1,"id":"x-2","result":"busy","paths":[],"error":"picker busy"}
{"v":1,"id":"x-3","result":"locked","paths":[],"error":"Tender is locked"}
{"v":1,"id":"x-4","result":"error","paths":[],"error":"multi-select is only supported in open mode"}
```

## 5. 最小客户端流程

1. 生成唯一 `id`。
2. 连接端点（建议 300–500 ms 连接超时）；连接失败 → 回退。
3. 写入一行 JSON（含末尾 `\n`）并 flush；**保持连接**。
4. 异步读一行 JSON 响应：
   - 收到 `ok`：使用 `paths[0]`；
   - 收到 `cancelled`：结束，不要回退；
   - 收到 `busy` / `locked` / `error`：回退到本地/原生选择器或提示；
   - 连接断开且未收到响应：视为 `error`，回退；
   - 应用退出/用户取消请求时：直接关闭连接（服务端会取消 picker）。
5. 用 `id` 校验响应归属；每次请求新建连接。

### 5.1 Python 测试片段（命名管道）

```python
import json

req = {
    "v": 1, "id": "smoke-1", "mode": "open", "title": "选择 CSV 文件",
    "filter": "*.csv", "startDir": "C:\\tmp", "multi": False,
    "requester": "smoke",
}
with open(r"\\.\pipe\Tender.Picker.v1", "r+b", buffering=0) as f:
    f.write((json.dumps(req, ensure_ascii=False) + "\n").encode("utf-8"))
    buf = b""
    while b"\n" not in buf:
        chunk = f.read(4096)
        if not chunk:
            break
        buf += chunk
print(buf.decode("utf-8", "replace").strip())
```

测试时应配合 scratch Tender（见 §8），不要在真实实例上反复弹窗。

### 5.2 Qt/C++ 参考实现

- Tender 的 `TenderPickerClient` 是完整参考：异步 `QLocalSocket`、500 ms 连接超时、`id` 校验、单行响应解析、`finished(result, paths, error)` 信号（`paths` 为列表，多选时多个元素）、`cancel()` 直接 abort socket。
- 5 个调用点（图片另存到、导入密码 CSV、导入 Cookie 文件、Ctrl+O 打开本地文件、路由路径选择）都只调用统一的 `openPicker`，上层 purpose 逻辑未变。

## 6. 推荐客户端策略

- **必须可回退**：Tender 未启动、端点不存在、连接超时、`busy` / `locked` / `error`、连接中途断开 → 回退到本地选择器（Breezer 保留的 `SaveFileDialog.qml`）或原生选择器，保证应用可用。
- `cancelled` 不触发回退。
- 连接成功后不要设置很短的“用户操作超时”；否则会误取消用户正在浏览的选择器。
- 连接失败快速判定（300–500 ms），避免 UI 卡顿。
- `ownerRect` 用逻辑坐标；若调用方不提供，选择器居中主屏。
- 不要把网页/不可信内容直接作为 `title` 或 `startDir` 传入（标题由宿主自己决定，起始目录限制在安全范围）。
- 保存语义由调用方决定：Tender 只返回用户确认的路径，不保证不覆盖、不自动唯一化。
- 如果调用方想模拟“模态”，可在等待期间禁用主窗输入，并在收到结果/连接断开/应用退出时恢复；Tender 侧选择器是置顶工具窗，不是跨进程 owner 模态窗。

## 7. 错误/边界清单

- Tender 未运行 / 端点名不对 → 连接失败（无响应）。
- Tender 锁屏中 → `locked`；请求进行中被锁 → `cancelled`。
- 同时两个请求 → 第二个立即 `busy`；前一个选择器窗口淡出期间也可能 `busy`。
- 客户端断开连接 → Tender 取消当前 picker；没有响应可读。
- 协议版本不是数字 `1` → `error`（`unsupported protocol version`）。
- `multi:true` + `mode=open`：正常多选，`paths` 1..N 个；`multi:true` + `mode=save/folder` → `error`（`multi-select is only supported in open mode`）；`multi` 非 bool → `error`（`invalid field type`）；超过 100 个 → `error`（`too many files`）。
- 请求体超过 64 KiB / 非 JSON / 非对象 → `error`，响应 `id` 可能为空。
- 不存在的 `startDir` 不报错，回退到 Tender 上次选择目录或主目录。
- `save` 目标已存在不弹确认、不自动改名；调用方处理。
- 网页 `<input type=file>`、`showOpenFilePicker()`、WinRT `FileOpenPicker`、Office/Adobe/JetBrains 自绘选择器不在本 API 范围。
- 现有 `FileDialogWatcher` 全局接管（经典 Win32 `#32770` 打开/文件夹框）是另一条独立机制，不要与本 API 混用。

## 8. 测试与运行配置

### 8.1 Scratch Tender（不碰真实实例与真实配置）

```powershell
$env:TENDER_CONFIG_DIR = "C:/tmp/scratch/<task>/cfg"
Start-Process -FilePath "C:/tmp/scratch/<task>/app/Tender.exe" -ArgumentList `
  "--allow-multiple","--no-hook","--no-folder-redirect",`
  "--picker-ipc-name","Tender.Picker.ScratchTest","--quit-after","120000"
```

- 启动约需 6–8 秒；用 `Tender.exe --allow-multiple` 时**必须**显式 `--picker-ipc-name` 才监听。
- 实测 `--quit-after` 有时不退出，scratch 进程请按 PID `Stop-Process`，**不要杀用户正在运行的 dist 实例**。
- 真实实例（未传 `--allow-multiple`）默认监听 `Tender.Picker.v1`。

### 8.2 已有自动化验证（Tender）

- `TenderTests`：`filePickerApiGeneralization`（含 multi 的 Ctrl/Shift/全选、`pickedMany` 顺序、多路径响应）、`pickerIpcProtocolAndService`（协议解析/归一化/拒绝、`multi` 仅 open/类型校验、多路径 `makeResponse`、真实 `QLocalSocket` 请求-响应、`busy`、断连取消、畸形 JSON）。
- 完整：`ctest --preset windows-msvc-release --output-on-failure`（2/2）。
- Breezer 侧：`BreezerTests -platform offscreen`（47 passed，含 `tenderPickerClientProtocol`：序列化、响应解析、fake `QLocalServer` 往返、无 Tender 快速失败）。

### 8.3 已实测行为（2026-12-26）

- open / folder / save 三种请求的 picker 标题等于请求 `title`。
- picker 打开时第二连接立即收到 `busy`。
- 关闭请求连接后 picker 窗口消失（Tender 取消）。
- 点击 CSV 卡片后返回 path 正确的 `ok` 响应。
- `ownerRect` 居中：150% DPI 下物理窗口 rect = 逻辑 × 1.5，中心对齐调用方窗口。
- Breezer 激活主窗后 Ctrl+O → Tender 弹出「打开本地文件」并居中于 Breezer；Esc（filter 输入框有焦点时第一个 Esc 只失焦，第二个才取消）后无本地回退框；端点不存在时 Breezer 弹本地 `SaveFileDialog` 回退。
