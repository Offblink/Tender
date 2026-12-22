import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "snapAssistWindow"
    title: "贴靠候选 — Tender"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden

    readonly property var items: App.snapAssistItems
    readonly property int currentIndex: App.snapAssistIndex

    Item {
        id: rootItem
        anchors.fill: parent
        focus: true

        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Escape) {
                App.snapAssistCancel()
                event.accepted = true
            } else if (event.key === Qt.Key_Up) {
                App.snapAssistMove(-1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                App.snapAssistMove(1)
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter
                       || event.key === Qt.Key_Space) {
                App.snapAssistCommit()
                event.accepted = true
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeXl
            color: Expressive.glassRegularBg
            border.width: 1
            border.color: Expressive.glassBorder
        }

        Text {
            x: 16
            y: 10
            text: "贴靠到另一侧"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.titleMedium.size
            font.weight: Expressive.type.titleMedium.weight
        }

        Text {
            x: 16
            y: 33
            text: "↑↓ 选择 · Enter 确认 · Esc 取消"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
        }

        Item {
            id: listArea
            x: 0
            y: 52
            width: parent.width
            height: parent.height - 52
            clip: true

            Text {
                visible: win.items.length === 0
                anchors.centerIn: parent
                text: "没有其他可贴靠的窗口"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Repeater {
                model: win.items
                delegate: Item {
                    id: card
                    readonly property bool selected: index === win.currentIndex

                    x: 12
                    y: index * 114
                    width: win.width - 24
                    height: 108

                    scale: selected ? 1.0 : (cardMouse.containsMouse ? 1.02 : 0.97)
                    Behavior on scale {
                        NumberAnimation {
                            duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastSpatial
                            easing.type: Easing.OutBack
                            easing.overshoot: Expressive.springOvershoot
                        }
                    }

                    Rectangle {
                        anchors.fill: parent
                        radius: Expressive.shapeLg
                        color: card.selected
                            ? Expressive.withAlpha(App.accentColor, 0.30)
                            : (cardMouse.containsMouse
                               ? Expressive.withAlpha(Expressive.content, 0.10)
                               : "transparent")
                        border.width: card.selected ? 1.5 : (cardMouse.containsMouse ? 1 : 0)
                        border.color: card.selected
                            ? Expressive.withAlpha(App.accentColor, 0.85)
                            : Expressive.withAlpha(App.accentColor, 0.45)

                        Behavior on border.color {
                            ColorAnimation {
                                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveDefaultEffects
                            }
                        }

                        Behavior on color {
                            ColorAnimation {
                                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveDefaultEffects
                            }
                        }
                    }

                    // DWM thumbnail destination (synced with
                    // ShellController::updateSnapAssistThumbnails):
                    // panel logical (24, 52 + index*114 + 6), size 172x96.
                    Rectangle {
                        id: thumbPlaceholder
                        x: 12
                        y: 6
                        width: 172
                        height: 96
                        radius: Expressive.shapeMd
                        color: Expressive.surfaceContainerHighest
                        clip: true

                        FileGlyph {
                            visible: !App.switcherThumbnailsEnabled
                                && modelData.fileWindow
                            anchors.centerIn: parent
                            width: 40
                            height: 40
                            kind: "tender"
                        }

                        Image {
                            visible: !App.switcherThumbnailsEnabled
                                && !modelData.fileWindow
                                && modelData.iconKey.length > 0
                                && modelData.iconKey.indexOf("glyph:") !== 0
                            anchors.centerIn: parent
                            width: 40
                            height: 40
                            sourceSize.width: 64
                            sourceSize.height: 64
                            fillMode: Image.PreserveAspectFit
                            source: visible ? "image://icon/" + modelData.iconKey : ""
                        }
                    }

                    FileGlyph {
                        visible: modelData.iconKey.indexOf("glyph:") === 0
                        x: 196
                        y: 16
                        width: 20
                        height: 20
                        kind: visible ? modelData.iconKey.substring(6) : "tender"
                    }

                    Image {
                        visible: modelData.iconKey.length > 0
                            && modelData.iconKey.indexOf("glyph:") !== 0
                        x: 196
                        y: 16
                        width: 20
                        height: 20
                        sourceSize.width: 32
                        sourceSize.height: 32
                        fillMode: Image.PreserveAspectFit
                        source: visible ? "image://icon/" + modelData.iconKey : ""
                    }

                    Text {
                        x: 196
                        y: 42
                        width: parent.width - 208
                        height: 48
                        text: modelData.title || ""
                        elide: Text.ElideRight
                        maximumLineCount: 2
                        wrapMode: Text.Wrap
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelLarge.size
                        font.weight: Expressive.type.labelLarge.weight
                    }

                    MouseArea {
                        id: cardMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            App.snapAssistSelect(index)
                            App.snapAssistCommit()
                        }
                    }
                }
            }
        }
    }

    onActiveChanged: {
        if (active)
            rootItem.forceActiveFocus()
    }

    onVisibilityChanged: {
        if (visible)
            rootItem.forceActiveFocus()
    }
}
