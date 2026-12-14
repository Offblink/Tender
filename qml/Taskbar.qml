import QtQuick
import QtQuick.Window
import ElevenToEight

Window {
    id: win
    objectName: "taskbarWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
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
        topLeftRadius: Expressive.shapeLg
        topRightRadius: Expressive.shapeLg
        bottomLeftRadius: 0
        bottomRightRadius: 0
        color: Expressive.glassRegularBg

        // Top hairline highlight (glass edge).
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            height: 1
            color: Expressive.glassHairline
            opacity: 0.6
        }

        // Start button: four rounded squares, expressive hover pill.
        Item {
            id: startButton
            width: 44
            height: parent.height
            anchors.left: parent.left
            anchors.top: parent.top

            Rectangle {
                anchors.centerIn: parent
                width: 36
                height: 36
                radius: Expressive.shapeFull
                color: startMouse.containsMouse
                    ? Expressive.withAlpha(Expressive.content, 0.10)
                    : "transparent"

                Behavior on color {
                    ColorAnimation {
                        duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                    }
                }
            }

            Grid {
                anchors.centerIn: parent
                columns: 2
                spacing: 2
                Rectangle { width: 7; height: 7; radius: 2; color: Expressive.content }
                Rectangle { width: 7; height: 7; radius: 2; color: Expressive.content }
                Rectangle { width: 7; height: 7; radius: 2; color: Expressive.content }
                Rectangle { width: 7; height: 7; radius: 2; color: Expressive.content }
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
                        anchors.leftMargin: 1
                        anchors.rightMargin: 1
                        anchors.topMargin: 3
                        anchors.bottomMargin: 3
                        radius: Expressive.shapeSm
                        color: modelData.active
                            ? Expressive.withAlpha(Expressive.content, 0.12)
                            : (mouse.containsMouse
                               ? Expressive.withAlpha(Expressive.content, 0.07)
                               : "transparent")

                        Behavior on color {
                            ColorAnimation {
                                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                            }
                        }
                    }

                    Rectangle {
                        visible: modelData.active
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 2
                        width: 24
                        height: 3
                        radius: Expressive.shapeFull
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
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelLarge.size
                        font.weight: Expressive.type.labelLarge.weight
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
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            text: win.clockText
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.labelLarge.size
            font.weight: Expressive.type.labelLarge.weight
        }
    }
}
