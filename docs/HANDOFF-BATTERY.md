# HANDOFF · 低电量提醒接管（已实现，2026-12-26）

> 状态：已实现并通过台式机可验证项。相关技能：`skill://tender-battery-low-notification-takeover`。
> 实现落点：`src/core/BatteryAlertService.{h,cpp}`（状态机 + 电源方案抑制/备份/恢复）、`Settings` 的 `battery.takeover` / `battery.lowThreshold`、`NotificationService::injectBatteryNotification`（`kind="battery"`，进历史；`notify.takeover` 开启时按标题过滤系统电池 toast）、`SoundService::Kind::BatteryLow`（`assets/sounds/battery-low.wav`）、`NotificationToast.qml` / `NotificationCenter.qml` 的 battery 分支、`SettingsPage.qml` 电池区。
> CLI：`--battery-probe <file>`、`--battery-simulate <percent>`、`--restore-battery-notification`、`--preview-sound battery-low`。

## 目标

由 Tender 接管 Windows 的低电量提醒：

1. 关掉系统原生的低电量通知（只关通知标志，不动严重电量动作）；
2. 设置页新增“低电量提示下限”（开关 + 百分比）；
3. 电量低于下限时弹 Tender 自己的通知卡片（可进 Win+N 历史、可带提示音），接管原提示。

## 本机实测（2026-12-26，`powercfg /q SCHEME_CURRENT SUB_BATTERY`）

当前活动方案：平衡 `381b4222-f694-41f0-9685-ff5bb260df2e`（台式机，无电池；真实测试需 HP 笔记本）。

| 设置 | GUID | 别名 | 当前 DC 值 |
|---|---|---|---|
| 低电量通知 | `bcded951-187b-4d05-bccc-f7e51960c258` | `BATFLAGSLOW` | 1（开） |
| 低电池电量通知（严重） | `5dbb7c9f-38e9-40d2-9749-4f8a0e9f640f` | `BATFLAGSCRIT` | 1（开） |
| 电池电量水平低 | `8183ba9a-e910-48da-8769-14ae6dc1170a` | `BATLEVELLOW` | 8% |
| 关键电池电量水平 | `9a66d8d7-4ff7-4ef9-b5a2-5a326ca2a469` | `BATLEVELCRIT` | 3% |
| 保留电池电量 | `f3c5027d-cd16-4930-aa6b-90db844a8f00` | `BATLEVELRESERVE` | 6% |
| 低电量操作 | `d8742dcb-3e6a-4b3c-b3fe-374623cdcf06` | `BATACTIONLOW` | 0（不操作） |
| 关键级别电池操作 | `637ea02f-bbcb-4015-8e2c-a1c7b9c0b546` | `BATACTIONCRIT` | 2（**休眠**） |

- **只改 `BATFLAGSLOW`（DC）= 0**，保留 `BATFLAGSCRIT` 和 `BATACTIONCRIT`：严重电量仍由 Windows 通知/休眠兜底。
- 不要用 `notify.takeover`（全局 `ShowBanner=0`）或 `ToastEnabled=0` 来做电池接管；电池 toast 在 `HKCU\...\Notifications\Settings` 里没有可识别的 AUMID 键。
- 当前低电量水平是 8% 而不是 Windows 常见的 20%；设置项默认值不能假设 20%，要显示/校验真实值。

## 已有可复用代码

- `src/core/SystemStatus.{h,cpp}`：`refreshBattery()` 每 15 秒调 `GetSystemPowerStatus`，已有 `batteryPercent / batteryPresent / batteryAcConnected / batteryCharging` 和 `openPowerSettings()`。
- `src/core/NotificationService.{h,cpp}` + `qml/NotificationToast.qml` + `qml/NotificationCenter.qml`：本地注入卡片（`injectTestNotification()` 是雏形）、历史 `notification-history.json`、`kind` 分支（routine/transfer/capture）。
- `src/core/SoundService.{h,cpp}`：按 `sound.enabled` 播放内嵌 WAV。
- `src/core/Settings.{h,cpp}`：QSettings INI，新增扁平键 `battery.takeover` / `battery.lowThreshold`。

## 实现方案

### 1. 系统通知抑制（精确、可恢复）

- 新核心类 `BatteryAlertService`（或先并入 `SystemStatus`）：
  - 开开关时：读取当前活动方案的 DC `BATFLAGSLOW` 原值，写入 `%APPDATA%\Tender\battery-notify-backup.json`（含活动方案 GUID + 原值），再把 DC `BATFLAGSLOW` 写 0。
  - 优先用 Win32 `PowerGetActiveScheme` / `PowerReadDCValueIndex` / `PowerWriteDCValueIndex`（`powrprof`）；失败可退回 `powercfg /setdcvalueindex SCHEME_CURRENT SUB_BATTERY BATFLAGSLOW 0` 并解析返回码。
  - 写权限需真机确认；需要提权时走 UAC 或明确提示，不能静默失败。
  - 关闭开关、正常退出、切换电源方案/恢复默认后重新施加；“设置已关但备份文件还在”按崩溃残留恢复；提供 `--restore-battery-notification` 兜底。
  - 退出时恢复原值（只恢复备份里记录的值）。

### 2. 状态机与触发

- 输入：`present && !acConnected && percent <= threshold`（充电/接电源不弹）。
- 一次放电只弹一次：触发后置 `notified=true`；插电/充电或电量回升到 `threshold + 3~5%`（滞回）才复位。
- 启动时已低于阈值：延迟几秒再弹；无电池（台式机）不弹。
- 可选：监听 `WM_POWERBROADCAST` 的 `PBT_APMPOWERSTATUSCHANGE`，否则复用 15s 轮询（最多晚 15s）。
- 阈值下限动态读取 `BATLEVELCRIT`，设置范围建议 5–50%，默认 20%，步进 1%，且必须 `>= BATLEVELCRIT + 2`。

### 3. 设置页

- 设置 → 电池区（`qml/pages/SettingsPage.qml`）：
  - Toggle「接管低电量提示」→ `battery.takeover`（默认关）；
  - 阈值选择（5–50%，默认 20）；
  - 显示当前电量/无电池状态；「测试提示」按钮（复用通知注入）；
  - 说明“退出时恢复系统设置”。
- 配置键：`battery.takeover`（bool）、`battery.lowThreshold`（int）。

### 4. 弹窗与声音

- 复用 `NotificationService` 本地注入：`kind = "battery"`、`appId = "Tender.Battery"`、`key = "battery:<ts>"`，写入 `notification-history.json` 以进入 Win+N 历史。
- `NotificationToast.qml` / `NotificationCenter.qml` 加 `battery` 分支：电池图标、标题「电量不足」、正文「剩余 X%，低于 20% 下限」、按钮「打开电源设置」（`Status.openPowerSettings()`）与「知道了」；点击不能走 `openAppByAumid`。
- `SoundService::Kind::BatteryLow`（受 `sound.enabled` 控制）；关闭 `BATFLAGSLOW` 后系统不再播原生低电量音，需在笔记本实测确认不双响。
- 与全局通知接管 `notify.takeover` 独立；若其开启且系统电池 toast 被 `UserNotificationListener` 捕获，需按 AUMID/标题过滤避免多一张卡（AUMID 待真机抓）。

## 风险与未决

- Tender 崩溃时 `BATFLAGSLOW` 可能留在 0：正常退出恢复 + 下次启动自愈；严重电量休眠动作不受影响。
- 切换电源方案/恢复默认会把标志写回 1 → 系统通知复活并双弹，需要重施（活动方案 GUID 变化检测）。
- Win11 Energy Saver 自动开启（20%）是否另有 toast、HP OEM 工具（HPEnhance/OMEN）是否也弹低电量提示，需在笔记本确认。
- 电源方案是系统级共享，会影响本机所有用户（这也是退出必须恢复的原因）。
- 重启/休眠恢复后状态机内存态丢失，若仍低于阈值可能再弹一次（可接受；如需避免要持久化“本次放电已提示”）。

## 验证清单

- 单测：状态机跨阈值/滞回/插电复位/无电池/阈值修改/重复防抖（不依赖真实电池）。
- CLI：`--battery-probe` 输出 `GetSystemPowerStatus` + 活动方案 + 四个 powercfg 值；`--battery-simulate 19` 或设置页测试按钮看卡片/历史/截图。
- 笔记本真机：当前 90% 时临时把阈值设 95% 触发卡片；再调高系统低电量水平并打开 `BATFLAGSLOW` 验证系统不弹；退出 Tender 后 `powercfg /q` 确认 `BATFLAGSLOW` 恢复 1；验证 `BATACTIONCRIT` 没被改。

## 实现后验证记录（2026-12-26，台式机）

- 构建 + `ctest --preset windows-msvc-release --output-on-failure`：2/2 通过（含新增 `batteryAlertSettingsAndState`：阈值钳制、跨阈值只弹一次、滞回/插电/充电复位、无电池、阈值调高、Settings 持久化与信号、备份 JSON 往返）。
- `--battery-probe`：`flagSlow=1`、`flagCrit=1`、`levelLow=8`、`levelCrit=3`、`levelReserve=6`、`actionLow=0`、`actionCrit=2`，活动方案 `{381B4222-F694-41F0-9685-FF5BB260DF2E}`；本机非管理员即可写 DC 值（`PowerWriteDCValueIndex` / `powercfg /setdcvalueindex` 实测均成功）。
- 接管生效/退出恢复：scratch 配置 `battery.takeover=true` 启动 → 运行中 probe `flagSlow=0`、备份 `original=1` 且其他值不变 → `--quit-after` 正常退出后 `flagSlow=1`、备份删除。
- 崩溃残留：强杀进程后 `flagSlow=0` + 备份存在 → `--restore-battery-notification` 恢复 `flagSlow=1` 并删备份；无备份时该命令返回 0。`battery.takeover=false` 启动时发现备份也会自动恢复。
- 卡片/历史/设置页截图（scratch 隔离配置）：`--battery-simulate 19` 弹出电池图标 + 「电量不足 / 剩余 19%，低于 20% 下限 / 打开电源设置 / 知道了」，写入 `notification-history.json`（`kind=battery`）；`--show-notification-center` 显示电池历史卡；SettingsPage 电池区（开关、下限步进、当前状态、测试按钮）渲染正常，QML 日志无报错。
- 未验证（需笔记本真机）：真实电池跨阈值自动触发、关闭 `BATFLAGSLOW` 后系统原生低电量 toast/提示音确实不再出现（含 Energy Saver / HP OEM 通知）、`notify.takeover` 同时开启时系统电池 toast 的 AUMID 过滤是否完善。
