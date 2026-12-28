import QtQuick
import QtQuick.Window
import Tender

/// 网格流式重排的应用卡片组：按住拖动，其余卡片实时让位，松手提交新顺序。
Item {
    id: root

    property var items: []
    property var viewport: null
    property int columns: 1
    property int cellSize: Expressive.grid.tile
    property int gap: Expressive.grid.gutter
    property string selectedAppId: ""

    readonly property int count: items ? items.length : 0
    width: parent ? parent.width : 0
    height: Math.max(1, Math.ceil(count / Math.max(1, columns))) * (cellSize + gap) - gap

    // Virtualization: only instantiate tile rows near the enclosing Flickable
    // viewport. The group keeps its full layout height so scroll geometry is
    // unchanged, but a ~260-app grid holds a few dozen live delegates instead
    // of all of them. Tiles scrolled in are rebuilt from the same items model.
    readonly property int rowStep: cellSize + gap
    readonly property int rowCount: Math.max(1, Math.ceil(count / Math.max(1, columns)))
    // Keep the visible rows alive while the start screen is hidden: rebuilding
    // them (and re-requesting icons) on every open made the start screen feel
    // sluggish. Off-screen rows are still never instantiated.
    readonly property bool pageActive: viewport ? viewport.visible : true
    readonly property real viewContentY: viewport ? viewport.contentY : 0
    readonly property real viewHeight: viewport ? viewport.height : 4000
    // Content-space y of this grid. Updated from layout signals instead of a
    // binding so a grid created while the Flickable is scrolled gets its real
    // offset as soon as the Column positions it (mapToItem is not observable,
    // and the delegate Column's own y changes without moving this item).
    property real gridContentY: 0
    function updateGridContentY() {
        gridContentY = viewport ? viewport.mapFromItem(root, 0, 0).y + viewport.contentY : 0
    }
    onYChanged: updateGridContentY()
    onHeightChanged: updateGridContentY()
    onWidthChanged: updateGridContentY()
    onViewportChanged: updateGridContentY()
    Component.onCompleted: updateGridContentY()
    Connections {
        target: root.parent
        ignoreUnknownSignals: true
        function onYChanged() { root.updateGridContentY() }
        function onHeightChanged() { root.updateGridContentY() }
        function onWidthChanged() { root.updateGridContentY() }
    }
    // Raw row bounds are intentionally left unclamped on the far side so a
    // grid entirely above or below the viewport yields an empty slice
    // (lastVisibleRow < firstVisibleRow) instead of pinning one row alive.
    readonly property int visibleFirstRow: {
        var row = Math.floor((viewContentY - gridContentY) / rowStep) - 1
        return Math.max(0, row)
    }
    readonly property int visibleLastRow: {
        var row = Math.floor((viewContentY + viewHeight - gridContentY) / rowStep) + 1
        return Math.min(rowCount - 1, row)
    }
    readonly property int firstVisibleRow: {
        var row = visibleFirstRow
        if (dragAppId.length > 0 && dragIndex >= 0)
            row = Math.min(row, Math.floor(dragIndex / Math.max(1, columns)))
        return Math.max(0, row)
    }
    readonly property int lastVisibleRow: {
        var row = visibleLastRow
        if (dragAppId.length > 0 && dragIndex >= 0)
            row = Math.max(row, Math.floor(dragIndex / Math.max(1, columns)))
        return Math.min(rowCount - 1, row)
    }
    readonly property int firstVisibleIndex: firstVisibleRow * Math.max(1, columns)
    readonly property int visibleSliceCount: {
        if (!pageActive || count <= 0 || lastVisibleRow < firstVisibleRow)
            return 0
        var end = Math.min(count, (lastVisibleRow + 1) * Math.max(1, columns))
        return Math.max(0, end - firstVisibleIndex)
    }
    function appAt(index) {
        var list = root.items || []
        return index >= 0 && index < list.length ? list[index] : null
    }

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
        model: root.visibleSliceCount
        delegate: Tile {
            id: tile
            readonly property int appIndex: root.firstVisibleIndex + index
            readonly property var app: {
                var list = root.items || []
                return appIndex >= 0 && appIndex < list.length ? list[appIndex] : null
            }
            readonly property string appId: app ? app.appId : ""
            visible: app !== null
            x: root.dragAppId === appId ? root.dragX(appId) : root.slotXFor(appId)
            y: root.dragAppId === appId ? root.dragY(appId) : root.slotYFor(appId)
            z: root.dragAppId === appId ? 20 : 0
            tileSize: "small"
            title: app ? app.name : ""
            iconSource: app && app.iconKey && app.iconKey.length > 0
                ? "image://icon/" + app.iconKey : ""
            selected: app !== null && root.selectedAppId === app.appId
            dragRoot: root
            dragCardId: appId
            onClicked: {
                if (app)
                    App.launchApp(app.appId)
            }
            onRightClicked: (gx, gy) => {
                if (app)
                    App.showContextMenu("app", app.appId,
                                        Math.round(gx), Math.round(gy))
            }

            Behavior on x {
                enabled: root.dragAppId !== appId
                    && (root.dragAppId.length > 0 || root.settleAppId === appId)
                NumberAnimation {
                    duration: TenderTheme.reducedMotion ? 1 : 180
                    easing.type: Easing.OutBack
                    easing.overshoot: 1.04
                }
            }

            Behavior on y {
                enabled: root.dragAppId !== appId
                    && (root.dragAppId.length > 0 || root.settleAppId === appId)
                NumberAnimation {
                    duration: TenderTheme.reducedMotion ? 1 : 180
                    easing.type: Easing.OutBack
                    easing.overshoot: 1.04
                }
            }
        }
    }
}
