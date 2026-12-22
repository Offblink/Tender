import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "switcherWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden

    readonly property var items: App.switcherItems
    readonly property int currentIndex: App.switcherIndex
    readonly property bool altMode: App.switcherMode === "alt"
    readonly property int slotCount: {
        var h = Screen.height
        var maxByScreen = Math.max(1, Math.floor((h - 24) / 114))
        return Math.min(8, maxByScreen, Math.max(1, items.length))
    }
    readonly property int visibleStart: {
        if (items.length <= slotCount)
            return 0
        return Math.max(0, Math.min(currentIndex - 3, items.length - slotCount))
    }

    // Win+Tab grid geometry: centered both horizontally and vertically.
    readonly property real winPitchX: 236
    readonly property real winPitchY: 204
    readonly property int winCols: Math.max(1, Math.min(items.length, Math.floor((width - 2 * 48 + 16) / winPitchX)))
    readonly property int winRows: Math.max(1, Math.ceil(Math.max(1, items.length) / winCols))
    readonly property real winStartX: Math.round((width - (winCols * winPitchX - 16)) / 2)
    readonly property real winStartY: Math.round((height - (winRows * winPitchY - 16)) / 2)

    Item {
        id: rootItem
        anchors.fill: parent
        focus: true

        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Escape) {
                App.switcherCancel()
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                App.switcherCommit()
                event.accepted = true
            } else if (event.key === Qt.Key_Left) {
                App.switcherMove(-1, 0)
                event.accepted = true
            } else if (event.key === Qt.Key_Right) {
                App.switcherMove(1, 0)
                event.accepted = true
            } else if (event.key === Qt.Key_Up) {
                App.switcherMove(0, -1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                App.switcherMove(0, 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Tab) {
                App.switcherStep(event.modifiers & Qt.ShiftModifier ? -1 : 1)
                event.accepted = true
            }
        }

        // ---------- Alt+Tab: floating glass panel with vertical card list ----------
        Item {
            visible: win.altMode
            anchors.fill: parent

            Rectangle {
                id: altPanel
                anchors.fill: parent
                radius: Expressive.shapeXl
                color: Expressive.glassRegularBg
                border.width: 1
                border.color: Expressive.glassBorder

                // Top hairline (glass highlight).
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 1
                    height: 1
                    radius: 1
                    color: Expressive.glassHairline
                    opacity: 0.6
                }
            }

            Item {
                anchors.fill: parent
                clip: true

                Repeater {
                    model: win.slotCount
                    delegate: Item {
                        id: slot
                        readonly property int itemIndex: win.visibleStart + index
                        readonly property var item: itemIndex < win.items.length ? win.items[itemIndex] : null
                        readonly property bool selected: itemIndex === win.currentIndex

                        visible: item !== null
                        x: 12
                        y: 12 + index * 114
                        width: 360
                        height: 108

                        scale: slot.selected ? 1.0 : (slotMouse.containsMouse ? 1.02 : 0.97)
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
                            color: slot.selected
                                ? Expressive.withAlpha(App.accentColor, 0.30)
                                : (slotMouse.containsMouse
                                   ? Expressive.withAlpha(Expressive.content, 0.10)
                                   : "transparent")
                            border.width: slot.selected ? 1.5 : (slotMouse.containsMouse ? 1 : 0)
                            border.color: slot.selected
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

                        // DWM thumbnail is composited by the system into this rectangle.
                        // Geometry matches updateThumbnails(): x=24, y=18+slot*114, 172x96.
                        Rectangle {
                            id: thumbPlaceholder
                            x: 12
                            y: 6
                            width: 172
                            height: 96
                            radius: Expressive.shapeMd
                            color: Expressive.surfaceContainerHighest
                        }

                        FileGlyph {
                            visible: slot.item && slot.item.iconKey.indexOf("glyph:") === 0
                            anchors.left: thumbPlaceholder.right
                            anchors.leftMargin: 12
                            anchors.top: parent.top
                            anchors.topMargin: 12
                            width: 20
                            height: 20
                            kind: visible ? slot.item.iconKey.substring(6) : "tender"
                        }

                        Image {
                            visible: slot.item && slot.item.iconKey.length > 0
                                && slot.item.iconKey.indexOf("glyph:") !== 0
                            anchors.left: thumbPlaceholder.right
                            anchors.leftMargin: 12
                            anchors.top: parent.top
                            anchors.topMargin: 12
                            width: 20
                            height: 20
                            sourceSize.width: 32
                            sourceSize.height: 32
                            fillMode: Image.PreserveAspectFit
                            source: visible ? "image://icon/" + slot.item.iconKey : ""
                        }

                        Text {
                            anchors.left: thumbPlaceholder.right
                            anchors.leftMargin: 12
                            anchors.right: parent.right
                            anchors.rightMargin: 12
                            anchors.top: thumbPlaceholder.top
                            anchors.topMargin: 40
                            text: slot.item ? slot.item.title : ""
                            elide: Text.ElideRight
                            maximumLineCount: 2
                            wrapMode: Text.Wrap
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.titleMedium.size
                            font.weight: Expressive.type.titleMedium.weight
                        }

                        MouseArea {
                            id: slotMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: {
                                App.switcherSelect(slot.itemIndex)
                                App.switcherCommit()
                            }
                        }
                    }
                }
            }
        }

        // ---------- Win+Tab: translucent scrim + expressive glass tiles ----------
        Rectangle {
            visible: !win.altMode
            anchors.fill: parent
            color: Expressive.scrim

            // Clicking the empty scrim area (outside any tile) exits Win+Tab.
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                onClicked: App.switcherCancel()
            }

            Repeater {
                model: win.items
                delegate: Item {
                    id: tile
                    readonly property bool selected: index === win.currentIndex

                    x: win.winStartX + (index % win.winCols) * win.winPitchX
                    y: win.winStartY + Math.floor(index / win.winCols) * win.winPitchY
                    width: 220
                    height: 188

                    scale: tile.selected ? 1.03 : (tileMouse.containsMouse ? 1.02 : 1.0)
                    Behavior on scale {
                        NumberAnimation {
                            duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastSpatial
                            easing.type: Easing.OutBack
                            easing.overshoot: Expressive.springOvershoot
                        }
                    }

                    Rectangle {
                        anchors.fill: parent
                        radius: tile.selected ? Expressive.shapeXl : Expressive.shapeLg
                        color: tile.selected
                            ? App.accentColor
                            : (tileMouse.containsMouse
                               ? Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.92)
                               : Expressive.withAlpha(Expressive.surfaceContainer, 0.72))
                        border.width: tile.selected ? 0 : (tileMouse.containsMouse ? 1.5 : 1)
                        border.color: tile.selected
                            ? "transparent"
                            : (tileMouse.containsMouse
                               ? Expressive.withAlpha(App.accentColor, 0.65)
                               : Expressive.glassBorder)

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

                    // DWM thumbnail destination (synced with ShellController::updateThumbnails):
                    // tile-local (12,12) size 196x110, logical pixels.
                    Rectangle {
                        id: thumbBox
                        x: 12
                        y: 12
                        width: 196
                        height: 110
                        radius: Expressive.shapeMd
                        color: Expressive.surfaceContainerHighest
                        clip: true

                        FileGlyph {
                            visible: !App.switcherThumbnailsEnabled
                                && modelData.iconKey.indexOf("glyph:") === 0
                            anchors.centerIn: parent
                            width: 48
                            height: 48
                            kind: visible ? modelData.iconKey.substring(6) : "tender"
                        }

                        Image {
                            visible: !App.switcherThumbnailsEnabled
                                && modelData.iconKey.length > 0
                                && modelData.iconKey.indexOf("glyph:") !== 0
                            anchors.centerIn: parent
                            width: 48
                            height: 48
                            sourceSize.width: 64
                            sourceSize.height: 64
                            fillMode: Image.PreserveAspectFit
                            source: visible ? "image://icon/" + modelData.iconKey : ""
                        }
                    }

                    FileGlyph {
                        visible: modelData.iconKey.indexOf("glyph:") === 0
                        x: 12
                        y: 132
                        width: 20
                        height: 20
                        kind: visible ? modelData.iconKey.substring(6) : "tender"
                    }

                    Image {
                        visible: modelData.iconKey.length > 0
                            && modelData.iconKey.indexOf("glyph:") !== 0
                        x: 12
                        y: 132
                        width: 20
                        height: 20
                        sourceSize.width: 32
                        sourceSize.height: 32
                        fillMode: Image.PreserveAspectFit
                        source: visible ? "image://icon/" + modelData.iconKey : ""
                    }

                    Text {
                        x: 40
                        y: 130
                        width: parent.width - 52
                        height: 46
                        text: modelData.title
                        elide: Text.ElideRight
                        maximumLineCount: 2
                        wrapMode: Text.Wrap
                        color: tile.selected ? App.onAccentColor : Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                        font.weight: Expressive.type.labelMedium.weight
                    }

                    MouseArea {
                        id: tileMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            App.switcherSelect(index)
                            App.switcherCommit()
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
