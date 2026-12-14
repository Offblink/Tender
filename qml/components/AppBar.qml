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
            duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastSpatial
            easing.type: Easing.OutBack
            easing.overshoot: Expressive.springOvershoot
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: Expressive.shapeXl
        color: Expressive.surfaceContainer
        border.width: 1
        border.color: Expressive.glassBorder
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
                    anchors.margins: 6
                    radius: Expressive.shapeLg
                    color: mouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.10)
                        : "transparent"
                }
                Column {
                    anchors.centerIn: parent
                    spacing: 6
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: modelData.glyph || ""
                        color: Expressive.content
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 20
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: modelData.label || ""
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
                    onClicked: root.actionClicked(index)
                }
            }
        }
    }
}
