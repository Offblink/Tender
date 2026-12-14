import QtQuick
import ElevenToEight

Rectangle {
    id: root
    property string text: "1"

    width: Math.max(20, badgeText.implicitWidth + 12)
    height: 20
    radius: Expressive.shapeFull
    color: App.accentColor

    Text {
        id: badgeText
        anchors.centerIn: parent
        text: root.text
        color: App.onAccentColor
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.labelMedium.size
        font.weight: Expressive.type.labelMedium.weight
    }
}
