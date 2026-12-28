import QtQuick
import Tender

Item {
    id: root
    property real value: -1   // < 0 means indeterminate
    property color color: TenderTheme.accentColor

    implicitHeight: 8
    clip: true

    Rectangle {
        anchors.fill: parent
        radius: Expressive.shapeFull
        color: Expressive.surfaceContainerHighLight
    }

    Rectangle {
        visible: root.value >= 0
        height: parent.height
        width: Math.max(0, Math.min(1, root.value)) * parent.width
        radius: Expressive.shapeFull
        color: root.color
    }

    Rectangle {
        id: indeterminate
        visible: root.value < 0
        height: parent.height
        width: parent.width * 0.38
        radius: Expressive.shapeFull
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
