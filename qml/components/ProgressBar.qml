import QtQuick
import ElevenToEight

Item {
    id: root
    property real value: -1   // < 0 means indeterminate
    property color color: App.accentColor

    implicitHeight: 4
    clip: true

    Rectangle {
        anchors.fill: parent
        radius: 0
        color: Metro.line
    }

    Rectangle {
        visible: root.value >= 0
        height: parent.height
        width: Math.max(0, Math.min(1, root.value)) * parent.width
        color: root.color
    }

    Rectangle {
        id: indeterminate
        visible: root.value < 0
        height: parent.height
        width: parent.width * 0.38
        color: root.color
        x: -width

        NumberAnimation on x {
            from: -indeterminate.width
            to: root.width
            duration: 2600
            loops: Animation.Infinite
            running: indeterminate.visible
        }
    }
}
