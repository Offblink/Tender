import QtQuick
import ElevenToEight

Item {
    id: root
    property bool open: false
    property string title: ""
    property string message: ""
    property string acceptText: "确定"
    property string cancelText: "取消"
    property bool hasCancel: true
    signal accepted()
    signal cancelled()

    visible: open
    z: 1000

    function show(t, m, acceptLabel, cancelLabel) {
        title = t
        message = m
        if (acceptLabel !== undefined)
            acceptText = acceptLabel
        if (cancelLabel !== undefined)
            cancelText = cancelLabel
        open = true
    }

    function close() {
        open = false
    }

    Rectangle {
        anchors.fill: parent
        color: Metro.scrim
        MouseArea {
            anchors.fill: parent
            onClicked: {
                root.open = false
                root.cancelled()
            }
        }
    }

    Rectangle {
        id: card
        width: 460
        height: Math.max(180, 64 + (messageText.implicitHeight > 0 ? messageText.implicitHeight + 24 : 0))
        anchors.centerIn: parent
        radius: 0
        color: Metro.paper
        y: parent ? (parent.height - height) / 2 + (root.open ? 0 : 12) : 0

        Behavior on y {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Metro.motion.fast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Metro.curveMain
            }
        }

        Text {
            id: titleText
            x: 24
            y: 24
            width: card.width - 140 - 48
            text: root.title
            wrapMode: Text.Wrap
            color: Metro.ink
            font.family: Metro.fontFamily
            font.pixelSize: Metro.type.subtitle.size
            font.weight: Metro.type.subtitle.weight
        }

        Text {
            id: messageText
            x: 24
            y: titleText.y + titleText.implicitHeight + 12
            width: card.width - 140 - 48
            text: root.message
            visible: text.length > 0
            wrapMode: Text.Wrap
            color: Metro.ink
            font.family: Metro.fontFamily
            font.pixelSize: Metro.type.body.size
            font.weight: Metro.type.body.weight
        }

        Column {
            anchors.right: parent.right
            anchors.top: parent.top
            width: 140

            Repeater {
                model: root.hasCancel ? [
                    { label: root.acceptText, primary: true, act: "accept" },
                    { label: root.cancelText, primary: false, act: "cancel" }
                ] : [
                    { label: root.acceptText, primary: true, act: "accept" }
                ]
                delegate: Rectangle {
                    width: 140
                    height: 56
                    color: mouse.containsMouse ? Metro.hover : "transparent"
                    border.width: 0
                    Text {
                        anchors.centerIn: parent
                        text: modelData.label
                        color: Metro.ink
                        font.family: Metro.fontFamily
                        font.pixelSize: Metro.type.body.size
                        font.weight: modelData.primary ? 600 : 400
                    }
                    MouseArea {
                        id: mouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            root.open = false
                            if (modelData.act === "accept")
                                root.accepted()
                            else
                                root.cancelled()
                        }
                    }
                }
            }
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: Metro.line
        }
    }
}
