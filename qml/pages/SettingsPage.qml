import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    component ToggleRow: Item {
        id: row
        property string label
        property bool checked
        signal toggled(bool checked)

        width: parent ? parent.width : 0
        height: 60

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerLowLight
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)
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

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.height + 120
        clip: true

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
                onBackClicked: App.closePage()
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
                text: "当前：" + (App.darkTheme ? "深色" : "浅色") + "（跟随系统时随 Windows 应用主题切换）"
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
                        width: 72
                        height: 78

                        Rectangle {
                            x: 12
                            y: 0
                            width: 48
                            height: 48
                            radius: Expressive.shapeFull
                            color: modelData.color
                            border.width: modelData.name === App.accentName ? 3 : 0
                            border.color: Expressive.contentLight
                        }

                        Text {
                            x: 0
                            y: 54
                            width: 72
                            horizontalAlignment: Text.AlignHCenter
                            text: modelData.name
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }

                        MouseArea {
                            anchors.fill: parent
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
                label: "开机自启（写入 HKCU Run）"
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
                label: "接管系统通知（原生横幅静音，Tender 自绘弹窗）"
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
                text: "开启后会关闭 Windows 原生通知横幅，由 Tender 弹出通知卡片；通知仍保留在 Win+N 通知中心。点击卡片打开来源应用，Get It 收起该通知。"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Button {
                text: "测试通知"
                onClicked: App.showTestNotification()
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
                label: "Win+R 打开 Tender 运行框"
                checked: App.hotkeyRunEnabled
                onToggled: (c) => App.setHotkeyRunEnabled(c)
            }
            ToggleRow {
                label: "Win+T 打开 Tender 任务管理器（Ctrl+Shift+Esc 留给系统）"
                checked: App.hotkeyTaskMgrEnabled
                onToggled: (c) => App.setHotkeyTaskMgrEnabled(c)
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
                text: "任务栏"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            Text {
                width: parent.width
                text: "提示：在开始屏幕、搜索结果或全部应用页右键应用可固定/取消固定到任务栏。"
                wrapMode: Text.Wrap
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            ToggleRow {
                label: "使用替代任务栏（隐藏 Windows 原生任务栏）"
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
                text: "扩展工具"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            // Sub-options: dynamic wallpaper (Dyn) and file unlock (Unlock).
            Rectangle {
                width: parent.width
                height: 64
                radius: Expressive.shapeLg
                color: dynRowMouse.containsMouse
                    ? Expressive.withAlpha(Expressive.contentLight, 0.10)
                    : Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }

                Column {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 72
                    spacing: 2
                    Text {
                        text: "动态壁纸"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.body.size
                        font.weight: 500
                    }
                    Text {
                        text: Wallpaper.active ? "正在桌面播放 · " + Wallpaper.statusText : "用自己的 GIF 当桌面壁纸，图标照常显示"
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
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: 20
                }
                MouseArea {
                    id: dynRowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: App.openPage("dyn")
                }
            }

            Rectangle {
                width: parent.width
                height: 64
                radius: Expressive.shapeLg
                color: unlockRowMouse.containsMouse
                    ? Expressive.withAlpha(Expressive.contentLight, 0.10)
                    : Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }

                Column {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 72
                    spacing: 2
                    Text {
                        text: "文件解锁"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.body.size
                        font.weight: 500
                    }
                    Text {
                        text: "找出占用进程，强制移动 / 删除 / 重命名被占用的对象"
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
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: 20
                }
                MouseArea {
                    id: unlockRowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: App.openPage("unlock")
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
}
