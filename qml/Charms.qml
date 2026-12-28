import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "charmsWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden

    readonly property int widthLogical: 86
    readonly property var bellEase: [0.65, 0.0, 0.35, 1.0]
    property real reveal: 0

    function playOpen(reset) {
        motion.playOpen(reset)
    }

    function playClose() {
        motion.playClose()
    }

    RevealMotion {
        id: motion
        host: win
        openRevealDuration: 180
        closeRevealDuration: 150
        openCurve: win.bellEase
        closeCurve: win.bellEase
        onCloseFinished: if (App.charmsClosing) App.finishHideCharms()
    }

    Connections {
        target: App
        function onCharmsClosingChanged() {
            if (App.charmsClosing)
                win.playClose()
            else if (win.visible)
                win.playOpen(false)
        }
    }

    onActiveChanged: {
        if (active)
            focusScope.forceActiveFocus()
    }

    onVisibleChanged: {
        if (visible) {
            focusScope.forceActiveFocus()
            playOpen(true)
        } else {
            motion.reset()
        }
    }

    Item {
        id: focusScope
        x: 0
        y: 0
        width: win.width
        height: win.height
        focus: true
        Keys.onEscapePressed: App.dismissCharms()

        Item {
            id: slideRoot
            width: win.width
            height: win.height
            x: (1 - win.reveal) * win.width

            PopupSurface {
                anchors.fill: parent
                hairline: false

                Column {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: 86

                    Repeater {
                        model: [
                            { label: "搜索", glyph: "\uE721", action: "search" },
                            { label: "共享", glyph: "\uE72D", action: "share" },
                            { label: "开始", glyph: "\uE80F", action: "start" },
                            { label: "设备", glyph: "\uE772", action: "device" },
                            { label: "设置", glyph: "\uE713", action: "settings" }
                        ]
                        delegate: Item {
                            width: 86
                            height: 66
                            scale: mouse.containsMouse ? (mouse.pressed ? 0.95 : 1.08) : 1.0

                            Behavior on scale {
                                enabled: !App.reducedMotion
                                NumberAnimation {
                                    duration: mouse.pressed ? 90 : 180
                                    easing.type: Easing.OutBack
                                    easing.overshoot: 1.12
                                }
                            }

                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: 4
                                radius: Expressive.shapeLg
                                color: mouse.containsMouse
                                    ? Expressive.withAlpha(Expressive.content, 0.12)
                                    : "transparent"
                                border.width: mouse.containsMouse ? 1 : 0
                                border.color: Expressive.withAlpha(Expressive.content, 0.28)
                                Behavior on color {
                                    ColorAnimation {
                                        duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                                    }
                                }
                            }

                            Column {
                                anchors.centerIn: parent
                                spacing: 4
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.glyph
                                    color: Expressive.content
                                    font.family: "Segoe MDL2 Assets"
                                    font.pixelSize: 20
                                }
                                TenderText {
                                    role: "labelMedium"
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.label
                                    color: Expressive.contentVariant
                                }
                            }

                            MouseArea {
                                id: mouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: App.charmsAction(modelData.action)
                            }
                        }
                    }
                }
            }
        }
    }
}
