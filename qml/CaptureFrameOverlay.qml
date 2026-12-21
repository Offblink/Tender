import QtQuick
import QtQuick.Window
import Tender

// Click-through full-screen frame shown during screen recording so the
// selected capture region stays outlined while the desktop remains usable.
Window {
    id: win
    objectName: "captureFrameWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
           | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    color: "transparent"
    visibility: Window.Hidden
    x: 0
    y: 0
    width: 800
    height: 600

    property int overlayScreenIndex: 0
    property int physX: 0
    property int physY: 0
    property int physW: 1920
    property int physH: 1080
    property real overlayDpr: 1.0

    Rectangle {
        visible: Capture.state === "recording" && Capture.hasSelection
        x: (Capture.selection.x - win.physX) / win.overlayDpr
        y: (Capture.selection.y - win.physY) / win.overlayDpr
        width: Capture.selection.width / win.overlayDpr
        height: Capture.selection.height / win.overlayDpr
        color: "transparent"
        border.width: 1
        border.color: App.accentColor
    }
}
