import QtQuick
import Tender

// Horizontal level slider (value 0..1) with drag and wheel stepping.
Item {
    id: levelSlider
    property real value: 0
    property bool available: true
    signal valueRequested(real ratio)
    signal stepRequested(int direction)
    implicitHeight: 28

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: 8
        radius: Expressive.shapeFull
        color: Expressive.withAlpha(Expressive.content, 0.16)

        Rectangle {
            width: parent.width * Math.max(0, Math.min(1, levelSlider.value))
            height: parent.height
            radius: parent.radius
            color: levelSlider.available
                ? TenderTheme.accentColor
                : Expressive.withAlpha(Expressive.content, 0.3)
        }
    }

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: 20
        height: 20
        radius: Expressive.shapeFull
        x: Math.max(0, Math.min(levelSlider.width - width,
            levelSlider.value * levelSlider.width - width / 2))
        color: levelSlider.available
            ? TenderTheme.accentColor
            : Expressive.withAlpha(Expressive.content, 0.35)
        border.width: 2
        border.color: Expressive.surface
        scale: levelSliderMouse.pressed ? 1.1
            : (levelSliderMouse.containsMouse ? 1.28 : 1.0)

        Behavior on scale {
            enabled: !TenderTheme.reducedMotion
            NumberAnimation {
                duration: levelSliderMouse.pressed ? 90 : 170
                easing.type: Easing.OutBack
                easing.overshoot: 1.12
            }
        }
    }

    MouseArea {
        id: levelSliderMouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: levelSlider.available
        preventStealing: true
        onPressed: (ev) => levelSlider.valueRequested(Math.max(0, Math.min(1, ev.x / levelSlider.width)))
        onPositionChanged: (ev) => {
            if (pressed)
                levelSlider.valueRequested(Math.max(0, Math.min(1, ev.x / levelSlider.width)))
        }
        onWheel: (wheel) => {
            levelSlider.stepRequested(wheel.angleDelta.y > 0 ? 1 : -1)
            wheel.accepted = true
        }
    }
}
