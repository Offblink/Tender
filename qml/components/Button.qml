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
            return mouse.pressed ? Qt.darker(TenderTheme.accentColor, 1.15)
                : (mouse.hovered ? Qt.lighter(TenderTheme.accentColor, 1.08) : TenderTheme.accentColor)
        if (buttonRole === 2 || buttonRole === 3)
            return mouse.hovered
                ? Expressive.withAlpha(Expressive.content, mouse.pressed ? 0.14 : 0.09)
                : "transparent"
        if (mouse.pressed)
            return Expressive.withAlpha(Expressive.content, 0.16)
        if (mouse.hovered)
            return Expressive.withAlpha(Expressive.content, 0.10)
        return Expressive.surfaceContainerHigh
    }
    border.width: buttonRole === 2 ? 1 : 0
    border.color: mouse.hovered
        ? Expressive.withAlpha(TenderTheme.accentColor, 0.65)
        : Expressive.outline
    scale: !enabled ? 1.0 : (mouse.pressed ? 0.96 : (mouse.hovered ? 1.03 : 1.0))

    Behavior on color {
        ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
    }
    Behavior on border.color {
        ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
    }
    Behavior on scale {
        enabled: !TenderTheme.reducedMotion
        NumberAnimation {
            duration: mouse.pressed ? 90 : 180
            easing.type: Easing.OutCubic
        }
    }

    TenderText {
        id: label
        anchors.centerIn: parent
        text: root.text
        role: "labelLarge"
        color: root.buttonRole === 1
            ? TenderTheme.accentInk
            : (root.buttonRole === 3 ? Expressive.primary : Expressive.content)
    }

    StateLayer {
        id: mouse
        anchors.fill: parent
        radius: root.radius
        focusable: true
        hoverOpacity: 0
        pressOpacity: 0
        onClicked: root.clicked()
    }
}
