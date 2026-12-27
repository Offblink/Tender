import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    component ToggleRow: Item {
        id: row
        property string label
        property bool checked
        readonly property bool hovered: rowHover.hovered
        signal toggled(bool checked)

        width: parent ? parent.width : 0
        height: 60

        HoverHandler {
            id: rowHover
        }

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeLg
            color: row.hovered
                ? Expressive.surfaceContainerHighLight
                : Expressive.surfaceContainerLowLight
            border.width: 1
            border.color: row.hovered
                ? Expressive.withAlpha(App.accentColor, 0.5)
                : Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

            Behavior on color {
                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
            }
            Behavior on border.color {
                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
            }
        }

        Text {
            anchors.left: parent.left
            anchors.leftMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 96
            text: row.label
            wrapMode: Text.Wrap
            color: Expressive.contentLight
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
            font.weight: Expressive.type.bodyMedium.weight
        }

        Toggle {
            anchors.right: parent.right
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            checked: row.checked
            onToggled: (c) => row.toggled(c)
        }
    }

    component DirRow: Rectangle {
        id: dirRow
        property string label: ""
        property string value: ""
        property string placeholder: ""
        signal browse()

        width: parent ? parent.width : 0
        height: 64
        radius: Expressive.shapeLg
        color: Expressive.surfaceContainerLowLight
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

        Column {
            anchors.left: parent.left
            anchors.leftMargin: 16
            anchors.right: browseButton.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3
            Text {
                text: dirRow.label
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
                font.weight: Expressive.type.bodyMedium.weight
            }
            Text {
                width: parent.width
                text: dirRow.value.length > 0 ? dirRow.value : dirRow.placeholder
                color: dirRow.value.length > 0 ? Expressive.contentVariantLight
                                                : Expressive.withAlpha(Expressive.contentVariantLight, 0.7)
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
                elide: Text.ElideMiddle
            }
        }

        Button {
            id: browseButton
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: "选择…"
            buttonRole: 2
            onClicked: dirRow.browse()
        }
    }

    property real savedScrollY: App.settingsScrollY
    property bool scrollRestored: false
    property bool leavingSettings: false

    function applyRestore() {
        if (scrollRestored)
            return
        var maxY = Math.max(0, flick.contentHeight - flick.height)
        if (savedScrollY > 0 && maxY < savedScrollY)
            return
        flick.contentY = Math.min(savedScrollY, maxY)
        scrollRestored = true
    }

    function saveAwayApiKey() {
        var key = awayApiKeyField.text.trim()
        if (key.length === 0)
            return
        if (Away.saveApiKey(key))
            awayApiKeyField.clear()
    }

    Timer {
        interval: 250
        running: true
        onTriggered: {
            if (page.scrollRestored)
                return
            page.flick.contentY = Math.min(page.savedScrollY,
                Math.max(0, page.flick.contentHeight - page.flick.height))
            page.scrollRestored = true
        }
    }

    Component.onCompleted: {
        Qt.callLater(applyRestore)
        Away.refresh()
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.height + 120
        clip: true
        onContentHeightChanged: page.applyRestore()
        onContentYChanged: {
            if (page.scrollRestored && !page.leavingSettings)
                App.settingsScrollY = contentY
        }

        Column {
            id: col
            x: 48
            y: 32
            width: flick.width - 96
            spacing: 16

            PageHeader {
                width: parent.width
                title: "设置"
                showBack: true
                onBackClicked: App.pageBack()
            }

            Item { width: 1; height: 8 }

            Text {
                text: "主题"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            Row {
                spacing: 8

                Repeater {
                    model: [
                        { label: "跟随系统", mode: "system" },
                        { label: "浅色", mode: "light" },
                        { label: "深色", mode: "dark" }
                    ]
                    delegate: Button {
                        text: modelData.label
                        buttonRole: App.themeMode === modelData.mode ? 1 : 2
                        onClicked: App.setThemeMode(modelData.mode)
                    }
                }
            }

            Text {
                width: parent.width
                text: "当前：" + (App.darkTheme ? "深色" : "浅色")
                wrapMode: Text.Wrap
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Item { width: 1; height: 8 }

            Text {
                text: "强调色"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            Flow {
                width: parent.width
                spacing: 12

                Repeater {
                    model: App.accentList
                    delegate: Item {
                        id: swatch
                        readonly property bool hovered: swatchMouse.containsMouse
                        width: 72
                        height: 78

                        Rectangle {
                            x: 12
                            y: 0
                            width: 48
                            height: 48
                            radius: Expressive.shapeFull
                            color: "transparent"
                            border.width: 2
                            border.color: modelData.color
                            scale: swatch.hovered ? 1.22 : 1.0
                            opacity: swatch.hovered ? 0.45 : 0

                            Behavior on opacity {
                                NumberAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                            }
                            Behavior on scale {
                                enabled: !App.reducedMotion
                                NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
                            }
                        }

                        Rectangle {
                            x: 12
                            y: 0
                            width: 48
                            height: 48
                            radius: Expressive.shapeFull
                            color: modelData.color
                            border.width: modelData.name === App.accentName ? 3 : 0
                            border.color: Expressive.contentLight
                            scale: swatch.hovered
                                ? (swatchMouse.pressed ? 1.04 : 1.10)
                                : (modelData.name === App.accentName ? 1.03 : 1.0)

                            Behavior on scale {
                                enabled: !App.reducedMotion
                                NumberAnimation {
                                    duration: swatchMouse.pressed ? 90 : 180
                                    easing.type: Easing.OutBack
                                    easing.overshoot: 1.08
                                }
                            }
                        }

                        Text {
                            x: 0
                            y: 54
                            width: 72
                            horizontalAlignment: Text.AlignHCenter
                            text: modelData.name
                            color: swatch.hovered ? Expressive.contentLight : Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                            font.weight: swatch.hovered ? 600 : 400

                            Behavior on color {
                                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                            }
                        }

                        MouseArea {
                            id: swatchMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: App.setAccent(modelData.name)
                        }
                    }
                }
            }

            Item { width: 1; height: 12 }

            Text {
                text: "外观与行为"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            ToggleRow {
                label: "减少动效"
                checked: App.reducedMotion
                onToggled: (c) => App.setReducedMotion(c)
            }
            ToggleRow {
                label: "启动应用后收起开始屏幕"
                checked: App.closeOnLaunch
                onToggled: (c) => App.setCloseOnLaunch(c)
            }
            ToggleRow {
                label: "开机自启"
                checked: App.autostart
                onToggled: (c) => App.setAutostart(c)
            }

            Item { width: 1; height: 12 }

            Text {
                text: "通知"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            ToggleRow {
                label: "接管系统通知"
                checked: App.notifyTakeover
                onToggled: (c) => App.setNotifyTakeover(c)
            }

            Text {
                width: parent.width
                visible: App.notifyBusy || App.notifyError.length > 0
                wrapMode: Text.Wrap
                text: App.notifyBusy ? "正在请求通知访问权限…" : App.notifyError
                color: App.notifyError.length > 0 ? Expressive.error : Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "由 Tender 显示通知卡片，Win+N 可打开通知历史。"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Button {
                text: "测试通知"
                onClicked: App.showTestNotification()
            }

            ToggleRow {
                label: "通知铃声"
                checked: App.soundEnabled
                onToggled: (c) => App.setSoundEnabled(c)
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "提醒、文件传输完成与截屏/录屏保存使用各自专属铃声（截屏失败为低沉提示音）。"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Row {
                spacing: 8
                Button {
                    text: "试听提醒"
                    onClicked: App.previewSound("reminder")
                }
                Button {
                    text: "试听传输"
                    onClicked: App.previewSound("transfer")
                }
                Button {
                    text: "试听截屏"
                    onClicked: App.previewSound("capture")
                }
                Button {
                    text: "试听低电量"
                    onClicked: App.previewSound("battery-low")
                }
            }

            Item { width: 1; height: 12 }

            Text {
                text: "电池"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            ToggleRow {
                label: "接管低电量提示"
                checked: App.batteryTakeover
                onToggled: (c) => App.setBatteryTakeover(c)
            }

            Rectangle {
                width: parent.width
                height: 60
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: "低电量提示下限"
                    color: Expressive.contentLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                    font.weight: Expressive.type.bodyMedium.weight
                }

                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Button {
                        text: "−"
                        enabled: App.batteryLowThreshold > App.batteryLowThresholdMin
                        onClicked: App.setBatteryLowThreshold(App.batteryLowThreshold - 1)
                    }
                    Text {
                        width: 56
                        height: 40
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: Text.AlignHCenter
                        text: App.batteryLowThreshold + "%"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                        font.weight: 600
                    }
                    Button {
                        text: "+"
                        enabled: App.batteryLowThreshold < 50
                        onClicked: App.setBatteryLowThreshold(App.batteryLowThreshold + 1)
                    }
                }
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "当前状态：" + (Status.batteryPresent ? Status.batteryStatus
                                                            : "未检测到电池（接入电池后生效）")
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Text {
                width: parent.width
                visible: App.batteryAlertError.length > 0
                wrapMode: Text.Wrap
                text: App.batteryAlertError
                color: Expressive.error
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "电量降到下限时由 Tender 弹出提醒卡片并播放提示音。接管期间会关闭 Windows 的低电量通知（关键电量提醒与自动休眠保持不变），退出 Tender 或关闭此开关后恢复。"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Button {
                text: "测试低电量提醒"
                onClicked: App.testBatteryNotification()
            }

            Item { width: 1; height: 12 }

            Text {
                text: "热键与切换器"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            ToggleRow {
                label: "Win 键打开开始屏幕"
                checked: App.hotkeyStartEnabled
                onToggled: (c) => App.setHotkeyStartEnabled(c)
            }
            ToggleRow {
                label: "Win+C 打开 charms"
                checked: App.hotkeyCharmsEnabled
                onToggled: (c) => App.setHotkeyCharmsEnabled(c)
            }
            ToggleRow {
                label: "Win+N 打开通知历史"
                checked: App.hotkeyNotificationsEnabled
                onToggled: (c) => App.setHotkeyNotificationsEnabled(c)
            }
            ToggleRow {
                label: "Win+S 打开设置"
                checked: App.hotkeySettingsEnabled
                onToggled: (c) => App.setHotkeySettingsEnabled(c)
            }
            ToggleRow {
                label: "Win+R 打开 Tender 运行框"
                checked: App.hotkeyRunEnabled
                onToggled: (c) => App.setHotkeyRunEnabled(c)
            }
            ToggleRow {
                label: "Win+T 打开 Tender 任务管理器"
                checked: App.hotkeyTaskMgrEnabled
                onToggled: (c) => App.setHotkeyTaskMgrEnabled(c)
            }
            ToggleRow {
                label: "Win+E 打开 Tender 文件窗口"
                checked: App.hotkeyExplorerEnabled
                onToggled: (c) => App.setHotkeyExplorerEnabled(c)
            }
            ToggleRow {
                label: "Win+V 打开 Tender 剪贴板历史"
                checked: App.hotkeyClipboardEnabled
                onToggled: (c) => App.setHotkeyClipboardEnabled(c)
            }
            ToggleRow {
                label: "接管音量 / 静音键"
                checked: App.mediaKeysEnabled
                onToggled: (c) => App.setMediaKeysEnabled(c)
            }
            ToggleRow {
                label: "接管 Alt+Tab 切换器"
                checked: App.switcherAltTabEnabled
                onToggled: (c) => App.setSwitcherAltTab(c)
            }
            ToggleRow {
                label: "接管 Win+Tab 切换器"
                checked: App.switcherWinTabEnabled
                onToggled: (c) => App.setSwitcherWinTab(c)
            }
            ToggleRow {
                label: "切换器显示实时缩略图"
                checked: App.switcherThumbnailsEnabled
                onToggled: (c) => App.setSwitcherThumbnails(c)
            }

            Item { width: 1; height: 12 }

            Text {
                text: "语音输入"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            ToggleRow {
                label: "接管 Win+H 语音输入（本地离线识别，首次使用下载约 300 MB 模型）"
                checked: Voice.winHijackEnabled
                onToggled: (c) => Voice.setWinHijackEnabled(c)
            }

            ToggleRow {
                label: "自动添加逗号和句号"
                checked: Voice.autoPunctuationEnabled
                onToggled: (c) => Voice.setAutoPunctuationEnabled(c)
            }

            Rectangle {
                width: parent ? parent.width : 0
                height: 56
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    text: Voice.modelStatusText
                    color: Voice.modelReady
                        ? Expressive.contentVariantLight
                        : Expressive.error
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Button {
                visible: !Voice.modelReady
                enabled: !Voice.modelDownloading
                text: Voice.modelDownloading
                    ? ("正在下载语音模型 " + Voice.modelProgress + "%")
                    : "下载语音模型（约 300 MB）"
                onClicked: Voice.downloadModels()
            }

            Item { width: 1; height: 12 }

            Text {
                text: "截屏与录屏"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            ToggleRow {
                label: "接管 PrtSc 截屏（Alt+PrtSc 截取窗口）"
                checked: App.capturePrtscEnabled
                onToggled: (c) => App.setCapturePrtscEnabled(c)
            }

            DirRow {
                label: "默认截图目录"
                value: App.captureScreenshotDir
                placeholder: "图片\\Screenshots"
                onBrowse: App.pickCaptureDir("screenshot")
            }

            DirRow {
                label: "默认录屏目录"
                value: App.captureRecordDir
                placeholder: "视频\\Captures"
                onBrowse: App.pickCaptureDir("record")
            }

            Rectangle {
                width: parent.width
                height: 64
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: "录制帧率"
                    color: Expressive.contentLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                    font.weight: Expressive.type.bodyMedium.weight
                }

                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Button {
                        text: "30 fps"
                        buttonRole: App.captureRecordFps === 30 ? 1 : 2
                        onClicked: App.setCaptureRecordFps(30)
                    }
                    Button {
                        text: "60 fps"
                        buttonRole: App.captureRecordFps === 60 ? 1 : 2
                        onClicked: App.setCaptureRecordFps(60)
                    }
                }
            }

            Rectangle {
                width: parent.width
                height: 64
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: "OCR 语言"
                    color: Expressive.contentLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                    font.weight: Expressive.type.bodyMedium.weight
                }

                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Repeater {
                        model: [
                            { label: "自动", value: "auto" },
                            { label: "中文", value: "zh-Hans-CN" },
                            { label: "EN-US", value: "en-US" },
                            { label: "EN-GB", value: "en-GB" }
                        ]
                        Button {
                            text: modelData.label
                            buttonRole: App.captureOcrLanguage === modelData.value ? 1 : 2
                            onClicked: App.setCaptureOcrLanguage(modelData.value)
                        }
                    }
                }
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "PrtSc 打开截屏/录屏/OCR/滚动截屏遮罩（Alt+PrtSc 截取窗口）；Win+PrtSc、Win+Shift+S 保持系统原生。录屏选区确认后先 3 秒倒计时再开始，倒计时不计入视频；录屏中仍可截屏或 OCR。滚动截屏自动滚动窗口并拼接长图（仅向下，最多 25 屏 / 16000 px，可随时停止）。OCR 仅本机处理，只支持印刷体，不保留表格结构；系统缺少语言包时无法识别对应语言。部分 OEM 键盘将 PrtSc 映射到厂商程序时无法拦截。"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Item { width: 1; height: 12 }

            Text {
                text: "任务栏"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            Text {
                width: parent.width
                text: "提示：在开始屏幕或搜索结果中右键应用可固定/取消固定到任务栏。"
                wrapMode: Text.Wrap
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            ToggleRow {
                label: "使用替代任务栏"
                checked: App.taskbarMode === "metro"
                onToggled: (c) => {
                    if (c)
                        confirmDialog.show("切换任务栏",
                            "将隐藏 Windows 原生任务栏并由 Tender 接管。退出 Tender 或用 --restore-taskbar 会恢复原生任务栏。",
                            "切换", "取消")
                    else
                        App.setTaskbarMode("native")
                }
            }

            Item { width: 1; height: 12 }

            Text {
                text: "文件管理器"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            ToggleRow {
                label: "显示隐藏文件"
                checked: App.fileManagerShowHidden
                onToggled: (c) => App.setFileManagerShowHidden(c)
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "文件窗口会列出隐藏文件。"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            ToggleRow {
                label: "接管文件夹打开"
                checked: App.folderHandlerEnabled
                onToggled: (c) => App.setFolderHandlerEnabled(c)
            }

            ToggleRow {
                label: "重定向资源管理器窗口到 Tender"
                checked: App.redirectWindowsEnabled
                onToggled: (c) => App.setRedirectWindowsEnabled(c)
            }

            ToggleRow {
                label: "接管其他应用的文件选择器"
                checked: App.takeoverFileDialogsEnabled
                onToggled: (c) => App.setTakeoverFileDialogsEnabled(c)
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "默认关闭。开启后，其他应用打开文件或选择文件夹时用 Tender 选择器覆盖原对话框；关闭后立即恢复系统原生选择器。"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            ToggleRow {
                label: "自动修复入口关联"
                checked: App.selfHealEnabled
                onToggled: (c) => App.setSelfHealEnabled(c)
            }

            Rectangle {
                width: parent.width
                height: 80
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.right: parent.right
                    anchors.rightMargin: 228
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Text {
                        text: "入口关联状态：" + (App.assocStatus === "ok" ? "已生效"
                            : App.assocStatus === "repaired" ? "已自动修复"
                            : App.assocStatus === "failed" ? "未生效 / 应用失败"
                            : App.assocStatus === "fallback" ? "已回落（仅窗口重定向）"
                            : "未启用")
                        color: App.assocStatus === "failed" ? Expressive.error : Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "仅影响当前用户；关闭开关或「恢复原生」即还原。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }

                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Button {
                        text: "重新应用"
                        buttonRole: 2
                        onClicked: App.reapplyFolderAssociation()
                    }
                    Button {
                        text: "恢复原生"
                        buttonRole: 2
                        onClicked: App.restoreFolderAssociation()
                    }
                }
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "由 Tender 接管文件夹打开；窗口重定向会拦截新开的资源管理器窗口。「用资源管理器打开」不会被拦截。"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Item { width: 1; height: 12 }

            Text {
                text: "桌面图标"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            ToggleRow {
                label: "接管桌面图标（Tender 桌面图标层）"
                checked: App.desktopIconsEnabled
                onToggled: (c) => App.setDesktopIconsEnabled(c)
            }

            ToggleRow {
                label: "自动排列图标"
                checked: App.desktopIconsAutoArrange
                onToggled: (c) => App.setDesktopIconsAutoArrange(c)
            }

            ToggleRow {
                label: "桌面翻页"
                checked: App.desktopIconsPagingEnabled
                onToggled: (c) => App.setDesktopIconsPagingEnabled(c)
            }

            Rectangle {
                width: parent.width
                height: 60
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.right: parent.right
                    anchors.rightMargin: 176
                    anchors.verticalCenter: parent.verticalCenter
                    text: "桌面图标状态：" + (App.desktopIconsStatus === "ok" ? "正在接管"
                        : App.desktopIconsStatus === "unsupported" ? "当前系统不支持（已保留原生桌面）"
                        : App.desktopIconsStatus === "fallback" ? "已回落"
                        : "未启用")
                    elide: Text.ElideRight
                    color: App.desktopIconsStatus === "unsupported" ? Expressive.error : Expressive.contentLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }

                Button {
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    enabled: App.desktopIconsEnabled
                    text: "恢复为 Windows 桌面"
                    buttonRole: 2
                    onClicked: desktopConfirmDialog.show("恢复 Windows 桌面",
                        "将停止 Tender 桌面图标层并恢复 Windows 原生桌面图标。", "恢复", "取消")
                }
            }

            Item { width: 1; height: 12 }

            Text {
                text: "扩展工具"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            // Sub-options: dynamic wallpaper (Dyn).
            Rectangle {
                width: parent.width
                height: 64
                radius: Expressive.shapeLg
                color: dynRowMouse.containsMouse
                    ? Expressive.surfaceContainerHighLight
                    : Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: dynRowMouse.containsMouse
                    ? Expressive.withAlpha(App.accentColor, 0.5)
                    : Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)
                scale: dynRowMouse.pressed ? 0.997 : (dynRowMouse.containsMouse ? 1.004 : 1.0)

                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Behavior on border.color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Behavior on scale {
                    enabled: !App.reducedMotion
                    NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                }

                Column {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 72
                    spacing: 2
                    Text {
                        text: "壁纸"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.body.size
                        font.weight: 500
                    }
                    Text {
                        text: Wallpaper.active ? "正在桌面显示 · " + Wallpaper.statusText : "允许动态壁纸（GIF 动图）与静态图片，图标照常显示"
                        width: parent.width
                        elide: Text.ElideRight
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\u203A"
                    color: dynRowMouse.containsMouse ? Expressive.primaryLight : Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: 20
                    transform: Translate {
                        x: dynRowMouse.containsMouse ? 4 : 0
                        Behavior on x {
                            enabled: !App.reducedMotion
                            NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                        }
                    }
                    Behavior on color {
                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                    }
                }
                MouseArea {
                    id: dynRowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        page.leavingSettings = true
                        App.settingsScrollY = flick.contentY
                        App.openPage("dyn")
                    }
                }
            }

            // Sub-options: usage statistics (FengLazi).
            Rectangle {
                width: parent.width
                height: 64
                radius: Expressive.shapeLg
                color: usageRowMouse.containsMouse
                    ? Expressive.surfaceContainerHighLight
                    : Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: usageRowMouse.containsMouse
                    ? Expressive.withAlpha(App.accentColor, 0.5)
                    : Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)
                scale: usageRowMouse.pressed ? 0.997 : (usageRowMouse.containsMouse ? 1.004 : 1.0)

                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Behavior on border.color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Behavior on scale {
                    enabled: !App.reducedMotion
                    NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                }

                Column {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 72
                    spacing: 2
                    Text {
                        text: "凤辣子 · 使用时长统计"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.body.size
                        font.weight: 500
                    }
                    Text {
                        text: Usage.enabled
                            ? "今日 " + Usage.todayText + " · " + Usage.statusText
                            : "已关闭 · 点击开启"
                        width: parent.width
                        elide: Text.ElideRight
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\u203A"
                    color: usageRowMouse.containsMouse ? Expressive.primaryLight : Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: 20
                    transform: Translate {
                        x: usageRowMouse.containsMouse ? 4 : 0
                        Behavior on x {
                            enabled: !App.reducedMotion
                            NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                        }
                    }
                    Behavior on color {
                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                    }
                }
                MouseArea {
                    id: usageRowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        page.leavingSettings = true
                        App.settingsScrollY = flick.contentY
                        App.openPage("usage")
                    }
                }
            }

            // Media viewer (Feel) entry.
            Rectangle {
                width: parent.width
                height: 64
                radius: Expressive.shapeLg
                color: feelRowMouse.containsMouse
                    ? Expressive.surfaceContainerHighLight
                    : Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: feelRowMouse.containsMouse
                    ? Expressive.withAlpha(App.accentColor, 0.5)
                    : Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)
                scale: feelRowMouse.pressed ? 0.997 : (feelRowMouse.containsMouse ? 1.004 : 1.0)

                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Behavior on border.color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Behavior on scale {
                    enabled: !App.reducedMotion
                    NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                }

                Column {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 72
                    spacing: 2
                    Text {
                        text: "媒体查看器 · Feel"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.body.size
                        font.weight: 500
                    }
                    Text {
                        text: "内置图片 / 视频 / 音频查看与播放"
                        width: parent.width
                        elide: Text.ElideRight
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\u203A"
                    color: feelRowMouse.containsMouse ? Expressive.primaryLight : Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: 20
                    transform: Translate {
                        x: feelRowMouse.containsMouse ? 4 : 0
                        Behavior on x {
                            enabled: !App.reducedMotion
                            NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                        }
                    }
                    Behavior on color {
                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                    }
                }
                MouseArea {
                    id: feelRowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        page.leavingSettings = true
                        App.settingsScrollY = flick.contentY
                        App.openPage("feel")
                    }
                }
            }

            ToggleRow {
                label: "接管媒体文件打开（用 Feel 打开图片 / 视频 / 音频）"
                checked: App.feelTakeoverEnabled
                onToggled: (c) => App.setFeelTakeoverEnabled(c)
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "默认关闭。开启后双击常见图片 / 视频 / 音频文件由 Feel 打开：写入当前用户 ProgID 与扩展名关联并备份原默认，关闭开关或退出 Tender 时恢复。"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Row {
                spacing: 10
                Button {
                    text: "恢复原关联"
                    buttonRole: 2
                    enabled: App.feelTakeoverEnabled
                    onClicked: App.restoreFeelTakeover()
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "状态：" + (App.feelTakeoverStatus === "ok" ? "已接管"
                           : (App.feelTakeoverStatus === "repaired" ? "已接管（已修复）"
                           : (App.feelTakeoverStatus === "failed" ? "未生效" : "未启用")))
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
            }

            // Mouse layer (custom cursor icons).
            Text {
                text: "鼠标"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            ToggleRow {
                label: "使用 Tender 鼠标图标（替换当前会话系统光标）"
                checked: App.cursorCustomEnabled
                onToggled: (c) => App.setCursorCustomEnabled(c)
            }

            ToggleRow {
                label: "按住 Ctrl 显示放大镜（松开收回）"
                checked: App.cursorMagnifierEnabled
                onToggled: (c) => App.setCursorMagnifierEnabled(c)
            }

            Rectangle {
                visible: App.cursorMagnifierEnabled
                width: parent.width
                height: 64
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: "放大镜倍率"
                    color: Expressive.contentLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                    font.weight: Expressive.type.bodyMedium.weight
                }

                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Repeater {
                        model: [2, 2.5, 3, 4]
                        Button {
                            readonly property bool selected:
                                Math.abs(App.cursorMagnifierZoom - modelData) < 0.01
                            text: modelData + "×"
                            buttonRole: selected ? 1 : 0
                            implicitHeight: 34
                            implicitWidth: 56
                            onClicked: App.setCursorMagnifierZoom(modelData)
                        }
                    }
                }
            }

            Rectangle {
                width: parent.width
                height: 64
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.right: restoreCursorButton.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    text: "关闭图标替换时恢复 Windows 原光标；退出 Tender 自动恢复"
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }

                Button {
                    id: restoreCursorButton
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: "恢复 Windows 光标"
                    buttonRole: 2
                    onClicked: App.restoreSystemCursors()
                }
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "自定义光标为 Tender 自绘图标，覆盖箭头 / 文本 / 手型 / 十字 / 缩放 / 移动 / 忙碌等系统状态；应用自带的自定义光标保持不变。图标随系统光标大小缩放，不修改 Windows 光标方案。按住 Ctrl 约 0.2 秒后在光标旁弹出圆形放大镜并跟随光标（按其它键即取消），松开 Ctrl 收回；不接管鼠标按键。"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Item { width: 1; height: 12 }

            // Nearby transfer switches (communication UI lives on the start-screen card / nearby page).
            Text {
                text: "附近传输"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            ToggleRow {
                label: "启用附近传输"
                checked: Nearby.enabled
                onToggled: (c) => Nearby.enabled = c
            }

            ToggleRow {
                label: "蓝牙辅助发现（不可用时自动降级为 Wi-Fi 扫描）"
                checked: Nearby.bleRendezvous
                onToggled: (c) => Nearby.bleRendezvous = c
            }

            ToggleRow {
                label: "已信任设备自动接受"
                checked: Nearby.autoAcceptTrusted
                onToggled: (c) => Nearby.autoAcceptTrusted = c
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "设置页只放开关；接收 / 发送 / 进度与信任设备管理在开始页顶部的「附近传输」卡片里。接收端会临时开启 Tender-XXXXXX 移动热点，结束后自动恢复原热点与 Wi-Fi。"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Item { width: 1; height: 12 }

            // Away file agent config (enable switch and full transcript live on the away card / page).
            Text {
                text: "离开一下（Away）"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "设备链路只走局域网 / 热点直连，不跨互联网；模型请求会发往下面填写的 API 端点（可填本地端点完全离线）。开启后已信任设备可读写、删除本机文件；默认写前备份、删除进回收站并记录审计。开关、请求与完整对话在开始页「离开一下」卡片和「离开一下」页面中。"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Column {
                width: parent.width
                spacing: 6

                Text {
                    text: "API 地址（OpenAI 兼容完整端点，直接 POST 到此地址）"
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
                InputField {
                    id: awayApiUrlField
                    width: parent.width
                    maxLength: 512
                    text: Away.apiUrl
                    placeholderText: "https://api.example.com/v1/chat/completions"
                    onAccepted: Away.apiUrl = text
                    onEdited: (value) => Away.apiUrl = value
                }
            }

            Column {
                width: parent.width
                spacing: 6

                Text {
                    text: "模型"
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
                InputField {
                    id: awayModelField
                    width: parent.width
                    maxLength: 128
                    text: Away.model
                    placeholderText: "例如 deepseek-chat / local-model"
                    onAccepted: Away.model = text
                    onEdited: (value) => Away.model = value
                }
            }

            Column {
                width: parent.width
                spacing: 6

                Text {
                    text: "API Key（使用 Windows DPAPI 加密保存，界面与日志不回显）"
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
                Row {
                    width: parent.width
                    spacing: 8

                    InputField {
                        id: awayApiKeyField
                        width: parent.width - awayKeySaveBtn.width - awayKeyClearBtn.width - 16
                        maxLength: 512
                        echoMode: TextInput.Password
                        placeholderText: Away.apiKeySaved ? "已保存（输入新 Key 覆盖）" : "输入 API Key"
                        onAccepted: page.saveAwayApiKey()
                    }
                    Button {
                        id: awayKeySaveBtn
                        text: "保存"
                        buttonRole: 1
                        enabled: awayApiKeyField.text.trim().length > 0
                        onClicked: page.saveAwayApiKey()
                    }
                    Button {
                        id: awayKeyClearBtn
                        text: "清除"
                        buttonRole: 2
                        enabled: Away.apiKeySaved
                        onClicked: {
                            Away.clearApiKey()
                            awayApiKeyField.clear()
                        }
                    }
                }
                Text {
                    text: Away.apiKeySaved ? "API Key 已保存" : "未保存 API Key"
                    color: Away.apiKeySaved ? Expressive.primaryLight : Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
            }

            Row {
                width: parent.width
                spacing: 10

                Button {
                    id: awayTestBtn
                    text: Away.testing ? "测试中…" : "测试连接"
                    buttonRole: 2
                    enabled: !Away.testing
                    onClicked: Away.testConnection()
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - awayTestBtn.width - 10
                    wrapMode: Text.Wrap
                    text: Away.testStatus.length > 0
                          ? Away.testStatus
                          : "用当前配置发送一次最小请求（无工具、10 秒超时），不会输出 API Key。"
                    color: Away.testStatus.indexOf("连接成功") === 0
                           ? Expressive.primaryLight : Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
            }

            Text {
                visible: Away.error.length > 0
                width: parent.width
                wrapMode: Text.Wrap
                text: Away.error
                color: Expressive.error
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            ToggleRow {
                label: "写前备份（覆盖、追加、永久删除前先备份；备份失败则中止操作）"
                checked: Away.backupBeforeWrite
                onToggled: (c) => Away.backupBeforeWrite = c
            }

            ToggleRow {
                label: "移动热点兜底（双方不在同一局域网时由本机提供 Tender-XXXXXX 热点；开启 Away 期间保持，关闭后恢复原热点）"
                checked: Away.hotspotFallback
                onToggled: (c) => Away.hotspotFallback = c
            }

            DirRow {
                label: "接收目录（已信任设备发来的文件保存到此）"
                value: Away.receiveDir
                placeholder: "Downloads\\TenderAway"
                onBrowse: App.openPicker("pickFolder", "", Away.receiveDir, "away.dir")
            }

            Rectangle {
                width: parent.width
                height: 64
                radius: Expressive.shapeLg
                color: awayPeersMouse.containsMouse
                    ? Expressive.surfaceContainerHighLight
                    : Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: awayPeersMouse.containsMouse
                    ? Expressive.withAlpha(App.accentColor, 0.5)
                    : Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Behavior on border.color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }

                Column {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.right: parent.right
                    anchors.rightMargin: 44
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Text {
                        text: "已信任设备管理"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.body.size
                        font.weight: 500
                    }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: "已信任 " + (Away.trustedPeers || []).length
                              + " 台 · 去「附近传输」页配对 / 忘记设备"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\u203A"
                    color: awayPeersMouse.containsMouse ? Expressive.primaryLight
                                                        : Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: 20
                }
                MouseArea {
                    id: awayPeersMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        page.leavingSettings = true
                        App.settingsScrollY = flick.contentY
                        App.openPage("nearby")
                    }
                }
            }

            Row {
                width: parent.width
                spacing: 12

                Button {
                    text: "清空对话记录"
                    buttonRole: 2
                    enabled: Away.exchanges.length > 0
                    onClicked: awayClearDialog.show("清空对话记录",
                        "将清空所有「离开一下」的对话记录（不影响审计日志、写前备份和已接收文件）。是否继续？",
                        "清空", "取消")
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "共 " + Away.exchanges.length + " 条 · 不影响审计与备份"
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
            }

            Item { width: 1; height: 12 }

            // Sub-options: TongQue app lock.
            Rectangle {
                width: parent.width
                height: 64
                radius: Expressive.shapeLg
                color: lockRowMouse.containsMouse
                    ? Expressive.surfaceContainerHighLight
                    : Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: lockRowMouse.containsMouse
                    ? Expressive.withAlpha(App.accentColor, 0.5)
                    : Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)
                scale: lockRowMouse.pressed ? 0.997 : (lockRowMouse.containsMouse ? 1.004 : 1.0)

                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Behavior on border.color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Behavior on scale {
                    enabled: !App.reducedMotion
                    NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                }

                Column {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 72
                    spacing: 2
                    Text {
                        text: "铜雀 · 应用锁"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.body.size
                        font.weight: 500
                    }
                    Text {
                        text: Lock.configured
                            ? Lock.statusText + (Lock.ruleCount > 0 ? " · " + Lock.ruleCount + " 条规则" : "")
                            : "为程序设置 PIN，切到该程序时自动遮挡"
                        width: parent.width
                        elide: Text.ElideRight
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\u203A"
                    color: lockRowMouse.containsMouse ? Expressive.primaryLight : Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: 20
                    transform: Translate {
                        x: lockRowMouse.containsMouse ? 4 : 0
                        Behavior on x {
                            enabled: !App.reducedMotion
                            NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                        }
                    }
                    Behavior on color {
                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                    }
                }
                MouseArea {
                    id: lockRowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        page.leavingSettings = true
                        App.settingsScrollY = flick.contentY
                        App.openPage("lock")
                    }
                }
            }

            Item { width: 1; height: 12 }

            Text {
                text: "关于"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            Text {
                width: parent.width
                text: "Tender " + App.version
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.body.size
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "设计规格：Expressive.css（MIT）· Windows 8 Microsoft Design Language\n运行时：Qt " + App.qtVersion + "（LGPLv3，动态链接）\n本程序仅使用用户态覆盖层，不注入任何进程。"
                color: Expressive.muted
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }
        }
    }

    ScrollBar {
        target: flick
        anchors.top: flick.top
        anchors.bottom: flick.bottom
        anchors.topMargin: 32
        anchors.bottomMargin: 32
        anchors.right: parent.right
        anchors.rightMargin: 24
    }

    Dialog {
        id: confirmDialog
        anchors.fill: parent
        onAccepted: App.setTaskbarMode("metro")
    }

    Dialog {
        id: desktopConfirmDialog
        anchors.fill: parent
        onAccepted: App.restoreNativeDesktop()
    }

    Dialog {
        id: awayClearDialog
        anchors.fill: parent
        hasCancel: true
        onAccepted: Away.clearHistory()
    }
}
