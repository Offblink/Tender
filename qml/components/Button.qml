import QtQuick
import ElevenToEight

Rectangle {
    id: root
    property string text: ""
    property int buttonRole: 0   // 0 standard, 1 primary, 2 outline, 3 text
    property bool checked: false
    signal clicked()

    implicitHeight: 32
    implicitWidth: Math.max(88, label.implicitWidth + 24)
    radius: 0
    opacity: enabled ? 1.0 : 0.45
    color: {
        if (buttonRole === 1)
            return mouse.pressed ? Qt.darker(App.accentColor, 1.15) : App.accentColor
        if (buttonRole === 3)
            return "transparent"
        if (mouse.pressed)
            return Metro.press
        if (mouse.containsMouse)
            return Metro.hover
        return buttonRole === 0 ? Metro.paper : "transparent"
    }
    border.width: buttonRole === 2 ? 2 : (buttonRole === 0 ? 2 : 0)
    border.color: buttonRole === 2 ? Metro.ink : Metro.line

    Behavior on color {
        ColorAnimation { duration: App.reducedMotion ? 1 : Metro.motion.quick }
    }

    Text {
        id: label
        anchors.centerIn: parent
        text: root.text
        font.family: Metro.fontFamily
        font.pixelSize: Metro.type.body.size
        font.weight: Metro.type.body.weight
        color: root.buttonRole === 1 ? App.onAccentColor : Metro.ink
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: root.clicked()
    }
}
