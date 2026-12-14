import QtQuick
import ElevenToEight

Rectangle {
    id: root
    property string text: "1"

    width: 20
    height: 20
    radius: 0
    color: Metro.scrim

    Text {
        anchors.centerIn: parent
        text: root.text
        color: Metro.paper
        font.family: Metro.fontFamily
        font.pixelSize: Metro.type.caption.size
        font.weight: Metro.type.caption.weight
    }
}
