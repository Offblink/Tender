import QtQuick
import QtQuick.Window
import Tender

// Eight frameless-window resize hot zones (4 edges + 4 corners).
// Anchor it to fill the window root; set `blocked` while maximized /
// fullscreen / animating. Handles call Window.window.startSystemResize().
Item {
    id: frame
    property bool blocked: false

    ResizeHandle {
        x: 0
        anchors.top: parent.top
        anchors.topMargin: 8
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        width: 6
        edges: Qt.LeftEdge
        resizeCursor: Qt.SizeHorCursor
        blocked: frame.blocked
    }
    ResizeHandle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: 8
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        width: 6
        edges: Qt.RightEdge
        resizeCursor: Qt.SizeHorCursor
        blocked: frame.blocked
    }
    ResizeHandle {
        y: 0
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.right: parent.right
        anchors.rightMargin: 8
        height: 5
        edges: Qt.TopEdge
        resizeCursor: Qt.SizeVerCursor
        blocked: frame.blocked
    }
    ResizeHandle {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.right: parent.right
        anchors.rightMargin: 8
        height: 6
        edges: Qt.BottomEdge
        resizeCursor: Qt.SizeVerCursor
        blocked: frame.blocked
    }
    ResizeHandle {
        x: 0
        y: 0
        width: 8
        height: 8
        edges: Qt.LeftEdge | Qt.TopEdge
        resizeCursor: Qt.SizeFDiagCursor
        blocked: frame.blocked
    }
    ResizeHandle {
        anchors.right: parent.right
        y: 0
        width: 8
        height: 8
        edges: Qt.RightEdge | Qt.TopEdge
        resizeCursor: Qt.SizeBDiagCursor
        blocked: frame.blocked
    }
    ResizeHandle {
        x: 0
        anchors.bottom: parent.bottom
        width: 8
        height: 8
        edges: Qt.LeftEdge | Qt.BottomEdge
        resizeCursor: Qt.SizeBDiagCursor
        blocked: frame.blocked
    }
    ResizeHandle {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: 8
        height: 8
        edges: Qt.RightEdge | Qt.BottomEdge
        resizeCursor: Qt.SizeFDiagCursor
        blocked: frame.blocked
    }
}
