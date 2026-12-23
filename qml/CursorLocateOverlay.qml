import QtQuick
import QtQuick.Window
import Tender

// Locate-cursor effect: two translucent echoes of Tender's own cursor shape
// swing left/right around the real (unmoved) hotspot, plus a pulsing accent
// halo. Topmost, click-through, never activates. C++ positions the window so
// (width/2, height/2) lands on the physical cursor hotspot.
Window {
    id: win
    objectName: "cursorLocateOverlay"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
           | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    color: "transparent"
    visibility: Window.Hidden
    width: 140
    height: 140
    x: -10000
    y: -10000

    property string cursorState: ""
    property real hotspotX: 0
    property real hotspotY: 0
    property real iconSize: 32
    property bool reduced: false
    property real progress: 0

    readonly property bool hasGhost: cursorState !== ""
    readonly property color haloColor: App.accentColor

    function offsetAt(t, lag) {
        if (win.reduced)
            return 0
        var q = (t - lag) / (1 - lag)
        if (q <= 0 || q >= 1)
            return 0
        return 14 * (1 - q) * Math.sin(2 * Math.PI * 3 * q)
    }

    Image {
        id: ghostA
        visible: win.hasGhost && !win.reduced
        width: win.iconSize
        height: win.iconSize
        x: win.width / 2 - win.hotspotX + win.offsetAt(win.progress, 0)
        y: win.height / 2 - win.hotspotY
        source: win.hasGhost ? "qrc:/cursoricons/" + win.cursorState + ".png" : ""
        smooth: true
        fillMode: Image.Stretch
        opacity: Math.max(0, (1 - win.progress) * 0.58)
    }

    Image {
        id: ghostB
        visible: win.hasGhost && !win.reduced
        width: win.iconSize
        height: win.iconSize
        x: win.width / 2 - win.hotspotX + win.offsetAt(win.progress, 0.08) * 0.72
        y: win.height / 2 - win.hotspotY
        source: win.hasGhost ? "qrc:/cursoricons/" + win.cursorState + ".png" : ""
        smooth: true
        fillMode: Image.Stretch
        opacity: Math.max(0, (1 - win.progress) * 0.30)
    }

    Rectangle {
        id: halo
        readonly property real pulse: win.reduced ? 0 : (0.5 - 0.5 * Math.cos(2 * Math.PI * 2 * win.progress))
        width: 34 + 28 * pulse
        height: width
        radius: width / 2
        x: win.width / 2 - width / 2
        y: win.height / 2 - height / 2
        color: "transparent"
        border.width: 2
        border.color: win.haloColor
        opacity: Math.max(0, (1 - win.progress) * (win.reduced ? 0.9 : 0.85))
    }
}
