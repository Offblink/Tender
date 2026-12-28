import QtQuick
import Tender

// Keyboard key cap. Clickable when `clickable` is true.
Rectangle {
    id: keycap
    property string label: ""
    property bool clickable: false
    signal clicked()
    implicitWidth: keyLabel.implicitWidth + 18
    implicitHeight: 26
    radius: 8
    color: keyMouse.containsMouse && clickable ? Expressive.secondaryContainer : Expressive.surfaceContainerHigh
    border.width: 1
    border.color: clickable && keyMouse.containsMouse ? Expressive.primary
                                                      : Expressive.withAlpha(Expressive.outlineVariant, 0.55)
    Text {
        id: keyLabel
        anchors.centerIn: parent
        text: parent.label
        color: Expressive.content
        font.family: "Consolas"
        font.pixelSize: 12
        font.weight: 600
    }
    MouseArea {
        id: keyMouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: clickable
        cursorShape: clickable ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: keycap.clicked()
    }
}
