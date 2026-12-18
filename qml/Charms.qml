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
        if (App.reducedMotion) {
            openGroup.stop()
            closeGroup.stop()
            reveal = 1
            return
        }
        if (reset)
            reveal = 0
        closeGroup.stop()
        openReveal.to = 1
        openGroup.restart()
    }

    function playClose() {
        if (App.reducedMotion) {
            openGroup.stop()
            closeGroup.stop()
            reveal = 0
            App.finishHideCharms()
            return
        }
        openGroup.stop()
        closeReveal.to = 0
        closeGroup.restart()
    }

    ParallelAnimation {
        id: openGroup
        NumberAnimation {
            id: openReveal
            target: win
            property: "reveal"
            to: 1
            duration: 180
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
    }

    ParallelAnimation {
        id: closeGroup
        NumberAnimation {
            id: closeReveal
            target: win
            property: "reveal"
            to: 0
            duration: 150
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        onFinished: if (App.charmsClosing)
            App.finishHideCharms()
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
            openGroup.stop()
            closeGroup.stop()
            reveal = 0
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

            Rectangle {
                anchors.fill: parent
                radius: Expressive.shapeXl
                color: Expressive.glassRegularBg
                border.width: 1
                border.color: Expressive.glassBorder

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
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.label
                                    color: Expressive.contentVariant
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelMedium.size
                                    font.weight: Expressive.type.labelMedium.weight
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
