# Tender

Tender（原 Wag）是 Windows 11 上的子操作系统 —— 不是换皮主题，而是自己长出一整套桌面：开始屏幕、替代任务栏、切换器、文件窗口与桌面图标层、通知接管、Win+R、任务管理器、铜雀应用锁、凤辣子使用时长、动态壁纸、文件解锁、截屏/录屏/OCR/滚动截屏、Win+H 本地语音输入、内置媒体查看器 Feel、以及统一的「附近」（聊天 / 文件传输 / 信使）都在这一个 exe 里。原生 **C++20 + Qt 6（Qt Quick / QML）+ Win32 + OpenCV**，视觉采用 M3 Expressive（弹簧 / 形状 / 圆角 / 玻璃）。不注入进程、不改系统文件、不需要管理员权限、不引入 WebView。人脸与语音模型不随安装包分发，首次使用时按需下载。

![开始屏幕](docs/shots/start.png)

## 功能

- **开始屏幕（Win）**：M3 Expressive 磁贴网格、置顶区、可翻面时钟磁贴、提醒卡片、状态统计卡片、天气卡片（whereami Wi-Fi 定位 + 上知数据源）、铜雀应用锁卡片、凤辣子使用时长卡片、帮助卡片（面向小白的上手指南，含快捷键速查与各功能入口）、电源菜单（关机/重启）；顶部卡片（时钟 / 提醒 / 天气 / 状态 / 铜雀应用锁 / 凤辣子 / 帮助）按行左对齐排布：同一行内紧邻卡片宽度与间距排列，拖动可在行内/行间换位，也可直接拖到下方另起一行（无需先填满上一行），松手自动归位并持久化到 `start.cardLayout`（缺省位置按 `start.cardOrder` 自动换行生成）；枚举开始菜单 `.lnk` 与 UWP 应用（`shell:AppsFolder`）；「已置顶」与各组应用卡片均支持按住拖动排序（按网格流式重排，非自由摆放；已置顶顺序写回 `start.pinned`，各组应用顺序写回 `start.appOrder`）；提醒卡片可拖动区域覆盖标题与列表下方空白（列表项可拖动、点击仍编辑，勾选与新建按钮保留原交互）；右键菜单提供打开文件位置、置顶到开始屏、固定到任务栏。
- **搜索**：应用按前缀/词首/子串/组名/拼音排序，忘了切输入法也能用全拼、首字母或空格分隔搜索（`xiangji` / `xj` / `xiang ji` → 相机），无直接匹配时支持拼写纠错（`xiangjii` → 相机、`edeg` → Microsoft Edge、`像机` → 相机）；搜索框内联显示当前候选（`query ➡ 候选` / 前缀补全），`↑/↓` 在候选列表中移动选中项，`Enter` 打开当前候选，`Tab` 仅把当前候选补全到搜索框，`Ctrl+Enter` 用默认浏览器打开 Bing 搜索；全机文件与文件夹通过本机 Everything IPC 检索并与应用分区显示。
- **Charms（Win+C）**：右侧玻璃控制中心，从右侧滑入（右→左）展开、滑出收起，再次 Win+C、Esc 或点击外部关闭，内容超出时可上下滚动。分三组：**开关**（Wi-Fi、蓝牙、移动热点、音量静音、亮度；热点与亮度按可用性显示，开关带实时状态副标题）、**工具**（截屏 / 录屏 / OCR / 滚动截屏直达对应模式、语音输入 Win+H、附近）、**会话**（锁定屏幕、待机、关机 / 重启带确认、设置）。
- **设置（Win+S）**：快捷键直接打开 Tender 设置页（可在设置页的「热键与切换器」关闭）。
- **切换器**：Alt+Tab 竖排玻璃卡片；Win+Tab 半透明粘性卡片网格；支持 `DwmRegisterThumbnail` 实时缩略图（`switcher.thumbnails` 控制）；不接管虚拟桌面。
- **替代任务栏（可选）**：隐藏原生任务栏并预留工作区；开始按钮、固定应用与运行窗口（点击最小化/激活、滚轮切换、右键菜单、拖动重排 + 磁吸让位）；窗口过多时自动收缩并支持横向滚动（滚轮 / 箭头 / 活动窗口自动滚入），悬停显示完整标题；托盘区包含系统托盘溢出、Wi-Fi/蓝牙/移动热点、音量/亮度、电池/电源、时间日期（连接/音量/亮度/电池四个图标可按住拖动重排 + 磁吸让位，顺序持久化到 `taskbar.trayOrder`；点击时间区域弹出月历，支持月份切换与回到今天）；全屏窗口时自动隐藏；退出或 `--restore-taskbar` 恢复原生任务栏。
- **日历与状态**：点击任务栏时间弹出月历（周一开始、今日/选中高亮、前后月切换、回到今天；支持方向键选日、PageUp/PageDown 或滚轮翻月、Home/T 回到今天）。每条状态有日期、可选标题和状态类型（开心、兴奋、期待、浪漫、感恩、平静、放松、专注、疲惫、难过、焦虑、生气，每种映射到固定颜色）；同一天可多条，按当天手动顺序排列（悬停行可置顶 / 上移 / 下移，点击行编辑，删除需二次确认）；月历日期下方显示当天状态颜色点（最多 3 个，更多显示 `+`），今天有状态时任务栏时钟旁显示色点。开始屏幕显示本月状态统计卡片与统计页（按记录次数：状态记录数、有记录天数、使用状态数、状态分布与明细）。数据保存于 `%APPDATA%\Tender\states.json`（首次启动自动迁移旧 `schedules.json`）。
- **提醒**：开始屏幕「提醒」卡片按时间排序显示每条提醒（同一时间的单次提醒按日期由早到晚），支持当日完成勾选；每条有标题与单个 `HH:mm` 时间（上下滚动刻度选择），重复预设为单次 / 每天 / 工作日 / 周末 / 自定义星期几；单次日期复用月历组件选择，不选日期时自动确定为最近一次。到点弹出 Tender 通知卡片并播放专属提醒铃声；卡片不自动消失，支持延后（1–120 分钟，只记录延后到期时间、不改原始时间）、Get It 完成本次、下次别叫我（循环提醒可用，仅跳过最近一次，之后自动恢复）；循环类按当天完成、次日恢复，单次完成后保留为已完成。支持休眠/唤醒后补提醒。数据保存于 `%APPDATA%\Tender\routines.json`。
- **通知接管（可选）**：逐应用 `ShowBanner=0` 隐藏原生横幅，通过 Windows `UserNotificationListener` 轮询捕获通知，在右下角显示 Tender 自绘卡片（5 秒自动收起，点击打开来源应用，`Get It` 先渐隐再收起并从通知中心移除）；多条通知从下往上填充，新通知出现在底部，已有卡片平滑上移/下移，仅新出现的卡片渐显；窗口高度同步动画。Win+N 打开右侧滑入的通知历史面板（列出当前提醒与历史通知，支持点击打开来源应用、单条清除与全部清除，历史持久化到 `notification-history.json`）。接管只隐藏横幅，Windows 仍会播放系统通知提示音，Tender 不重复播放；设置页「测试通知」仍播放系统提示音。
- **专属铃声**：提醒、附近来信、文件传输完成、截屏/录屏保存与低电量各有独立内嵌铃声（提醒：三音上行的暖铃；来信：F#6→D6 两音下行铃；传输完成：滑音 + 马林巴两音；截屏/录屏保存：轻快门 + 确认音；保存失败：低沉双击）；设置 → 通知可开关与试听（`sound.enabled`）。系统接管通知仍由 Windows 播放原生提示音，Tender 不重复播放。
- **截屏 / 录屏 / OCR / 滚动截屏**：PrtSc 打开遮罩，顶部切换截屏 / 录屏 / OCR / 滚动截屏四种模式（Alt+PrtSc 截取当前窗口）；支持矩形 / 窗口选区、标注、复制、另存；录屏控制条可拖动，录屏中仍可截屏 / OCR / 嵌套编辑；滚动截屏自动滚轮并拼成长图（避开固定顶 / 底栏，上限 25 屏 / 16000 px，可随时停止）；OCR 使用 Windows 本地识别。保存后弹提示并播放专属铃声。
- **Win+H 语音输入**：接管 Win+H，使用本地离线 SenseVoice + Silero VAD + CT-Transformer 标点，边说边通过 SendInput 写入当前输入框；底部 HUD 只显示 4 条跃动条形图（不显示文字、不抢焦点），Esc 取消。首次使用时自动下载约 300 MB 模型到 `%APPDATA%\Tender\models\voice`；设置页可关闭接管 / 自动标点或手动下载模型。
- **媒体查看器 · Feel**：内置图片 / 音频 / 视频查看与播放（Media Foundation），支持媒体库卡片网格、文件夹与面包屑、筛选 / 搜索 / 收藏 / 重命名 / 选择模式 / 移动 / 回收站删除、视频首帧缩略图缓存、悬停进度预览、长按变速、图片旋转持久化与 OCR；设置 → 媒体查看器可接管常见图片 / 视频 / 音频默认打开（写 Win11 UserChoiceLatest 哈希并备份，关闭或退出恢复原关联）。
- **附近（原离开一下 + 附近传输）**：开始屏只剩一张「附近」卡片，点进去是设备与会话的三级页面：顶部「附近传输」开关启用后通过 BLE / 局域网自动发现附近设备，靠近的设备会直接出现在列表里；点进设备会话即可聊天，聊天框右侧「发送文件」按钮把文件发给对方（临时热点直连、断点续传、对方无需确认、结束后自动恢复原热点与 Wi-Fi），文件以卡片形式记录在会话里，收到的文件同时通知并落到接收目录。可选「信使」开关开启后，已信任设备发来的消息由本地 OpenAI 兼容 LLM Agent 自动处理并回复（文件工具：移动 / 复制 / 重命名 / 删除 / 搜索等；默认写前备份、删除进回收站并记录审计日志）；API 可填本地端点完全离线。
- **应用内更新**：设置 → 关于 → 更新 支持自动检查（启动后每天一次，`update.autoCheck`）与手动「检查更新」；发现新版本后可一键下载 GitHub 发布包的 Windows 压缩包、解压并原地替换当前程序目录后自动重启，配置与数据保留在 `%APPDATA%\Tender`。
- **自定义光标 / 放大镜**：设置 → 鼠标可启用 16 状态 Glass/Neon 自绘光标（SetSystemCursor，崩溃标记与一键恢复 Windows 光标）；按住 Ctrl 约 220 ms 临时放大光标附近（30fps，可调倍率 / 尺寸 / 偏移）。
- **待机（屏保）**：闲置达到设定时间（默认 180 秒）或按 Win+Shift+L / 托盘菜单进入纯黑待机画面，只显示时间、日期与唤醒提示；移动鼠标、点击或按任意键立即唤醒。待机中达到闲置锁屏时间时不会自行退出或亮屏：锁屏在黑屏背后待命，唤醒后直接显示锁屏。待机与附近无关，无论信使是否开启都按此生效，可在设置 → 锁屏的「闲置锁屏」区开关。全屏应用、录屏 / 截屏遮罩与铜雀锁定期间自动跳过；启动时关闭旧式 Windows 黑屏屏保，退出时恢复。
- **闲置锁屏**：设置主 PIN 后，无操作默认 10 分钟（可在铜雀页面调整或关闭），或按 Win+Shift+P / 托盘「锁定屏幕」立即进入全屏锁屏：先显示安静的封面页（清晰固定插画背景 + 大时钟日期 + 头像与名字；上滑时背景随进度渐进变模糊），点击、上滑、滚轮上滚、方向上键或按其他任意键（含空格、回车）才展开解锁面板（头像 + 玻璃卡片）；展开后立即像应用锁一样自动开始可用的人脸 / 指纹识别（封面页本身不会开启摄像头或指纹传感器，直接键入 PIN 也不启动；点击识别图标或按空格键可重新开始；输 PIN 自动取消生物识别），按 Esc、下滑、滚轮下滚或方向下键回到封面页并停止识别；支持主 PIN、主人脸与 Windows Hello 指纹解锁；待机中继续无操作会在黑屏背后进入锁屏待命（待机不退出、屏幕不亮），唤醒时直接显示锁屏；锁屏界面无操作达到待机时间后同样进入待机，唤醒回到锁屏。锁屏期间隐藏 Tender 自身窗口并拦截 Win 组合键、Alt+Tab、Alt+Esc、Alt+F4、Ctrl+Esc。自绘锁屏不是 Windows 安全锁屏：Ctrl+Alt+Del 可打开系统安全界面。
- **铜雀指纹解锁**：应用锁遮罩与敏感操作弹窗（改 PIN、删人脸、退出 Tender 等）除 PIN、人脸外新增 Windows Hello 指纹（WBF 验证，不保存指纹数据；无设备/未录入/关闭时自动隐藏）。
- **低电量接管**：设置 → 电池开启后接管 Windows 低电量通知，弹出 Tender 电池卡片与专属铃声并写入通知历史；接管期间关闭系统低电量通知，退出或关闭后恢复（关键电量与自动休眠不改）。
- **Picker IPC**：本机 `Tender.Picker.v1`（QLocalServer）允许第三方应用（如 Breezer 浏览器）调用 Tender 文件选择器，支持打开 / 保存 / 选文件夹与多选打开（上限 100 项）。
- **Win+R 运行框**：可接管原生 Win+R；候选来自 PATH、App Paths、RunMRU 与自身历史，支持内联补全与模糊匹配（`powre ➡ powershell`）、`↑/↓` 历史、`Tab` 执行候选、`Enter` 执行原文、`Ctrl+Shift+Enter` 以管理员运行，打开时默认填入上次输入。
- **任务管理器（Win+T）**：用 Win+T 打开 Tender 任务管理器（先显示页面再采样，Esc 关闭），Ctrl+Shift+Esc 归还原生 Windows 任务管理器，两者共存：系统 CPU/内存汇总、默认按名称固定排列的树状进程表（图标、名称、PID、CPU%、内存，可展开/折叠；刷新更新数值不移动行，点击列头才重排；搜索命中时保留父子路径）、结束任务（确认后级联结束该进程及其所有子进程）；不做性能图表、启动项、服务与提权。
- **铜雀 · 应用锁**：开始屏幕「铜雀」卡片打开应用锁管理页；可锁 exe 或商店应用，设置 6 位 PIN、密保问题与恢复码，支持独立 PIN、暂停、解锁会话（同一窗口保持解锁，关闭后重开重新上锁）。被锁程序进入前台时，Tender 在全部显示器上覆盖置顶层，输入 PIN 解锁；遮罩不会因前台抖动而反复闪烁，键盘输入由窗口级输入过滤直接接收，不依赖 QML 焦点。可选**人脸识别便捷解锁**（OpenCV YuNet + SFace，模型首次使用时下载约 39 MB）：在应用锁页录入多角度人脸模板（正面 / 稍向左 / 稍向右），模板经 DPAPI 以当前 Windows 用户加密保存、不保存照片；识别全程只在后台采集，锁屏与铜雀界面不显示摄像头画面；锁屏出现后立即自动识别，连续稳定匹配直接解锁，歪脸与轻度侧脸可识别，遮挡/背光/陌生人/超时/无摄像头自动回退 PIN；主 PIN 的验证弹窗也支持人脸自动确认。解锁界面的笑脸图标位于原锁图标位置，识别失败会摇头且可点击重试，识别成功后短暂显示对勾；铜雀管理页安全卡片保留主人脸设置（状态徽标、说明、重新录入 / 删除人脸与两个开关），但不显示笑脸预览方块；规则卡片仍可录入 / 删除各规则人脸。首次启动会自动导入旧铜雀配置（`%LOCALAPPDATA%\TongQue\settings.json`）。
- **文件窗口与桌面图标层**：Win+E 打开 Tender 自绘卡片式文件窗口（圆角、自绘图标、面包屑、排序下拉、快速访问磁吸排序、框选、拖放、右键菜单与回收站视图）；可选桌面图标层（`desktopIcons.enabled`，默认关）与实验性桌面翻页（默认关）。文件窗口与文件选择窗口的贴靠 / 最大化 / 还原（Win+方向键、拖到屏幕边缘、双击标题栏）统一走 120ms 可中断几何动画，`motion.reduced` 时立即到位；Win+D 显示桌面/再按还原同样覆盖 Tender 文件窗口、设置页与浮动窗口；标题栏为 Tender 自绘拖动（不进系统 Snap 菜单），传输窗口标题栏同样自绘拖动但不贴靠；桌面上的目录快捷方式（`.lnk` 指向目录）同样可作为文件拖放目标，松手按默认移动 / Ctrl 复制 / Alt 创建快捷方式落到其目标目录。
- **桌面图标层交互**：桌面不再显示回收站图标；非 Alt 文件拖动时底部居中滑出垃圾桶（Android launcher 样式，Alt 排序不显示），拖入松手直接移入回收站（无确认；外部文件拖入桌面同样可落到垃圾桶）。修饰键按「按下时机」分流：**先 Ctrl + 拖动** = 涂抹多选（沿拖动路径扫过图标添加选中，起点已选则反向擦除；空白处普通拖 = 框选并清空、Shift + 拖 = 追加框选、Ctrl + 拖 = 涂抹）；**先 Alt + 拖动** = 排序 / 网格重排（可拖到任意网格空槽，允许留空、不强制紧凑，越界夹紧；拖动中磁吸到最近槽位、占用槽链式让位，多选作为整体块保持相对槽位平移；松手落最终槽并写入 `desktop-icons.json`，重启保持；开启「自动排列图标」时禁用自由重排）；**无修饰拖动** = 移动文件（落文件夹移入该目录、拖出窗口走原生拖放、落空白无操作）；**拖动开始后再按 Ctrl** = 复制，**再按 Alt** = 创建快捷方式（生成 `.lnk`，不移动源）；拖动开始后只切换动作，不改变拖动模式。多选后拖动任一项整批随拖（文件操作与 Alt 重排均按选中集处理）。
- **壁纸（设置 → 扩展工具）**：允许动态壁纸（GIF 动图）与静态图片（PNG / JPG / BMP / TIFF）做桌面壁纸，挂在图标层与系统壁纸层之间（D3D11 + DirectComposition），图标照常显示点击；支持在预览上拖出裁切选区、整图居中铺满、停止后恢复原壁纸。选择图片作为壁纸时，Tender 会把图片复制到 `%APPDATA%\Tender\dyn-wallpaper\` 并由副本渲染，原图片不会被占用，可自由移动 / 删除 / 重命名；旧配置启动时自动迁移为副本。
- **文件解锁**：文件操作因占用冲突（移动 / 删除 / 重命名）时自动弹出解锁窗口，扫描占用进程（Restart Manager + 句柄表），支持强制删除 / 重命名 / 移动到；先请求占用窗口正常关闭，仍占用则结束进程；无法结束时请求管理员权限排入重启队列。
- **凤辣子 · 使用时长统计（开始屏卡片 / 设置 → 扩展工具）**：原生移植 feng-lazi 前台应用使用时长统计，1 秒粒度按 exe 完整路径累计连续使用段（精确起止时刻、跨午夜拆分、亚秒余量累计、暂停/继续），排除桌面、任务栏、锁屏、系统外壳与 Tender 自身；使用时段（24 小时甘特图）、各应用占比、近 7 天三页统计；数据保存于 `%APPDATA%\Tender\usage.db`（SQLite，与旧凤辣子同 schema），首次启动自动从 `%LOCALAPPDATA%\UsageTrackerV4\usage.db`（或 V5 / 经典版最新库）只读导入，源库不动；开关与暂停状态在统计页控制。
- **剪贴板历史（Win+V）**：接管 Win+V 打开 Tender 自绘剪贴板历史面板（默认开启，可在设置 → 热键与切换器关闭）；记录文本、图片与文件列表，文件项显示路径与对应图标（文件夹与文件夹快捷方式使用 Tender 自绘文件夹图标，快捷方式带 ↗ 角标；其他文件用关联类型图标）、图片文件以缩略图作为图标，图片项显示缩略图与尺寸；支持 ↑/↓ 选择、Enter 粘贴、Del 删除单条、Esc 关闭与清空全部。选择条目会把它写回系统剪贴板、恢复原前台窗口并注入 Ctrl+V。历史保存于 `%APPDATA%\Tender\clipboard`（最多 40 条，图片另存 PNG），尊重 `ExcludeClipboardContentFromMonitorProcessing` 与 `CanIncludeInClipboardHistory` 剪贴板格式（密码管理器等可要求不记录）。
- **主题与设置**：`system` / `light` / `dark` 主题、20 色强调色、减少动效、热键/切换器/任务栏/自启开关、设置页与组件画廊。
- **键盘钩子**：`WH_KEYBOARD_LL` 拦截 Win/Alt，需要系统组合时用 `SendInput` 转发；各开关可在设置页关闭恢复原生行为。
- **音量 / 静音键接管**：拦截键盘音量 + / 音量 − / 静音键，不再弹出 Windows 原生 OSD；音量键调整系统音量 2% 并弹出 Tender 音量卡片，静音键直接切换（任务栏音量图标立即变化，不弹卡片）。设置页「热键与切换器」可关闭（`hotkey.mediaKeys`）。亮度键在部分笔记本上走 ACPI / HID 系统通道（不经过键盘钩子），无法在用户态拦截，仍由 Windows 原生处理。

## 构建

前置：Windows 11 x64、MSVC 2022 Build Tools、Qt 6.8.3（`msvc2022_64`）、CMake ≥ 3.21、Python 3、OpenCV 4.10 预编译包（默认路径 `C:/Users/37549/Tools/opencv-4.10.0/opencv/build`，可用 CMake 变量 `TENDER_OPENCV_ROOT` 覆盖）与 sherpa-onnx 2.0.4（默认路径 `C:/Users/37549/Tools/sherpa-onnx-2.0.4`，可用 CMake 变量 `TENDER_SHERPA_ROOT` 覆盖）。人脸模型（YuNet、SFace）与 Win+H 语音模型不再内嵌或随包分发，首次使用时由应用下载（支持断点续传、镜像回退与 SHA-256 校验），分别存放于 `%APPDATA%\Tender\face-models` 与 `%APPDATA%\Tender\models\voice`。`tools/package.ps1` 只复制 Qt / OpenCV / sherpa-onnx 运行时 DLL。

```bash
python tools/gen_metro_qml.py
cmake --preset windows-msvc-release
cmake --build --preset windows-msvc-release --parallel 8
ctest --preset windows-msvc-release --output-on-failure
powershell -NoProfile -File tools/package.ps1
```

产物在 `dist/`（含 windeployqt 复制的 Qt 运行时），直接运行 `dist\Tender.exe`。配置位于 `%APPDATA%\Tender\config.ini`，状态数据位于 `%APPDATA%\Tender\states.json`（迁移前旧文件 `schedules.json` 保留不删），提醒数据位于 `%APPDATA%\Tender\routines.json`，使用时长统计位于 `%APPDATA%\Tender\usage.db`，可用环境变量 `TENDER_CONFIG_DIR` 覆盖目录（首次启动自动从旧 `%APPDATA%\Wag` 复制配置与数据）。

## 安装 / 更新

`tools/install.ps1` 把 `dist/` 安装或更新到固定路径 `%LOCALAPPDATA%\Programs\Tender`（当前用户目录，无需管理员、不写 HKLM）：先停止从目标路径运行的 Tender，再原地覆盖文件并校验 `Tender.exe` 的 SHA256，最后启动新版本；`%APPDATA%\Tender` 下的配置与数据不受影响。

```powershell
powershell -NoProfile -File tools/install.ps1                 # 安装/更新并启动
powershell -NoProfile -File tools/install.ps1 -NoStart         # 只替换文件
powershell -NoProfile -File tools/install.ps1 -Check           # 只检查源/目标路径与哈希
powershell -NoProfile -File tools/install.ps1 -Target <dir>    # 覆盖安装路径（用于验收）
```

## 命令行

无参数时托盘常驻并安装键盘钩子。验收/调试常用选项（完整列表见 `--help`）：

| 选项 | 说明 |
|---|---|
| `--restore-taskbar` / `--restore-notifications` | 恢复原生任务栏 / 通知横幅并退出 |
| `--show-start` / `--show-charms` / `--gallery` | 启动时显示开始屏幕 / Charms / 组件画廊 |
| `--show-page settings\|taskmgr\|states\|lock\|dyn\|usage\|help\|nearby\|away\|feel` | 启动时打开设置 / 任务管理器 / 状态统计 / 应用锁 / 壁纸 / 使用时长 / 上手指南 / 附近（`nearby` 与 `away` 都指向同一页）/ 媒体查看器页 |
| `--show-switcher alt\|win` | 启动时显示切换器 |
| `--show-run [--run-query <q>]` | 显示 Win+R 运行框并预填输入 |
| `--run-probe <file>` / `--run-execute <cmd>` | 输出运行框候选 JSON / 执行命令（0 成功，1 失败） |
| `--taskmgr-probe <file>` / `--taskmgr-end <pid>` | 输出任务管理器进程快照 JSON / 结束指定 PID（0 成功，1 失败） |
| `--show-flyout wifi\|bluetooth\|hotspot\|battery\|volume\|brightness\|weather\|calendar` | 打开对应系统面板 |
| `--show-menu connectivity\|wifi\|bluetooth\|hotspot\|battery\|volume\|brightness\|start` | 打开托盘菜单 |
| `--show-tray-overflow` / `--show-notification` | 打开通知区溢出面板 / 显示测试通知卡片 |
| `--preview-sound <reminder\|away-message\|transfer\|capture\|capture-error\|battery-low>` | 试听对应铃声后退出（0 成功，2 未知类型） |
| `--capture-preview <screenshot\|record\|ocr\|scroll> [--capture-preview-state selecting]` | 打开截屏遮罩预览（探针） |
| `--capture-scroll-rect <x,y,w,h>` | 自动进入滚动截屏并开始（探针） |
| `--voice-transcribe <wav> [--voice-probe-out <file>]` / `--voice-start` | 离线语音转写 / 启动 Win+H 语音输入（需已下载语音模型） |
| `--battery-probe <file>` / `--battery-simulate <percent>` / `--restore-battery-notification` | 低电量状态探针 / 模拟电量 / 恢复系统电池通知 |
| `--nearby-probe <file>` / `--away-probe <file>` | 输出附近传输 / 附近（Away）状态 JSON 后退出 |
| `--update-probe <file>` | 检查 GitHub 最新发布并写出更新状态 JSON 后退出（0 成功，1 失败） |
| `--show-notification-center` | 启动时显示 Win+N 通知历史面板 |
| `--show-clipboard` / `--clipboard-capture` / `--clipboard-probe <file>` | 显示剪贴板历史面板 / 把当前系统剪贴板收进历史（探针）/ 输出剪贴板历史 JSON（探针） |
| `--notification-probe <file>` / `--status-probe <file>` / `--weather-probe <file>` / `--usage-probe <file>` | 写出通知 / 系统状态 / 天气 / 使用时长 JSON 后退出 |
| `--search-probe <file> --search-query <q>` | 通过 Everything 搜索并写出 JSON 后退出 |
| `--lock-preview [--lock-preview-name <name>]` / `--lock-test <exe>` | 显示应用锁遮罩预览 / 模拟被锁程序 |
| `--face-probe-image <path> [--face-probe-image2 <path>] [--face-probe-out <file>]` | 离线检测图片人脸并提取特征、比较两张图相似度，写出 JSON 后退出（需已下载人脸模型） |
| `--unlock-scan <path> [--unlock-scan-out <file>]` / `--unlock-action <delete\|move\|rename> --unlock-path <path> [--unlock-dest <x>]` | 扫描文件占用 / 执行强制操作 |
| `--dyn-apply <gif> [--dyn-crop x,y,w,h] [--dyn-probe <file>]` | 应用动态壁纸并报告状态后停止 |
| `--hook-probe <file>` | 把钩子判定逐行写入日志 |
| `--no-hook` / `--allow-multiple` / `--quit-after <ms>` | 冒烟测试：不装钩子 / 跳过多实例保护 / 定时退出 |
| `--grab-window <objectName> --grab-file <png> [--grab-delay ms]` | 抓取指定 QML 窗口保存 PNG 后退出 |
| `--help` / `--version` | 帮助 / 版本 |

## 配置

`config.ini`（QSettings INI）常用键：

| key | 默认 | 说明 |
|---|---|---|
| `taskbar.mode` | `native` | `native` / `metro`（启用替代任务栏） |
| `accent` / `theme.mode` | `cobalt` / `system` | 20 色强调色；主题 `system` / `light` / `dark` |
| `hotkey.start` / `hotkey.charms` / `hotkey.settings` / `hotkey.notifications` / `hotkey.run` / `hotkey.taskmgr` | `win` / `win+c` / `win+s` / `win+n` / `win+r` / `win+t` | 设为 `off` 放行原生行为 |
| `hotkey.clipboard` | `win+v` | 接管 Win+V 打开 Tender 剪贴板历史；设为 `off` 恢复系统 Win+V 且停止记录 |
| `hotkey.mediaKeys` | `true` | 接管音量 +/− 与静音键（Tender 卡片，不弹原生 OSD） |
| `switcher.altTab` / `switcher.winTab` / `switcher.thumbnails` | `true` | 切换器开关与实时缩略图 |
| `start.pinned` / `taskbar.pinned` | 空 / 自动探测 | 开始屏置顶应用 / 任务栏固定应用列表 |
| `notify.takeover` | `false` | 接管系统通知（仅隐藏原生横幅） |
| `sound.enabled` | `true` | 提醒 / 来信 / 文件传输 / 截屏录屏 / 低电量专属铃声开关 |
| `voice.winH` / `voice.autoPunctuation` | `true` / `true` | 接管 Win+H 语音输入 / 自动标点 |
| `capture.prtsc` / `capture.recordFps` / `capture.ocrLanguage` | `true` / `30` / `auto` | 接管 PrtSc / 录屏帧率 / OCR 语言 |
| `cursor.custom` / `cursor.magnifier.enabled` | `true` / `true` | Glass/Neon 自绘光标 / 按住 Ctrl 放大镜 |
| `battery.takeover` / `battery.lowThreshold` | `false` / `20` | 低电量通知接管 / 提醒阈值（5–50） |
| `nearby.enabled` / `away.enabled` | `false` / `false` | 附近传输（附近页）/ 信使 |
| `feel.takeover` | `false` | 接管媒体文件默认打开（Feel） |
| `usage.enabled` | `true` | 凤辣子使用时长统计开关 |
| `start.cardOrder` | 7 项默认 | 开始屏顶部卡片顺序（缺省排布与新增卡片补齐依据） |
| `taskbar.trayOrder` | 连接/音量/亮度/电池 | 任务栏托盘图标拖拽重排后的顺序 |
| `start.cardLayout` | 空 | 开始屏卡片自由位置 `id:x:y` 列表（拖拽后写入） |
| `start.appOrder` | 空 | 开始屏各组应用卡片的自定义顺序（appId 列表） |
| `autostart` | `false` | 开机自启 |
| `weather.city` | 自动定位 | 手动指定城市名或 9 位城市代码 |
| `run.history` / `run.last` | 自动记录 | 运行框历史（最多 20 条）/ 上次输入 |
| `motion.reduced` | `false` | 减少动效 |
| `update.autoCheck` | `true` | 启动后每天自动检查 GitHub 发布更新 |

## 截图

| 开始屏幕 | 搜索 |
|---|---|
| ![开始屏幕](docs/shots/start.png) | ![搜索](docs/shots/search.png) |

![替代任务栏](docs/shots/taskbar.png)

| Charms | Alt+Tab | Win+Tab |
|---|---|---|
| ![Charms](docs/shots/charms.png) | ![Alt+Tab](docs/shots/switcher_alt.png) | ![Win+Tab](docs/shots/switcher_win.png) |

| 文件窗口 | 设置 |
|---|---|
| ![文件窗口](docs/shots/file_window.png) | ![设置](docs/shots/settings.png) |

| 任务管理器 | 组件画廊 |
|---|---|
| ![任务管理器](docs/shots/task_manager.png) | ![组件画廊](docs/shots/gallery.png) |

| 铜雀 · 应用锁 | 凤辣子 · 使用时长 | 状态统计 |
|---|---|---|
| ![铜雀 · 应用锁](docs/shots/lock.png) | ![凤辣子 · 使用时长](docs/shots/usage.png) | ![状态统计](docs/shots/states.png) |

| 通知卡片 | Win+R 运行框 | 通知中心 |
|---|---|---|
| ![通知卡片](docs/shots/notification.png) | ![Win+R 运行框](docs/shots/run.png) | <img src="docs/shots/notification_center.png" width="200" alt="通知中心"> |

| 上手指南 | 附近 | 待机（屏保） |
|---|---|---|
| ![上手指南](docs/shots/help.png) | ![附近](docs/shots/away.png) | <img src="docs/shots/standby.png" width="360" alt="待机"> |

## 参考项目

| 项目 | 用途 |
|---|---|
| [Metro.css](https://github.com/Offblink/Metro.css) | 设计 token 与强调色盘来源；`tools/gen_metro_qml.py` 生成 `qml/Metro.qml` 与 `src/core/MetroTokens.h`，`tools/check_tokens.py` 校验同步 |
| [Gasp-Design](https://github.com/Offblink/Gasp-Design) | 任务栏 / 开始屏拖动重排、磁吸让位等动效参考 |
| [Get-It](https://github.com/Offblink/Get-It) | 提醒（routine）模块设计参考：单时间提醒、到点弹窗、延后（snooze 不改原时间）、Get It 完成、休眠补提醒与系统提示音 |
| [feng-lazi](https://github.com/Offblink/feng-lazi) | 凤辣子使用时长统计原项目与数据来源：1 秒粒度段累计语义、精确起止时刻、排除规则与 SQLite schema；首次启动从 `%LOCALAPPDATA%\UsageTrackerV4\usage.db`（或 V5 / 经典版最新库）只读导入 |
| [TongQue（铜雀）](https://github.com/Offblink/TongQue) | 应用锁原项目与配置导入来源：6 位 PIN / 密保 / 恢复码、PBKDF2-SHA256、解锁会话、前台切换监听与全屏遮罩、规则管理；首次启动导入旧铜雀 `%LOCALAPPDATA%\TongQue\settings.json` |
| [Dyn](https://github.com/Offblink/Dyn) | 动态壁纸原项目：GIF 动图播放、预览选区裁切与按屏幕比例自动成形；Tender 作为常驻子系统原生实现为 D3D11 + DirectComposition，挂在图标层与壁纸层之间，并同时支持静态图片 |
| [Unlock](https://github.com/Offblink/Unlock) | 文件解锁原项目：扫描占用进程（Restart Manager + 句柄表）、强制删除 / 重命名 / 移动与重启队列；Tender 原生实现文件解锁窗口（冲突时自动弹出；右键 Unlock 菜单已移除） |
| [Feel](https://github.com/Offblink/Feel) | 本地媒体查看器原项目，已并入 Tender 为内置页面（原生 C++/QML 重写，见 `docs/SPEC-FEEL.md`）；旧版 PySide6 独立应用已 EOL |
| [颜心 ColorHeart](https://github.com/Offblink/ColorHeart) | 状态/心情记录与月历统计参考：每日心情上色、月度分布与统计 |
| [Flow / TaskFlow](https://github.com/Offblink/Flow) | 任务卡片列表交互参考：完成语义、手动排序/置顶、删除确认与状态展示 |
| [whereami](https://github.com/Offblink/whereami) | Wi-Fi 定位（扫描周边 BSSID + Apple 定位服务取坐标中位数），用于天气卡片城市定位 |
| [Stratos（上知）](https://github.com/Offblink/Stratos) | 天气数据源：`t.weather.itboy.net` 接口与城市代码 |
| [pinyin-data](https://github.com/mozillazg/pinyin-data) | 开始屏中文应用与文件名的离线拼音匹配：`tools/gen_pinyin_data.py` 从 `pinyin.txt` 生成 `src/core/PinyinData.inc`（MIT） |
| [Fungi](https://github.com/CN-Fungi/Fungi) | 局域网跨主机 Agent 互联与文件/消息收发参考：附近传输与「离开一下」的局域网多端通信设计 |
| [SenseVoice](https://github.com/QwenAudio/SenseVoice) | 本地离线语音识别模型：Win+H 语音输入经 sherpa-onnx 加载 SenseVoice int8 模型与自动标点 |
| [OpenCV](https://github.com/opencv/opencv) | 图像处理与人脸识别基础库（4.10 预编译，动态链接）；人脸检测与特征提取经其人脸识别和 DNN 接口调用 |
| [opencv_zoo](https://github.com/opencv/opencv_zoo) | 人脸模型来源：YuNet 检测（MIT）与 SFace 特征（Apache-2.0），首次使用时从仓库 raw 地址下载 |
| [sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx) | 本地离线语音推理运行时（2.0.4，动态链接），并提供 SenseVoice / CT-Transformer / Silero VAD 模型下载 |
| [Silero VAD](https://github.com/snakers4/silero-vad) | 语音活动检测模型：Win+H 语音输入经 sherpa-onnx 加载 `silero_vad.onnx` |
| [UserChoiceLatestHash](https://github.com/cssxn/UserChoiceLatestHash) | Win11 `UserChoiceLatest` 哈希算法（MIT），vendor 在 `third_party/UserChoiceLatestHash`，用于媒体与文件关联 |
| [voidtools/ES](https://github.com/voidtools/ES) | Everything 命令行接口参考：全机文件与文件夹检索的命令行查询方式 |

## 友情项目

| 项目 | 简介 |
|---|---|
| [MDPad](https://github.com/Offblink/MDPad) | 独立 Markdown 编辑器（PySide6 + Fluent）：实时预览与导出、字体颜色标记、Mermaid / KaTeX、划线笔记、字体设置与文件关联 |
| [Breezer](https://github.com/Offblink/Breezer) | Tender 的默认浏览器（C++ / Qt 6 QML + WebView2）：多标签与收藏夹、分段续传下载、路由与代理、密码库与 Edge Cookie 导入、通过 Tender Picker API 接入网页文件选择（单选 / 多选） |

## 派生项目

| 项目 | 简介 |
|---|---|
| [Tonight](https://github.com/Offblink/Tonight) | 从 Tender 抽出的独立 UI/UX 组件库（C++ / Qt 6 QML）：M3 Expressive tokens、主题单例、交互层、手绘 glyph、窗口动效原语与 81 个可复用 QML 组件，附 Gallery 组件画廊 |
| [InTend](https://github.com/Offblink/InTend) | Tender 的 Android 局域网伴侣（Capacitor 9 / WebView）：扫码配对后与 Tender 主机聊天、收发文件、浏览并下载电脑文件（默认地址、断点续传、Markdown 阅读），桌面端通过内嵌 HTTP 桥（端口 47658）提供能力 |

## 云服务与远程桌面

目前 Tender 还没有内置云服务支持：现有功能都在本机运行，Tender 主机之间仅通过局域网 / 热点直连（附近传输、InTend 手机接入）。**远程主机**（两台 Tender 主机之间的远程桌面，参考 Ophio，命令优先 + 语义壳层同步 + 按需单帧截图兜底，跨网经 Go 中继）处于规划阶段，规格见 [`docs/SPEC-REMOTE.md`](docs/SPEC-REMOTE.md)，待实现；官网等云服务尚未规划。

## 已知限制

- 仅支持主显示器；副屏 AppBar、多屏切换器未做。
- 全机文件搜索依赖本机安装 Everything 1.4.1+；通过 IPC 查询并以 `-startup` 自动拉起托盘进程，未安装时只显示应用与互联网搜索结果。
- 独占全屏与安全桌面（UAC / Ctrl+Alt+Del）上的切换器与覆盖层放行给系统；不重写第三方窗口边框/标题栏；不接管虚拟桌面。
- 通知接管仅作用于主显示器；监听接口拿不到原通知按钮与启动参数，点击卡片只能打开来源应用；`Get It` 会从通知中心删除该条。
- 替代任务栏隐藏原生任务栏时保留其透明窗口（`WS_EX_LAYERED` alpha=0 + 穿透）以维持 Win11 XAML 托盘树，溢出面板通过 UI Automation 唤起。
- Win+R 运行框只匹配 PATH 可执行文件、App Paths 与历史，不做浏览按钮、Everything 或网页搜索。
- 任务管理器以当前用户权限运行，无法读取或结束受保护/提权进程；结束父进程时会级联结束其子进程（受保护子进程可能失败并提示）。
- 状态与提醒仅保存在本机 JSON；状态按天手动排序、统计按记录次数计；提醒只在 Tender 运行时弹出（无开机自启闹钟/自定义铃声合成，仅内嵌提醒铃声），不调用 Windows 系统闹钟与通知中心持久化；单次提醒完成后保留列表中。
- 使用时长统计仅在 Tender 运行时累计；旧式 UWP 宿主（ApplicationFrameHost）与桌面/任务栏/锁屏/系统外壳不计时（与凤辣子一致）；暂停状态不跨重启保存；与独立凤辣子同时运行会各写各的数据库。
- QML `TextInput` 的中文输入法组合输入未做自动化实测（基础 Unicode 输入已验证）。
- 亮度键不经过键盘钩子 / 可读 HID 报告（实测 HP Pavilion Plus 14-eh1xxx），Tender 无法接管或隐藏系统原生亮度提示框；仅能接管音量 / 静音键。
- 人脸识别是 PIN 的便捷解锁因子（不能替代 PIN / 密保 / 恢复码）：依赖本机摄像头与 OpenCV YuNet + SFace 模型（模型首次使用时下载，存于 `%APPDATA%\Tender\face-models`）；大面积遮挡、大角度侧脸、暗光或背光下不保证识别，失败会回退 PIN；不做活体检测，无法防照片/屏幕欺骗，安全等级低于 Windows Hello。
- Win+H 语音输入首次使用需联网下载约 300 MB 模型（存于 `%APPDATA%\Tender\models\voice`）；无法向管理员窗口注入文字；流式 partial 不带标点，停顿分段或用退格修正前缀。
- 滚动截屏仅支持向下、竖向滚动；管理员窗口会被 UIPI 拦截，独占全屏 / DRM 画面不支持；长图不进入现有标注编辑器。录屏混入系统声音依赖系统音频设备。
- 媒体查看器个别格式受系统解码器限制（FLAC >1x、AVIF / HEIC、在线流媒体与字幕）；OCR 仅支持印刷体，不保留表格结构。
- 附近传输需要局域网 / 热点连通并放行 47654 端口，首次收发后自动信任设备；信使需要配置 OpenAI 兼容端点，模型请求会发送到该端点。

## 许可

- 本项目：MIT。
- Qt 6：LGPLv3（动态链接，`dist/` 内为 Qt 运行时 DLL；再分发请保留 Qt 许可声明与可替换说明）。
- 设计规格：Mobile-Design · M3 Expressive（MIT）；强调色盘数值取自 Metro.css（MIT）。
- 拼音数据：[pinyin-data](https://github.com/mozillazg/pinyin-data)（MIT，Copyright (c) 2016 mozillazg），用于 `src/core/PinyinData.inc`。
- OpenCV 4.10：Apache-2.0（动态链接 `dist/opencv_world4100.dll`）；人脸模型来自 [opencv_zoo](https://github.com/opencv/opencv_zoo)：YuNet（`face_detection_yunet_2023mar.onnx`，MIT）与 SFace（`face_recognition_sface_2021dec.onnx`，Apache-2.0），首次使用时下载，许可证文本见 `assets/models/`。
- 语音识别：sherpa-onnx 2.0.4（Apache-2.0）与 SenseVoice / CT-Transformer / Silero VAD 模型，首次使用时下载，许可证以各上游仓库为准。
