import QtQuick
import ElevenToEight

Item {
    id: root
    property bool checked: false
    signal toggled(bool checked)

    implicitWidth: 44
    implicitHeight: 20

    Rectangle {
        id: track
        anchors.fill: parent
        radius: 0
        color: root.checked ? App.accentColor : "transparent"
        border.width: 2
        border.color: root.checked ? App.accentColor : Metro.muted
    }

    Rectangle {
        id: knob
        width: 12
        height: 12
        y: (root.height - height) / 2
        x: root.checked ? root.width - width - 4 : 4
        radius: 0
        color: root.checked ? App.onAccentColor : Metro.muted

        Behavior on x {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Metro.motion.quick
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Metro.curveMain
            }
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: root.toggled(!root.checked)
    }
}
