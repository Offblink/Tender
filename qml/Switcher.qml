import QtQuick
import QtQuick.Window
import ElevenToEight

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

        // ---------- Alt+Tab: left vertical card list ----------
        Rectangle {
            visible: win.altMode
            anchors.fill: parent
            color: Metro.chrome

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

                        Rectangle {
                            anchors.fill: parent
                            radius: 0
                            color: slot.selected ? Metro.chrome2 : Metro.chrome
                            border.width: slot.selected ? 2 : 0
                            border.color: App.accentColor
                        }

                        // DWM thumbnail is composited by the system into this rectangle.
                        Rectangle {
                            id: thumbPlaceholder
                            x: 12
                            y: 6
                            width: 172
                            height: 96
                            radius: 0
                            color: Metro.chrome2
                        }

                        Image {
                            anchors.left: thumbPlaceholder.right
                            anchors.leftMargin: 12
                            anchors.top: parent.top
                            anchors.topMargin: 12
                            width: 20
                            height: 20
                            fillMode: Image.PreserveAspectFit
                            source: slot.item && slot.item.iconKey.length > 0 ? "image://icon/" + slot.item.iconKey : ""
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
                            color: Metro.paper
                            font.family: Metro.fontFamily
                            font.pixelSize: Metro.type.body.size
                            font.weight: Metro.type.body.weight
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                App.switcherSelect(slot.itemIndex)
                                App.switcherCommit()
                            }
                        }
                    }
                }
            }
        }

        // ---------- Win+Tab: full-screen application switcher ----------
        Rectangle {
            visible: !win.altMode
            anchors.fill: parent
            color: Metro.chrome

            Repeater {
                model: win.items
                delegate: Item {
                    id: tile
                    readonly property int columns: Math.max(1, Math.floor((win.width - 2 * 48 + 12) / 132))
                    readonly property bool selected: index === win.currentIndex

                    x: 48 + (index % columns) * 132
                    y: 48 + Math.floor(index / columns) * 132
                    width: 120
                    height: 140

                    Rectangle {
                        anchors.fill: parent
                        radius: 0
                        color: tile.selected ? App.accentColor : Metro.chrome
                        border.width: tile.selected ? 0 : 0
                    }

                    Image {
                        x: (parent.width - 48) / 2
                        y: 16
                        width: 48
                        height: 48
                        fillMode: Image.PreserveAspectFit
                        source: modelData.iconKey.length > 0 ? "image://icon/" + modelData.iconKey : ""
                    }

                    Text {
                        x: 8
                        y: 78
                        width: parent.width - 16
                        height: 44
                        text: modelData.title
                        elide: Text.ElideRight
                        maximumLineCount: 2
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                        color: tile.selected ? App.onAccentColor : Metro.paper
                        font.family: Metro.fontFamily
                        font.pixelSize: Metro.type.caption.size
                        font.weight: Metro.type.caption.weight
                    }

                    MouseArea {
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
