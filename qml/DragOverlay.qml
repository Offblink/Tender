import QtQuick
import QtQuick.Window
import Tender

// Global drag action pill used while a native OLE drag is in flight (desktop /
// file window -> external, or external -> Tender). Topmost, non-activating,
// transparent to input and never shown in Alt+Tab. C++ ShellController owns the
// visibility and positions the window next to the cursor.
Window {
    id: win
    objectName: "dragOverlayWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
           | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    color: "transparent"
    visibility: Window.Hidden
    width: Math.max(1, Math.ceil(pill.width))
    height: 36
    x: -10000
    y: -10000

    Rectangle {
        id: pill
        x: 0
        y: 0
        width: row.implicitWidth + 28
        height: 36
        radius: 18
        color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.97)
        border.width: 1
        border.color: App.dragOverlayTrash
            ? Expressive.error
            : Expressive.withAlpha(App.accentColor, 0.6)

        Row {
            id: row
            anchors.centerIn: parent
            spacing: 8

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: App.dragOverlayTrash
                    ? "🗑"
                    : (App.dragOverlayAction === "copy"
                       ? "＋"
                       : (App.dragOverlayAction === "link" ? "↗" : "→"))
                color: App.dragOverlayTrash ? Expressive.error : App.accentColor
                font.family: Expressive.fontFamily
                font.pixelSize: 16
                font.weight: 700
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: App.dragOverlayText
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.labelMedium.size
                font.weight: 500
                maximumLineCount: 1
            }
        }
    }
}
