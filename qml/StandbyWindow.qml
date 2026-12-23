import QtQuick
import QtQuick.Window
import Tender

// Tender standby curtain: replaces the legacy Windows screensaver. It is a
// plain topmost black window (the display stays on, so restoring is an
// instant overlay hide). Any mouse movement/click/key wakes via the C++
// wake poller; clicking the surface also exits directly.
Window {
    id: win
    objectName: "standbyWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
           | Qt.WindowDoesNotAcceptFocus
    color: "#000000"
    visibility: Window.Hidden
    title: "Tender 待机"

    property string clockText: Qt.formatTime(new Date(), "HH:mm")
    property string dateText: Qt.formatDate(new Date(), "yyyy年M月d日 dddd")

    function refreshClock() {
        var now = new Date()
        clockText = Qt.formatTime(now, "HH:mm")
        dateText = Qt.formatDate(now, "yyyy年M月d日 dddd")
    }

    onVisibleChanged: if (visible)
        refreshClock()

    Timer {
        interval: 1000
        repeat: true
        running: win.visible
        onTriggered: win.refreshClock()
    }

    Rectangle {
        anchors.fill: parent
        color: "#000000"

        Column {
            anchors.centerIn: parent
            spacing: 10

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: win.clockText
                color: "#B3FFFFFF"
                font.family: Expressive.fontFamily
                font.pixelSize: 96
                font.weight: 300
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: win.dateText
                color: "#66FFFFFF"
                font.family: Expressive.fontFamily
                font.pixelSize: 20
            }
        }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 48
            text: "移动鼠标、点击或按任意键唤醒 · Win+Shift+L 切换待机"
            color: "#4DFFFFFF"
            font.family: Expressive.fontFamily
            font.pixelSize: 14
        }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.BlankCursor
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
            onClicked: App.exitStandby()
        }
    }
}
