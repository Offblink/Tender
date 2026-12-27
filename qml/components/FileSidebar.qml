import QtQuick
import Tender

Rectangle {
    id: sidebar
    property var host: null

    function cancelQuickDrag() {
        if (quickArea.dragIndex >= 0) {
            quickArea.cancelDrag()
            return true
        }
        return false
    }

    width: 212
    anchors.left: parent.left
    anchors.top: parent.top
    anchors.bottom: parent.bottom
    color: Expressive.surfaceContainerLow

    Flickable {
        id: sideFlick
        anchors.fill: parent
        anchors.margins: 8
        clip: true
        contentWidth: width
        contentHeight: sideColumn.height
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: sideColumn
            width: sideFlick.width
            spacing: 2

            Text {
                text: "快速访问"
                leftPadding: 10
                height: 28
                verticalAlignment: Text.AlignVCenter
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 11
                font.weight: 600
            }

            // Quick access: press-drag reorders with magnetic sibling shift.
            Item {
                id: quickArea
                width: sideColumn.width
                height: Math.max(pitch, File.quickAccess.length * pitch)
                property real pitch: 42
                property real rowH: 38
                property int dragIndex: -1
                property int targetIndex: -1
                property bool shiftAnim: false
                property real pointerY: 0
                property real pressY: 0
                property real dragOffset: 0

                function cancelDrag() {
                    dragIndex = -1
                    targetIndex = -1
                    shiftAnim = false
                }

                Repeater {
                    model: File.quickAccess
                    delegate: Item {
                        id: quickSlot
                        property var item: modelData
                        property int delegateIndex: index
                        readonly property bool isDragging: quickArea.dragIndex === delegateIndex
                        readonly property bool current: item && item.path === File.path
                        readonly property real shift: {
                            var D = quickArea.dragIndex
                            var H = quickArea.targetIndex
                            if (D < 0 || H < 0 || delegateIndex === D)
                                return 0
                            var w = quickArea.pitch
                            if (D < H && delegateIndex > D && delegateIndex <= H)
                                return -w
                            if (D > H && delegateIndex >= H && delegateIndex < D)
                                return w
                            return 0
                        }
                        width: quickArea.width
                        height: quickArea.pitch
                        y: delegateIndex * quickArea.pitch
                        z: isDragging ? 20 : 0

                        Item {
                            id: quickChip
                            x: 4
                            width: quickSlot.width - 8
                            height: quickArea.rowH
                            y: 2 + (quickSlot.isDragging
                                    ? (quickArea.pointerY - quickArea.dragOffset - quickSlot.y)
                                    : quickSlot.shift)
                            scale: quickSlot.isDragging ? 1.04 : 1.0

                            Behavior on y {
                                enabled: !quickSlot.isDragging && quickArea.shiftAnim
                                NumberAnimation {
                                    duration: App.reducedMotion ? 1 : 200
                                    easing.type: Easing.OutBack
                                    easing.overshoot: 1.04
                                }
                            }
                            Behavior on scale {
                                enabled: !App.reducedMotion
                                NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                            }

                            Rectangle {
                                anchors.fill: parent
                                radius: Expressive.shapeFull
                                color: quickSlot.current
                                    ? Expressive.withAlpha(App.accentColor, 0.22)
                                    : (qMouse.containsMouse
                                        ? Expressive.withAlpha(Expressive.content, 0.06)
                                        : "transparent")
                                border.width: quickDrop.containsDrag ? 2 : 0
                                border.color: App.accentColor
                                Behavior on color {
                                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                }
                            }
                            FileGlyph {
                                x: 10
                                anchors.verticalCenter: parent.verticalCenter
                                width: 18
                                height: 18
                                kind: quickSlot.item && quickSlot.item.iconKind
                                    ? quickSlot.item.iconKind : "folder"
                            }
                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 38
                                anchors.right: parent.right
                                anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                text: quickSlot.item && quickSlot.item.name ? quickSlot.item.name : ""
                                elide: Text.ElideRight
                                color: quickSlot.current ? Expressive.content : Expressive.contentVariant
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                                font.weight: quickSlot.current ? 600 : 400
                            }

                            MouseArea {
                                id: qMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                cursorShape: Qt.PointingHandCursor
                                property bool didDrag: false

                                onPressed: (ev) => {
                                    if (ev.button !== Qt.LeftButton)
                                        return
                                    var p = mapToItem(quickArea, ev.x, ev.y)
                                    quickArea.pressY = p.y
                                    quickArea.pointerY = p.y
                                    quickArea.dragOffset = p.y - quickSlot.y
                                    quickArea.targetIndex = quickSlot.delegateIndex
                                    quickArea.shiftAnim = true
                                    quickArea.dragIndex = quickSlot.delegateIndex
                                    didDrag = false
                                }
                                onPositionChanged: (ev) => {
                                    if (quickArea.dragIndex !== quickSlot.delegateIndex)
                                        return
                                    var p = mapToItem(quickArea, ev.x, ev.y)
                                    quickArea.pointerY = p.y
                                    var center = p.y - quickArea.dragOffset + quickArea.rowH / 2
                                    var maxIdx = Math.max(0, File.quickAccess.length - 1)
                                    quickArea.targetIndex = Math.max(0, Math.min(maxIdx,
                                        Math.round((center - quickArea.pitch / 2) / quickArea.pitch)))
                                    if (Math.abs(p.y - quickArea.pressY) > 5)
                                        didDrag = true
                                }
                                onReleased: (ev) => {
                                    if (ev.button === Qt.RightButton) {
                                        var sp = qMouse.mapToItem(null, ev.x, ev.y)
                                        host.showSideMenu(quickSlot.item, "quick", sp.x, sp.y)
                                        return
                                    }
                                    if (quickArea.dragIndex === quickSlot.delegateIndex) {
                                        var from = quickSlot.delegateIndex
                                        var to = quickArea.targetIndex
                                        var dragged = didDrag
                                        quickArea.shiftAnim = false
                                        quickArea.dragIndex = -1
                                        quickArea.targetIndex = -1
                                        didDrag = false
                                        if (dragged) {
                                            if (from !== to)
                                                File.moveQuickAccess(from, to)
                                            return
                                        }
                                    }
                                    if (ev.button === Qt.LeftButton && quickSlot.item)
                                        File.navigate(quickSlot.item.path)
                                }
                                onCanceled: {
                                    quickArea.cancelDrag()
                                    didDrag = false
                                }
                            }
                            DropArea {
                                id: quickDrop
                                anchors.fill: parent
                                enabled: !!(quickSlot.item && quickSlot.item.path)
                                    && !quickSlot.current
                                onEntered: (drag) => {
                                    if (quickSlot.item)
                                        host.dragTargetLabel = quickSlot.item.name
                                    host.dragHintTarget(quickSlot.item ? quickSlot.item.name : "",
                                                       drag.proposedAction)
                                }
                                onPositionChanged: (drag) => host.dragHintTarget(
                                    quickSlot.item ? quickSlot.item.name : "",
                                    drag.proposedAction)
                                onExited: {
                                    if (quickSlot.item
                                            && host.dragTargetLabel === quickSlot.item.name)
                                        host.dragTargetLabel = ""
                                    host.dragHintExited()
                                }
                                onDropped: (drop) => {
                                    if (quickSlot.item && quickSlot.item.path)
                                        host.acceptDrop(drop, quickSlot.item.path, false)
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                width: parent.width
                height: 1
                color: Expressive.withAlpha(Expressive.outlineVariant, 0.7)
            }

            Text {
                text: "经常访问"
                leftPadding: 10
                height: 28
                verticalAlignment: Text.AlignVCenter
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 11
                font.weight: 600
            }

            Repeater {
                model: File.frequent
                delegate: FileSideRow {
                    host: sidebar.host
                    width: sideColumn.width
                    rowData: modelData
                    current: modelData && modelData.path === File.path
                    onActivated: {
                        if (modelData)
                            File.navigate(modelData.path)
                    }
                    onRightClicked: (lx, ly) => host.showSideMenu(modelData, "frequent", lx, ly)
                }
            }

            Rectangle {
                width: parent.width
                height: 1
                color: Expressive.withAlpha(Expressive.outlineVariant, 0.7)
            }

            Text {
                text: "此电脑"
                leftPadding: 10
                height: 28
                verticalAlignment: Text.AlignVCenter
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 11
                font.weight: 600
            }

            Repeater {
                model: File.locations
                delegate: FileSideRow {
                    host: sidebar.host
                    width: sideColumn.width
                    rowData: modelData
                    current: modelData && modelData.path === File.path
                    onActivated: {
                        if (modelData)
                            File.navigate(modelData.path)
                    }
                }
            }
        }
    }

    ScrollBar {
        anchors.right: parent.right
        anchors.rightMargin: 2
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        target: sideFlick
        active: sideFlick.contentHeight > sideFlick.height
    }
}
