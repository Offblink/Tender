import QtQuick
import Tender

Column {
    id: root
    spacing: 20
    width: parent ? parent.width : 0

    signal subpageRequested(string target)
    signal sectionRequested(string sectionId)
    signal taskbarConfirmRequested()
    signal desktopRestoreRequested()
    signal awayClearRequested()

    SettingSection {
        title: "主题"
        spacing: 12

        Rectangle {
            objectName: "theme"
            width: parent.width
            height: 64
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerLowLight
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

            TenderText {
                role: "bodyMedium"
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: "主题模式"
                color: Expressive.contentLight
            }

            Row {
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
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
        }

        TenderText {
            role: "caption"
            width: parent.width
            text: "当前：" + (App.darkTheme ? "深色" : "浅色")
            wrapMode: Text.Wrap
            color: Expressive.contentVariantLight
        }
    }

    SettingSection {
        title: "强调色"
        spacing: 12

        Flow {
            objectName: "accent"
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

                    TenderText {
                        role: "caption"
                        x: 0
                        y: 54
                        width: 72
                        horizontalAlignment: Text.AlignHCenter
                        text: modelData.name
                        color: swatch.hovered ? Expressive.contentLight : Expressive.contentVariantLight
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
    }

    SettingSection {
        title: "外观与行为"

        SettingRow {
            objectName: "reducedMotion"
            label: "减少动效"
            checked: App.reducedMotion
            onToggled: (c) => App.setReducedMotion(c)
        }
        SettingRow {
            objectName: "closeOnLaunch"
            label: "启动应用后收起开始屏幕"
            checked: App.closeOnLaunch
            onToggled: (c) => App.setCloseOnLaunch(c)
        }
        SettingRow {
            objectName: "autostart"
            label: "开机自启"
            checked: App.autostart
            onToggled: (c) => App.setAutostart(c)
        }
    }
}
