import QtQuick
import ElevenToEight

Item {
    id: root
    property string title: ""
    property string subtitle: ""
    property bool showBack: false
    property color textColor: Metro.ink
    property color subtitleColor: Metro.muted
    property color arrowColor: Metro.ink
    signal backClicked()

    implicitHeight: subtitle.length > 0 ? 76 : 60

    Item {
        id: backButton
        visible: root.showBack
        width: 44
        height: 44
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.topMargin: 10

        Rectangle {
            anchors.fill: parent
            color: backMouse.containsMouse ? Metro.hover : "transparent"
        }

        Item {
            width: 18
            height: 18
            anchors.centerIn: parent
            rotation: -45

            Rectangle {
                width: 14
                height: 2
                color: root.arrowColor
                x: 0
                y: 0
            }
            Rectangle {
                width: 2
                height: 14
                color: root.arrowColor
                x: 0
                y: 0
            }
        }

        MouseArea {
            id: backMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: root.backClicked()
        }
    }

    Text {
        id: titleText
        anchors.left: root.showBack ? backButton.right : parent.left
        anchors.leftMargin: root.showBack ? 12 : 0
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: root.showBack ? 2 : -4
        text: root.title
        elide: Text.ElideRight
        color: root.textColor
        font.family: Metro.fontFamily
        font.pixelSize: 42
        font.weight: 300
    }

    Text {
        visible: root.subtitle.length > 0
        anchors.left: titleText.left
        anchors.right: parent.right
        anchors.top: titleText.bottom
        anchors.topMargin: 2
        text: root.subtitle
        elide: Text.ElideRight
        color: root.subtitleColor
        font.family: Metro.fontFamily
        font.pixelSize: Metro.type.body.size
        font.weight: Metro.type.body.weight
    }
}
