import QtQuick
import Tender

Item {
    id: root
    property color color: TenderTheme.accentColor
    property bool paused: false

    implicitWidth: 64
    implicitHeight: 64

    Item {
        id: spinner
        anchors.fill: parent

        RotationAnimator {
            target: spinner
            from: 0
            to: 360
            duration: 5500
            loops: Animation.Infinite
            running: root.visible && !root.paused
        }

        Repeater {
            model: 5
            delegate: Rectangle {
                id: dot
                width: 8
                height: 8
                radius: Expressive.shapeFull
                color: root.color
                x: root.width / 2 + Math.sin(index * 72 * Math.PI / 180) * 23 - width / 2
                y: root.height / 2 - Math.cos(index * 72 * Math.PI / 180) * 23 - height / 2

                SequentialAnimation {
                    loops: Animation.Infinite
                    running: root.visible && !root.paused
                    PauseAnimation { duration: index * 240 }
                    NumberAnimation {
                        target: dot
                        property: "opacity"
                        from: 1.0
                        to: 0.25
                        duration: 600
                    }
                    NumberAnimation {
                        target: dot
                        property: "opacity"
                        from: 0.25
                        to: 1.0
                        duration: 1000
                    }
                }
            }
        }
    }
}
