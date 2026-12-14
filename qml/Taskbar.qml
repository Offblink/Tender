import QtQuick
import QtQuick.Window
import ElevenToEight

Window {
    id: win
    objectName: "taskbarWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: Metro.chrome
    visibility: Window.Hidden

    property string clockText: Qt.formatTime(new Date(), "HH:mm")
    property string dateText: Qt.formatDate(new Date(), "yyyy-MM-dd")

    Timer {
        interval: 1000
        repeat: true
        running: win.visible
        onTriggered: {
            var now = new Date()
            win.clockText = Qt.formatTime(now, "HH:mm")
            win.dateText = Qt.formatDate(now, "yyyy-MM-dd")
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Metro.chrome

        // Start button: four squares, pure geometry.
        Item {
            id: startButton
            width: 40
            height: parent.height
            anchors.left: parent.left
            anchors.top: parent.top

            Rectangle {
                anchors.fill: parent
                color: startMouse.containsMouse ? Metro.chrome2 : "transparent"
            }

            Grid {
                anchors.centerIn: parent
                columns: 2
                spacing: 2
                Rectangle { width: 7; height: 7; color: Metro.paper }
                Rectangle { width: 7; height: 7; color: Metro.paper }
                Rectangle { width: 7; height: 7; color: Metro.paper }
                Rectangle { width: 7; height: 7; color: Metro.paper }
            }

            MouseArea {
                id: startMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: App.toggleStart()
            }
        }

        // Window buttons.
        Row {
            id: windowButtons
            anchors.left: startButton.right
            anchors.right: clock.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            clip: true

            Repeater {
                model: App.windows
                delegate: Item {
                    width: Math.min(200, Math.max(96, titleText.implicitWidth + 48))
                    height: windowButtons.height

                    Rectangle {
                        anchors.fill: parent
                        color: modelData.active ? Metro.chrome2 : (mouse.containsMouse ? Metro.chrome2 : "transparent")
                    }

                    Rectangle {
                        visible: modelData.active
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 3
                        color: App.accentColor
                    }

                    Image {
                        id: iconImage
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16
                        height: 16
                        fillMode: Image.PreserveAspectFit
                        source: modelData.iconKey.length > 0 ? "image://icon/" + modelData.iconKey : ""
                    }

                    Text {
                        id: titleText
                        anchors.left: iconImage.right
                        anchors.leftMargin: 8
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.title
                        elide: Text.ElideRight
                        color: Metro.paper
                        font.family: Metro.fontFamily
                        font.pixelSize: Metro.type.caption.size
                        font.weight: Metro.type.caption.weight
                    }

                    MouseArea {
                        id: mouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: App.taskbarWindowClicked(modelData.hwnd)
                    }
                }
            }
        }

        Text {
            id: clock
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: win.clockText
            color: Metro.paper
            font.family: Metro.fontFamily
            font.pixelSize: Metro.type.body.size
            font.weight: Metro.type.body.weight
        }
    }
}
