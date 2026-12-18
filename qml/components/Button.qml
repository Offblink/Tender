import QtQuick
import Tender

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
            return mouse.pressed ? Qt.darker(App.accentColor, 1.15)
                : (mouse.containsMouse ? Qt.lighter(App.accentColor, 1.08) : App.accentColor)
        if (buttonRole === 2 || buttonRole === 3)
            return mouse.containsMouse
                ? Expressive.withAlpha(Expressive.contentLight, mouse.pressed ? 0.14 : 0.09)
                : "transparent"
        if (mouse.pressed)
            return Expressive.withAlpha(Expressive.contentLight, 0.16)
        if (mouse.containsMouse)
            return Expressive.withAlpha(Expressive.contentLight, 0.10)
        return Expressive.surfaceContainerHighLight
    }
    border.width: buttonRole === 2 ? 1 : 0
    border.color: mouse.containsMouse
        ? Expressive.withAlpha(App.accentColor, 0.65)
        : Expressive.outlineLight
    scale: !enabled ? 1.0 : (mouse.pressed ? 0.96 : (mouse.containsMouse ? 1.03 : 1.0))

    Behavior on color {
        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
    }
    Behavior on border.color {
        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
    }
    Behavior on scale {
        enabled: !App.reducedMotion
        NumberAnimation {
            duration: mouse.pressed ? 90 : 180
            easing.type: Easing.OutCubic
        }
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
        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: root.clicked()
    }
}
