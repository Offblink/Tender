import QtQuick
import Tender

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
    focus: open

    Keys.onPressed: (event) => {
        if (!root.open)
            return
        if (event.key === Qt.Key_Escape && root.hasCancel) {
            root.open = false
            root.cancelled()
            event.accepted = true
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            root.open = false
            root.accepted()
            event.accepted = true
        }
    }

    onOpenChanged: {
        if (open)
            forceActiveFocus()
    }

    function show(t, m, acceptLabel, cancelLabel) {
        title = t
        message = m
        if (acceptLabel !== undefined)
            acceptText = acceptLabel
        if (cancelLabel !== undefined)
            cancelText = cancelLabel
        open = true
        forceActiveFocus()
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
        height: Math.max(180, content.implicitHeight + 24 + 16 + 40 + 24)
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

        Column {
            id: content
            x: 24
            y: 24
            width: card.width - 48
            spacing: 12

            Text {
                width: parent.width
                text: root.title
                wrapMode: Text.Wrap
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.subtitle.size
                font.weight: Expressive.type.subtitle.weight
            }

            Text {
                width: parent.width
                text: root.message
                visible: text.length > 0
                wrapMode: Text.Wrap
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
                font.weight: Expressive.type.bodyMedium.weight
            }
        }

        Row {
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: 24
            anchors.bottomMargin: 24
            spacing: 8

            Rectangle {
                visible: root.hasCancel
                width: cancelLabel.implicitWidth + 32
                height: 40
                radius: Expressive.shapeFull
                color: cancelMouse.containsMouse
                    ? Expressive.withAlpha(Expressive.contentLight, cancelMouse.pressed ? 0.14 : 0.09)
                    : "transparent"
                scale: cancelMouse.pressed ? 0.96 : (cancelMouse.containsMouse ? 1.03 : 1.0)

                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Behavior on scale {
                    enabled: !App.reducedMotion
                    NumberAnimation { duration: cancelMouse.pressed ? 90 : 180; easing.type: Easing.OutCubic }
                }

                Text {
                    id: cancelLabel
                    anchors.centerIn: parent
                    text: root.cancelText
                    color: Expressive.primaryLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.labelLarge.size
                    font.weight: Expressive.type.labelLarge.weight
                }

                MouseArea {
                    id: cancelMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        root.open = false
                        root.cancelled()
                    }
                }
            }

            Rectangle {
                width: acceptLabel.implicitWidth + 32
                height: 40
                radius: Expressive.shapeFull
                color: acceptMouse.pressed
                    ? Qt.darker(Expressive.primaryLight, 1.15)
                    : (acceptMouse.containsMouse
                       ? Qt.lighter(Expressive.primaryLight, 1.08)
                       : Expressive.primaryLight)
                scale: acceptMouse.pressed ? 0.96 : (acceptMouse.containsMouse ? 1.03 : 1.0)

                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Behavior on scale {
                    enabled: !App.reducedMotion
                    NumberAnimation { duration: acceptMouse.pressed ? 90 : 180; easing.type: Easing.OutCubic }
                }

                Text {
                    id: acceptLabel
                    anchors.centerIn: parent
                    text: root.acceptText
                    color: Expressive.contentPrimaryLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.labelLarge.size
                    font.weight: Expressive.type.labelLarge.weight
                }

                MouseArea {
                    id: acceptMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        root.open = false
                        root.accepted()
                    }
                }
            }
        }
    }
}
