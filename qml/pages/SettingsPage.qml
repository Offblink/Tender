import QtQuick
import ElevenToEight

Rectangle {
    id: page
    color: Metro.paper

    component ToggleRow: Item {
        id: row
        property string label
        property bool checked
        signal toggled(bool checked)

        width: parent ? parent.width : 0
        height: 56

        Text {
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 80
            text: row.label
            wrapMode: Text.Wrap
            color: Metro.ink
            font.family: Metro.fontFamily
            font.pixelSize: Metro.type.body.size
            font.weight: Metro.type.body.weight
        }

        Toggle {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            checked: row.checked
            onToggled: (c) => row.toggled(c)
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: Metro.line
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
                text: "强调色"
                color: Metro.ink
                font.family: Metro.fontFamily
                font.pixelSize: Metro.type.subtitle.size
                font.weight: Metro.type.subtitle.weight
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
                            radius: 0
                            color: modelData.color
                            border.width: modelData.name === App.accentName ? 3 : 0
                            border.color: Metro.ink
                        }

                        Text {
                            x: 0
                            y: 54
                            width: 72
                            horizontalAlignment: Text.AlignHCenter
                            text: modelData.name
                            color: Metro.muted
                            font.family: Metro.fontFamily
                            font.pixelSize: Metro.type.caption.size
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
                color: Metro.ink
                font.family: Metro.fontFamily
                font.pixelSize: Metro.type.subtitle.size
                font.weight: Metro.type.subtitle.weight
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
                label: "在开始屏幕显示全部应用入口"
                checked: App.showAllApps
                onToggled: (c) => App.setShowAllApps(c)
            }
            ToggleRow {
                label: "开机自启（写入 HKCU Run）"
                checked: App.autostart
                onToggled: (c) => App.setAutostart(c)
            }

            Item { width: 1; height: 12 }

            Text {
                text: "热键与切换器"
                color: Metro.ink
                font.family: Metro.fontFamily
                font.pixelSize: Metro.type.subtitle.size
                font.weight: Metro.type.subtitle.weight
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
                color: Metro.ink
                font.family: Metro.fontFamily
                font.pixelSize: Metro.type.subtitle.size
                font.weight: Metro.type.subtitle.weight
            }

            ToggleRow {
                label: "使用 Metro 任务栏（隐藏 Windows 原生任务栏）"
                checked: App.taskbarMode === "metro"
                onToggled: (c) => {
                    if (c)
                        confirmDialog.show("切换任务栏",
                            "将隐藏 Windows 原生任务栏并由 11To8 接管。退出 11To8 或用 --restore-taskbar 会恢复原生任务栏。",
                            "切换", "取消")
                    else
                        App.setTaskbarMode("native")
                }
            }

            Item { width: 1; height: 12 }

            Text {
                text: "关于"
                color: Metro.ink
                font.family: Metro.fontFamily
                font.pixelSize: Metro.type.subtitle.size
                font.weight: Metro.type.subtitle.weight
            }

            Text {
                width: parent.width
                text: "11To8 " + App.version
                color: Metro.ink
                font.family: Metro.fontFamily
                font.pixelSize: Metro.type.body.size
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "设计规格：Metro.css（MIT）· Windows 8 Microsoft Design Language\n运行时：Qt " + App.qtVersion + "（LGPLv3，动态链接）\n本程序仅使用用户态覆盖层，不注入任何进程。"
                color: Metro.muted
                font.family: Metro.fontFamily
                font.pixelSize: Metro.type.caption.size
            }
        }
    }

    Dialog {
        id: confirmDialog
        anchors.fill: parent
        onAccepted: App.setTaskbarMode("metro")
    }
}
