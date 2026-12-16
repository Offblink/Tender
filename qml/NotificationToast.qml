import QtQuick
import QtQuick.Window
import Wag

Window {
    id: win
    objectName: "notificationToastWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    visibility: Window.Hidden
    width: 392
    height: Math.max(148, 24 + Math.min(items.length, 4) * 148 + Math.max(0, Math.min(items.length, 4) - 1) * 10)

    readonly property var items: App.notifications ? App.notifications.slice(0, 4) : []
    readonly property int appIconSize: 56

    Item {
        id: root
        anchors.fill: parent

        Column {
            id: column
            x: 12
            y: 12
            width: parent.width - 24
            spacing: 10

            Repeater {
                model: win.items
                delegate: Rectangle {
                    id: card
                    width: column.width
                    height: 148
                    radius: Expressive.shapeLgInc
                    color: Expressive.glassRegularBg
                    border.width: 1
                    border.color: cardMouse.containsMouse
                        ? Expressive.withAlpha(App.accentColor, 0.75)
                        : Expressive.glassBorder

                    opacity: 0
                    Component.onCompleted: appearAnim.start()
                    NumberAnimation {
                        id: appearAnim
                        target: card
                        property: "opacity"
                        from: 0
                        to: 1
                        duration: App.reducedMotion ? 1 : 180
                    }

                    Timer {
                        id: autoHideTimer
                        interval: 5000
                        running: true
                        onTriggered: App.hideNotification(modelData.id)
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        anchors.topMargin: 1
                        height: 1
                        color: Expressive.glassHairline
                        opacity: 0.5
                    }

                    MouseArea {
                        id: cardMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: App.activateNotification(modelData.id)
                    }

                    Rectangle {
                        id: appIconSlot
                        x: 16
                        y: 16
                        width: win.appIconSize
                        height: win.appIconSize
                        radius: Expressive.shapeLg
                        color: Expressive.withAlpha(Expressive.content, 0.08)

                        Image {
                            anchors.fill: parent
                            anchors.margins: 4
                            visible: modelData.iconKey.length > 0
                            source: modelData.iconKey.length > 0 ? "image://icon/" + modelData.iconKey : ""
                            sourceSize.width: 96
                            sourceSize.height: 96
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }
                        Text {
                            anchors.centerIn: parent
                            visible: modelData.iconKey.length === 0
                            text: "\uEA8F"
                            color: Expressive.contentVariant
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 30
                        }
                    }

                    Column {
                        id: textCol
                        x: 16 + win.appIconSize + 12
                        y: 16
                        width: parent.width - x - 16
                        spacing: 3

                        Text {
                            width: parent.width
                            text: modelData.appName
                            elide: Text.ElideRight
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                            font.weight: Expressive.type.caption.weight
                        }
                        Text {
                            width: parent.width
                            visible: modelData.title.length > 0
                            text: modelData.title
                            elide: Text.ElideRight
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.titleMedium.size
                            font.weight: 600
                        }
                        Text {
                            width: parent.width
                            visible: modelData.body.length > 0
                            text: modelData.body
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            wrapMode: Text.Wrap
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                    }

                    Text {
                        id: timeLabel
                        anchors.left: parent.left
                        anchors.leftMargin: 16 + win.appIconSize + 12
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 20
                        text: modelData.timeText
                        color: Expressive.withAlpha(Expressive.contentVariant, 0.85)
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Rectangle {
                        id: getItButton
                        anchors.right: parent.right
                        anchors.rightMargin: 14
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 14
                        width: 92
                        height: 32
                        radius: Expressive.shapeFull
                        color: getItMouse.containsMouse
                            ? Qt.darker(App.accentColor, 1.12)
                            : App.accentColor

                        Behavior on color {
                            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                        }

                        Text {
                            anchors.centerIn: parent
                            text: "Get It"
                            color: App.onAccentColor
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                            font.weight: Expressive.type.labelLarge.weight
                        }

                        MouseArea {
                            id: getItMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: App.dismissNotification(modelData.id)
                        }
                    }
                }
            }
        }
    }
}
