import QtQuick
import Tender

Item {
    id: root
    property string title: ""
    property string subtitle: ""
    property bool showBack: false
    property color textColor: Expressive.contentLight
    property color subtitleColor: Expressive.contentVariantLight
    property color arrowColor: Expressive.contentLight
    signal backClicked()

    implicitHeight: subtitle.length > 0 ? 76 : 60

    Item {
        id: backButton
        visible: root.showBack
        width: 44
        height: 44
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.topMargin: 6

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeFull
            color: backMouse.containsMouse
                ? Expressive.withAlpha(Expressive.contentLight, 0.10)
                : "transparent"
            border.width: backMouse.containsMouse ? 1 : 0
            border.color: Expressive.withAlpha(root.arrowColor, 0.28)

            Behavior on color {
                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
            }
        }

        Item {
            width: 18
            height: 18
            anchors.centerIn: parent
            rotation: -45
            scale: backMouse.containsMouse ? 1.12 : 1.0
            transform: Translate {
                x: backMouse.containsMouse ? -2 : 0
                Behavior on x {
                    enabled: !App.reducedMotion
                    NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                }
            }
            Behavior on scale {
                enabled: !App.reducedMotion
                NumberAnimation { duration: 180; easing.type: Easing.OutBack; easing.overshoot: 1.12 }
            }

            Rectangle {
                width: 14
                height: 2
                radius: 1
                color: root.arrowColor
                x: 0
                y: 0
            }
            Rectangle {
                width: 2
                height: 14
                radius: 1
                color: root.arrowColor
                x: 0
                y: 0
            }
        }

        MouseArea {
            id: backMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: root.backClicked()
        }
    }

    Text {
        id: titleText
        anchors.left: root.showBack ? backButton.right : parent.left
        anchors.leftMargin: root.showBack ? 12 : 0
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: root.showBack ? 0 : -6
        text: root.title
        elide: Text.ElideRight
        color: root.textColor
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.headline.size
        font.weight: Expressive.type.headline.weight
    }

    Text {
        visible: root.subtitle.length > 0
        anchors.left: titleText.left
        anchors.right: parent.right
        anchors.top: titleText.bottom
        anchors.topMargin: 2
        text: root.subtitle
        elide: Text.ElideRight
        color: root.subtitleColor
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.bodyMedium.size
        font.weight: Expressive.type.bodyMedium.weight
    }
}
