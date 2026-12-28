import QtQuick
import Tender

// 36x36 round navigation button used by FileWindow / FilePickerWindow toolbars.
Item {
    id: root
    property string glyph: ""
    signal clicked()

    width: 36
    height: 36
    opacity: enabled ? 1.0 : 0.35

    Rectangle {
        anchors.fill: parent
        radius: Expressive.shapeFull
        color: layer.hovered && root.enabled
            ? Expressive.withAlpha(Expressive.content, 0.08)
            : "transparent"
        Behavior on color {
            ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
        }
    }

    Text {
        anchors.centerIn: parent
        text: root.glyph
        color: Expressive.content
        font.family: Expressive.fontFamily
        font.pixelSize: 18
    }

    StateLayer {
        id: layer
        anchors.fill: parent
        radius: Expressive.shapeFull
        hoverOpacity: 0
        pressOpacity: 0
        onClicked: root.clicked()
    }
}
