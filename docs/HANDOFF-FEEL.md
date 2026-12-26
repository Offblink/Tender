# Feel 原生重写 · HANDOFF（2026-12-24 第四轮：待机 / UI 反馈）

权威规格：`docs/SPEC-FEEL.md`。本文件记录当前真实状态、未提交 WIP、已完成/未完成项与验证配方。

## 2026-12-25 第十一轮（e2e 遗留问题：重命名 / 抽屉 tab / 旋转跨存储位置）

- **重命名回车/点空白/切页全部失效（根因）**：① `commitRename()` 的 `page.renameDraft.trimmed()` 不是 JS 字符串方法（QML 只有 `trim()`），每次提交抛 TypeError → Enter、点空白、点 tab（`setSection` 先调 `commitRename`）全部中断；② `TextInput.onTextEdited: (value) => ...` 误以为 `textEdited` 有参数（Qt 6.8 `textEdited()` 无参），`value` 为 `undefined` → `Cannot assign [undefined] to QString`，`renameDraft` 停在原文件名。改为 `onTextEdited: page.renameDraft = text`（标题/卡片）与 `page.bookmarkLabel = text`（书签对话框同样中招），`trimmed()` → `trim()`。e2e：右键重命名→改字→Enter 落盘 `IQDiary→Q2`（feel.log 有「重命名」行）；改字→点空白 → `Z3`；改字→点「播放」tab → 提交并切页；Esc 取消保留原名。
- **抽屉 tab 点击无响应（根因）**：书签空态 `Text` 在 `Column` 里用了 `anchors.top/anchors.topMargin`，Qt 警告「QML Column: Cannot specify top ... Column will not function」→ Column 失效、`bookmarkList` 跑到 y=0 盖住顶部 tab 行（ListView 吃点击，hover 仍透传到 tab）。改为 `bookmarkList.visible: drawerTab === "bookmarks" && Feel.bookmarks.length > 0`，空态 Text 去 anchors（`width: parent.width; horizontalAlignment: Text.AlignHCenter; topPadding: 14`）。e2e：播放列表→书签→文件信息（显示 文件名/路径/文件夹/大小/类型/修改时间/分辨率）→播放列表 四步全通；关闭按钮正常；stderr 零 QML 警告。
- **旋转跨存储位置持久化**：原先只按绝对路径写 `feel.db rotation` 表（同路径重启保持；外部移动/改名后丢失）。新增内容键 `sha1:<hex>`（大小 + 首/尾 64 KiB 的 SHA1）写入同一 rotation 表；`setCurrentFile` 路径查不到时回退内容键并回填新路径行；重置为 0 同时清内容键。e2e：`sample.png` 旋转 90°（DB 写 path 行 + `sha1:` 行）→ 退出 → 移到 `lib6-moved/renamed.png` → 同配置重开仍 90° 且回填新路径行。单测 `feelRotationFollowsContentAcrossMove`（移动保持、重置清内容键、同内容副本不复活）。注意：跨配置目录（不同 `TENDER_CONFIG_DIR`/换机器）仍需带走 `feel.db`。
- **其他 e2e**：悬停进度条预览（`video_long.mp4` 20s 暂停 0:05 悬停 → 180×132 预览小窗非黑）；长按 → 280ms 后 `feel.log`「临时倍速 2x」、松开恢复 1.0×；右键菜单打开/重命名可用；图片旋转按钮（x≈238）与 Ctrl+R 均可；帮助页/设置页正常；`ctest -R core`（含新单测）通过。
- **仍剩**：`openWith` 二实例真机 E2E（用户 dist 实例占着单实例名，未做）、M5 全量媒体矩阵/性能/旧 feel.db 导入验收、README 更新；书签非空时行点击/删除未前台 e2e。

## 2026-12-24 第十轮（Feel 媒体文件接管开关）

- 新增 `src/core/MediaAssociation.{h,cpp}`：HKCU `Software\Classes\.ext` 默认值 → `Tender.MediaFile`（`shell\open\command` = `"Tender.exe" --feel-open "%1"`）；删除 `.ext\OpenWithProgids` 之外同时删除 `FileExts\.ext\UserChoice` **和** `UserChoiceLatest`（本机 Win11 26300 两者都有），原值（含两者 ProgId/Hash）备份到 `<configDir>/media-association.json`，`restore()` 精确还原；不写 HKLM。扩展名覆盖 Feel §5.1 图片/视频/音频，**排除 `.ts`**（开发机上是 TypeScript）。
- `Settings` 新增 `feel.takeover`（默认 false）与 `feel.takeoverStatus`；`ShellController` 暴露 `feelTakeoverEnabled/feelTakeoverStatus`、`setFeelTakeoverEnabled/reapplyFeelTakeover/restoreFeelTakeover`（均 `Q_INVOKABLE`），启动时按设置重新接管、退出时还原注册表并保留设置、10 分钟自检只检测不抢回用户手动改的默认应用。
- 设置页两处入口：Tender 设置页「媒体查看器 · Feel」行下方（`ToggleRow` 接管媒体文件打开 + 状态 + 恢复原关联），Feel 设置页新增「媒体文件接管」区；`--no-folder-redirect` 下不写注册表（探针隔离）。
- **Win11 26300 实测坑（第一次实现无效的根因）**：只写 `HKCU\Software\Classes\.ext` + 删 `UserChoice/UserChoiceLatest` 不行——本机 Shell 真正认的是 `UserChoiceLatest`（必须有有效 `Hash`；删掉会被系统立刻用 Photos 重建并带新 Hash；`.png/.webp` 直接 ERR 0x80070483；只有未知扩展名才回退 HKCU Classes）。`UserChoiceLatest\ProgId` 是子键 `ProgId` 的值（`ProgId` 名），`Hash` 在父键；Hash 输入=盐（按 MachineID 末字符 %3 选 D185/3822/97B6）+ timestamp（ProgId 子键 LastWriteTime 经 FileTimeToSystemTime/SystemTimeToFileTime 归一）+ ext + SID + MachineID（去花括号）+ ProgId，哈希算法 = **MIT 的 cssxn/UserChoiceLatestHash**（已 vendor 到 `third_party/UserChoiceLatestHash/`，含 LICENSE/95KB 表；本机 26300.10251 实测 `-verify .jpg/.png/.webp` 全部 match；用有效 Hash 写 `.webp` 的 UserChoiceLatest 后 `AssocQueryString('.webp')` 返回 Tender.exe）。注意 timestamp 要按 ms 归一（用 `FileTimeToSystemTime`+`SystemTimeToFileTime`，不是截到秒）。
- 验证：`TenderTests mediaAssociationApplyRestore` 用内存 registry 覆盖旧 `.jpg` 的 class default/UserChoice/UserChoiceLatest 备份→apply→probe→reconcile→restore 精确还原、`.png` 原本无键还原后无键、二次 apply/restore 干净，并用 README 已知向量校验哈希 `JOBZ2dl4dKM=`；`Tender`/`TenderTests` 构建 + `ctest -R core` 通过；真实 `AssocQueryString` 校验 `.jpg/.mp4` 解析到 Tender.exe 后由用户双击复测。

## 2026-12-24 第九轮（用户反馈热修，2026-12-24）

- **点击键帽无反应**：`FeelPage.qml` 的 `KeyCap` 组件里 `MouseArea.onClicked: clicked()` 调到了 MouseArea 自己的 `clicked` 信号（自调用，父组件信号从未发出）；改为 `keycap.clicked()`（与 ChipButton/StageAction 一致）。
- **选择模式无法取消 / Esc 无反应 / 顶栏选择按钮无效**：`FeelService::setSelectionMode` 只有 `Q_PROPERTY WRITE` 没有 `Q_INVOKABLE`，QML 调 `Feel.setSelectionMode(false)` 静默失败；加 `Q_INVOKABLE` 后 Esc、取消按钮、顶栏切换都走通。
- **帮助页文案太长**：删掉「当前阶段说明与已知限制」整段，鼠标说明压成一行。
- **设置页四个开关无效（用户问「接管开关呢」）**：`ShellController` 的 `setCapturePrtscEnabled`（接管 PrtSc）、`setCaptureRecordFps`（录屏帧率）、`setCaptureOcrLanguage`（OCR 语言）、`setCursorCustomEnabled`（使用 Tender 鼠标图标 / 光标接管）只有 `Q_PROPERTY WRITE` 没有 `Q_INVOKABLE`，QML `App.setXxx(...)` 静默失败；全部补 `Q_INVOKABLE`。脚本审计 `App.*(` 调用现已零缺失。
- **WebP/AVIF 缩略图丢失（LRU 回归）**：资料库卡片 `Image.source` 用了 `modelData.path`（原图），WebP/AVIF 在 Qt 解码失败；改回用 `modelData.url`（Qt 可解码为原图 file URL，不可解码的 WebP/AVIF 由 `startVideoThumbnails` 走 shell 回退成 `feel-thumbs/<sha1>.png` 后更新 URL），再交给 `Feel.thumbUrl()` 走 256 LRU provider。
- 构建/测试：`cmake --build --preset windows-msvc-release --target Tender TenderTests`、`ctest -R core`；未做前台 e2e（用户在使用电脑），由用户复测。

## 2026-12-24 第八轮（§3 缺口批量实施；用户在工作，未做前台 e2e）

按「先做 §3 缺口、问题 1/2 暂不动、不做前台 e2e」完成以下项（单测/探针已验，界面行为待用户不在时补真机 e2e）：

- **进度条悬停预览帧**：`FeelMediaEngine::seekPreview()` 清旧帧并等 `SEEKED` 后由 `OnVideoStreamTick` 取新帧（不再复用旧帧/黑帧）；`FeelService` 独立预览引擎（静音、不干扰主播放）+ `requestPreview(ms)`/`previewImage`/`previewImageChanged`；QML `FeelSlider` hover 70ms 防抖 + `FeelPreviewItem` 180×132 浮窗；`FeelSlider.marks` 同时显示书签刻度。探针 `FEEL_PREVIEW_PROBE_MEDIA=<video> TenderTests feelMediaPreviewProbe`（20/50/80% 三帧均非黑，实测通过）。
- **长按 ←/→ 临时变速**：`invokeAction(play.seekBack/Forward)` 定时 280ms + `GetAsyncKeyState` 检测按键仍按住 → 临时 0.5×/2×（不写 `feel.speed`），30ms 轮询松开恢复；`virtualKeyForSequence` 支持重绑后的 `[`/`]`/`-`/`=`/字母；`playbackRate` 临时值期间反映有效倍速。单测 `feelVirtualKeyMapping`。
- **双击/拖拽阈值**：`dragThreshold` 5px、单击延迟 300ms（`page.clickDelay`）；视频旋转补 120ms 动画（与图片一致）。
- **`once` 首帧**：`FIRSTFRAMEREADY` 时立即 `readFrame()` 并 `frameChanged`，暂停首帧不再等下一个 tick。
- **OCR**：`OcrService::recognizeFile` 在 Qt 解码失败时回退 `FileManagerService::shellThumbnail(1920)`（WebP/HEIC/TIFF）；探针 `FEEL_OCR_PROBE_IMAGE=<图>` 实测含空格中文路径 PNG 与 WebP 均识别成功。
- **资料库右键菜单**：卡片 `RightButton` → 打开/移入…/重命名/删除（文件夹：打开/重命名/删除）；点外部/Esc/切页/切媒体关闭；打开命中 `openLibraryIndex`，移入走同 `requestMoveTarget`。QML 已过 qmllint（无语法/重复 id），未真机点验。
- **日志**：新增 `src/core/FeelLog.{h,cpp}`：`<configDir>/logs/feel.log`，1 MiB × 3 轮转；记录打开文件/目录、播放失败、重命名/删除/移入、OCR 开始与结果、快捷键改绑；`FeelService` 暴露 `openLogFile()/openLogDir()/logFilePath()`，设置页加「打开日志文件/打开日志目录」两按钮与路径文本。单测 `feelLogRotationAndPrune`。
- **帮助页**：补鼠标/触摸板说明（悬停预览、长按变速、音量滚轮、右键菜单）与已知限制（FLAC 1.25–2×/部分容器、AVIF/HEIC 依赖 WIC、在线流媒体/字幕不支持、OCR 仅印刷体）。`feelShortcutSpecialKeys` 验证 `[`/`]`/`=`/`-` 改绑往返。
- **旧 Feel `config.json` 迁移**：`Settings::migrateLegacyFeelConfig()` 读 `%APPDATA%\Feel\config.json`（测试/隔离配置用 `TENDER_LEGACY_FEEL_CONFIG` 覆盖，`TENDER_CONFIG_DIR` 存在时不会偷读真实 APPDATA），支持嵌套对象与 `Group/Key` 两种形状；仅在无任何 `feel.*` 键时执行并写 `feel.migratedLegacy=true`。单测 `feelLegacyFeelConfigMigration`。
- **内存 LRU 缩略图**：新增 `src/core/FeelThumbProvider.{h,cpp}`（`image://feelthumb/<base64url>`，256 条 LRU，按 `sourceSize` 解码缩放）；`main.cpp` 注册，资料库卡片改走 `Feel.thumbUrl(...)`。单测 `feelThumbProviderLru`。
- **缩略图缓存清理**：`FeelLog::pruneThumbCache(dir, keep=500, maxAgeDays=30)`，`FeelService` 启动时后台执行（保留最新 500 张并删 30 天以上）；单测随 `feelLogRotationAndPrune`。
- **文件句柄释放**：`feelRenameReleasesMediaHandle` 用临时 WAV 打开→重命名当前文件成功→再改名成功（验证引擎关闭释放句柄）；`setCurrentFile` 同时关闭预览引擎、取消长按变速。
- **验证**：`TenderTests` 新增 6+2 项通过；`feelMediaPreviewProbe` 3 帧非黑；OCR 空格路径/WebP 探针通过；待做：Tender 目标构建（含 QML cache）与 `ctest -R core` 全量、**真机 e2e 仍未做**（悬停预览弹窗位置/右键菜单/长按变速/旋转/日志按钮/帮助页），以及问题 1/2（重命名、抽屉 tab）留待用户不在时 e2e。
- **仍剩**：`openWith` 二实例真机 E2E、M5 全量媒体矩阵/性能/旧 feel.db 导入验收、README 更新。

## 2026-12-24 第六轮（已完成、已部署、已推送 `fd96500`）

- **列表循环/手动切视频崩溃（最高优先）已修**：根因是共享 D3D11 设备未开多线程保护（`ID3D10Multithread::SetMultithreadProtected(TRUE)`）+ 频繁 `Shutdown`/重建 Media Engine 触发硬件解码线程崩溃（栈在 DXVA/ D3D 驱动，堆损坏 0xC0000374 / AV 0xC0000005）。修法：设备开多线程保护；`FeelMediaEngine::open` 复用同一 `IMFMediaEngine`（`SetSource` 换源，不再每次 Shutdown 重建）；事件带代次丢弃过期事件；`close()`/`tick()` 加 shuttingDown 守卫；`seenPlaying` 防过期 ENDED；补 `Load()`。验证：`TenderTests feelMediaEngineSwitchProbe`（env `FEEL_SWITCH_PROBE_MEDIA=<多视频目录>`）12 次手动切换 + 自动续播 6/6 轮通过。
- **文件信息 tab 卡死**：`currentInfo` 改为缓存 map（不再在 QML binding 里调 MF `GetDuration`/阻塞），`refreshCurrentInfo()` 异步取分辨率（QImageReader/Shell 回退），时长/视频分辨率随信号更新；打开/切换 tab 不再卡。
- **大目录返回慢**：缩略图准备（stat/哈希/shell）与缩略图生成整体移入 worker；OCR 缓存检查改为一次 `FeelStore::ocrEntries()` 查询（不再每张图一条 SQLite）；扫描仍 worker + requestId 丢弃过期结果。
- **抽屉滚轮穿透**：drawer 背景加 `acceptedButtons: Qt.NoButton` 的 MouseArea 吞掉 wheel；列表自身仍可滚。
- **上一页/下一页页面历史**：`FeelService` 历史改为统一 `{section, path}` 页面栈（≤50）：导航文件夹/打开文件/打开卡片/切 section 入栈；`goBack/goForward` 恢复页面并 `sectionRequested`；goback/goForward 跳过失效路径；资料库与播放页箭头 tooltip 改「上一页/下一页 (Alt+←/→)」；Alt+←/→ 统一走页面历史；`recordSectionChange` 由 QML `setSection` 调用（历史恢复不再入栈）。旧目录历史单测已改写为页面历史语义。
- **重命名对齐资源管理器**：卡片与标题输入框居中 + `clip: true`（短名居中、长名不溢出）；Return/Enter 提交、Esc 取消（改用 `Keys.onReturnPressed/onEnterPressed/onEscapePressed`）；失焦或点空白/其他控件**提交**（不再丢弃编辑）；激活时选中主文件名（不含扩展名）；工具栏按钮点击也提交。`renameCancelArea` 保留但改为提交。
- **卡片文件名溢出**：`Text.WrapAnywhere` + `clip: true`（两行省略）。
- **tooltip 出界**：`FeelToolButton` tooltip 与排序 tooltip 按窗口边界 clamp，并自动上下翻转。
- **模式/倍速改上弹列表**：点击弹列表选中（单次/列表/单曲/随机；0.5–2.0×，不支持的档位禁用）；`M`/`[`/`]` 保留；点外部关闭。
- **音量图标滚轮**：`FeelToolButton` 新增 `wheeled(delta)`；音量按钮悬停滚轮 ±`volumeStepPct` 并显示 OSD，调音量自动解除静音。
- **全屏可见退出**：全屏时右上角显示退出全屏按钮（保留 F/Esc/双击）。
- **Toast 上移**：播放态底部偏移避开 mediaBar（122）/ imageBar（76）。
- **资源管理器 WebP 缩略图**：`FileManagerService` 对 `thumbnailEligible` 但 Qt 不能解码的图片（webp/tif 等）不再直接 `iconFile`（Qt 无 qwebp 插件），改走与视频相同的异步 `shellThumbnail` → `IconStore` 路径（自定义图标恢复路径同步）。已在隔离配置抓图确认 `photo.webp` 卡片显示缩略图。
- **后续热修（06:5x，未前台验证；用户复测仍无效 → 见下方「⚠️ 未解决」）**：重命名输入焦点逻辑原挂在 TextInput 自己的 `onVisibleChanged` 上（TextInput 自身 `visible` 从不变化 → 从未 `forceActiveFocus`，回车/点空白无响应、`renameInputItem` 为空/陈旧）；改为挂在包裹 Rectangle（`cardRenameBox` / `titleRenameBox`）的 `onVisibleChanged` 上（与资源管理器一致），隐藏时清理 `renameInputItem`；`renameCancelArea` 命中检测加 try/catch；播放页标题改名的点击提交遮罩从 page 根 z90 移入 playSection z15（低于 drawer z30，不再吞抽屉 tab 点击）；抽屉滚轮吞掉从 `acceptedButtons: Qt.NoButton` MouseArea 改为 `WheelHandler`；卡片点击/marquee 按下兜底先提交改名。dist sha256 = `FC37EC24D5A3CB7ED4B8560613B1CC7AA7FC680B22FEEB71FF83BC051BAADAC4`（PID 4668）。
- **验证**：`cmake --build --preset windows-msvc-release --target Tender TenderTests` 成功；`ctest --preset windows-msvc-release -R core` 通过（43.4s）；Feel 单测 4 项通过；引擎切换探针 6/6；dist 已部署，build/dist sha256 = `E61721E237D438CB5D64A1B9872B5B20819BB83890F2C458BD84E23BC4D39DD8`；提交 `fd96500` 已推 origin/main。

## ⚠️ 未解决（2026-12-24 第七轮反馈；**2026-12-25 第十一轮已定位并修复，见文首**）

**状态：第七轮两次修复均未生效（6ff/hotfix `7a02934` 后用户复测：问题照旧）。不要再按旧假设改；下一轮必须先在本机真的驱动界面复现。**

1. **重命名：回车无响应 + 点空白无反应**
   - 用户截图：文件夹卡内联重命名框（`IQDiary`，居中紫色边框），按回车不提交，点空白处也不退出编辑。
   - 已尝试但无效：① 把自动聚焦/选中主文件名从 `TextInput.onVisibleChanged` 移到包裹 Rectangle（`cardRenameBox` / `titleRenameBox`）的 `onVisibleChanged`；② `renameCancelArea` 命中检测加 try/catch；③ 卡片点击/marquee 按下兜底 `commitRename()`；④ Enter/Esc 改用 `Keys.onReturnPressed/onEnterPressed/onEscapePressed`。
   - 待验证的疑点（都未证实）：焦点是否真的落在 `cardRenameInput`（`activeFocus` / `Window.activeFocusItem`）；全局 `Shortcut`（`lib.open`=Enter）是否仍拦截；`renameCancelArea` z200 是否真收到 press（或 GridView/委托层吃掉）；`page.renameInputItem` 是否被 GridView 复用/销毁成悬挂对象；是否 QML 编译产物与源码不一致。
   - 复现材料：`C:/tmp/scratch/feel-verify/` 下任意含文件夹的目录（如 `media3`、`webp-media`），`Tender.exe --allow-multiple --no-hook --feel-open <dir> --feel-section library`；卡片 hover 重命名按钮 → 改字 → Enter / 点空白。
   - **硬要求**：下次用户不在时自己 e2e（允许临时开窗口/`computer`/`SendInput`/写 QTest/加诊断日志/放宽 `--feel-*` 探针参数），拿到焦点/命中/事件链证据后再改，不能只靠静态推断标完成。
   - **用户 2026-12-24 指示**：e2e 重点就放在「重命名」与下面「抽屉 tab」这两个地方，先加好调试日志/探针方便定位（例如打印 activeFocus、mouse 命中对象、drawerTab 赋值与事件是否到达）。

2. **抽屉 tab 点击无响应（播放列表 / 书签 / 文件信息）**
   - 用户截图：抽屉顶部三 tab，`书签` 高亮，点击其余 tab 不切换。
   - 已尝试但无效：① 把播放页标题改名遮罩从 page 根 z90 移入 `playSection` z15（低于 drawer z30）；② 抽屉滚轮吞掉由 `acceptedButtons: Qt.NoButton` MouseArea 改 `WheelHandler`；③ 修 `tabMouse` 重复 id（drawer 改 `drawerTabMouse`）。
   - 待验证疑点：是否有全页/局部 MouseArea 仍盖住抽屉；drawer 内 `Column` 与 tab 的 MouseArea 是否真收到 click；`page.drawerTab` 赋值或 `visible` 绑定是否被 JS 错误打断；是否整窗鼠标事件异常（与问题 1 同源）。
   - **硬要求**：同上，自己 e2e 取证（可先打印/探针确认 Pointer 命中对象）后再修。

**注意**：工作区有他人未跟踪文件（`docs/SPEC-MOUSE-LAYER.md`、`assets/cursors/*` 等，属鼠标层任务），不要动/不要提交。

## 上一轮反馈清单（2026-12-24 第五轮，已在第六轮完成；留档）

用户截图逐条反馈，下一轮第一优先做这些（按严重度）：

1. **列表循环切下一个视频直接卡死**（稳定性最高优先）：`list` 模式自动/手动切下一项卡死；查 `FeelMediaEngine` 关闭旧源/打开新源 + MF 事件/帧泵线程死锁、`openIndex` 同步阻塞、`Shutdown`；连续切 10+ 视频真机验收。
2. **抽屉 → 文件信息 一点就卡**（IMG11）：文件信息 tab 未真正可用/同步阻塞；改异步 stat/probe，不得卡主线程；文件名/路径/大小/类型/时间/分辨率/时长。
3. **滚动事件穿透**（IMG24）：播放列表/书签/文件信息抽屉内滚轮不消费，滚动/缩放穿透到背后播放页；抽屉必须吞掉 wheel（`wheel.accepted=true`/拦截）。
4. **返回/前进箭头语义改为「上一页 / 下一页」**（IMG13/14；资料库与播放页都改）：不是上一级目录/目录历史，而是浏览页历史；tooltip、Alt+←/→、`playToolbar` 两箭头一起改。
5. **重命名输入溢出 + 点空白不退出**（IMG15）：超长文件名不得画出输入框圆角；点击输入框外空白必须取消重命名（用户实测仍不返回，查 overlay 命中与事件传播）。
6. **资料库卡片文件名溢出**（IMG17）：长文件名溢出卡片圆角/边界；需省略/裁剪（含选中/hover）。
7. **悬停 tooltip 出界/溢出全修**（IMG18/21/22）：资料库返回/前进、书签按钮、底部媒体控制条整行、图片工具栏返回/前进；统一按窗口边界 clamp 或改为上方显示，不挡/不被裁。
8. **大目录返回加载慢**：参考旧 Feel 优化（worker 扫描 + requestId 丢过期结果、GridView 虚拟化、一次性灌 model、缩略图/OCR 异步增量、不在 UI 线程做 IO/stat）；1200+ 项返回目录不能冻结。
9. **模式/倍速改上弹列表**（IMG19/20）：`单曲`、`1.0×` 点击不再循环切换，改弹出列表选中（不支持的倍速禁用）；`M`/`[`/`]` 保留。
10. **音量图标滚轮直接调音量**（IMG23）：悬停音量图标滚轮 ±volumeStepPct 并显示 OSD；调音量解除静音。
11. **全屏退出不只 Esc**（IMG12）：加可见退出按钮/移到边缘显示按钮或双击/F 切换等（保留 Esc）。
12. **Toast 上移**（IMG16）：收藏等 toast 再上移一点，别压 `1 / 1259` 底部文本。
13. 备注：临时测试热键 `Win+F` 打开 Feel（原 Win+Shift+F；用户 2026-12-24 确认**保留不移除**）；`Win+Shift+L` 为 Tender 待机切换。

## 0. 仓库与工作区状态（先读）

- 仓库：`C:/Users/37549/Desktop/Vibe Coding/useful/Tender`。
- `main` HEAD = `a5c1c59`（peer 已提交的 capture/start 修复链在 `0d00a21` 之上）。
- **工作区未提交 WIP = 任务 8 全部 Feel 改动 + 2026-12-23 晚/24 轮修复待机与 UI**（均未 commit、未 push）：
  - 新增：`src/core/FeelMediaEngine.{h,cpp}`、`src/shell/FeelVideoItem.{h,cpp}`、`qml/StandbyWindow.qml`。
  - 修改：`CMakeLists.txt`、`src/main.cpp`、`qml/components/FeelIcon.qml`、`qml/pages/FeelPage.qml`、`src/core/FeelService.{h,cpp}`、`src/core/FeelStore.{h,cpp}`、`src/core/Settings.{h,cpp}`、`src/shell/HotkeyState.{h,cpp}`、`src/shell/HotkeyHook.{h,cpp}`、`src/shell/ShellController.{h,cpp}`、`tests/test_core.cpp`、`docs/HANDOFF-FEEL.md`、`docs/SPEC-FEEL.md`。
- **dist 状态**：`dist/Tender.exe` 与 `build/release/Release/Tender.exe` 同 sha256 = `381f10f44bc7b89ff6a3d5ddcd20c867e70babcc54829fe1b4943c37abc6e17d`（本会话 deploy，PID 16000；含全部未提交 WIP + 待机 + 滚轮修正 + 测试热键改 Win+F；**未推远端**）。
- 构建/部署前仍按旧规矩：先确认无 `cmake/cl.exe` 在跑，共享 build 目录不并行。

## 1. 本轮验证与修复（2026-12-23 第三轮）

已完成并**实测**：

1. **视频黑屏 / 时长 0:00（根因修复）**
   - 现象：`FeelMediaEngine` 打开 clip.mp4 窗口全黑、时长 0:00（`FeelProbe` M0 对同一文件正常）。
   - 根因：`FeelMediaEngine::Impl::ensureGraphics()` 缺 `MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET)`（M0 `FeelProbe` 有）。
   - 修复：`FeelMediaEngine.{h,cpp}` 加 `mfInit` 标志，`ensureGraphics` 调 `MFStartup`，析构 `MFShutdown()`。
   - 验证：Scratch 打开 clip.mp4，视频出帧（蓝底白块）、进度 0:01/0:02、播放/暂停按钮正确；Space 暂停、Right 快进 seek、Down 音量（OSD 75%）、`]` 倍速（toast 1.25×）、`B` 书签弹窗均已实测。
2. **资料库卡片 hover 按钮闪动 + 圆角裁切（用户反馈）**
   - 根因：`visible: cardMouse.containsMouse` 在指针进入子按钮（renameMouse/deleteMouse）时父 MouseArea 失去 hover → Row 隐藏 → 指针又落回卡片 → 无限闪；卡片圆角半径 28，按钮边距 8 落在圆角外。
   - 修复：`card.hovered` 合并 `cardMouse/renameMouse/deleteMouse/favMouse` 的 containsMouse；hover Row 与收藏按钮边距 8 → 12。
   - 验证：真实指针悬停卡片→移入重命名按钮，1 秒后按钮仍显示（不闪），圆钮完整在圆角内。
3. **资料库重命名 UI（用户反馈：“首先居中，其次只改下面”）**
   - 修复：`qml/pages/FeelPage.qml` 标题栏输入框仅在 `page.section !== "library"` 显示；资料库下标题文本点击重命名禁用（`enabled: ... && page.section !== "library"`）；卡片内 `cardRenameInput` 改 `verticalAlignment: TextInput.AlignVCenter`。
   - 验证：资料库点卡片重命名 → 标题栏保持普通文本 `clip.mp4`，仅卡片内联输入框出现且文字垂直居中。
4. **OCR 中文搜索匹配**
   - 现象：WinRT OCR（zh-Hans-CN）返回中文带字间空格（`测 试 图 片 你 好 世 界`），直接 `contains("测试图片")` 不命中。
   - 修复：`FeelService.cpp` 加 `compactForSearch()`（去所有空白），OCR 匹配时对 OCR 文本与 query 都去空白后 `contains(..., Qt::CaseInsensitive)`。
   - 验证：`--ocr-probe` 对 `C:/tmp/scratch/feel-verify/ocr-media/ocr_test.png` 识别成功（431ms，zh-Hans-CN）；Feel 资料库搜索“测试图片”保留该卡片、搜索“不存在xyz”→ 0/1 且“没有匹配的项目”。`feel.db` `ocr_cache` 确认写入 raw 文本。
5. **WebP（用户指出没加待办）**
   - 事实：本机 Qt 6.8.3 安装**没有 qwebp 插件**（`C:/Qt/6.8.3/msvc2022_64/plugins/imageformats` 仅 gif/ico/jpeg/svg，dist 同）；`QImage::load("photo.webp")` 失败；Windows WIC（WPF BitmapImage）可正常解码 webp。
   - 修复：`FeelService.cpp` 用 `QImageReader::supportedImageFormats()` 判断 Qt 不支持的图片扩展名（webp/avif/heic/tif 等）：缩略图 worker 从“仅 video”扩展为“video + Qt 不可解码 image”，走 `FileManagerService::shellThumbnail(path, 320)` 写 `feel-thumbs/<sha1>.png`；播放页 `setCurrentFile` 对不可解码图片异步 `shellThumbnail(path, 1920)` 写 PNG 缓存，`imageUrl()` 返回该缓存路径（`m_imageFallbackPath`）。
   - 验证：`webp-media/photo.webp`（PIL 生成）播放页正常显示蓝矩形+橙圆；资料库卡片显示缩略图。
6. **播放页滚轮缩放（用户反馈“没响应鼠标滚轮”）**
   - 现状代码：`canvasMouse`/`videoMouse` 的 `onWheel` 同时取 `angleDelta` 与 `pixelDelta`（先 y 后 x），并设 `wheel.accepted = true`。
   - 实测：真实桌面点击激活 canvas 后滚轮 → 诊断 toast 显示 `wheel -120/0`，视频 `scale` 生效（已移除诊断 toast/console.log）。**注意**：`MouseArea.onWheel` 依赖真实 hover（`contains`）；合成 `WM_MOUSEWHEEL`/`scroll` 在窗口未激活/光标未进入时不会触发。最后对图片页做桌面注入的一次复测仍显示 100%（同一次会话窗口被用户同时操作/焦点竞争，未定论）→ 下轮先干净复验一次图片滚轮。
   - 踩坑：把 `WheelHandler` 挂在 canvas 或 page root 都收不到（会被上方 MouseArea 吞 wheel）；不要改回该方案。
7. **构建/测试**
   - `cmake --build --preset windows-msvc-release --target Tender TenderTests --parallel 8` 成功（最后一次全量 QML 编译 12:42，exe 12:47 仍在 build）。
   - `ctest --preset windows-msvc-release -R core --output-on-failure`：在修复 `play.toggle` 断言后通过（1/1，60.58s，131 tests passed + 之前唯一失败项已修）。**webp/rename/wheel 改动之后只重新编译了 Tender/TenderTests，未再跑全量 ctest**；下轮提交前建议再跑一次。
   - 已有失败项提醒：`fileManagerF5Actions` 在锁屏/无剪贴板会话可能失败（环境相关 pre-existing）。

## 1-A. 2026-12-23 晚 ~ 12-24 轮：Tender 待机 + UI 修正（已完成、已 deploy，未提交）

1. **Windows 黑屏/鼠标不恢复根因**：注册表 `HKCU\Control Panel\Desktop` 中 `ScreenSaveActive=1`、`ScreenSaveTimeOut=180`、`SCRNSAVE.EXE=scrnsave.scr`（纯黑旧屏保）。已手工关掉（`ScreenSaveActive=0`）；Tender 启动时 `disableWindowsScreensaver()` 关闭系统屏保、退出时按原值恢复。
2. **Tender 自有待机 `StandbyWindow.qml`**（`standbyWindow`）：
   - 自动进入：`ShellController::onStandbyIdleTick()` 每秒 `GetLastInputInfo`，闲置 ≥ `standby.timeoutSec`（默认 180，`config.ini` 可调；`standby.enabled` 可关）；全屏前台应用、录屏/截图 overlay、铜雀锁定、Away 活动时跳过。
   - 手动：全局热键 `Win+Shift+L`（`HotkeyState`/`HotkeyHook` → `standbyTapped`）切换；托盘右键菜单「进入待机」。
   - 退出：`Win+Shift+L` 或用时 30ms 轮询 `GetLastInputInfo` 与光标位移（≥4px）→ `exitStandby()`；点击表面同样退出；进入后 400ms 宽限防热键松键误退。
   - 黑幕显示时钟/日期/提示，期间持 `ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED`（显示器和系统不真睡，恢复=瞬时隐藏窗口）。
   - 实测：deploy 后闲置自动显示 `Tender 待机` 窗口；注入一次鼠标移动后 0.2s 内 `vis=False`。
3. **Feel 上一轮 UI 修正（已 deploy）**：
   - 资料库删「资料库」大标题，返回/前进+面包屑行移顶部；排序图标下移筛选行右侧，扩展名菜单并入排序菜单。
   - 卡片重命名 `TextInput` 改 `anchors.verticalCenter`（不再 `anchors.fill` 依赖 `verticalAlignment`）；资料库 section 新增 `renameCancelArea`（z 200）点输入框外取消改名；卡片输入失焦改 `cancelRename()`。
   - 地址栏行 `z:6` 修 tooltip 被 chips 压住；图片工具栏左侧加返回/前进目录按钮；`lib.back/forward` context 改 `global`（播放页也响应 Alt+←/→）。
   - **滚轮缩放根因**：QML 调 `Feel.setZoom(...)`（Q_PROPERTY WRITE setter 非 Q_INVOKABLE）失败；改为 `Feel.zoomIn()/zoomOut()`（图片/视频两处）。
4. **验证**：`cmake --build --preset windows-msvc-release --target Tender` 成功；`TenderTests` 成功；`ctest -R core` → 131 passed，1 failed = 已知环境项 `fileManagerF5Actions()`（CutRole 剪贴板）。Standby 窗口可见→鼠标移动退出已实测；其它 UI 未前台目检（用户要求）。
5. 临时测试热键：打开 Feel 已由 `Win+Shift+F` 改为 **`Win+F`**（`HotkeyState`/`HotkeyHook`/`ShellController`），用户 2026-12-24 确认保留不移除。

## 2. 已实现功能（对照 SPEC，截至当前 WIP）

- §5.3 资料库：卡片网格+缩略图（含 webp 等 shell 回退）、文件夹卡、面包屑+历史栈（≤50）返回/前进 Alt+←/→、筛选行（chips/扩展名/搜索 Ctrl+F）、OCR∪文件名∪目录名搜索、收藏、重命名（仅卡片内联输入）、回收站删除（单/多选）、选择模式/涂抹多选、移入 F7、空态四态。右键菜单**未做**。
- §5.4 设置：跳转步长/音量步长/默认播放模式/OCR 开关/直接删除；日志按钮**未做**。
- §5.6 快捷键：资料库/全局/播放动作均已 implemented，按 page context 门控；帮助页键帽点击改绑 + 捕获遮罩。
- §5.7 OCR：1 线程 OCR pool 串行、generation 取消、只跑图片、`ocr_cache(path,mtime,size,text)`、F5 清缓存、关闭 OCR 清 search/取消任务、中文空白归一化搜索。WinRT 中文识别已实测。
- §5.2 播放：MF Media Engine frame-server（33ms tick → TransferVideoFrame → QImage → FeelVideoItem），MFStartup 已修；自动播放、Space 暂停、视频 ←/→ seekStep、非视频 ←/→ 上下个、↑/↓ 音量、M 模式循环、[/] 倍速（跳不支持档）、E 收藏、B 书签弹窗、滑块 seek、音量/静音 OSD、视频单击 230ms 播放/暂停、双击全屏、滚轮/=/− 缩放、拖拽平移、旋转与缩放作用 videoHolder、抽屉三 tab（播放列表/书签/文件信息）、书签增删跳转。

## 3. 任务 8 剩余缺口 / 未完成 parity

- 播放交互细节：**进度条悬停视频预览帧（70ms 防抖 180×132）——用户 2026-12-24：旧 Feel 实现后段帧是黑的，必须优化取帧方案（seek 后等 FIRSTFRAMEREADY/泵帧取帧、不复用旧帧/黑帧；不能照抄旧 Feel）**、长按 ←/→ 临时 0.5×/2×（280ms + GetAsyncKeyState）、书签刻度在进度条上、点击/双击/拖拽阈值精调、`once` 首帧黑帧确认（FIRSTFRAMEREADY + 泵帧）。
  - 已完成/已拍板：倍速/模式上弹列表已做；**底栏内联滑块用户确认保留（不做悬停竖向滑块）**；图片滚轮缩放已复验通过；临时热键 `Win+F` **保留不移除**。
- 视频旋转渲染：rotation 作用在 videoHolder（QML transform）需实测；音频无视频输出。
- OCR：中文/空格路径已测中文图；空格路径未单独测；OcrService 本身对 webp 不支持（QImage.load 失败）——若要 OCR webp 需走 WIC 解码。
- 日志：`logs/feel.log` 1MiB×3 轮转 + 设置页「打开日志文件/目录」按钮未做。用户 2026-12-24 指示：e2e 时先把调试重点放在重命名与抽屉 tab 两处（加日志方便调试）。
- 帮助页已知限制/鼠标触摸板说明可补全；改绑捕获键名映射（`=`/`-`/`[`/`]`）需实测 `QKeySequence::PortableText` 往返。
- 右键菜单（媒体：打开/移入/重命名/删除；文件夹：重命名/删除）未做。
- 打开方式链路（openWithExecutable → 第二实例 `feel-open:`）真机端到端未验。
- README / SPEC 状态更新、M5 全量验收（媒体矩阵/性能/旧 feel.db 导入）未做。
- 旧 Feel `config.json` 一次迁移（§4.2 键表）未做。
- 内存 LRU 缩略图 provider/`FeelThumbProvider` 未做（当前 QML Image 缓存 + 磁盘缓存；视频/webp 缩略图 320×180 PNG；webp 播放页回退 1920 PNG 缓存）。
- 窗口释放/占用实测（切文件/删除/重命名/移入前 `setCurrentFile("")` → `m_engine->close()`）未验。
- 本地库/图片 webp 回退缓存（`feel-thumbs/<sha1>.png` 与 view1920 缓存）无清理策略，旧文件会累积。

## 4. 用户已拍板的 UI/架构规则（后续不要违反）

1. 独立窗口 `FeelWindow`（对齐 FileWindow），不放进开始屏卡片，只保留设置页入口。
2. 标题栏拖动、8 向 resize、最小化/最大化/关闭、贴边吸附 + Snap Assist、Win+方向键、几何动画统一 `App.animateWindowGeometry(120ms, Expressive.curveMain)` + surface 0.97→1 settle；F 全屏，Esc 退全屏 → 关浮层 → 关窗。
3. 图标：Feel 独立播放三角图标；按钮按 Feel 风格用 `FeelIcon` 图标按钮 + tooltip/键帽提示，不要纯文字按钮；空态用图标+文字 pill。
4. 空态：`StageEmptyState` 统一（居中、无灰底边框、一主一次）。
5. 工具栏：图片工具栏独立 strip 不遮图；排序图标在资料库标题行右侧；顶部打开文件夹只出现一次、刷新在顶栏。
6. 页间切换：旧页淡出+左移 24，新页淡入+从方向侧 36 滑入，220ms curveMain；reducedMotion 关闭。
7. 删除：回收站（`FOF_ALLOWUNDO`），`directDelete` 仅跳过确认；删除当前媒体先释放 QML/引擎源再删。
8. 触控板缩放发出 `-`/`=`，`play.zoomIn="="`、`play.zoomOut="-"` 默认绑定保留。
9. 资料库目录权威 = `Feel.libraryPath`（D9），播放队列/当前播放不拖回库目录。
10. 打开文件夹 picker = 导航资料库；CLI `--feel-open <dir>` = 扫描并打开首个媒体；文件入口跟随父目录并 push 历史。
11. 下载/部署硬规矩：构建+ctest 通过后自动部署 dist（停 dist 进程 → 复制 exe → 恢复 Shell_TrayWnd → 清 env → Start-Process dist → 核 sha256）；SSH 443 推送 `ssh://git@ssh.github.com:443/Offblink/Tender.git main:main`，随后 fetch 更新 origin/main tracking。
12. **用户 2026-12-23 反馈新增**：资料库卡片重命名只允许改卡片内联输入（居中），标题栏不要同时出现第二个输入框；卡片 hover 按钮不能闪动/被圆角切。

## 5. 关键实现细节 / 本轮踩坑

- `SHFileOperationW`/`FO_MOVE`：`#define NOMINMAX`、`WIN32_LEAN_AND_MEAN` 后再 include `<windows.h>` + `<shellapi.h>`。
- TextMetrics 无 `advanceWidth(text)`：设 `measure.text` 读属性。
- QML 模块不含 QtQuick.Layouts 部署，不要 `import QtQuick.Layouts`。
- `edit` 工具 EBUSY：共享工作区有 cl.exe 构建时锁源文件；等构建结束再编辑；**peer 并发构建会撞 LNK1104（实测 FeelService.obj 被锁）**，先问 peer/等结束。
- FeelMediaEngine：MF Media Engine frame-server；必须 `MFStartup`；`MF_MEDIA_ENGINE_EVENT_PAUSED` 不存在（用 `..._PAUSE`=9/PLAY=8/PLAYING=13/SEEKED=17/DURATIONCHANGE=21），FIRSTFRAMEREADY=1009；M0 细节见 SPEC §6.4。
- 图片缩略图：Qt 自带 imageformats 无 qwebp；用 `QImageReader::supportedImageFormats()` 动态判断；shellThumbnail 走 Windows WIC 可解 webp。
- OCR 中文 WinRT 输出带字间空格；搜索必须去空白比较。
- 滚轮：MouseArea 在 hover 时会吞掉 wheel，根级 WheelHandler 收不到；必须用 MouseArea `onWheel` 且窗口真实激活/指针进入。合成 `WM_MOUSEWHEEL` 在未 hover 时 `contains=false` 会被忽略；`win.scroll` 在窗口未聚焦/被盖时也不可靠。验证滚轮前先 `AppActivate(pid)` + 真实 `computer.click` 命中 canvas。
- 桌面自动化干扰：用户/peer 可能同时操作同一台桌面（关闭窗口、点 tab、抢焦点、Win 覆盖窗口）；用 `--grab-window` 自抓或尽快在单次 eval 内完成，勿把 scratch 窗口当独占测试台。`console.log` 在 Windows GUI 子进程默认进 OutputDebugString（需要 `QT_ASSUME_STDERR_HAS_CONSOLE=1` 才进 stderr）。
- 测试 `fileManagerF5Actions` 锁屏下因 CutRole/剪贴板失败（既有环境失败）；Feel 单测单独跑需 PATH 加 `C:/Qt/6.8.3/msvc2022_64/bin`（或走 ctest）。
- Scratch 资源：`C:/tmp/scratch/feel-verify/`（app/、cfg*/、media/、media2/、media3/、ocr-media/ocr_test.png、webp-media/photo.webp、deploy.ps1、截图 smoke_video*.png/webp_play.png/webp_lib.png）；`media2/clip.mp4` 2 秒 320×240；`media3` 40 张 png + clip；`ocr-media/ocr_test.png` 是中文“测试图片 你好世界 / Feel 媒体查看器 OCR 测试”。
- `--feel-probe` 是 M0 独立引擎探针（不受 FeelService 影响）；`--ocr-probe <image> <out.json>` 的 positional 第一个是输出 JSON（别把输出写在图片位置）。
- **QML 调 C++**：`Q_PROPERTY(... WRITE setZoom)` 的 setter 不能直接从 QML 当方法调（`Feel.setZoom(...)` 抛错静默无效）；要加 `Q_INVOKABLE` 或调现成 `Q_INVOKABLE`（`zoomIn()/zoomOut()`）。
- **tooltip 被同级行压住**：QML 的 `z` 只在同一 parent 内比较；面包屑 Row 的 tooltip z=300 仍会被后绘制的 filterRow（z=2）盖住，必须提升外层 Row 的 z（已设 `z:6`）。
- **旧屏保**：`HKCU\Control Panel\Desktop` 的 `ScreenSaveActive=1 / ScreenSaveTimeOut=180 / SCRNSAVE.EXE=scrnsave.scr` 会造成 3 分钟纯黑屏且用户报鼠标不恢复；Tender 启动时 `SPI_SETSCREENSAVEACTIVE` 关闭，退出恢复。Tender 待机用 `StandbyWindow` + `GetLastInputInfo`/`GetCursorPos` 30ms 轮询；Win+Shift+L 切换；`ES_DISPLAY_REQUIRED` 保持显示器不真睡。
- 新增热键都在 `HotkeyState::onKey` 的 Win 组合分支（`KeyF` = 临时打开 Feel（Win+F，原 Win+Shift+F），`KeyL` = Win+Shift+L 待机），经 `HotkeyHook` 新信号转 `ShellController`；改共享 `HotkeyState`/`HotkeyHook` 后会触发 C++ 重编 + `TenderTests`。

## 6. 恢复工作的验证顺序

1. 先确认无 peer 构建/部署；`git status` 看是否只有 Feel 文件。
2. 提交前先 `ctest --preset windows-msvc-release -R core --output-on-failure`（本轮最后 QML/webp 改动后未重跑全量）；再增量构建 `Tender TenderTests`。
3. 复验清单：
   - 图片页真实滚轮缩放（AppActivate + 桌面 click canvas + scroll，看 100%→110%）。
   - 视频控件：Space/←/→/↑/↓/[/]/B 书签/模式 M；bookmark 输入框用真实点击输入（之前用 `win.type` 无焦点导致字母触发快捷键）。
   - OCR：搜索“测试图片”命中、“不存在xyz”过滤；F5 清缓存重跑。
   - WebP：播放页与资料库缩略图（`--feel-open webp-media/photo.webp`，`--feel-open webp-media --feel-section library --grab-window feelWindow`）。
   - 帮助页改绑（点击键帽→捕获→按新键→confirm `feel.shortcuts` 持久化与冲突提示）。
4. 通过后只提交本会话文件，新文件需 take：`CMakeLists.txt`、`qml/components/FeelIcon.qml`、`qml/pages/FeelPage.qml`、`qml/StandbyWindow.qml`、`src/core/FeelService.{h,cpp}`、`src/core/FeelStore.{h,cpp}`、`src/core/FeelMediaEngine.{h,cpp}`、`src/core/Settings.{h,cpp}`、`src/shell/FeelVideoItem.{h,cpp}`、`src/shell/HotkeyState.{h,cpp}`、`src/shell/HotkeyHook.{h,cpp}`、`src/shell/ShellController.{h,cpp}`、`src/main.cpp`、`tests/test_core.cpp`、`docs/HANDOFF-FEEL.md`、`docs/SPEC-FEEL.md`；然后 deploy/verify sha256；SSH443 推送后更新 origin/main tracking。
5. 剩余缺口按 **文首「下一轮优先完成（2026-12-24）」→ §3** 顺序推进；优先验证：列表循环切视频卡死、文件信息卡死、抽屉滚动穿透、返回/前进上一页语义、重命名溢出/点空白取消、卡片长文件名溢出、tooltip 出界、大目录返回速度、模式/倍速上弹列表、音量滚轮。

## 7. 技能/流程参考

- 技能 `tender-feel-native-rewrite`（同步更新本文件到 skill 描述即可）；`report-member-chapter-append`、`tender-filewindow-*` 等仅作窗口行为参考。
