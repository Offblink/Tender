import QtQuick
import Tender

// Checkbox with optional trailing label. The parent owns the `checked` state.
Item {
    id: root
    property string label: ""
    property bool checked: false
    readonly property bool hovered: layer.hovered
    signal toggled(bool checked)

    implicitWidth: Math.max(22, box.width + (label.length > 0 ? labelText.implicitWidth + 10 : 0))
    implicitHeight: 24

    Rectangle {
        id: box
        width: 22
        height: 22
        anchors.verticalCenter: parent.verticalCenter
        radius: Expressive.shapeXs + 2
        color: root.checked
            ? TenderTheme.accentColor
            : (layer.hovered ? Expressive.surfaceContainerHighest : "transparent")
        border.width: root.checked ? 0 : 1.5
        border.color: root.checked ? TenderTheme.accentColor : Expressive.outline

        Behavior on color {
            ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
        }

        Text {
            anchors.centerIn: parent
            visible: root.checked
            text: "✓"
            color: TenderTheme.accentInk
            font.family: Expressive.fontFamily
            font.pixelSize: 14
            font.weight: 700
        }
    }

    TenderText {
        id: labelText
        anchors.left: box.right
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
        onClicked: root.toggled(!root.checked)
    }
}
