import QtQuick
import QtQuick.Window
import Tender

// Ctrl-hold magnifier lens: topmost, click-through, never activates.
// C++ (MagnifierService) positions/resizes the window and pushes frames into
// MagnifierItem; this file only declares the native window and the item.
Window {
    id: win
    objectName: "magnifierOverlayWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
           | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    color: "transparent"
    visibility: Window.Hidden
    width: 220
    height: 220
    x: -10000
    y: -10000

    MagnifierItem {
        objectName: "magnifierItem"
        anchors.fill: parent
        accent: App.accentColor
    }
}
