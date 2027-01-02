import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    readonly property int sidebarWidth: 236
    property string currentSection: App.settingsSection.length > 0 ? App.settingsSection : "appearance"
    property real savedScrollY: App.settingsScrollY
    property bool scrollRestored: false
    property bool leavingSettings: false
    property string searchQuery: ""
    property bool searchActive: searchQuery.trim().length > 0
    property bool searchWasActive: false
    property real searchSavedY: 0
    property real restoreSearchTarget: -1
    property string pendingLocateKey: ""

    readonly property var sections: [
        { id: "profile", title: "个人信息", subtitle: "锁屏显示的头像与名称", group: "设置", icon: "\uE77B" },
        { id: "appearance", title: "外观", subtitle: "主题、强调色与启动行为", group: "设置", icon: "\uE790" },
        { id: "notify", title: "通知与提醒", subtitle: "系统通知接管、铃声与低电量提醒", group: "设置", icon: "\uE7ED" },
        { id: "hotkeys", title: "热键与切换器", subtitle: "Win 键热键、媒体键与 Alt+Tab / Win+Tab", group: "设置", icon: "\uE765" },
        { id: "capture", title: "输入与截屏", subtitle: "截屏录屏、OCR 与 Win+H 语音输入", group: "设置", icon: "\uE722" },
        { id: "desktop", title: "桌面与鼠标", subtitle: "任务栏、桌面图标与 Tender 光标", group: "设置", icon: "\uE7F4" },
        { id: "files", title: "文件与媒体", subtitle: "文件管理器接管与 Feel 媒体关联", group: "设置", icon: "folder" },
        { id: "extensions", title: "扩展与连接", subtitle: "壁纸、凤辣子与铜雀", group: "扩展", icon: "\uE71B" },
        { id: "away", title: "附近", subtitle: "附近传输、聊天与离开一下模型 API", group: "扩展", icon: "\uE724" },
        { id: "intend", title: "InTend 手机接入", subtitle: "手机扫码配对、聊天与文件互传（HTTP 47658）", group: "扩展", icon: "\uE8EA" },
        { id: "about", title: "关于", subtitle: "版本、更新与许可信息", group: "其他", icon: "\uE946" }
    ]

    readonly property var searchEntries: [
        { section: "profile", key: "profileAvatar", title: "头像", detail: "锁屏显示的头像图片", keywords: "个人信息 头像 图片 锁屏 avatar picture profile" },
        { section: "profile", key: "profileName", title: "名称", detail: "锁屏显示的名字", keywords: "个人信息 名称 昵称 用户名 锁屏 profile name" },
        { section: "appearance", key: "theme", title: "主题模式", detail: "跟随系统 / 浅色 / 深色", keywords: "主题 深色 浅色 跟随系统 theme mode dark light appearance" },
        { section: "appearance", key: "accent", title: "强调色", detail: "选择 Tender 的强调色与配色", keywords: "强调色 主题色 配色 accent color palette" },
        { section: "appearance", key: "reducedMotion", title: "减少动效", detail: "缩短或关闭界面动画", keywords: "减少动效 动画 过渡 reduced motion animation" },
        { section: "appearance", key: "closeOnLaunch", title: "启动应用后收起开始屏幕", detail: "打开应用后自动关闭开始屏幕", keywords: "开始屏幕 收起 启动 应用 close launch" },
        { section: "appearance", key: "autostart", title: "开机自启", detail: "登录 Windows 后自动运行 Tender", keywords: "开机 自启 启动 autostart startup login" },

        { section: "notify", key: "notifyTakeover", title: "接管系统通知", detail: "由 Tender 显示通知卡片", keywords: "通知 系统通知 接管 toast notification" },
        { section: "notify", key: "notifyTest", title: "测试通知", detail: "发送一条测试通知卡片", keywords: "测试通知 test notification" },
        { section: "notify", key: "soundEnabled", title: "通知铃声", detail: "提醒 / 来信 / 传输 / 截屏 / 低电量专属铃声", keywords: "铃声 声音 通知 sound ringtone" },
        { section: "notify", key: "soundPreview", title: "试听铃声", detail: "试听提醒、来信、传输、截屏、低电量提示音", keywords: "试听 铃声 preview sound" },
        { section: "notify", key: "batteryTakeover", title: "接管低电量提示", detail: "电量低时由 Tender 弹出提醒卡片", keywords: "电池 电量 低电量 提醒 battery low" },
        { section: "notify", key: "batteryThreshold", title: "低电量提示下限", detail: "调整触发低电量提醒的百分比", keywords: "电池 电量 阈值 百分比 battery threshold" },
        { section: "notify", key: "batteryTest", title: "测试低电量提醒", detail: "立即触发一条低电量提醒", keywords: "测试 低电量 battery test" },

        { section: "hotkeys", key: "hotkeyStart", title: "Win 键打开开始屏幕", detail: "接管 Win 键显示 Tender 开始屏幕", keywords: "Win 热键 开始屏幕 hotkey start" },
        { section: "hotkeys", key: "hotkeyCharms", title: "Win+C 打开 charms", detail: "接管 Win+C 右侧 charms 栏", keywords: "Win+C charms 热键 hotkey" },
        { section: "hotkeys", key: "hotkeyNotifications", title: "Win+N 打开通知历史", detail: "接管 Win+N 通知中心", keywords: "Win+N 通知 历史 通知中心 hotkey notification" },
        { section: "hotkeys", key: "hotkeySettings", title: "Win+S 打开设置", detail: "接管 Win+S 打开 Tender 设置", keywords: "Win+S 设置 热键 hotkey settings" },
        { section: "hotkeys", key: "hotkeyRun", title: "Win+R 打开 Tender 运行框", detail: "接管 Win+R 运行对话框", keywords: "Win+R 运行 热键 hotkey run" },
        { section: "hotkeys", key: "hotkeyTaskMgr", title: "Win+T 打开 Tender 任务管理器", detail: "接管 Win+T 任务管理器", keywords: "Win+T 任务管理器 热键 hotkey task manager" },
        { section: "hotkeys", key: "hotkeyExplorer", title: "Win+E 打开 Tender 文件窗口", detail: "接管 Win+E 文件管理器", keywords: "Win+E 文件管理器 资源管理器 热键 hotkey explorer" },
        { section: "hotkeys", key: "hotkeyClipboard", title: "Win+V 打开 Tender 剪贴板历史", detail: "接管 Win+V 剪贴板", keywords: "Win+V 剪贴板 热键 hotkey clipboard" },
        { section: "hotkeys", key: "mediaKeys", title: "接管音量 / 静音键", detail: "接管键盘音量与静音键", keywords: "音量 静音 媒体键 热键 volume mute media" },
        { section: "hotkeys", key: "switcherAltTab", title: "接管 Alt+Tab 切换器", detail: "用 Tender 切换器替代系统 Alt+Tab", keywords: "Alt+Tab 切换器 switcher" },
        { section: "hotkeys", key: "switcherWinTab", title: "接管 Win+Tab 切换器", detail: "用 Tender 全屏切换器替代系统 Win+Tab", keywords: "Win+Tab 切换器 switcher" },
        { section: "hotkeys", key: "switcherThumbnails", title: "切换器显示实时缩略图", detail: "切换器卡片中使用实时窗口缩略图", keywords: "切换器 缩略图 thumbnail switcher" },

        { section: "capture", key: "capturePrtsc", title: "接管 PrtSc 截屏", detail: "PrtSc 打开截屏/录屏/OCR 遮罩，Alt+PrtSc 截取窗口", keywords: "截屏 截图 PrtSc 录屏 capture screenshot print screen" },
        { section: "capture", key: "captureDirScreenshot", title: "默认截图目录", detail: "更换截图保存位置", keywords: "截图 目录 保存 路径 screenshot folder" },
        { section: "capture", key: "captureDirRecord", title: "默认录屏目录", detail: "更换录屏保存位置", keywords: "录屏 目录 保存 路径 record folder" },
        { section: "capture", key: "captureFps", title: "录制帧率", detail: "30 fps / 60 fps", keywords: "录屏 帧率 fps 30 60 record" },
        { section: "capture", key: "captureOcrLanguage", title: "OCR 语言", detail: "自动 / 中文 / EN-US / EN-GB", keywords: "OCR 文字识别 语言 中文 英文 language" },
        { section: "capture", key: "voiceWinHijack", title: "接管 Win+H 语音输入", detail: "本地离线识别，首次使用下载模型", keywords: "语音 输入 听写 Win+H voice typing dictation" },
        { section: "capture", key: "voicePunctuation", title: "自动添加逗号和句号", detail: "语音输入自动标点", keywords: "语音 标点 punctuation" },
        { section: "capture", key: "voiceModel", title: "语音模型状态", detail: "查看本地语音识别模型是否就绪", keywords: "语音 模型 状态 下载 voice model" },
        { section: "capture", key: "voiceModelDownload", title: "下载语音模型", detail: "下载约 300 MB 的离线语音模型", keywords: "语音 模型 下载 300MB voice model download" },

        { section: "desktop", key: "taskbarMode", title: "使用替代任务栏", detail: "用 Tender 任务栏隐藏并接管 Windows 任务栏", keywords: "任务栏 替代 接管 taskbar metro" },
        { section: "desktop", key: "desktopIcons", title: "接管桌面图标", detail: "启用 Tender 桌面图标层", keywords: "桌面 图标 接管 desktop icons" },
        { section: "desktop", key: "desktopAutoArrange", title: "自动排列图标", detail: "自动整理桌面图标位置", keywords: "桌面 图标 自动排列 arrange" },
        { section: "desktop", key: "desktopPaging", title: "桌面翻页", detail: "桌面图标分页显示", keywords: "桌面 翻页 paging" },
        { section: "desktop", key: "desktopRestore", title: "恢复为 Windows 桌面", detail: "停止 Tender 桌面图标层", keywords: "恢复 桌面 图标 Windows restore desktop" },
        { section: "desktop", key: "cursorCustom", title: "使用 Tender 鼠标图标", detail: "替换当前会话系统光标", keywords: "鼠标 光标 图标 自定义 cursor mouse" },
        { section: "desktop", key: "cursorMagnifier", title: "按住 Ctrl 显示放大镜", detail: "按住 Ctrl 在光标旁显示放大镜", keywords: "鼠标 放大镜 Ctrl magnifier zoom" },
        { section: "desktop", key: "cursorZoom", title: "放大镜倍率", detail: "2× / 2.5× / 3× / 4×", keywords: "放大镜 倍率 zoom" },
        { section: "desktop", key: "cursorRestore", title: "恢复 Windows 光标", detail: "恢复系统原光标图标", keywords: "鼠标 光标 恢复 Windows cursor restore" },

        { section: "files", key: "fileManagerShowHidden", title: "显示隐藏文件", detail: "文件窗口列出隐藏文件", keywords: "文件管理器 隐藏文件 hidden files" },
        { section: "files", key: "folderHandler", title: "接管文件夹打开", detail: "由 Tender 打开文件夹", keywords: "文件夹 接管 关联 folder handler" },
        { section: "files", key: "redirectWindows", title: "重定向资源管理器窗口到 Tender", detail: "拦截新开的资源管理器窗口", keywords: "资源管理器 重定向 explorer redirect" },
        { section: "files", key: "takeoverFileDialogs", title: "接管其他应用的文件选择器", detail: "用 Tender 选择器覆盖系统文件对话框", keywords: "文件选择器 对话框 接管 file dialog picker" },
        { section: "files", key: "selfHeal", title: "自动修复入口关联", detail: "自动修复文件夹入口关联", keywords: "入口 关联 自动修复 self heal" },
        { section: "files", key: "folderAssocStatus", title: "入口关联状态", detail: "重新应用或恢复原生文件夹关联", keywords: "关联 状态 重新应用 恢复 原生 association" },
        { section: "files", key: "feelEntry", title: "媒体查看器 · Feel", detail: "内置图片 / 视频 / 音频查看与播放", keywords: "媒体 查看器 图片 视频 音频 播放器 Feel" },
        { section: "files", key: "feelTakeover", title: "接管媒体文件打开", detail: "用 Feel 打开图片 / 视频 / 音频", keywords: "媒体 接管 关联 图片 视频 音频 Feel" },
        { section: "files", key: "feelRestore", title: "恢复原媒体关联", detail: "恢复系统原来的媒体文件打开方式", keywords: "媒体 恢复 原关联 Feel" },

        { section: "extensions", key: "wallpaper", title: "壁纸", detail: "动态壁纸（GIF 动图）与静态图片", keywords: "壁纸 动态壁纸 GIF Dyn wallpaper" },
        { section: "extensions", key: "fenglazi", title: "凤辣子 · 使用时长统计", detail: "应用使用时长与今日统计", keywords: "凤辣子 使用时长 统计 时间 usage" },
        { section: "extensions", key: "lock", title: "铜雀 · 应用锁", detail: "为程序设置 PIN，切到该程序自动遮挡", keywords: "铜雀 应用锁 PIN 遮挡 解锁 lock" },
        { section: "away", key: "nearbyBle", title: "蓝牙辅助发现", detail: "不可用时自动降级为 Wi-Fi 扫描", keywords: "附近 附近传输 蓝牙 BLE 发现 nearby bluetooth" },
        { section: "away", key: "nearbyAutoAccept", title: "已信任设备自动接受", detail: "自动接受已信任设备的传输", keywords: "附近 附近传输 已信任 设备 自动接受 auto accept" },
        { section: "away", key: "awayPeers", title: "已信任设备管理", detail: "配对或忘记附近设备", keywords: "附近 附近传输 已信任设备 配对 忘记 nearby peers trusted" },
        { section: "away", key: "nearbyReceiveDir", title: "附近接收目录", detail: "附近设备发来的文件保存到此", keywords: "附近 附近传输 接收 目录 receive folder" },
        { section: "away", key: "awayApiUrl", title: "离开一下 API 地址", detail: "OpenAI 兼容完整端点", keywords: "附近 离开一下 Away API 地址 端点 url endpoint" },
        { section: "away", key: "awayModel", title: "离开一下模型", detail: "例如 deepseek-chat / local-model", keywords: "附近 离开一下 Away 模型 model" },
        { section: "away", key: "awayApiKey", title: "离开一下 API Key", detail: "使用 Windows DPAPI 加密保存", keywords: "附近 离开一下 Away API Key 密钥 口令" },
        { section: "away", key: "awayTest", title: "离开一下测试连接", detail: "发送一次最小请求验证 API 配置", keywords: "附近 离开一下 Away 测试 连接 test connection" },
        { section: "away", key: "awayBackup", title: "写前备份", detail: "覆盖、追加、永久删除前先备份", keywords: "附近 离开一下 Away 写前备份 备份 backup" },
        { section: "away", key: "awayHotspot", title: "移动热点兜底", detail: "双方不在同一局域网时由本机提供热点", keywords: "附近 离开一下 Away 热点 hotspot" },
        { section: "away", key: "awayReceiveDir", title: "离开一下接收目录", detail: "离开一下收发的文件保存到此", keywords: "附近 离开一下 Away 接收 目录 receive folder" },
        { section: "away", key: "awayClear", title: "清空附近对话记录", detail: "清空所有附近会话记录", keywords: "附近 清空 对话 记录 clear history" },

        { section: "intend", key: "intendEnabled", title: "启用 InTend 手机接入", detail: "手机通过局域网 HTTP 连接本机", keywords: "InTend 手机 配对 HTTP 47658 接入 intend phone" },
        { section: "intend", key: "intendUrl", title: "InTend 配对二维码与地址", detail: "扫码配对、手输 URL 与重置令牌", keywords: "InTend 二维码 扫码 配对 token 令牌 url QR intend" },
        { section: "intend", key: "intendFirewall", title: "InTend 防火墙放行", detail: "添加 TCP 47658 入站规则", keywords: "InTend 防火墙 端口 47658 firewall intend" },

        { section: "about", key: "updateAutoCheck", title: "自动检查更新", detail: "启动后每天自动检查一次 GitHub 发布", keywords: "更新 自动检查 升级 update auto check github" },
        { section: "about", key: "updateCheck", title: "检查更新", detail: "手动检查并一键下载安装新版本", keywords: "更新 升级 新版本 update upgrade release" },
        { section: "about", key: "about", title: "关于 Tender", detail: "版本与许可信息", keywords: "关于 版本 许可 license version about" }
    ]

    readonly property var activeSection: sectionFor(currentSection)

    readonly property var searchResults: {
        var q = searchQuery.trim().toLowerCase()
        var out = []
        if (q.length === 0)
            return out
        for (var i = 0; i < searchEntries.length; ++i) {
            var e = searchEntries[i]
            if ((e.title + " " + e.detail + " " + e.keywords).toLowerCase().indexOf(q) >= 0)
                out.push(e)
        }
        return out
    }

    function sectionFor(id) {
        for (var i = 0; i < sections.length; ++i) {
            if (sections[i].id === id)
                return sections[i]
        }
        return sections[0]
    }

    function sectionTitle(id) {
        var s = sectionFor(id)
        return s ? s.title : ""
    }

    function sectionIcon(id) {
        var s = sectionFor(id)
        return s ? s.icon : ""
    }

    function sourceFor(id) {
        if (id === "profile")
            return "SettingsProfilePage.qml"
        if (id === "appearance")
            return "SettingsAppearancePage.qml"
        if (id === "notify")
            return "SettingsNotifyPage.qml"
        if (id === "hotkeys")
            return "SettingsHotkeyPage.qml"
        if (id === "capture")
            return "SettingsCapturePage.qml"
        if (id === "desktop")
            return "SettingsDesktopPage.qml"
        if (id === "files")
            return "SettingsFilesPage.qml"
        if (id === "extensions")
            return "SettingsExtensionsPage.qml"
        if (id === "away")
            return "SettingsAwayPage.qml"
        if (id === "intend")
            return "SettingsIntendPage.qml"
        if (id === "about")
            return "SettingsAboutPage.qml"
        return "SettingsAppearancePage.qml"
    }

    function applyRestore() {
        if (scrollRestored || searchActive || pendingLocateKey.length > 0)
            return
        var maxY = Math.max(0, contentFlick.contentHeight - contentFlick.height)
        if (savedScrollY > 0 && maxY < savedScrollY)
            return
        contentFlick.contentY = Math.min(savedScrollY, maxY)
        scrollRestored = true
    }

    function restoreAfterSearch() {
        restoreSearchTarget = searchSavedY
        applySearchRestore()
    }

    function applySearchRestore() {
        if (restoreSearchTarget < 0 || searchActive)
            return
        var maxY = Math.max(0, contentFlick.contentHeight - contentFlick.height)
        if (restoreSearchTarget > 0 && maxY < restoreSearchTarget)
            return
        contentFlick.contentY = Math.min(restoreSearchTarget, maxY)
        scrollRestored = true
        App.settingsScrollY = contentFlick.contentY
        restoreSearchTarget = -1
    }

    function findItem(item, key) {
        if (!item)
            return null
        if (item.objectName === key)
            return item
        var kids = item.children || []
        for (var i = 0; i < kids.length; ++i) {
            var found = findItem(kids[i], key)
            if (found)
                return found
        }
        return null
    }

    function applyPendingLocate() {
        if (pendingLocateKey.length === 0 || searchActive)
            return
        if (!moduleLoader.item)
            return
        var target = findItem(moduleLoader.item, pendingLocateKey)
        if (!target)
            return
        var maxY = Math.max(0, contentFlick.contentHeight - contentFlick.height)
        var y = target.mapToItem(contentCol, 0, 0).y
        contentFlick.contentY = Math.max(0, Math.min(maxY, y - 24))
        scrollRestored = true
        App.settingsScrollY = contentFlick.contentY
        pendingLocateKey = ""
    }

    function selectSection(id) {
        if (currentSection === id && !searchActive)
            return
        pendingLocateKey = ""
        restoreSearchTarget = -1
        searchWasActive = false
        if (searchField.text.length > 0) {
            searchField.clear()
            searchQuery = ""
        }
        currentSection = id
        App.settingsSection = id
        scrollRestored = true
        App.settingsScrollY = 0
        contentFlick.contentY = 0
    }

    function openSearchResult(entry) {
        pendingLocateKey = entry.key
        searchWasActive = false
        restoreSearchTarget = -1
        if (searchField.text.length > 0) {
            searchField.clear()
            searchQuery = ""
        }
        if (currentSection !== entry.section) {
            currentSection = entry.section
            App.settingsSection = entry.section
        }
        scrollRestored = true
        App.settingsScrollY = 0
        contentFlick.contentY = 0
        if (moduleLoader.item)
            Qt.callLater(page.applyPendingLocate)
    }

    function openSubpage(name) {
        leavingSettings = true
        App.settingsScrollY = contentFlick.contentY
        App.openPage(name)
    }

    onSearchQueryChanged: {
        var active = searchQuery.trim().length > 0
        if (active) {
            if (!searchWasActive) {
                searchSavedY = contentFlick.contentY
                scrollRestored = true
            }
            searchWasActive = true
        } else if (searchWasActive) {
            searchWasActive = false
            if (pendingLocateKey.length === 0)
                Qt.callLater(page.restoreAfterSearch)
        }
    }

    Component.onCompleted: {
        Away.refresh()
        Qt.callLater(applyRestore)
    }

    Timer {
        interval: 250
        running: true
        onTriggered: {
            if (page.pendingLocateKey.length > 0)
                page.applyPendingLocate()
            else if (page.restoreSearchTarget >= 0)
                page.applySearchRestore()
            else
                page.applyRestore()
        }
    }

    // ---------- Sidebar ----------
    Rectangle {
        id: sidebar
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: page.sidebarWidth
        color: Expressive.surfaceContainerLow

        Rectangle {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 1
            color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)
        }

        PageHeader {
            id: sideHeader
            x: 16
            y: 16
            width: parent.width - 32
            title: "设置"
            showBack: true
            onBackClicked: App.pageBack()
        }

        Item {
            id: searchWrap
            x: 16
            y: sideHeader.height + 26
            width: parent.width - 32
            height: 44

            InputField {
                id: searchField
                anchors.left: parent.left
                anchors.right: clearButton.visible ? clearButton.left : parent.right
                anchors.rightMargin: clearButton.visible ? 4 : 0
                anchors.verticalCenter: parent.verticalCenter
                height: 44
                maxLength: 64
                placeholderText: "搜索设置"
                onEdited: (value) => page.searchQuery = value
            }

            Item {
                id: clearButton
                visible: searchField.text.length > 0
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: 34
                height: 34

                Rectangle {
                    anchors.fill: parent
                    radius: Expressive.shapeFull
                    color: clearMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.08) : "transparent"
                    TenderText {
                        anchors.centerIn: parent
                        text: "×"
                        role: "body"
                        color: Expressive.contentVariantLight
                    }
                }
                MouseArea {
                    id: clearMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        searchField.clear()
                        page.searchQuery = ""
                    }
                }
            }
        }

        Flickable {
            id: navFlick
            anchors.top: searchWrap.bottom
            anchors.topMargin: 12
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 12
            contentHeight: navCol.height + 8
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: navCol
                x: 12
                width: navFlick.width - 24
                spacing: 2

                Repeater {
                    model: page.sections
                    delegate: Column {
                        width: parent.width
                        spacing: 2

                        Item {
                            visible: index === 0 || page.sections[index - 1].group !== modelData.group
                            width: parent.width
                            height: visible ? 30 : 0

                            TenderText {
                                anchors.left: parent.left
                                anchors.leftMargin: 12
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 4
                                role: "caption"
                                text: modelData.group
                                color: Expressive.contentVariantLight
                            }
                        }

                        Item {
                            id: navItem
                            readonly property bool selected: page.currentSection === modelData.id
                            width: parent.width
                            height: 42

                            Rectangle {
                                anchors.fill: parent
                                radius: Expressive.shapeFull
                                color: navItem.selected
                                    ? Expressive.withAlpha(TenderTheme.accentColor, 0.22)
                                    : (navMouse.containsMouse
                                        ? Expressive.withAlpha(Expressive.content, 0.06)
                                        : "transparent")
                                Behavior on color {
                                    ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
                                }
                            }

                            Icon {
                                x: 10
                                anchors.verticalCenter: parent.verticalCenter
                                name: modelData.icon
                                size: 16
                                color: navItem.selected ? TenderTheme.accentColor : Expressive.contentVariant
                            }

                            TenderText {
                                role: "bodyMedium"
                                anchors.left: parent.left
                                anchors.leftMargin: 40
                                anchors.right: parent.right
                                anchors.rightMargin: 12
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.title
                                elide: Text.ElideRight
                                color: navItem.selected ? Expressive.contentLight : Expressive.contentVariantLight
                                font.weight: navItem.selected ? 600 : 400
                            }

                            MouseArea {
                                id: navMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: page.selectSection(modelData.id)
                            }
                        }
                    }
                }
            }
        }
    }

    // ---------- Content ----------
    Flickable {
        id: contentFlick
        anchors.left: sidebar.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        clip: true
        contentHeight: contentCol.height + 96
        boundsBehavior: Flickable.StopAtBounds

        onContentHeightChanged: {
            if (page.pendingLocateKey.length > 0)
                Qt.callLater(page.applyPendingLocate)
            else if (page.restoreSearchTarget >= 0)
                page.applySearchRestore()
            else
                page.applyRestore()
        }
        onContentYChanged: {
            if (page.scrollRestored && !page.leavingSettings && !page.searchActive
                && page.pendingLocateKey.length === 0)
                App.settingsScrollY = contentY
        }

        Column {
            id: contentCol
            readonly property int maxContentWidth: 1180
            width: Math.max(320, Math.min(maxContentWidth, contentFlick.width - 96))
            x: Math.max(48, Math.round((contentFlick.width - width) / 2))
            y: 32
            spacing: 18

            TenderText {
                role: "headline"
                text: page.searchActive ? "搜索" : (page.activeSection ? page.activeSection.title : "设置")
                color: Expressive.contentLight
            }

            TenderText {
                role: "bodyMedium"
                width: parent.width
                wrapMode: Text.Wrap
                text: page.searchActive
                    ? "搜索全部设置项，点击结果跳转到对应位置"
                    : (page.activeSection ? page.activeSection.subtitle : "")
                color: Expressive.contentVariantLight
            }

            Item { width: 1; height: 4 }

            Column {
                visible: page.searchActive
                width: parent.width
                spacing: 8

                TenderText {
                    role: "caption"
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: page.searchResults.length > 0
                        ? "找到 " + page.searchResults.length + " 项设置"
                        : "没有找到匹配的设置，试试「主题」「通知」「鼠标」「API」"
                    color: Expressive.contentVariantLight
                }

                Repeater {
                    model: page.searchResults
                    delegate: SettingsLinkRow {
                        title: modelData.title
                        subtitle: modelData.detail
                        metaText: page.sectionTitle(modelData.section)
                        iconName: page.sectionIcon(modelData.section)
                        onClicked: page.openSearchResult(modelData)
                    }
                }
            }

            Loader {
                id: moduleLoader
                visible: !page.searchActive
                width: parent.width
                height: visible && item ? item.implicitHeight : 0
                source: page.sourceFor(page.currentSection)
                onLoaded: {
                    if (item && page.pendingLocateKey.length > 0)
                        Qt.callLater(page.applyPendingLocate)
                    else if (!page.scrollRestored)
                        Qt.callLater(page.applyRestore)
                }
            }
        }
    }

    ScrollBar {
        target: contentFlick
        anchors.top: contentFlick.top
        anchors.bottom: contentFlick.bottom
        anchors.topMargin: 28
        anchors.bottomMargin: 28
        anchors.right: parent.right
        anchors.rightMargin: 24
    }

    Connections {
        target: moduleLoader.item
        function onSubpageRequested(target) {
            page.openSubpage(target)
        }
        function onSectionRequested(sectionId) {
            page.selectSection(sectionId)
        }
        function onTaskbarConfirmRequested() {
            taskbarConfirmDialog.show("切换任务栏",
                "将隐藏 Windows 原生任务栏并由 Tender 接管。退出 Tender 或用 --restore-taskbar 会恢复原生任务栏。",
                "切换", "取消")
        }
        function onDesktopRestoreRequested() {
            desktopConfirmDialog.show("恢复 Windows 桌面",
                "将停止 Tender 桌面图标层并恢复 Windows 原生桌面图标。", "恢复", "取消")
        }
        function onAwayClearRequested() {
            awayClearDialog.show("清空对话记录",
                "将清空所有「附近」的对话记录（不影响审计日志、写前备份和已接收文件）。是否继续？",
                "清空", "取消")
        }
        function onIntendResetRequested() {
            intendResetDialog.show("重置配对令牌",
                "将生成新的配对令牌，已配对的手机立即失效，需要重新扫码。是否继续？",
                "重置", "取消")
        }
    }

    ConfirmDialog {
        id: taskbarConfirmDialog
        anchors.fill: parent
        onAccepted: App.setTaskbarMode("metro")
    }

    ConfirmDialog {
        id: desktopConfirmDialog
        anchors.fill: parent
        onAccepted: App.restoreNativeDesktop()
    }

    ConfirmDialog {
        id: awayClearDialog
        anchors.fill: parent
        hasCancel: true
        onAccepted: Away.clearHistory()
    }

    ConfirmDialog {
        id: intendResetDialog
        anchors.fill: parent
        hasCancel: true
        onAccepted: Intend.resetToken()
    }
}
