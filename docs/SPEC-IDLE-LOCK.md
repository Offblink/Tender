# Tender 闲置锁屏 + 双锁三因子解锁（PIN / 指纹 / 人脸）SPEC

- 日期：2026-12-26
- 状态：**已实现并部署（2026-12-26，commit `658d2ac`，dist SHA256 `27CA62E6…`）**；实现与验证记录见 §18。
- 范围：Tender 仓库内的**两种锁**——
  1. **铜雀应用锁**（Tender 内置模块：`LockService` + `LockOverlay` + `LockPage`）
  2. **闲置锁屏**（新增：待机之后按闲置时间进入的全屏锁屏）
  两种锁都必须具备三种解锁方式：**PIN、指纹、人脸**。
- 非范围：独立 TongQue（WinUI 3 项目）；替换 Windows 登录/真锁屏或 Credential Provider；读取 Windows 账户密码；多用户；防破解/安全桌面；云同步。
- 关联：`docs/SPEC.md`、`docs/SPEC-FEEL.md`（待机 `StandbyWindow`）、`docs/HANDOFF-FEEL.md §1-A`。

---

## 1. 目标与硬约束

1. **两种锁 × 三种解锁方式**：
   - 铜雀应用锁：PIN（主 PIN 或规则独立 PIN）＋ 人脸（已有，规则模板或继承主人脸）＋ **指纹（新增）**。
   - 闲置锁屏：PIN（主 PIN）＋ 人脸（主人脸模板）＋ **指纹（新增）**。
2. **PIN 永远是兜底**：生物识别只是便捷因子，失败/不可用/被取消时回退 PIN；未设置主 PIN（`Lock.configured() == false`）时**不得**进入闲置锁屏，避免锁死。
3. **指纹只用 Windows Hello 已录入指纹**：通过 Windows Biometric Framework（WinBio）`POOL_SYSTEM` 验证，Tender **不采集、不保存、不导出**指纹图像或模板；WBF 只返回 `Match` / `RejectDetail`。
4. **人脸沿用现有实现**：OpenCV YuNet + SFace，DPAPI 模板，0.48 阈值、连续 3 帧；模型首次使用时下载。不新增模型、不新增第三方依赖（仅新增系统 `winbio.lib` 链接）。
5. **视觉区分**（用户 2026-12-26 明确）：
   - 应用锁遮罩保持现有 `#141218` 暗底 + 居中卡片（叠加在被锁程序上）；
   - 闲置锁屏必须**另做一套全屏视觉**：内置固定玻璃质感插画背景（封面清晰，上滑过程中渐进模糊，揭示后完全模糊）+ 大时钟日期 + 头像 + 半透明玻璃卡片；**禁止纯黑 `#000000`**。
   - 两者都使用 `Expressive.*` token，尊重 `App.reducedMotion` 与 150% DPI。
6. **安全边界如实声明**：自绘锁屏是正常桌面上的置顶窗口，**不是** Windows 安全锁屏；`Ctrl+Alt+Del` 不可拦截。设置页/帮助页必须写明。
7. **不破坏既有行为**：现有铜雀功能（规则、独立 PIN、密保重置、恢复码、解锁会话、应用锁 PIN/人脸流程、待机 `Win+Shift+L`）保持不变；只做增量。
8. **数据兼容**：`lock.json` 只做向后兼容的字段追加；旧配置缺字段时按默认值加载。

---

## 2. 用户决策与既定语义（2026-12-26）

1. 给**铜雀模块**（Tender 内置应用锁）**加指纹**；
2. 新的**闲置锁屏也要刷脸**；
3. 两种锁都具备 **PIN / 人脸 / 指纹** 三种解锁方式；
4. 锁屏视觉与应用锁区分开，不再纯黑；
5. 闲置进入锁屏；该锁屏**不是** Windows 系统锁屏，不能替代 Windows 登录安全；
6. 本轮 spec + handoff 仅写文档，**不改代码、不构建、不部署**。

---

## 3. 现状与可复用资产

### 3.1 铜雀应用锁（已有）

| 项 | 位置 / 事实 |
|---|---|
| 服务 | `src/core/LockService.{h,cpp}`，2250 行；单一 `lock.json` 所有者 |
| 配置迁移 | `LockService::loadSettings()`（`src/core/LockService.cpp:339`）；`:360` 从 `%LOCALAPPDATA%\TongQue\settings.json` → `%APPDATA%\Tender\lock.json` |
| 主 PIN | PBKDF2-HMAC-SHA256 200k；`verifyPin()`（`src/core/LockService.h:169` / `.cpp:736`）；5 次锁 30s、10 次锁 5min，guard key `global` |
| 规则独立 PIN | `LockRule::pin`；`verifyRulePin()`（`.cpp:1577`）优先规则 PIN，否则主 PIN |
| 密保/恢复码 | 同一 `lock.json`；`forgotPin()/submitAnswer()/submitRecovery()/submitNewPin()` 全在 `LockService` |
| 遮罩窗口 | `qml/LockOverlay.qml`，objectName `lockOverlayWindow`；全虚拟桌面几何（`updateOverlayGeometry()` `.cpp:1244`） |
| 遮罩输入 | `LockService::eventFilter()`（`.cpp:1538`），PIN 阶段 6 位字母数字/退格/回车，不依赖 QML 焦点 |
| 前景/焦点 | `showOverlay()` `.cpp:1296`、`forceOverlayForeground/reassertOverlay`；`onTick()` `.cpp:1426` 定期重申 TOPMOST |
| 解锁会话 | `unlockedPids[ruleId] = pid`；进程退出或无可见顶层窗口才作废（`isUnlocked/pruneUnlocked`） |
| 人脸 | `FaceService/FaceEngine`（OpenCV YuNet+SFace），`m_face` 主人脸 + 规则 `rule.face`，`faceInheritMain`；`faceUsableForRule()` `.cpp:1829`、`faceMainUsable()` `.cpp:1838`；阈值 `FaceTemplates::kMatchThreshold=0.48`、`kConsecutiveMatches=3`；DPAPI entropy `Tender.FaceTemplate.v1`；模型首次使用下载 |
| 人脸 grant | 主人脸弹窗验证后 `m_mainFaceGrantUntil` 15s；`verifyPin("")` 消费（`.cpp:736`） |
| 设置页 | `qml/pages/LockPage.qml`：人脸区已存在（`:464` 起），敏感操作走 `askPin()` → `modalMode="pin"`，自动启动主人脸并监听 `faceGranted` |
| 遮罩显示与否 | `ShellController::lockActive()`（`src/shell/ShellController.cpp:7548`）目前只看 `m_lock->overlayVisible()`；`updateLockWindowState()`（`:7553`）隐藏 Tender 自己的全部窗口/任务栏等 |

### 3.2 待机/闲置（已有，不锁屏的根因）

- `ShellController::onStandbyIdleTick()`（`src/shell/ShellController.cpp:7407`）：每秒 `GetLastInputInfo`，闲置 ≥ `standby.timeoutSec`（默认 180s，`Settings.cpp:1751`，可设 `standby.enabled=false`）→ `enterStandby()`；进入后因 `m_standbyVisible` 早退，**不会继续到任何锁定状态**。
- `enterStandby()`（`:7370`）：全屏 `StandbyWindow`（`qml/StandbyWindow.qml`，objectName `standbyWindow`，纯黑 `#000000`）；`SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED)` 保持显示器/系统不睡；`Start-Process` 无关。
- `exitStandby()`（`:7396`）：只隐藏，不做认证。
- `onStandbyWakeTick()`（`:7437`）：30ms 轮询，`GetLastInputInfo` tick 变化或鼠标位移 ≥4px 即唤醒退出；进入后 400ms 宽限。
- 启动时 `disableWindowsScreensaver()` 关闭旧屏保（`HKCU\Control Panel\Desktop\ScreenSaveActive=0`）。
- 触发跳过：全屏前台、`m_capture->hasActiveOverlay()`、`m_away` 活动/监听、`lockActive()`。
- `StandbyWindow.qml` 使用 `WindowDoesNotAcceptFocus`；**新锁屏窗口不能带这个 flag**。
- 热键：`Win+Shift+L` 切换待机（`HotkeyState.cpp:423` → `HotkeyHook::standbyTapped` → `ShellController`）；Tender 低级键盘钩子统一接管 Win 组合。

### 3.3 现有人脸/设置入口

- `LockPage.qml` `openModal("pin", ...)` 在 `Lock.faceMainUsable` 时 `Qt.callLater` 调 `Lock.beginFaceVerify("")`；`closeModal()` 调 `Lock.cancelFaceVerify()`；`Component.onDestruction` 也取消。
- `Connections { target: Lock; function onFaceGranted() { ... } }`：仅 `modalMode === "pin"` 时取 `pendingAction` → `closeModal()` → `action("")` → `Lock.clearFaceGrant()`。
- `FacePreview.qml` 现在的实现只有笑脸 glyph + 状态环，无摄像头预览（用户要求保持）。
- `TenderGlyph.qml` 支持 `face` / `help` / `check` 等 `kind`，用 Canvas 24×24 设计框；新增指纹图标应加在这里（`kind:"fingerprint"`），不要在页面里自绘。

---

## 4. 本机指纹能力实测事实（WinBio / WBF）

> 2026-12-26 在本机用 Python ctypes 对 `winbio.dll` 实测；这是实施依据，不是推测。

| 项 | 实测结果 |
|---|---|
| 系统 | Windows 11 家庭版 中文版 `10.0.26300` x64 |
| 指纹设备 | `Synaptics UWP WBDI`，`USB\VID_06CB&PID_0124\AC9194FC8572`，状态 OK |
| 生物识别服务 | `WbioSrvc` Running / Automatic |
| `WinBioEnumBiometricUnits(0x8)` | 成功，1 个单元：UnitId `3`，PoolType `1`（system），SensorSubType `2`，Capabilities `0x21F`（SENSOR|MATCHING|DATABASE|PROCESSING|ENCRYPTION|SCP_V1；无 SECURE_SENSOR），描述 `Synaptics UWP WBDI` / manufacturer `Synaptics` / model `Synaptics WBF` |
| `WinBioOpenSession(0x8, WINBIO_POOL_SYSTEM=1, WINBIO_FLAG_DEFAULT=0, NULL, 0, WINBIO_DB_DEFAULT=0, &s)` | `S_OK (0x0)`，**普通非提权进程可打开** |
| 当前用户 SID | `S-1-5-21-4271692659-1952969651-65169513-1001` |
| `WinBioGetEnrolledFactors(&ident, &factors)`（**只有 2 个参数**） | `S_OK`，`factors = 0x8` → **指纹已录入**（face/iris/voice 均无） |
| ESS 状态 | `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\WinBio`：`ESSCapableOnLastStart=0`、`EnableESSPreviousValue=0`、`NonEssSensorsBlocked=0` → 未启用增强登录安全 |
| 登录提供者 | `HKLM\...\Authentication\LogonUI\LastLoggedOnProvider = {BEC09223-B018-416D-A0AC-523971B639F5}`（WinBio Credential Provider；当前用指纹登录） |
| `WinBioVerify` 可调用性 | 后台线程发起 `WinBioVerify(s, &ident, 0xFF, &unit, &match, &reject)`，约 350ms 后主线程 `WinBioCancel(s)` → 返回 `WINBIO_E_CANCELED (0x80098004)` → **调用被接受并在等待手指**（不是权限拒绝） |
| 尚未验证 | 真人按手指后 `Match=TRUE`；实施后必须由用户亲手按一次作为唯一硬件验收门槛 |

**结论**：直接复用 Windows Hello 的指纹录入；`WinBioVerify` 在普通进程 + 当前用户 SID 下可用；无需自己采集/存模板。

### 4.1 实施时必须遵守的 WinBio 细节

- 结构：`WINBIO_IDENTITY { ULONG Type; union { ULONG; GUID; struct { ULONG Size; UCHAR Data[68]; } AccountSid; UCHAR SecureId[32]; } Value; }`；SID 时 `Type = WINBIO_ID_TYPE_SID (3)`，`Size = GetLengthSid`，SID 由 `ConvertStringSidToSidW`（**advapi32**）或更好的 `OpenProcessToken` + `GetTokenInformation(TokenUser)` 取得。
- 头部：Windows SDK `shared/winbio_types.h`、`shared/winbio_err.h`、`um/winbio.h`；链接 `winbio.lib`。
- `WinBioGetEnrolledFactors(identity, factors)` 只有 2 个参数（曾误写成 3 个导致探测失败）。
- `WinBioVerify` 阻塞等待手指 → **必须 worker 线程**；取消用 `WinBioCancel(session)`（跨线程调用已实测有效，取消后返回 `WINBIO_E_CANCELED`）。
- 错误分类：`WINBIO_E_CANCELED` → 停止（用户输入 PIN/关闭界面）；`WINBIO_E_DEVICE_BUSY (0x80098010)` → 短退避重试；`WINBIO_E_NO_MATCH` / 返回 `S_OK` 且 `Match=FALSE` / `WINBIO_E_BAD_CAPTURE` → 视为未匹配，延迟后重新等待下一次触摸；其他 → `unavailable/error` 并回退 PIN。
- 服务/设备不存在、未录入、调用失败时 UI 只隐藏指纹图标或显示不可用提示；**绝不阻塞 PIN**。

---

## 5. 统一解锁模型

### 5.1 两个界面（Surface）

| Surface | 触发 | 窗口 | 可用 PIN | 可用人脸 | 可用指纹 |
|---|---|---|---|---|---|
| `AppOverlay` 铜雀应用锁 | 前台命中启用规则且未解锁 | `LockOverlay.qml`（`lockOverlayWindow`） | 规则独立 PIN 或主 PIN | 规则脸 / 继承主人脸（现状） | 全局 Windows 指纹（新增） |
| `IdleLock` 闲置锁屏 | 闲置达到 `idleLock.timeoutSec`、托盘「锁定屏幕」、`--lock-screen-preview` | `LockScreenWindow.qml`（`lockScreenWindow`，新增） | 仅主 PIN | 仅主人脸 | 全局 Windows 指纹 |
| `OwnerModal` 敏感操作弹窗（可选归入） | `LockPage.askPin()`（改 PIN、删人脸、退出 Tender 等） | `LockPage.qml` 内 modal | 主 PIN | 主人脸（现状） | 全局 Windows 指纹（新增） |

- `AppOverlay` 与 `IdleLock` **互斥**：`IdleLock` 显示期间抑制应用锁前景 watcher；`AppOverlay` 已显示时不再进入 `IdleLock`（闲置 tick 跳过）。
- `OwnerModal` 只做一次性 owner 验证，**不**混用锁屏/应用锁的 grant。

### 5.2 因子可用性

- PIN：`Lock.configured()` 为真才有主 PIN；规则可设独立 PIN。
- 人脸：
  - `AppOverlay`：`faceUsableForRule(rule)`（模型就绪 + `face.enabled` + 摄像头存在 + 规则脸或继承主人脸）。
  - `IdleLock`：`faceMainUsable()`（同上但必须主人脸 `m_face` 有效）；**不**自动下载模型。
- 指纹：`fingerprint.enabled`（默认 true）且 `fingerprintAvailable`（WbioSrvc + 指纹设备）且 `fingerprintEnrolled`（`WinBioGetEnrolledFactors` 含 0x8）。与规则独立 PIN 无关：指纹按当前 Windows 用户身份验证，对所有规则与锁屏生效（与主人脸继承同级的 owner 因子；如未来要按规则禁用，另加 per-rule 字段）。
- 设置页必须明确显示各因子状态，不因生物识别不可用而阻止设置 PIN / 进入锁屏。

### 5.3 优先级、取消与 grant

| 事件 | 人脸 | 指纹 | PIN |
|---|---|---|---|
| 任一锁界面显示（PIN 阶段） | 应用锁：可用则自动开始；闲置锁屏：不自动开始，点击生物识别图标或按空格键才启动 | 同左（闲置锁屏点击图标或按空格键才启动） | 接收键盘 |
| 输入 PIN 第一个字符 / 退格 | **取消**（`FaceService::stop`） | **取消**（`WinBioCancel`） | 进入 buffer |
| 生物识别失败（mismatch / no match / bad capture） | 状态提示，自动或点击重试 | 延迟约 800ms 重新 `WinBioVerify` 等待下一次触摸；点击图标立即重试 | 不受影响 |
| Face 成功 | 650ms 保持 check → 解锁当前 Surface | — | — |
| Fingerprint 成功 | 立即取消人脸 worker | 650ms 保持 matched → 解锁当前 Surface（可复用同一 hold 逻辑） | — |
| PIN 成功 | 停止生物识别 | 停止生物识别 | 校验并解锁/执行动作 |
| Surface 隐藏 / 关闭弹窗 / 取消 | stop | cancel/stop | 清空 buffer |

- **PIN 失败退避共用**：主 PIN 的 `global` guard 由应用锁主 PIN、应用锁规则（未设独立 PIN）、闲置锁屏、OwnerModal 共用；规则独立 PIN 用各自 `rule:<id>` guard。生物识别成功清除对应 guard（应用锁清 rule guard；闲置锁屏/OwnerModal 清 `global`）；生物识别失败**不**增加 PIN 失败计数。
- **OwnerModal grant**：主人脸 `m_mainFaceGrantUntil`（现有 15s）与新增 `m_mainFingerprintGrantUntil`（15s，一次性）语义相同：仅由 `verifyPin("")` 消费；`LockPage` 的 `onFaceGranted` / 新增 `onFingerprintGranted` 走相同的 `pendingAction` 流程；关闭弹窗/取消时调 `clearFaceGrant()` + `clearFingerprintGrant()`。**锁屏/应用锁解锁不得消费这两个 grant**；解锁动作不调用 `verifyPin("")`。
- **闲置锁屏重置**：忘记 PIN → 密保问题 → 恢复码 → 新 PIN 复用同一 `m_stage` 状态与 `overlay*` QML 状态；新 PIN 成功提交后写主 PIN、清 `global` guard、隐藏锁屏。应用锁原有规则 PIN 重置分支保持不变。
- 解锁应用锁保持现有语义：`beginUnlocked(rule, pid)`；解锁闲置锁屏只隐藏锁屏并恢复 Tender 外壳状态，**不**清除 `unlockedPids`（已解锁应用会话保持）。

---

## 6. 功能需求

| ID | 需求 | 验收标准 |
|---|---|---|
| FR-01 | 应用锁遮罩新增指纹解锁 | 指纹可用时遮罩显示指纹图标并自动开始验证；触摸匹配后解锁并绑定解锁会话；失败回退 PIN；无指纹设备/未录入/关闭时不显示指纹 UI |
| FR-02 | 应用锁遮罩同时支持人脸 + 指纹 | 现有 `overlayFaceUsable` 行为不变；新增指纹图标；任一因子成功即解锁；输入 PIN 时两者都停；错误抖动/check 状态清晰 |
| FR-03 | 铜雀模块指纹设置 | `LockPage` 新增「指纹解锁」区：状态徽标、说明、全局开关、打开 Windows 登录选项按钮；不提供 Tender 自建指纹录入；不存任何指纹数据 |
| FR-04 | 敏感操作弹窗支持指纹 | `askPin()` 的 PIN 弹窗显示人脸 + 指纹；指纹匹配后走一次性 grant → 执行 pendingAction 一次；关闭取消释放；不能跨 grant 复用 |
| FR-05 | 闲置锁屏触发 | 已设主 PIN 且 `idleLock.enabled` 时，无输入达到 `idleLock.timeoutSec` 进入锁屏；待机中到达阈值则 Standby → IdleLock；跳过全屏应用、录屏/截屏遮罩、应用锁遮罩、Windows 安全桌面/已锁（与离开一下/信使开关解耦）；不误锁未配置 PIN 的配置 |
| FR-06 | 闲置锁屏界面 | 新窗口 `lockScreenWindow`：全虚拟桌面几何、Frameless + StaysOnTop + Tool、可接受焦点；内置固定插画背景（封面清晰；上滑拖动过程中按进度渐进模糊，揭示后完全模糊）+ 时钟日期；**初始为安静封面页**（头像 + 名字 + 「已锁定」 + 底部「点击、上滑或按任意键解锁」提示，无玻璃卡片 / PIN 圆点 / 生物识别图标），点击、上滑、滚轮上滚、方向上键或任意键（空格 / 回车 / 数字字母 / 修饰键等，`LockService::revealLockScreen()` / `lockScreenRevealed`）才淡入解锁面板（头像 + 半透明玻璃卡片）；面板揭示后自动开始可用的人脸 / 指纹识别（与铜雀应用锁一致）；Esc、下滑（位移 > 48px）、滚轮下滚或方向下键（`LockService::collapseLockScreen()`）回到封面页（停止识别、清空 PIN / 重置状态、stage 回 pin）；滚轮上/下与方向键上/下分别只对应上滑/下滑，反方向在对应状态为无操作（不可上下混用），封面态 Esc / 下滑保持封面不揭示不启动识别；与 `LockOverlay` 视觉明确不同；`reducedMotion` 生效；多屏/150% DPI 正常 |
| FR-07 | 闲置锁屏三种解锁 | 主 PIN（复用 `verifyPin` 记录与 `global` guard）、主人脸（复用 `FaceService`）、Windows 指纹（WinBio）；进入锁屏的封面页**不自动启动**生物识别（不碰摄像头/指纹传感器）；揭示解锁面板后**自动**开始可用因子——与铜雀应用锁一致（`revealLockScreen()` 内部调 `beginLockScreenVerify()`；直接键入 PIN 字符 / 退格揭示时不启动）；点击生物识别图标或按空格键可重新开始；PIN 输入取消生物识别；匹配成功解锁并隐藏锁屏 |
| FR-08 | 锁屏重置流程 | 锁屏可「忘记 PIN」→ 密保 / 恢复码 → 设新主 PIN，成功后解锁；失败退避与现有流程一致；无密保时提示不可重置 |
| FR-09 | 闲置锁屏设置 | `LockPage` 新增「闲置锁屏」区：锁屏开关、待机开关、时长选项（5/10/15/30 分钟/自定义，默认 5 分钟）、状态与安全边界说明；无 PIN 时提示先设 PIN；支持立即锁定入口 |
| FR-10 | 立即锁定入口 | 托盘菜单「锁定屏幕」与全局热键 `Win+Shift+P`（`HotkeyState` → `HotkeyHook::lockScreenTapped` → `ShellController::lockNow()`）立即显示闲置锁屏（应用锁遮罩显示中 / 未配置 PIN 时不动作）；`Win+L` 为 Windows 保留无法接管；便于用户与验收 |
| FR-11 | 锁屏/应用锁输入隔离 | 锁屏期间：隐藏 Tender 自己的窗口/任务栏/待机窗；低层钩子吞掉会绕过锁屏的系统组合键（Win 及 Win 组合、Alt+Tab/Alt+Esc/Alt+F4、Ctrl+Esc、Win+L、Win+Shift+L），**普通字符/退格/回车必须送达锁屏窗口**；`Ctrl+Alt+Del` 不可拦（文档说明） |
| FR-12 | 应用锁与锁屏互斥 | 锁屏显示期间不弹应用锁遮罩；锁屏关闭后重新评估当前前台（若命中规则应及时上锁）；锁屏解锁不改变应用锁解锁会话 |
| FR-13 | 配置持久化 | `lock.json` 新增 `fingerprint{version,enabled}`、`idleLock{enabled,timeoutSec}`；旧配置缺字段走默认值；保存不丢规则/人脸/PIN/密保/恢复码；`autostart/logLevel` 现状保持 |
| FR-14 | 指纹/人脸不可用降级 | 无设备、无服务、未录入、模型未下载、无摄像头、禁用等任一情况：对应 UI 隐藏或显示不可用，PIN 始终可用；错误/忙碌有重试但不刷屏、不阻塞 UI |
| FR-15 | 安全边界文案 | 设置页/帮助页明确：自绘锁屏不是 Windows 安全锁屏；`Ctrl+Alt+Del` 可绕过；人脸无活体；指纹依赖 Windows Hello 录入；不收集 Windows 密码 |
| FR-16 | CLI / 探针 | 新增 `--lock-screen-preview`、`--lock-screen-reveal`（配合预览直接展开解锁面板）、`--fingerprint-probe [--fingerprint-probe-out <json>]`（可选 `--fingerprint-verify <sec>` 真人触摸）、`--grab-window lockScreenWindow` 截图；既有 `--lock-preview` 能显示指纹图标 |
| FR-17 | 构建与测试 | CMake 添加 `FingerprintService` 与 `winbio.lib`；新增单测覆盖配置/状态机/guard；既有测试基线不回归；构建 + ctest 通过 |

---

## 7. 闲置锁屏状态机与触发

```
                 ┌──────────── 任意输入/唤醒 ────────────┐
                 ▼                                       │
Active ── idle ≥ standby.timeoutSec ──▶ Standby ── idle ≥ idleLock.timeoutSec ──▶ IdleLock
  │                                      (仅时钟)           锁屏在黑屏背后待命，待机不退出/不亮屏
  │                                                         ▲        │
  │                                                         │        ├─ idle ≥ standby.timeoutSec ─▶ Standby（锁屏上方黑幕）
  │                                                         │        │                                    │
  │                                                         │        │◀──── 任意输入/唤醒（仅隐藏黑幕）────┘
  └──────────── idle ≥ idleLock.timeoutSec（standby 关闭或阈值更小）──┘
                                                                      │
         PIN / 人脸 / 指纹 / 重置(密保/恢复码→新 PIN) 成功 ◀──────────┘
                            │
                            ▼
                          Active（恢复任务栏/Tender 外观；重新评估应用锁）
```

### 7.1 计时规则

- 统一以 `GetLastInputInfo` 计算自上次输入的闲置毫秒数（`GetTickCount() - lii.dwTime`，注意 32 位回绕按现有写法处理）。
- 两个阈值独立：
  - `standby.timeoutSec` 默认 180（`config.ini` 现有键，不改）。
  - `idleLock.timeoutSec` 默认 **600 秒**（`lock.json`，可设 60–86400 秒；UI 选项 5/10/15/30 分钟或自定义）。
- 如果 `idleLock.timeoutSec <= standby.timeoutSec` 或待机关闭：闲置达到阈值直接进入 `IdleLock`，不经过 `Standby`。
- 待机中：`onStandbyWakeTick` 仍只处理 Standby 的任意输入唤醒；但须把闲置检测接通到锁屏阈值——达到 `idleLock.timeoutSec` 时**不唤醒回 Active，也不退出待机或亮屏**：只置 `m_standbyLockPending = true`（锁屏在黑屏背后待命），黑屏保持；下一次真实输入/鼠标移动通过 `exitStandby()` 隐藏黑幕并显示锁屏（不回 Active）。实现上 `onStandbyIdleTick()` 把 `EnterIdleLock` 映射为 pending，`onStandbyWakeTick()` 在阈值时也只置 pending 并继续轮询唤醒。
- 锁屏显示后：鼠标移动/点击/按键**不再**自动退出；只有认证成功或重置流程成功才退出。保留现有待机 400ms 进入宽限逻辑用于避免刚进入就触发输入误判。
- 锁屏 → 待机：锁屏显示（或从待机唤醒显示锁屏）后，若待机开启，在「锁屏展示满 `standby.timeoutSec`」且「系统实际闲置满 `standby.timeoutSec`」后进入待机（黑幕覆盖锁屏，锁保持激活）；锁屏上的交互会重置闲置计时，不会在用户输入 PIN / 等待识别时黑屏。待机中任意输入只隐藏黑幕回到锁屏，不回到 Active，并重新开始待机计时（`m_idleLockEnterMs = now`）。
- 进入 `IdleLock` 时保持显示器/系统唤醒（与 Standby 相同 `SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED)`；待机覆盖锁屏时保持唤醒；退出锁屏且不在待机时恢复 `ES_CONTINUOUS`）；避免显示器睡下后落到 Windows 原生锁屏。若未来允许显示器熄灭，需另接 `WM_POWERBROADCAST` / `WTSRegisterSessionNotification`（不在本轮）。
- 进入锁屏前记录 `m_idleLockEnterMs` 与输入 tick/光标位置；解锁后重置，避免残留导致下一次闲置立刻触发。

### 7.2 进入锁屏的跳过条件（与现有待机跳过对齐）

满足以下任一条件**不进入** `IdleLock`（也不打断当前应用）：

- `LockService::configured() == false`（未设主 PIN）或 `idleLock.enabled == false`。
- `m_lock->overlayVisible()`（应用锁遮罩已显示）或 `m_lock->idleLockVisible()`（已在锁屏）。
- `m_capture && m_capture->hasActiveOverlay()`（截屏/录屏/OCR/滚动截屏遮罩）。
- `m_away && (m_away->enabled() || m_away->listening())`。
- 前台是独占/全屏应用：复用待机现有判定（`isFullscreenOnMonitor`），但**排除 Tender 自己的 Standby/LockScreen 窗口**（因为待机窗口本身铺满屏幕）。
- Windows 已锁/安全桌面：建议用 WTS 会话通知（`WTSRegisterSessionNotification` / `WM_WTSSESSION_CHANGE`）或检测输入桌面不是 `Default`（`OpenInputDesktop` 失败/名称非 Default）时跳过；至少不要覆盖 UAC 安全桌面。
- Tender 正在退出（`m_shutdown`）。
- 手动 `lockNow()` 也遵守上述跳过（应用锁遮罩显示时忽略；未配置 PIN 时提示/不动作）。

### 7.3 与待机窗口的关系

- `StandbyWindow.qml` 本轮**保持现状**（纯黑时钟，不属于锁屏视觉范围；后续若统一再另改）。
- 待机 → 锁屏：待机黑幕不退出、不亮屏，锁屏在黑幕背后待命（`m_standbyLockPending`）；唤醒输入先隐藏黑幕再显示锁屏。手动锁屏（托盘「锁定屏幕」/ `Win+Shift+P` / `lockNow()`）仍先退出待机并立即显示锁屏。
- 锁屏 → 待机：锁屏展示且闲置达到待机时间后 `StandbyWindow` 覆盖在锁屏上方（锁服务 `setIdleLockStandbyCovered(true)`：丢弃进行中的 PIN/重置/识别、吞掉黑屏期间按键、暂停 `reassertOverlay` 防止锁屏被抬到黑幕上面）；唤醒只隐藏黑幕、恢复锁屏焦点与输入，锁保持激活；解锁后回到 Active（闲置计时重新开始，不自动回到 Standby）。
- 现有 `Win+Shift+L` 仍切换待机（锁屏激活时被锁定态热键过滤吞掉）；新增托盘「锁定屏幕」与全局热键 `Win+Shift+P` 作为手动锁屏入口（`Win+L` 由 Windows 内核保留，低级钩子无法拦截）。

---

## 8. 指纹服务（`FingerprintService`）规格

新增 `src/core/FingerprintService.{h,cpp}`（模式对齐 `FaceService`：GUI facade + 专用 QThread worker；不依赖 OpenCV/Qt GUI；只依赖 `winbio.lib` + `advapi32`）。

### 8.1 接口（建议）

```cpp
class FingerprintService : public QObject {
    Q_OBJECT
public:
    struct Availability {
        bool serviceRunning = false;
        bool devicePresent = false;
        bool enrolled = false;
        int unitCount = 0;
        QString deviceName;
        QString error;
    };
    explicit FingerprintService(QObject *parent = nullptr);
    ~FingerprintService() override;

    static Availability probe();      // 非阻塞/快速：枚举设备 + 查当前用户 enrolled（不点亮传感器）
    void refreshAvailability();       // 更新缓存并发 availabilityChanged
    void beginVerify();               // 打开 session 并在线程中 WinBioVerify
    void stop();                      // WinBioCancel + 停止 worker / 关 session

signals:
    void availabilityChanged();
    void stateChanged(const QString &state, const QString &text); // idle|starting|scanning|matched|mismatch|unavailable|error
    void verified();
};
```

- `probe()` 实现参考第 4 节：`WinBioEnumBiometricUnits(WINBIO_TYPE_FINGERPRINT, ...)` + 当前用户 SID + `WinBioGetEnrolledFactors(sid, &factors)`；`WinBioOpenSession` 失败时 `error` 写入 HRESULT 文本，不抛出。`WbioSrvc` 可用 `OpenSCManager/QueryServiceStatus` 或直接以 OpenSession 结果为准；不要要求管理员。
- `beginVerify()`：worker 线程打开 session → 置 `state="scanning"` → `WinBioVerify(session, &sid, WINBIO_SUBTYPE_ANY, &unitId, &match, &rejectDetail)`。不触碰相机。
- `stop()`：若 session 有效调 `WinBioCancel(session)`（跨线程有效，实测），等待 worker 退出/关闭 session；置 `state="idle"`。对象析构必须保证线程已停止（`BlockingQueuedConnection` shutdown，与 `FaceService` 一致）。
- 结果处理：
  - 成功且 `Match == TRUE` → `state="matched"`，emit `verified()`；随后 `stop` 关 session（或保持到解锁完成再关；保持简单：verified 后即停止 worker）。
  - `Match == FALSE` / `WINBIO_E_NO_MATCH` / `WINBIO_E_BAD_CAPTURE` → `state="mismatch"`，提示「未识别到指纹，请重试」；`LockService` 延迟约 800ms 自动 `beginVerify()` 重新等待下一次触摸；页面可点击图标立即重试。
  - `WINBIO_E_CANCELED` → `state="idle"`（不要报错抖动）。
  - `WINBIO_E_DEVICE_BUSY` → 退避（500ms，最多 3 次）后重试；仍失败 → `unavailable`/`error`。
  - 其他失败 → `unavailable`/`error` + 文案；不计数 PIN guard。

### 8.2 LockService 暴露的指纹属性 / 方法（建议）

- 属性：`fingerprintAvailable`、`fingerprintEnrolled`、`fingerprintEnabled`、`fingerprintUsable`（available && enrolled && enabled）、`fingerprintState`、`fingerprintStatusText`、`fingerprintVerifyActive`、`overlayFingerprintUsable`、`lockScreenFingerprintUsable`。
- 方法：`Q_INVOKABLE void setFingerprintEnabled(bool)`（保存 `lock.json` 并发 `changed/fingerprintChanged`）、`Q_INVOKABLE void retryFingerprintVerify()`、`Q_INVOKABLE void beginFingerprintVerify()`（OwnerModal 用）、`Q_INVOKABLE void cancelFingerprintVerify()`、`Q_INVOKABLE void clearFingerprintGrant()`。
- 信号：`fingerprintChanged()`、`fingerprintGranted()`、`idleLockVisibleChanged()`。
- `setFingerprintEnabled(false)`：取消当前指纹验证；反之若界面正显示且在 PIN 阶段、可用则启动。
- 设备未录入时设置页的开关仍可保存，但锁界面不显示指纹图标；按钮「打开 Windows 登录选项」调用 `App.openSystemSettings("signinoptions")`（`ShellController::openSystemSettings` 统一下发 `ms-settings:`，先收起 Tender 浮层再拉起系统设置）。

---

## 9. 人脸在闲置锁屏的复用

- 复用现有 `FaceService/FaceEngine` 与 `m_face`（主人脸模板）。不新增模型、不新增录入流程；无主人脸时锁屏不显示人脸图标。
- 可用性：`lockScreenFaceUsable = idleLockVisible && stage == Pin && faceMainUsable()`；`overlayFaceUsable` 保持现有定义。
- 启动：闲置锁屏进入时**不自动启动**人脸/指纹（与应用锁遮罩不同）：`showIdleLock()` 只把状态重置为 idle；用户点击生物识别图标或按空格键 → `beginLockScreenVerify()` 才 `startFaceVerify("", false, m_face)`（并启动可用的指纹）；模型未就绪（未下载）时不自动下载、不启动。
- 状态：`faceState/faceStatusText` 共享给当前 Surface 的 QML；成功沿用 650ms hold（`kFaceSuccessHoldMs`）→ 解锁；`finishFaceSuccess()` 按当前 Surface 分支：`AppOverlay` → `beginUnlocked`+`hideOverlay`；`IdleLock` → `hideIdleLock()`；`OwnerModal` → 设置 `m_mainFaceGrantUntil` + `emit faceGranted()`（现状）。
- 互斥：同一时间只能有一个 `FaceService` 验证任务；启动新任务前先 `stop()` 旧的；指纹成功或 PIN 输入时 `cancelFaceVerify()`。
- 现有 `FacePreview`（无摄像头预览，仅笑脸 + 状态环）继续用于 `LockPage` 模态；锁屏用独立布局（不嵌入 FacePreview 预览图）。

---

## 10. 架构与代码落点

### 10.1 `LockService`（`src/core/LockService.{h,cpp}`）— 单一锁配置/守卫/认证所有者

- 新增成员：`FingerprintService *m_fingerprintService`、`QQuickWindow *m_lockScreenWindow`、`bool m_idleLockVisible`、`LockSurface m_surface`（None/App/Idle）、`QDateTime m_mainFingerprintGrantUntil`、背景图缓存/计数（见 10.4）。
- 公开/可调用：
  - `void setLockScreenWindow(QQuickWindow *)`（安装 `eventFilter`，同 `setOverlayWindow`）。
  - `bool showIdleLock()` / `Q_INVOKABLE void hideIdleLock()` / `bool idleLockVisible() const`。
  - `Q_INVOKABLE void previewIdleLock()`（CLI 预览用；只在有 `lockScreenWindow` 时显示，允许未配置配置的预览场景由 scratch 配置提供 PIN）。
  - `verifyIdlePin`（或让 `submitPinBuffer()` 按 Surface 分支使用主 PIN 记录 + `global` guard）；`submitPinBuffer/forgotPin/submitAnswer/submitRecovery/submitNewPin` 按 Surface 分支。
  - 设置读写：`loadSettings/saveSettings` 增加 `fingerprint`、`idleLock` 字段；`setIdleLockEnabled/setIdleLockTimeoutSec` Q_INVOKABLE；属性 `idleLockEnabled/idleLockTimeoutSec`。
- 事件过滤：`if (watched == m_overlayWindow || watched == m_lockScreenWindow) && active && stage == Pin`；锁定画面与遮罩共用 PIN 键处理；按键时取消人脸 + 指纹（原逻辑只取消人脸，需扩展；也要取消 OwnerModal 的指纹）。
- 前景 watcher 隔离：
  - `handleForeground()`、`onTick()`、`refreshLock()` 在 `m_idleLockVisible` 为真时：不显示应用锁遮罩，只保证锁屏窗口 TOPMOST/前台（`reassertOverlay()` 对当前活动窗口）。
  - `hideIdleLock()` 后 `m_lastForeground = nullptr`，下个 tick 重新评估前台，避免解锁后应用锁漏锁或闪一下。
- 几何：抽取 `updateSurfaceGeometry(window)` 给 `LockOverlay`/`LockScreenWindow` 共用（遍历 `QGuiApplication::screens()` 取并集；中心取主屏）；`m_overlayCenterX/Y` 对锁屏也可用（或新增锁屏中心属性）。
- 焦点：`forceOverlayForeground()/reassertOverlay()` 泛化为活动窗口；`showIdleLock()` 后 `requestActivate()` + `SetFocus`；`eventFilter` 只依赖窗口按键事件，不依赖 QML 焦点。
- 现有 `hideOverlay()` 清 `m_mainFaceGrantUntil`；`hideIdleLock()` 同样清 face/fingerprint grant，但不得调用 `verifyPin("")`。

### 10.2 `ShellController`（`src/shell/ShellController.{h,cpp}`）

- `lockActive()`（`:7548`）改为 `m_lock && (m_lock->overlayVisible() || m_lock->idleLockVisible())`；所有现有 `if (lockActive()) return;` 保护自动覆盖两种锁。
- `updateLockWindowState()`（`:7553`）：条件改为两种锁任一激活；锁屏时同样隐藏 start/page/charms/switcher/flyouts/run/unlock/picker/transfer/feel/fileWindows/notify/taskbar；新增隐藏 `m_standbyWindow`；解锁后 `applyTaskbarMode()` 恢复。
- 连接 `LockService::idleLockVisibleChanged` → `updateLockWindowState()` + 热键锁定状态同步 + `m_standbyWakeTimer` 控制。
- 闲置 tick：
  - 保留 `m_standbyIdleTimer`（1s）；重构 `onStandbyIdleTick()` / 新增 `onIdleTick()`：
    1. 若 `idleLockVisible` → return（由解锁动作处理）；
    2. 计算 `idleMs` 与跳过条件（7.2）；
    3. 若 `m_lock->configured() && m_lock->idleLockEnabled() && idleMs >= timeoutMs` → `enterIdleLock()`；
    4. 否则走现有 Standby 进入逻辑。
  - `onStandbyWakeTick()`：若 `idleLockVisible` 直接 return；若在 Standby 且 idle 达到 idleLock 阈值 → `enterIdleLock()`（而非退出回 Active）；否则保持现有鼠标/输入唤醒。
  - `enterIdleLock()`：隐藏 Standby、停 `m_standbyWakeTimer`、`m_lock->showIdleLock()`（失败则回退原状态）；设置 `ES_DISPLAY_REQUIRED`；记录进入时间；若待机中已设置则沿用。
  - 解锁后：`m_idleLockEnterMs = 0`、`SetThreadExecutionState(ES_CONTINUOUS)`（如果不再在待机）。
- `Q_INVOKABLE void lockNow()`（托盘「锁定屏幕」/设置「立即锁定」）：`if (!m_lock || !m_lock->configured() || m_lock->overlayVisible()) return; exitStandby(); enterIdleLock();`（立即，不看闲置；仍遵守跳过全屏/录屏/Away？手动触发建议允许覆盖全屏检查，但不覆盖应用锁遮罩与未配置 PIN——在 spec 中明确：手动触发忽略全屏/录屏跳过，仅拒绝未配置 PIN/已在锁屏/应用锁遮罩显示）。
- 托盘菜单（`createTray` 附近）加「锁定屏幕」项，放在「进入待机」附近，点击 `lockNow()`。
- 将 `m_hook->setLocked(lockActive())` 在 `updateLockWindowState()` 里同步；`shutdown()` 时解除锁定/隐藏锁屏。
- 初始窗口查找（`initWindows` 约 `:1214`）：`m_lock->setLockScreenWindow(findWindow("lockScreenWindow"))`；`m_lockScreenWindow` 可按需存指针用于几何/恢复（或全由 LockService 管）。

### 10.3 热键锁定态（`src/shell/HotkeyState.{h,cpp}`、`HotkeyHook.{h,cpp}`）

- 新增 `bool m_locked` / `HotkeyHook::setLocked(bool)` / `HotkeyState::setLocked(bool)`（`Q_INVOKABLE` 不需要）。
- 锁定期间 `onKey` 必须在正常的 Pass/Inject 逻辑前拦截：
  - 吞掉：Win 键按下/抬起及所有 Win 组合（Win+R、Win+L、Win+E、Win+Shift+L 等，不 emit Tender 动作）、Alt+Tab / Alt+Esc / Alt+F4、Ctrl+Esc、Alt+F4（防关闭锁屏窗）、Ctrl+Shift+Esc（若可；任务管理器也被遮罩/锁屏挡住；若吞掉则避免其抢前台）。
  - **放行**：普通字母数字/符号、Backspace、Enter、Tab、Esc 等（交锁屏窗口；Esc 不应退出锁屏）；确保 PIN 输入、密保/恢复码输入和 QML 按钮点击工作。
  - 释放时清空 `m_winDown/m_altDown/m_swallowUps/m_forwardedKeys` 等状态，防止残留修饰键卡住。
- 不能拦截 `Ctrl+Alt+Del`（SAS）；设为已知限制。锁定态下 `Win+L` 被吞后不调用系统锁屏；用户要系统锁屏可退出 Tender 或另设（不在本轮）。

### 10.4 锁屏背景图（内置固定插画 + 渐进模糊）

- 2026-12-28 起背景改为**内置固定插画** `assets/lock_background.jpg`（2848×1600 粉蓝紫玻璃质感图，`qt_add_resources` 打进 `:/assets/lock_background.jpg`），不再抓取桌面快照（`LockService::captureLockBackground` / `lockScreenBackgroundToken` 已删除）。QML 底部保留同色系渐变兜底（`#B7DCE5 → #A7A3E0 → #8F86D9`），图片缺失也不纯黑。
- `src/core/LockBackgroundProvider.{h,cpp}`：`image://lockbackground/<level>`（0..3）返回预生成模糊级别；级别 0 为原图（`Format_RGB32`），级别 1..3 按 `sigma = 14 / 36 / 76`（源图像素，3 遍 box blur 近似高斯，先缩到 1/2 分辨率生成以省内存/纹理），按请求懒生成并加锁缓存。无 shader、不引入 `QtQuick.Effects` 模块。
- QML：`Repeater` 4 个 `Image` 叠放（`PreserveAspectCrop`、`smooth`、`asynchronous`），`opacity` 由 `win.blurPosition`（= `revealProgress` × 3）驱动相邻两级交叉淡化：封面 `revealProgress = 0` 清晰；上滑拖动 `dragProgress` 按 140px 线性 0→1；揭示 / 收起 / 点击 / 按键 / 滚轮走 220ms `OutCubic` Behavior；`App.reducedMotion` 时直接跳变。
- 封面 / 时钟 / 底部声明用深色 ink（`coverInk #1B1A22` / `coverInkVariant #3B3747`），玻璃卡片用 85% 暗底 `#D91F1D26` 保持白字可读；原深色快照用的紫色 tint / 暗角 / 卡片光晕已移除。

### 10.5 QML / 组件

- 新增 `qml/LockScreenWindow.qml`：`objectName: "lockScreenWindow"`，`flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool`（**不带** `WindowDoesNotAcceptFocus`），`visibility: Window.Hidden`，铺满虚拟桌面；绑定 `Lock.idleLockVisible`、`Lock.overlayStage`、`Lock.pinLength/pinFilled`、`Lock.overlayError`、`Lock.overlayQuestion`、`Lock.overlayHasRecovery`、`Lock.shakeTick`、`Lock.faceState`、`Lock.fingerprintState`、`Lock.lockScreenFaceUsable`、`Lock.lockScreenFingerprintUsable` 等。
- `qml/LockOverlay.qml`：在现有卡片时钟下方放统一生物识别图标（单一 `TenderGlyph`，内部图标区分人脸/指纹）；点击重试当前方式；PIN 输入时由 C++ 取消；`Connections` 的 `faceChanged` 扩展 `fingerprintChanged` 处理抖动；保持现有 PIN/密保/恢复码/新 PIN 四阶段不变。
- `qml/pages/LockPage.qml`：
  - 人脸区后新增「指纹解锁」区（状态徽标、说明、Toggle `Lock.fingerprintEnabled`、按钮 `App.openSystemSettings("signinoptions")`）；
  - 新增「闲置锁屏」区（Toggle、时长选择、说明/安全提示、「立即锁定」按钮调用 `App.lockNow()`；用 `Item` 包裹行内锚点，避免 Column 内 Row 子项全部 verticalCenter 崩布局的旧坑）；
  - 规则卡片说明更新（人脸/独立 PIN 语义不变；指纹全局生效提示）；
  - 模态 `modalMode === "pin"` 使用与两个锁界面相同的统一生物识别图标（单一 `TenderGlyph`，内部图标按 `resolveMode()` 在 `face` / `fingerprint` 间切换，点击图标或自适应「重试人脸/重试指纹」按钮重试当前方式并固定显示 3s，失败抖动统一）；`onEdited` 同时取消 `Lock.cancelFaceVerify()` 与 `Lock.cancelFingerprintVerify()`；`Connections` 加 `onFingerprintGranted` 与 `onFaceGranted` 相同流程，并跟踪 `onFaceChanged/onFingerprintChanged` 更新当前显示方式与抖动。
  - 组件新增 `TenderGlyph kind:"fingerprint"`（`qml/components/TenderGlyph.qml`：24×24 设计框弧线指纹，`active` 时 accent 扫描/呼吸，`matched` 时 check 或复用 check）。
- `qml/pages/HelpPage.qml`：补「闲置锁屏 / 指纹 / 三种解锁方式 / Ctrl+Alt+Del 限制」条目（实现后）。
- `src/main.cpp`：
  - `engine.loadFromModule` 窗口列表加 `"LockScreenWindow"`（`main.cpp:1787` 的列表）。
  - 新增 CLI：`--lock-screen-preview`、`--fingerprint-probe`、`--fingerprint-probe-out`、`--fingerprint-verify <sec>`；处理时在现有 `--lock-preview` 附近（`main.cpp:1983`）。
  - 注册 `lockbackground` image provider。
- `CMakeLists.txt`：
  - `APP_SOURCES` 加 `src/core/FingerprintService.{h,cpp}`（及 provider 若独立文件）；`QML_FILES` 加 `qml/LockScreenWindow.qml`。
  - `Tender` 与 `TenderTests` 的 `target_link_libraries` 加 `winbio.lib`（`Tender` 现有链接列表末尾追加）。
  - 新增/改 QML 会触发全量 qmlcachegen（按项目已知 8–13 分钟，勿并发 build）。
- `tests/test_core.cpp`：见 §15。

---

## 11. 配置与持久化

### 11.1 `%APPDATA%\Tender\lock.json`（新增字段）

```json
{
  "version": 1,
  "pin": { "...": "existing" },
  "securityQuestion": { "...": "existing" },
  "recovery": { "...": "existing" },
  "face": { "version": 1, "algo": "SFace", "enabled": true, "inherit": true, "blob": "DPAPI..." },
  "fingerprint": { "version": 1, "enabled": true },
  "idleLock": { "enabled": true, "timeoutSec": 600 },
  "rules": [ "...existing..." ],
  "pinLength": 6
}
```

- `fingerprint.enabled` 缺省 `true`；`idleLock.enabled` 缺省 `true`；`idleLock.timeoutSec` 缺省 `600`，加载时 `qBound(60, v, 86400)`。
- 不存任何指纹模板/图像；指纹录入由 Windows Hello 管理。
- `saveSettings()` 保持现有 `QSaveFile` 原子写；保持 `autostart/logLevel` 字段现状。
- 与 `config.ini` 的分工：`standby.*` 继续在 `config.ini`（现有 `Settings`）；新增锁屏/指纹配置放 `lock.json`（全部锁状态单一来源，便于 `TENDER_CONFIG_DIR` scratch 测试）。

### 11.2 默认值与行为变化

- 升级后默认：待机 180s（不变）→ 闲置 600s 自动进入闲置锁屏（新行为）；已设主 PIN 且指纹已录入时锁屏显示指纹；主人脸已录入且模型就绪时显示人脸。
- 用户可在 `LockPage` 关闭「闲置后自动锁屏」或改时长；若不想启用可在设置关掉（写 `idleLock.enabled=false`）。
- 若未设主 PIN：闲置锁屏逻辑直接跳过；设置页显示「先设置 PIN」提示。

---

## 12. UI/UX 规格

### 12.1 视觉分区（必须区分）

| | 铜雀应用锁（`LockOverlay`） | 闲置锁屏（`LockScreenWindow`） |
|---|---|---|
| 背景 | `#141218` 94% + 被锁程序画面 | 内置固定插画（封面清晰，上滑渐进模糊；非纯黑） |
| 构图 | 居中 460px 卡片，标题「<App> 已被锁定」，时钟 40px | 左上/顶部大时钟（约 96–120px）与日期；头像+显示名；底部/居中玻璃卡片 |
| 内容 | 人脸+指纹图标、PIN 圆点、忘记 PIN / 退出程序 | 人脸+指纹图标、PIN 圆点、错误提示、忘记 PIN → 密保/恢复码/新 PIN |
| 文案 | 应用名 + PIN 提示 | 「已锁定」/输入 PIN 或使用指纹/人脸 |

### 12.2 闲置锁屏布局与 token

- 背景：内置固定插画 4 级模糊栈（`image://lockbackground/0..3`，相邻级按 `revealProgress` 交叉淡化）；封面清晰 → 拖动上滑 0→1 渐进模糊 → 揭示后完全模糊；不得整屏纯黑（图缺失由浅色渐变兜底）；时钟/日期用 `Expressive.fontFamily`、深色 ink（`#1B1A22`）。
- 顶部：日期（如「2026年12月26日 星期六」）+ 大号时间 `HH:mm`（每秒更新）；位置左上留白 64/72px（参考 Win11 锁屏但用 Expressive）。
- 封面页与解锁面板两态：初始（`lockScreenRevealed == false`）只显示背景 + 左上时钟日期 + 主屏居中大头像（首字母）+ 显示名 + 「已锁定」+ 底部提示「点击、上滑或按任意键解锁」，不渲染（且禁用）玻璃卡片、PIN 圆点、生物识别图标、忘记 PIN；整屏点击、上滑（位移 > 48px）、滚轮上滚、方向上键或任意键（`LockService::handlePinKeyPress` 先揭示面板再按原语义处理该键）：空格 / 回车 / 修饰键等揭示并自动开始可用的人脸 / 指纹识别（`revealLockScreen()` → `beginLockScreenVerify()`；封面态空缓冲按回车只揭示、不报「未输完 PIN」错误），数字 / 字母 / 退格仅揭示不启动识别 → `lockScreenRevealed=true`，封面淡出（200ms）同时现有解锁面板淡入上浮（220ms）；面板下按 Esc、下滑（位移 > 48px）、滚轮下滚或方向下键（与封面上滑互为反向）（`collapseLockScreen()`）回到封面页（停止识别、清空 PIN / 错误 / 重置状态回 pin）；封面态 Esc / 下滑不揭示；待机黑幕覆盖、隐藏锁屏、重新显示锁屏均复位回封面页。
- 用户区：圆形头像（未设置头像时为首字母；2027-01-02 起可在「设置 → 个人信息」选择头像图片 → 弹出圆形裁剪窗口 `avatarCropWindow`：圆内拖动移动、滚轮或圆边缩放，确定后 `LockService::setProfileAvatarFromCrop` 按归一化圆心/半径从原图裁圆并保存为 `profile-avatar.png`；`image://profileavatar/<rev>` 由 `ProfileAvatarProvider` 居中裁方并圆形遮罩）+ 显示名（默认 `Blinvo`，可在「设置 → 个人信息」修改；`lock.json` 的 `profile: {name, avatar}`，见 §68 `SPEC-FILE-MANAGER.md`）。
- 玻璃卡片：居中下方或右下；圆角 `Expressive.shapeXl`；底色约 `#D91F1D26`（85% 暗色，亮背景上保证白字可读）+ 细边框 `#33FFFFFF`；内含：
  - 生物识别行：单一加载图标（一个 `TenderGlyph` 圆环 + 扫光），内部图标区分当前识别方式：`face` 或 `fingerprint`，成功态 `check`；扫描态 accent 高亮，失败态抖动；封面页不自动开始识别（图标静止）；揭示解锁面板后自动启动所有可用因子并并行识别（与铜雀应用锁一致；封面直接键入 PIN 不启动）；点击图标或按空格键可重新开始；选择规则：匹配 > 最近点击重试(3s) > 失败待处理 > 扫描中（都扫描优先人脸）> 上次活动/人脸；再次点击图标重试。
  - PIN 圆点（`●/○`，accent 已填充）+ 「输入 6 位 PIN 自动解锁」提示；
  - 错误文本（`danger` 色）；
  - 「忘记 PIN」链接（进入重置阶段）。
- 重置阶段复用 `LockOverlay` 的密保/恢复码/新 PIN 表单样式，但放在锁屏玻璃卡片内，背景仍保持非黑壁纸。
- 动效：进入锁屏淡入/上浮 180–240ms `Expressive.curveMain`；时钟秒变化不做抖动；错误抖动同现有 5 段；`App.reducedMotion` 时 duration=1。
- 多屏：窗口几何覆盖全部屏幕并集；背景铺满虚拟屏（`PreserveAspectCrop`）；内容在主屏居中/左上布局（按主屏几何换算）。
- 应用锁遮罩：将原人脸/指纹两个图标合并为单一生物识别图标（内部图标按当前方式切换，点击重试）；保持现有圆角卡片和布局，不改成锁屏风格。
- 铜雀设置页敏感操作弹窗（`LockPage.askPin`）：同样只显示单一生物识别图标（原人脸预览卡片与指纹行合并为一行，状态文本随当前方式切换，重试按钮自适应「重试人脸/重试指纹」），不再并排显示两个加载图标。

### 12.3 设置页（`LockPage.qml`）新增区

1. **指纹解锁**（放在人脸区后）
   - 标题 + 状态徽标：`已启用` / `已关闭` / `未录入指纹` / `无指纹设备` / `服务不可用`（映射 `fingerprintAvailable/enrolled/enabled`）。
   - 说明：「使用 Windows Hello 已录入的指纹，Tender 不保存指纹数据。请在 Windows 设置 → 账户 → 登录选项 中录入指纹。」
   - 按钮「打开 Windows 登录选项」→ `App.openSystemSettings("signinoptions")` → `ms-settings:signinoptions`（收起 Tender 浮层）。
   - Toggle「锁定后自动识别指纹」（全局，应用锁+闲置锁屏）。
   - 提示：「指纹按当前 Windows 账户识别，对所有应用锁规则与闲置锁屏生效」。
2. **闲置锁屏**（放在安全设置区/规则区上方或下方，保持现有页面风格）
   - 标题 + 状态徽标（`已启用` / `已关闭` / `未设置 PIN`）。
   - Toggle「闲置后自动锁屏」。
   - 时长选项 chips：5 / 10 / 15 / 30 分钟 + 自定义（InputField 数字，范围 1–1440 分钟，保存为秒 60–86400）；默认 5 分钟。
   - 说明：「无操作达到该时间进入 Tender 锁屏；待机（默认 3 分钟）后可继续到锁屏。全屏应用、录屏/截屏、离开一下、铜雀应用锁激活时跳过。」
   - 安全提示：「自绘锁屏只遮挡屏幕，按 Ctrl+Alt+Del 可打开 Windows 安全界面；不会替代 Windows 登录锁屏。」
   - 按钮「立即锁定」→ `App.lockNow()`。
3. **敏感操作弹窗**：`askPin` 弹窗在人脸行旁增加指纹按钮/状态（复用 `FacePreview` 或小图标），文案提示可输入 PIN / 人脸 / 指纹。

---

## 13. 安全边界与已知限制

- **不是安全桌面**：`LockScreenWindow` 与 `LockOverlay` 一样是当前用户会话的置顶窗口；可被 `Ctrl+Alt+Del` → 任务管理器（提权）结束未提权的 `Tender.exe` 绕过；UAC 安全桌面不可覆盖。README/帮助页/设置页要明确「个人外壳锁屏，不防物理接触攻击」。
- **不采集 Windows 密码**：PIN 是铜雀自己的 PBKDF2 记录，不是 Windows 账户密码；不读取/不保存 Windows 凭据。
- **指纹依赖 Windows Hello**：若用户未录入指纹、关闭 Windows Hello、驱动/服务异常或第三方不兼容，自动降级为 PIN（+人脸若可用）。
- **人脸无活体检测**：与现有 README 说明一致；低安全等级，低于 Windows Hello。
- **显示器不睡**：锁屏与待机一样用 `ES_DISPLAY_REQUIRED` 保持唤醒；如果系统进入睡眠/Windows 自行锁屏，回到的是 Windows 原生锁屏（本轮不处理），解锁后 Tender 重新评估空闲。
- **独占全屏**：进入锁屏前跳过；若在锁屏期间有程序强行顶层（如 UAC），可能被盖住；按现有 `LockOverlay` 的 `reassert` 处理。
- **多屏/DPI**：需覆盖全部屏幕并集；截图/抓屏以物理像素处理，实测 150% DPI。
- **不替换 Windows 登录/锁屏**；不做 Credential Provider；不做 Windows 原生动态锁。
- **独立 TongQue（WinUI 3）** 不在本轮：本轮以 Tender 内置铜雀模块与 Tender 闲置锁屏为准；如需在独立 TongQue 应用同步三种方式，另立规格。

---

## 14. CLI / 探针与验收

### 14.1 CLI

| 选项 | 行为 |
|---|---|
| `--lock-preview [--lock-preview-name <name>]`（现有） | 预览应用锁遮罩；scratch 配置有主 PIN + 指纹已录入/可用时显示人脸+指纹图标；配合 `--grab-window lockOverlayWindow --grab-file <png>` |
| `--lock-screen-preview`（新增） | 显示闲置锁屏 `lockScreenWindow`（不等待 idle；要求 `TENDER_CONFIG_DIR` 下已配置主 PIN；或测试模式允许强制预览）；默认停在安静封面页；配合 `--grab-window lockScreenWindow --grab-file <png> --grab-delay 1500` |
| `--lock-screen-reveal`（新增） | 配合 `--lock-screen-preview` 直接展开解锁面板（跳过封面页），用于截图/验证面板 UI；单独使用无效果 |
| `--fingerprint-probe [--fingerprint-probe-out <json>]`（新增） | 非阻塞探针：输出 `{serviceRunning, devicePresent, enrolled, factorMask, unitCount, deviceName, openSessionHr, verifyProbeHr}`；verifyProbe 可用短线程发起后立即 `WinBioCancel` 判定“调用被接受”（不要求手指）；含 `--allow-multiple --no-hook` 时也可跑 |
| `--fingerprint-verify <sec>`（新增，手动） | 真实等待手指 ≤ `<sec>` 秒，输出 `{match, rejectDetail, hr}` 后退出；用于真人验收 |
| `--show-page lock`（现有） | 打开铜雀页查看指纹/闲置锁屏设置区 |
| `--grab-window <objectName> --grab-file <png> ...`（现有） | 支持 `lockOverlayWindow`、`lockScreenWindow`、`pageWindow`、`startWindow` |

### 14.2 指纹探针复测配方（不依赖真人手指）

```python
# 仅说明；实现用 C++ 同名流程
# 1) WinBioEnumBiometricUnits(0x8) → unitCount/deviceName/caps
# 2) ConvertStringSidToSidW / GetTokenInformation → WINBIO_IDENTITY Type=3
# 3) WinBioGetEnrolledFactors(&ident, &factors) → factors & 0x8
# 4) WinBioOpenSession(0x8, 1, 0, NULL, 0, 0, &s)
# 5) 工作线程 WinBioVerify(s, &ident, 0xFF, ...); 约 300ms 后 WinBioCancel(s) → 期望 WINBIO_E_CANCELED 0x80098004
```

### 14.3 验收清单

| 编号 | 项 | 验证方式 | 通过标准 |
|---|---|---|---|
| A1 | 构建 | `cmake --build --preset windows-msvc-release --target TenderTests --parallel 8` + `--target Tender --parallel 12` | 成功；新增 QML 无告警（`QT_FORCE_STDERR_LOGGING=1`） |
| A2 | 单测 | `ctest --preset windows-msvc-release --output-on-failure` | 新用例全过；记录既有基线（当前 Tender 基线见 handoff；不要误修既有日期敏感用例） |
| A3 | 指纹探针 | scratch `Tender.exe --fingerprint-probe --fingerprint-probe-out out.json --allow-multiple --no-hook` | `devicePresent=true`, `enrolled=true`, `factorMask & 0x8`, `openSessionHr=0`, `verifyProbeHr=WINBIO_E_CANCELED` |
| A4 | 应用锁遮罩三方式 | scratch `--lock-preview --lock-preview-name Notepad --grab-window lockOverlayWindow --grab-file ...` | 截图有 PIN 圆点 + 人脸图标 + 指纹图标；界面非纯黑旧样式；无 QML 告警 |
| A5 | 应用锁真人指纹 | scratch 配置 + 锁定目标（Notepad）→ 触摸指纹 | 遮罩自动显示 → 指纹匹配 → 解锁；错指保持锁；输入 PIN 立即取消指纹 wait |
| A6 | 应用锁人脸回归 | 同 scratch 配主人脸/规则脸 | 人脸仍自动解锁；与指纹不互相抢状态；PIN 输入取消摄像头 |
| A7 | 闲置锁屏进入 | scratch `idleLock.timeoutSec=60` + 等待/或 `lockNow()` | 闲置到点从 Active/Standby 进入 `lockScreenWindow`；60s 前任意输入不锁 |
| A8 | 锁屏三方式 | scratch 锁屏 + 真人指纹 + 主人脸 + PIN | 三种方式各自可解锁；错误提示正确；PIN 输入取消摄像头/指纹 |
| A9 | 锁屏截图 | `--lock-screen-preview --grab-window lockScreenWindow --grab-file ...` | 背景非 #000000（像素采样至少有多色/亮度变化）、时钟/日期/头像/玻璃卡片/图标齐全；无 QML 告警 |
| A10 | 设置页 | `--show-page lock` + 截图/点击 | 指纹区状态/开关/打开登录选项可用；闲置锁屏开关/时长/立即锁定可用；无锚点错位 |
| A11 | 热键与隔离 | 锁屏时按 Win、Alt+Tab、Alt+F4、Ctrl+Esc、Win+L | 不退出/不弹 Tender 窗口；普通键仍输入到 PIN；`Ctrl+Alt+Del` 按预期打开 Windows 安全界面（已知限制） |
| A12 | 跳过条件 | 全屏视频、录屏/截屏遮罩、Away 活跃、应用锁遮罩 | 闲置到点不进入闲置锁屏；锁屏期间不弹应用锁遮罩；解锁后恢复任务栏/tracked 窗口 |
| A13 | 配置兼容 | 旧 `lock.json`（无 fingerprint/idleLock）启动 + 重新保存 | 默认指纹启用/闲置 600s；原 PIN/密保/规则/人脸 blob 不丢 |
| A14 | 敏感弹窗 | 托盘退出/改 PIN/删人脸 → 验证弹窗 | 人脸/指纹/PIN 任一成功只执行一次动作；关闭/取消后 grant 清空；不会被锁屏解锁消费 |
| A15 | 部署（实现会话） | 构建 + ctest 绿后按自动部署规矩上 dist | 停 dist → 轮询消失 → 复制 exe → 恢复任务栏 → 启动 → SHA/Responding 核对 |

> 注：A5/A6/A8 的真人指纹与真人脸必须现场人工验证；自动化无法伪造，report 必须如实标注。A7 的 60 秒等待可接受；若想更快可在 scratch 用 `lockNow()` 验证锁屏本体，再用 60s 验证自动触发。

---

## 15. 测试计划（`tests/test_core.cpp`）

新增单测（不依赖真实 WinBio 硬件）：

1. `lockFingerprintSettingsAndIdleDefaults`：
   - 新 `lock.json` 默认 `fingerprintEnabled == true`、`idleLockEnabled == true`、`idleLockTimeoutSec == 300`；
   - 保存后重新加载保留；旧 JSON 缺字段读取默认值；`setIdleLockTimeoutSec` 越界被 clamp 到 60–86400；
   - `saveSettings()` 不破坏 `pin/face/rules`。
2. `lockIdleGuardAndResetSemantics`（可拆出纯逻辑 helper）：
   - 主 PIN `global` guard 在应用锁/闲置锁屏/验证弹窗之间共享计数；
   - `verifyPin("")` 只消费 face/fingerprint grant，不能解锁闲置锁屏/应用锁；
   - 错误 PIN 退避逻辑不变；生物识别成功清 guard；
   - 闲置锁屏重置：密保/恢复码 → 新 PIN 写主 PIN；无密保提示；不误改规则独立 PIN。
3. `idleLockDecisionPolicy`（提取纯函数，可测）：
   - 阈值前后、standby 开关、`idleLock.timeoutSec < standby.timeoutSec`、配置未设置 PIN、跳过条件（全屏/capture/Away/已锁）返回预期动作（None/Standby/IdleLock）。
4. `fingerprintAvailabilityParsing`（若 `FingerprintService::probe()` 可注入/仅测字段解析）：
   - 枚举失败/未录入/关闭/无设备的 UI 状态映射；不触发真实传感器。
5. 现有测试更新：
   - `lockServiceSetupRulesAndPersistence` 默认规则计数/持久化不变（新增字段不破坏）；
   - `faceTemplatesAndLockPersistence` 现有断言继续通过；可补指纹字段默认/保存断言。

> 注意：`TenderTests` 链接配置需加 `winbio.lib`；测试不得打开真实指纹传感器等待手指（避免 CI/本地阻塞）。`--fingerprint-probe` 与真人验证走 CLI 手动门。

---

## 16. 实施顺序（建议）

1. **M1 指纹因子基础 + 应用锁**
   - `FingerprintService` + `CMakeLists`（源文件、`winbio.lib`）
   - `LockService` 指纹设置/属性/状态机/guard/事件取消 + 遮罩集成
   - `LockOverlay.qml`、`TenderGlyph kind:"fingerprint"`、`LockPage` 指纹区 + `askPin` 弹窗指纹
   - 单测 + `--fingerprint-probe` + scratch 应用锁截图/真人验证
2. **M2 闲置锁屏 + 人脸复用 + 状态机**
   - `LockService` 双 Surface、`LockScreenWindow.qml`、背景 provider、锁屏重置/三因子
   - `ShellController` 闲置状态机、`lockNow()`、托盘项、`lockActive()`/`updateLockWindowState()` 扩展
   - `HotkeyState/HotkeyHook` locked 模式
   - `LockPage` 闲置锁屏设置区 + 安全边界文案
   - 单测 + scratch 截图（非纯黑）+ 真人解锁 + 跳过条件
3. **M3 收尾**
   - `--lock-screen-preview` / `--fingerprint-verify` 探针、README / HelpPage 更新、最终构建/ctest/部署/提交
   - 验证 A1–A15，记录实测结果与限制

---

## 17. 待确认/假设（已按默认写入，开工前可改）

| 项 | 本 spec 取值 | 说明 |
|---|---|---|
| 闲置锁屏默认开关 | 开（`idleLock.enabled=true`） | 升级后已配主 PIN 的用户会开始自动锁屏；设置页可关 |
| 闲置锁屏默认时长 | 300 秒（5 分钟，自上次输入起算） | 待机仍 180 秒；到达 300s 从待机转锁屏 |
| 指纹对独立 PIN 规则 | 生效（全局 Windows 身份） | 与主人脸继承同级；如需按规则禁用另加字段 |
| 敏感操作弹窗指纹 | 支持（与主人脸同级，15s 一次性 grant） | 用户要求「两种锁三种方式」；弹窗是锁的配套 owner 验证 |
| 待机界面`StandbyWindow` | 保持纯黑现状 | 只有锁屏「不再纯黑」 |
| 独立 TongQue WinUI 3 | 不在本轮 | 需另立 spec（WinUI 人脸方案不同） |
| Windows 原生锁屏选项 | 不在本轮 | 安全边界写入文档；后续可加 `LockWorkStation()` 真安全模式 |
| 锁屏背景 | 内置插画 + 4 级预模糊渐进淡化，失败回退浅色渐变 | 编译进资源，无运行时快照 |

---

## 18. 实现与验证记录（2026-12-26）

- 实现 commit `658d2ac`：`FingerprintService`（WinBio worker + probe）、`LockBackgroundProvider`、`IdleLockPolicy`、`LockService` 双 Surface + 指纹 + 闲置锁屏配置、`qml/LockScreenWindow.qml`、`ShellController` 闲置状态机 + 托盘「锁定屏幕」+ `lockNow()`、`HotkeyState/HotkeyHook` 锁定态、`LockPage` 指纹区 + 闲置锁屏区、`UsageService`（凤辣子）待机/锁屏期间暂停统计、CLI `--fingerprint-probe`/`--fingerprint-verify`/`--lock-screen-preview` 与 `--grab-window lockScreenWindow`。
- 锁屏显示名默认 `Blinvo`（用户 2026-12-26 要求，不读取 Windows 账户显示名；2027-01-02 起可在「设置 → 个人信息」修改名称与头像，默认仍为 `Blinvo` 与首字母头像）。
- 实测（scratch `TENDER_CONFIG_DIR` + dist 副本，未改动真实 `%APPDATA%\Tender\lock.json`）：
  - `--fingerprint-probe`：`serviceRunning=true, devicePresent=true, enrolled=true, factorMask=8, unitCount=1, openSessionHr=0, verifyProbeHr=0x80098004 (WINBIO_E_CANCELED)`。
  - `--lock-preview`：遮罩显示指纹 glyph（扫描弧）+ PIN 圆点 + 「输入 6 位 PIN，或使用人脸 / 指纹解锁」；无 QML 告警。
  - `--lock-screen-preview --grab-window lockScreenWindow`：背景非纯黑（模糊桌面快照 + 紫色渐变底；暗画面下平均亮度 26.5），大时钟、日期（星期六）、头像 `B` + Blinvo、玻璃卡片、指纹、PIN 圆点、安全声明齐全；无 QML 告警。
  - 闲置自动触发：scratch `idleLock.timeoutSec=60`，无输入 68s 后 `lockScreenWindow` 显示并被抓图。
  - 锁屏 PIN 输入：真实 `keybd_event` 注入 `123456` 后锁屏窗口隐藏（解锁成功）。
  - ctest：`core` + `tokens` 2/2 通过（含新增 `lockFingerprintSettingsAndIdleDefaults` / `lockIdleGuardAndResetSemantics` / `idleLockDecisionPolicy` / `fingerprintAvailabilityStateMapping` / `hotkeyLockedSwallowsSystemKeysKeepsPin` / `usageServiceIdlePauseState`）。
- 未自动验收（需用户现场）：真手指触摸得到 `Match=TRUE`（`Tender.exe --fingerprint-verify 10`）、真人人脸在锁屏解锁、锁屏期间真实按 Win/Alt+Tab/Ctrl+Esc 的拦截（单测已覆盖 `HotkeyState` 逻辑）；`Ctrl+Alt+Del` 不可拦为已知限制。

- 2026-12-26 收尾：系统托盘原生菜单去掉「打开开始屏幕」；所有打开 Windows 设置的入口统一走 `ShellController::openSystemSettings(section)`，先收起开始屏/页面（含铜雀页）/Flyout/托盘菜单/通知中心/Run/Charms 再 `ms-settings:` 拉起并置前（登录选项、Wi-Fi、蓝牙、热点、电源、声音、显示、Charms 设备）；移除 `SystemStatus::open*Settings`、`LockService::openSignInOptions`、`ShellController::openPowerSettings`。

- 2026-12-27 闲置锁屏启动识别新增空格键快捷键：PIN 阶段按空格键调用 `beginLockScreenVerify()`（与点击生物识别图标同一路径；自动重复忽略，应用锁遮罩不响应，PIN 字符/退格/回车行为不变）；锁屏提示/LockPage/HelpPage/README/SPEC 文案同步补充「按空格键」；单测 `lockIdleGuardAndResetSemantics` 断言空格触发计数、自动重复不重复触发、PIN 输入路径不受影响。
- 2026-12-27 闲置锁屏改为「点击才开始识别」：`showIdleLockInternal()` 不再自动启动人脸/指纹（重置为 idle、不打开摄像头/指纹传感器）；新增 `LockService::beginLockScreenVerify()`（QML `LockScreenWindow.qml` 生物识别图标点击调用）按可用性启动主人脸 + IdleLock 指纹；`setFingerprintEnabled(true)` 的自动启动仅保留给应用锁遮罩；铜雀应用锁遮罩（`showOverlay()`）保持自动识别不变；测试断言 `showIdleLock()` 后 `faceState`/`fingerprintState` 为 idle 且未激活；LockPage/HelpPage/README/SPEC 文案同步（锁屏提示改为「点击上方图标开始人脸 / 指纹识别」）。
- 2026-12-27 新增全局热键：`Win+Shift+P` 立即进入闲置锁屏（`HotkeyState::KeyP` → action `lockScreen` → `HotkeyHook::lockScreenTapped` → `ShellController::lockNow()`），与托盘「锁定屏幕」同一路径（未设主 PIN / 应用锁遮罩显示中 / 已锁屏时不动作）；锁屏态下该组合仍被吞掉不触发；`Win+L` 由 Windows 保留无法接管；单测 `hotkeyLockScreenShortcut`。
- 2026-12-26 生物识别加载图标统一：`LockOverlay.qml` 与 `LockScreenWindow.qml` 各将原并排的人脸/指纹两个加载图标合并为一个 `bioIndicator`（单 `TenderGlyph`），内部图标按 `resolveMode()` 在 `face` / `fingerprint` 间切换，点击重试当前方式并固定显示 3s；匹配/失败/扫描状态与抖动统一到该图标。同日 `LockPage.qml` 的 `askPin` 弹窗也将人脸预览卡片与指纹行合并为同一套单一图标（状态文本与重试按钮随当前方式切换）。
- 2026-12-27 修复待机/锁屏互转（用户反馈「待机无缘无故退出、锁屏后不再进入待机」）：待机中达到闲置锁屏阈值不再调用 exitStandby 亮屏进锁屏，改为 `m_standbyLockPending = true` 在黑屏背后待命，下一次真实输入/鼠标移动由 `exitStandby()` 隐藏黑幕并显示锁屏（不回 Active）；锁屏展示且闲置达到 `standby.timeoutSec` 后 `enterStandby()` 允许覆盖锁屏，`LockService::setIdleLockStandbyCovered(true)` 丢弃进行中的 PIN/重置/识别、吞掉黑屏期间按键并暂停 `reassertOverlay` 防止锁屏被抬到黑幕上方，唤醒仅隐藏黑幕并恢复锁屏焦点，锁保持激活；`IdleLockPolicy` 新增 `lockScreenMs`（锁屏展示后须同时满足展示满时与系统实际闲置满时才进入待机）；单测 `idleLockDecisionPolicy` / `lockIdleStandbyCoverSuppressesInput`；scratch e2e（standby 10s / idleLock 60s / 已知 PIN 123456）：10.6s 进待机、66s 仍待机且无锁屏窗、唤醒 0.1s 显示锁屏、10.4s 后待机覆盖锁屏（z 序待机在锁屏上方）、黑屏期间注入 `9` 唤醒未污染 PIN、`123456` 解锁成功、解锁后 10.5s 再次进入待机、普通待机唤醒回 Active。
- 2026-12-27 闲置锁屏新增封面页（用户需求「点击、上滑等操作才进入现在的页面」）：`LockService` 新增 `lockScreenRevealed` 属性与 `revealLockScreen()`（`handlePinKeyPress` 收到任意键先揭示面板再按原语义处理；`forgotPin()` 进入重置阶段时置位；`showIdleLockInternal` / `hideIdleLock` / `setIdleLockStandbyCovered(true)` 复位为封面）；`LockScreenWindow.qml` 增加封面层（主屏居中大头像 + Blinvo + 已锁定 + 底部「点击、上滑或按任意键解锁」），整屏 MouseArea 响应点击 / 上滑（>48px）/ 滚轮任意方向，键盘侧任意键（空格 / 回车 / 方向键 / 数字字母等）均先揭示面板（封面态回车不触发 PIN 错误），`contentRoot` 仅 `revealed` 时淡入并启用（封面态不可点生物图标 / 忘记 PIN）；新增 CLI `--lock-screen-reveal` 供截图验证；单测 `lockIdleGuardAndResetSemantics` / `lockIdleStandbyCoverSuppressesInput` 覆盖封面初始态、任意键揭示、待机覆盖复位、隐藏 / 重新显示复位；README / HelpPage / LockPage / SPEC 文案同步。
- 2026-12-27 闲置锁屏下滑返回（用户补充「下滑，和上滑反操作」）：`LockScreenWindow.qml` 整屏 MouseArea `onReleased` 新增 `win.revealed && (mouse.y - pressY) > 48` → `Lock.collapseLockScreen()`（与封面上滑揭示互为反向），README / HelpPage / LockPage / SPEC 文案同步。
- 2026-12-27 卡片下方「返回 (Esc)」胶囊按钮按用户反馈（「底下那个 esc 按钮好丑」）移除，仅保留 Esc 快捷键与下滑手势；面板提示文案末尾补「· Esc 返回封面」。
- 2026-12-27 修复下滑返回无效（用户反馈「下滑我也不行」）：根因是 QML `MouseArea` 在拖拽后仍会发 `clicked`，`onReleased` 里 `collapseLockScreen()` 刚回封面，紧随的 `onClicked` 又因 `!win.revealed` 调 `revealLockScreen()` 把它撤销（上滑揭示之所以“能用”只是因 clicked 时已 revealed 成了 no-op）。修复：`coverArea` 增加 `swiped` 标志，`onReleased` 中 `Math.abs(dy) > 48` 即 `swiped = true` 并按方向执行揭示/返回，`onClicked` 在 `swiped` 时直接 return；同时封面上错误方向的下滑也不会被 clicked 误触成揭示。
- 2026-12-27 闲置锁屏揭示后自动识别 + 返回动作：`revealLockScreen()` 在置 `m_lockScreenRevealed=true` 后立即调 `beginLockScreenVerify()`（与铜雀应用锁一样并行启动可用人脸 + 指纹；封面页本身仍静默）；`handlePinKeyPress` 封面键入 PIN 字符 / 退格仅揭示不启动识别，空格 / 回车 / 方向键 / 修饰键等揭示并启动识别（`keepJustStartedBiometrics` 防止同一次按键随即取消），Enter 封面空缓冲仍不报错；新增 `Q_INVOKABLE collapseLockScreen()`（面板 Pin 阶段 Esc 于 `handlePinKeyPress`、重置阶段 Esc 于 `eventFilter`，以及下滑手势触发；原卡片下方「返回 (Esc)」胶囊按钮后按用户视觉反馈移除）：回封面、停止人脸 / 指纹、清空 PIN / 错误 / 重置状态回 pin；封面态 Esc 不揭示不启动；单测 `lockIdleGuardAndResetSemantics` 补揭示自动启动计数、Esc 返回、封面 Esc 无效、点击路径 reveal 启动、PIN 键入不启动、reset 阶段 collapse 断言；README / HelpPage / LockPage / SPEC 文案同步。
- 2026-12-28 锁屏背景改为固定插画 + 上滑渐进模糊（用户提供无界滤镜风格插画）：`assets/lock_background.jpg`（2848×1600，55 KB）经 `qt_add_resources` 打进资源；`LockBackgroundProvider` 重写为服务 `image://lockbackground/0..3` 四级预模糊（0 原图；1..3 sigma 14/36/76 源图像素，3 遍 box blur 近似高斯，1/2 分辨率生成并加锁懒缓存）；删除桌面快照抓取（`LockService::captureLockBackground` / `lockScreenBackgroundToken` / `m_lockBackground*` / `lockScreenBackgroundChanged`）。`LockScreenWindow.qml`：4 个 `Image` 叠放、按 `blurPosition = revealProgress × 3` 相邻级交叉淡化；`revealProgress` 在拖动时由 `dragProgress` 驱动（封面上滑 140px 0→1，面板下滑 1→0），点击/按键/滚轮/Esc 走 220ms `OutCubic` Behavior（`reducedMotion` 直接跳变）；移除旧紫色 tint / 暗角 / 卡片光晕，时钟、封面、底部声明改深色 ink，玻璃卡片底色加深为 `#D91F1D26`。文案同步 README / HelpPage / LockPage / SPEC。
- 2026-12-28 方向语义修正（用户要求「上滑对应下滑，滚轮也是、方向键也是，不要上下皆可」）：滚轮与方向键按方向拆分——滚轮上滚 = 上滑（封面揭示）、滚轮下滚 = 下滑（面板回封面，封面无操作）、方向键 ↑ = 上滑（封面揭示并启动识别，面板无操作）、方向键 ↓ = 下滑（面板回封面，封面无操作）；`LockService::handlePinKeyPress` 在 Pin 阶段优先处理 `Key_Up` / `Key_Down`，QML `coverArea.onWheel` 改为只看 `angleDelta.y > 0` 揭示 / `< 0` 收起（不再任意方向揭示）；单测 `lockIdleGuardAndResetSemantics` 补方向键正反断言；README / HelpPage / LockPage / SPEC 文案同步。

