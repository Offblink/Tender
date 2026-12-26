import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "voiceHudWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    visibility: Window.Hidden
    opacity: 0
    width: 420
    height: 64
    x: 0
    y: 0

    Rectangle {
        id: card
        anchors.fill: parent
        radius: 20
        color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.97)
        border.width: 1
        border.color: Voice.state === "error"
            ? Expressive.withAlpha(Expressive.error, 0.75)
            : Expressive.withAlpha(Expressive.outlineVariant, 0.55)

        Row {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 14
            spacing: 12

            // Jumping equalizer bars: active while dictating.
            Row {
                id: bars
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                height: 22

                Repeater {
                    model: 4
                    Rectangle {
                        width: 4
                        radius: 2
                        color: Voice.state === "error" ? Expressive.error : App.accentColor
                        anchors.verticalCenter: parent.verticalCenter
                        height: index % 2 === 0 ? 8 : 12

                        SequentialAnimation on height {
                            running: Voice.state === "listening"
                            loops: Animation.Infinite
                            PauseAnimation { duration: index * 90 }
                            NumberAnimation {
                                from: 5; to: index % 2 === 0 ? 18 : 22
                                duration: Voice.speaking ? 220 : 340
                                easing.type: Easing.InOutQuad
                            }
                            NumberAnimation {
                                from: index % 2 === 0 ? 18 : 22; to: 6
                                duration: Voice.speaking ? 220 : 340
                                easing.type: Easing.InOutQuad
                            }
                            NumberAnimation {
                                from: 6; to: index % 2 === 0 ? 12 : 16
                                duration: Voice.speaking ? 220 : 340
                                easing.type: Easing.InOutQuad
                            }
                            NumberAnimation {
                                from: index % 2 === 0 ? 12 : 16; to: 5
                                duration: Voice.speaking ? 220 : 340
                                easing.type: Easing.InOutQuad
                            }
                        }
                    }
                }
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - bars.width - hint.width - parent.spacing * 2
                text: Voice.statusText.length > 0 ? Voice.statusText : "Tender 语音输入"
                color: Voice.state === "error" ? Expressive.error : Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 13
                font.weight: Font.Medium
                elide: Text.ElideRight
                maximumLineCount: 1
            }

            Text {
                id: hint
                visible: Voice.state === "listening" || Voice.state === "downloading"
                anchors.verticalCenter: parent.verticalCenter
                text: Voice.state === "downloading" ? "Win+H 取消下载" : "Win+H 停止 · Esc 取消"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 11
            }
        }
    }
}
