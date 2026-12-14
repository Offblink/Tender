import QtQuick
import QtQuick.Window
import ElevenToEight

Window {
    id: win
    objectName: "charmsWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: Metro.chrome
    visibility: Window.Hidden

    readonly property int widthLogical: 86

    Item {
        id: focusScope
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: App.dismissCharms()
    }

    Item {
        id: slideRoot
        anchors.fill: parent
        x: win.visible ? 0 : width
        Behavior on x {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Metro.motion.fast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Metro.curveMain
            }
        }

        Rectangle {
            anchors.fill: parent
            color: Metro.chrome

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

                    Rectangle {
                        anchors.fill: parent
                        color: mouse.containsMouse ? Metro.chrome2 : "transparent"
                    }

                    Column {
                        anchors.centerIn: parent
                        spacing: 4
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: modelData.glyph
                            color: Metro.paper
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 20
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: modelData.label
                            color: Metro.paper
                            font.family: Metro.fontFamily
                            font.pixelSize: Metro.type.caption.size
                            font.weight: Metro.type.caption.weight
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

    onActiveChanged: {
        if (active)
            focusScope.forceActiveFocus()
    }

    onVisibleChanged: {
        if (visible)
            focusScope.forceActiveFocus()
    }
}
