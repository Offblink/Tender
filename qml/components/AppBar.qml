import QtQuick
import ElevenToEight

Item {
    id: root
    property var actions: []   // [{ label, glyph }]
    property bool open: true
    signal actionClicked(int index)

    implicitHeight: 88
    clip: true

    y: open ? 0 : height

    Behavior on y {
        NumberAnimation {
            duration: App.reducedMotion ? 1 : Metro.motion.fast
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Metro.curveMain
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: 0
        color: Metro.chrome
    }

    Row {
        anchors.left: parent.left
        anchors.top: parent.top
        height: parent.height

        Repeater {
            model: root.actions
            delegate: Item {
                width: 88
                height: 88
                Rectangle {
                    anchors.fill: parent
                    color: mouse.containsMouse ? Metro.chrome2 : "transparent"
                }
                Column {
                    anchors.centerIn: parent
                    spacing: 6
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: modelData.glyph || ""
                        color: Metro.paper
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 20
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: modelData.label || ""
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
                    onClicked: root.actionClicked(index)
                }
            }
        }
    }
}
