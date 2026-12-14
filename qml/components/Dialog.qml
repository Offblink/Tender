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
        color: Expressive.withAlpha(Expressive.contentLight, 0.45)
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
        radius: Expressive.shapeXl
        color: Expressive.surfaceContainerHighLight
        y: parent ? (parent.height - height) / 2 + (root.open ? 0 : 12) : 0

        Behavior on y {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastSpatial
                easing.type: Easing.OutBack
                easing.overshoot: Expressive.springOvershoot
            }
        }

        Text {
            id: titleText
            x: 24
            y: 24
            width: card.width - 140 - 48
            text: root.title
            wrapMode: Text.Wrap
            color: Expressive.contentLight
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.subtitle.size
            font.weight: Expressive.type.subtitle.weight
        }

        Text {
            id: messageText
            x: 24
            y: titleText.y + titleText.implicitHeight + 12
            width: card.width - 140 - 48
            text: root.message
            visible: text.length > 0
            wrapMode: Text.Wrap
            color: Expressive.contentVariantLight
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
            font.weight: Expressive.type.bodyMedium.weight
        }

        Column {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.rightMargin: 8
            anchors.topMargin: 8
            width: 132

            Repeater {
                model: root.hasCancel ? [
                    { label: root.acceptText, primary: true, act: "accept" },
                    { label: root.cancelText, primary: false, act: "cancel" }
                ] : [
                    { label: root.acceptText, primary: true, act: "accept" }
                ]
                delegate: Rectangle {
                    width: 132
                    height: 48
                    radius: Expressive.shapeFull
                    color: mouse.containsMouse
                        ? Expressive.withAlpha(Expressive.contentLight, 0.08)
                        : "transparent"
                    border.width: 0
                    Text {
                        anchors.centerIn: parent
                        text: modelData.label
                        color: modelData.primary ? Expressive.primaryLight : Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelLarge.size
                        font.weight: Expressive.type.labelLarge.weight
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
    }
}
