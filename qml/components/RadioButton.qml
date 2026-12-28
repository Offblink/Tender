import QtQuick
import Tender

// Radio button with optional trailing label. The parent owns `checked`.
Item {
    id: root
    property string label: ""
    property bool checked: false
    readonly property bool hovered: layer.hovered
    signal clicked()

    implicitWidth: Math.max(22, ring.width + (label.length > 0 ? labelText.implicitWidth + 10 : 0))
    implicitHeight: 24

    Rectangle {
        id: ring
        width: 22
        height: 22
        anchors.verticalCenter: parent.verticalCenter
        radius: Expressive.shapeFull
        color: "transparent"
        border.width: root.checked ? 6 : 2
        border.color: root.checked
            ? TenderTheme.accentColor
            : (layer.hovered ? TenderTheme.accentColor : Expressive.outline)

        Behavior on border.color {
            ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
        }
    }

    TenderText {
        id: labelText
        anchors.left: ring.right
        anchors.leftMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        text: root.label
        role: "bodyMedium"
        color: Expressive.content
    }

    StateLayer {
        id: layer
        anchors.fill: parent
        radius: Expressive.shapeSm
        focusable: true
        hoverOpacity: 0
        pressOpacity: 0
        onClicked: root.clicked()
    }
}
