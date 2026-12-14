import QtQuick
import ElevenToEight

Rectangle {
    id: root
    property string text: ""
    property int buttonRole: 0   // 0 tonal, 1 primary, 2 outline, 3 text
    property bool checked: false
    signal clicked()

    implicitHeight: 40
    implicitWidth: Math.max(88, label.implicitWidth + 32)
    radius: Expressive.shapeFull
    opacity: enabled ? 1.0 : 0.45
    color: {
        if (buttonRole === 1)
            return mouse.pressed ? Qt.darker(App.accentColor, 1.15) : App.accentColor
        if (buttonRole === 2 || buttonRole === 3)
            return mouse.containsMouse ? Expressive.withAlpha(Expressive.contentLight, 0.08) : "transparent"
        if (mouse.pressed)
            return Expressive.withAlpha(Expressive.contentLight, 0.16)
        if (mouse.containsMouse)
            return Expressive.withAlpha(Expressive.contentLight, 0.10)
        return Expressive.surfaceContainerHighLight
    }
    border.width: buttonRole === 2 ? 1 : 0
    border.color: Expressive.outlineLight

    Behavior on color {
        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
    }

    Text {
        id: label
        anchors.centerIn: parent
        text: root.text
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.labelLarge.size
        font.weight: Expressive.type.labelLarge.weight
        color: root.buttonRole === 1
            ? App.onAccentColor
            : (root.buttonRole === 3 ? Expressive.primaryLight : Expressive.contentLight)
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: root.clicked()
    }
}
