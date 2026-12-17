import QtQuick
import Tender

/// 网格流式重排的应用卡片组：按住拖动，其余卡片实时让位，松手提交新顺序。
Item {
    id: root

    property var items: []
    property int columns: 1
    property int cellSize: Expressive.grid.tile
    property int gap: Expressive.grid.gutter
    property string selectedAppId: ""

    readonly property int count: items ? items.length : 0
    width: parent ? parent.width : 0
    height: Math.max(1, Math.ceil(count / Math.max(1, columns))) * (cellSize + gap) - gap

    signal orderCommitted(string appId, int toIndex, var orderedIds)

    property string dragAppId: ""
    property string settleAppId: ""
    property int dragIndex: -1
    property int targetIndex: -1
    property real pointerX: 0
    property real pointerY: 0
    property real pressX: 0
    property real pressY: 0
    property real dragOffsetX: 0
    property real dragOffsetY: 0
    property bool didDrag: false

    function currentIds() {
        var out = []
        var list = root.items || []
        for (var i = 0; i < list.length; ++i)
            out.push(list[i].appId)
        return out
    }

    function previewOrder() {
        var ids = currentIds()
        if (dragAppId.length === 0 || dragIndex < 0 || targetIndex < 0)
            return ids
        var moved = ids.splice(dragIndex, 1)
        if (moved.length === 0)
            return ids
        var at = Math.max(0, Math.min(targetIndex, ids.length))
        ids.splice(at, 0, moved[0])
        return ids
    }

    function slotIndexFor(appId) {
        var idx = previewOrder().indexOf(appId)
        return idx < 0 ? 0 : idx
    }

    function tileXAt(idx) {
        return (idx % Math.max(1, columns)) * (cellSize + gap)
    }

    function tileYAt(idx) {
        return Math.floor(idx / Math.max(1, columns)) * (cellSize + gap)
    }

    function slotXFor(appId) {
        return tileXAt(slotIndexFor(appId))
    }

    function slotYFor(appId) {
        return tileYAt(slotIndexFor(appId))
    }

    function dragX(appId) {
        var maxX = Math.max(0, width - cellSize)
        return Math.max(0, Math.min(pointerX - dragOffsetX, maxX))
    }

    function dragY(appId) {
        var maxY = Math.max(0, height - cellSize)
        return Math.max(0, Math.min(pointerY - dragOffsetY, maxY))
    }

    function beginDrag(appId, p) {
        var ids = currentIds()
        var idx = ids.indexOf(appId)
        if (idx < 0)
            return
        var sx = tileXAt(idx)
        var sy = tileYAt(idx)
        dragAppId = appId
        dragIndex = idx
        targetIndex = idx
        pointerX = p.x
        pointerY = p.y
        pressX = p.x
        pressY = p.y
        dragOffsetX = p.x - sx
        dragOffsetY = p.y - sy
        didDrag = false
        settleAppId = ""
    }

    function updateDrag(appId, p) {
        if (dragAppId !== appId)
            return
        pointerX = p.x
        pointerY = p.y
        if (Math.abs(p.x - pressX) > 5 || Math.abs(p.y - pressY) > 5)
            didDrag = true
        if (!didDrag)
            return
        var maxX = Math.max(0, width - cellSize)
        var maxY = Math.max(0, height - cellSize)
        var cx = Math.max(0, Math.min(pointerX - dragOffsetX, maxX)) + cellSize / 2
        var cy = Math.max(0, Math.min(pointerY - dragOffsetY, maxY)) + cellSize / 2
        var step = cellSize + gap
        var col = Math.max(0, Math.min(Math.max(1, columns) - 1, Math.floor(cx / step)))
        var row = Math.max(0, Math.floor(cy / step))
        var idx = row * Math.max(1, columns) + col
        var total = currentIds().length
        targetIndex = Math.max(0, Math.min(total - 1, idx))
    }

    function endDrag(appId) {
        if (dragAppId !== appId)
            return
        var from = dragIndex
        var to = targetIndex
        var dragged = didDrag
        var ids = currentIds()
        dragAppId = ""
        dragIndex = -1
        targetIndex = -1
        didDrag = false
        if (!dragged || from < 0 || to < 0 || from === to)
            return
        var moved = ids.splice(from, 1)
        if (moved.length === 0)
            return
        var at = Math.max(0, Math.min(to, ids.length))
        ids.splice(at, 0, moved[0])
        settleAppId = appId
        settleTimer.restart()
        root.orderCommitted(appId, to, ids)
    }

    Timer {
        id: settleTimer
        interval: 260
        repeat: false
        onTriggered: root.settleAppId = ""
    }

    Repeater {
        model: root.items
        delegate: Tile {
            id: tile
            property string appId: modelData.appId
            x: root.dragAppId === appId ? root.dragX(appId) : root.slotXFor(appId)
            y: root.dragAppId === appId ? root.dragY(appId) : root.slotYFor(appId)
            z: root.dragAppId === appId ? 20 : 0
            tileSize: "small"
            title: modelData.name
            iconSource: modelData.iconKey && modelData.iconKey.length > 0
                ? "image://icon/" + modelData.iconKey : ""
            selected: root.selectedAppId === modelData.appId
            dragRoot: root
            dragCardId: appId
            onClicked: App.launchApp(modelData.appId)
            onRightClicked: (gx, gy) => App.showContextMenu("app", modelData.appId,
                                                            Math.round(gx), Math.round(gy))

            Behavior on x {
                enabled: root.dragAppId !== appId
                    && (root.dragAppId.length > 0 || root.settleAppId === appId)
                NumberAnimation {
                    duration: App.reducedMotion ? 1 : 180
                    easing.type: Easing.OutBack
                    easing.overshoot: 1.04
                }
            }

            Behavior on y {
                enabled: root.dragAppId !== appId
                    && (root.dragAppId.length > 0 || root.settleAppId === appId)
                NumberAnimation {
                    duration: App.reducedMotion ? 1 : 180
                    easing.type: Easing.OutBack
                    easing.overshoot: 1.04
                }
            }
        }
    }
}
