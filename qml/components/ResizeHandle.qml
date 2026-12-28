import QtQuick
import QtQuick.Window

// Frameless window edge/corner drag handle.
// Set `blocked` while maximized / fullscreen / animating.
MouseArea {
    id: rh
    property var edges: Qt.LeftEdge
    property int resizeCursor: Qt.SizeHorCursor
    property bool blocked: false
    acceptedButtons: Qt.LeftButton
    hoverEnabled: true
    enabled: !blocked
    cursorShape: enabled ? resizeCursor : Qt.ArrowCursor
    onPressed: (mouse) => {
        if (mouse.button === Qt.LeftButton && Window.window)
            Window.window.startSystemResize(rh.edges)
    }
}
