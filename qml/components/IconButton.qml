import QtQuick
import Tender

// Small square icon button (Segoe MDL2 / Fluent glyph) with hover tint.
Item {
    id: root
    property string glyph: ""
    property int buttonSize: 28
    property int glyphSize: 11
    property string glyphFamily: "Segoe MDL2 Assets"
    property color glyphColor: Expressive.content
    property color hoverColor: Expressive.withAlpha(Expressive.content, 0.12)
    property real radius: Expressive.shapeFull
    readonly property bool hovered: layer.hovered

    signal clicked()

    implicitWidth: buttonSize
    implicitHeight: buttonSize
    opacity: enabled ? 1.0 : 0.32

    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: root.enabled && layer.hovered ? root.hoverColor : "transparent"
        Behavior on color {
            ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
        }
    }

    Text {
        anchors.centerIn: parent
        text: root.glyph
        color: root.glyphColor
        font.family: root.glyphFamily
        font.pixelSize: root.glyphSize
    }

    StateLayer {
        id: layer
        anchors.fill: parent
        radius: root.radius
        focusable: true
        hoverOpacity: 0
        pressOpacity: 0.08
        onClicked: root.clicked()
    }
}
