import QtQuick
import QtQuick.Window
import Tender

// Topmost, non-activating, input-transparent preview shown while a Tender
// window is dragged to a screen edge/corner. Positioned by ShellController
// BEFORE show() so the first frame is already in place.
Window {
    id: win
    objectName: "snapPreviewWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
           | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    color: "transparent"
    visibility: Window.Hidden
    x: -10000
    y: -10000
    width: 100
    height: 100

    Rectangle {
        id: frame
        anchors.fill: parent
        anchors.margins: 6
        radius: 14
        color: Expressive.withAlpha(App.accentColor, 0.16)
        border.width: 2
        border.color: Expressive.withAlpha(App.accentColor, 0.85)
        opacity: 0.0
        scale: 0.97

        Behavior on opacity {
            enabled: !App.reducedMotion
            NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
        }
        Behavior on scale {
            enabled: !App.reducedMotion
            NumberAnimation { duration: 140; easing.type: Easing.OutBack; easing.overshoot: 1.03 }
        }
    }

    onVisibleChanged: {
        if (visible) {
            frame.opacity = 1.0
            frame.scale = 1.0
        } else {
            frame.opacity = 0.0
            frame.scale = 0.97
        }
    }
}
