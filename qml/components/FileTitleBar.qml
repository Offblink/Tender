import QtQuick
import Tender

Rectangle {
    id: titleBar
    property var host: null
    anchors.top: parent.top
    anchors.left: parent.left
    anchors.right: parent.right
    height: 44
    color: "transparent"

    WindowSnapDrag {
        anchors.fill: parent
        targetWindow: host
    }

    Row {
        anchors.left: parent.left
        anchors.leftMargin: 16
        anchors.right: windowButtons.left
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        FileGlyph {
            width: 20
            height: 20
            anchors.verticalCenter: parent.verticalCenter
            kind: "tender"
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 30
            text: host.title
            elide: Text.ElideRight
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
            font.weight: 500
        }
    }

    Row {
        id: windowButtons
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        spacing: 2
        Repeater {
            model: [
                { glyph: "—", action: "min" },
                { glyph: host.maximized ? "❐" : "□", action: "max" },
                { glyph: "✕", action: "close" }
            ]
            delegate: Rectangle {
                id: winBtn
                required property var modelData
                width: 36
                height: 32
                anchors.verticalCenter: parent.verticalCenter
                radius: Expressive.shapeFull
                color: winBtnMouse.containsMouse
                    ? (winBtn.modelData.action === "close"
                        ? Expressive.error
                        : Expressive.withAlpha(Expressive.content, 0.10))
                    : "transparent"
                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Text {
                    anchors.centerIn: parent
                    text: winBtn.modelData.glyph
                    color: winBtnMouse.containsMouse && winBtn.modelData.action === "close"
                        ? Expressive.contentError
                        : Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 14
                }
                MouseArea {
                    id: winBtnMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (winBtn.modelData.action === "min")
                            host.playMinimize()
                        else if (winBtn.modelData.action === "max")
                            host.toggleMaximize()
                        else
                            App.closeFileWindow(host)
                    }
                }
            }
        }
    }
}
