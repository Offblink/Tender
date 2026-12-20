import QtQuick
import QtQuick.Window
import Tender

// Custom frameless title-bar drag with Tender-owned edge snapping.
//
// Replaces QWindow::startSystemMove(): entering the OS move loop is what
// triggers Windows 11 Snap Layouts / Snap Assist / maximize previews. Here we
// move the window ourselves and show a Tender topmost preview overlay instead.
//
// The target window must expose: x, y, width, height, maximized, snapped,
// normalGeometry, maxAnimating, toggleMaximize(), applySnapGeometry(rect) and
// cancelMaxAnimation() (FileWindow does).
MouseArea {
    id: root
    property var targetWindow: null
    property bool supportsSnap: true
    property int edgeThreshold: 10

    readonly property bool dragging: draggingFlag
    property bool draggingFlag: false
    property bool restorePending: false
    property real pressGlobalX: 0
    property real pressGlobalY: 0
    property real dragOffX: 0
    property real dragOffY: 0
    property rect snapTarget: Qt.rect(0, 0, 0, 0)
    property string snapKind: ""

    acceptedButtons: Qt.LeftButton
    preventStealing: true
    cursorShape: Qt.ArrowCursor

    function globalPoint(mx, my) {
        return root.mapToGlobal(mx, my)
    }

    function clearPreview() {
        root.snapKind = ""
        App.hideSnapPreview()
    }

    function setSyncSuppressed(v) {
        if (root.targetWindow && root.targetWindow.geometrySyncSuppressed !== undefined)
            root.targetWindow.geometrySyncSuppressed = v
    }

    function scheduleSync() {
        if (root.targetWindow && root.targetWindow.scheduleGeometrySync)
            root.targetWindow.scheduleGeometrySync()
    }

    function updateSnap(pt) {
        if (!root.supportsSnap || !root.targetWindow) {
            clearPreview()
            return
        }
        var avail = App.screenAvailableGeometry(Math.round(pt.x), Math.round(pt.y))
        if (!avail || avail.width < 120 || avail.height < 120) {
            clearPreview()
            return
        }
        var T = root.edgeThreshold
        var left = pt.x <= avail.x + T
        var right = pt.x >= avail.x + avail.width - T
        var top = pt.y <= avail.y + T
        var bottom = pt.y >= avail.y + avail.height - T
        var halfW = Math.max(160, Math.floor(avail.width / 2))
        var halfH = Math.max(120, Math.floor(avail.height / 2))
        var kind = ""
        var r = Qt.rect(0, 0, 0, 0)
        if (top && left) {
            kind = "tl"
            r = Qt.rect(avail.x, avail.y, halfW, halfH)
        } else if (top && right) {
            kind = "tr"
            r = Qt.rect(avail.x + avail.width - halfW, avail.y, halfW, halfH)
        } else if (top) {
            kind = "max"
            r = Qt.rect(avail.x, avail.y, avail.width, avail.height)
        } else if (left) {
            kind = "left"
            r = Qt.rect(avail.x, avail.y, halfW, avail.height)
        } else if (right) {
            kind = "right"
            r = Qt.rect(avail.x + avail.width - halfW, avail.y, halfW, avail.height)
        }
        // Bottom edge only used when not near a corner/left/right edge.
        if (kind === "" && bottom) {
            kind = "bottom"
            r = Qt.rect(avail.x, avail.y + avail.height - halfH, avail.width, halfH)
        }
        if (kind === "") {
            if (root.snapKind.length > 0)
                clearPreview()
            return
        }
        if (root.snapKind === kind && root.snapTarget.x === r.x && root.snapTarget.y === r.y
                && root.snapTarget.width === r.width && root.snapTarget.height === r.height)
            return
        root.snapKind = kind
        root.snapTarget = r
        App.showSnapPreview(r.x, r.y, r.width, r.height)
    }

    onPressed: (mouse) => {
        if (!targetWindow || mouse.button !== Qt.LeftButton)
            return
        var p = globalPoint(mouse.x, mouse.y)
        pressGlobalX = p.x
        pressGlobalY = p.y
        draggingFlag = false
        snapKind = ""
        restorePending = root.supportsSnap
            && !!(targetWindow.maximized || targetWindow.snapped)
        dragOffX = p.x - targetWindow.x
        dragOffY = p.y - targetWindow.y
    }

    onPositionChanged: (mouse) => {
        if (!pressed || !targetWindow)
            return
        var p = globalPoint(mouse.x, mouse.y)
        if (!draggingFlag) {
            if (Math.abs(p.x - pressGlobalX) < 4 && Math.abs(p.y - pressGlobalY) < 4)
                return
            draggingFlag = true
            setSyncSuppressed(true)
            if (targetWindow.cancelMaxAnimation)
                targetWindow.cancelMaxAnimation()
            if (restorePending) {
                var normal = targetWindow.normalGeometry
                if (!normal || normal.width < 160 || normal.height < 120)
                    normal = Qt.rect(targetWindow.x, targetWindow.y,
                                     targetWindow.width, targetWindow.height)
                var ratio = Math.max(0.05, Math.min(0.95,
                    (pressGlobalX - targetWindow.x) / Math.max(1, targetWindow.width)))
                targetWindow.maximized = false
                targetWindow.snapped = false
                App.restoreWindowFromMaximize(targetWindow)
                targetWindow.width = normal.width
                targetWindow.height = normal.height
                dragOffX = ratio * normal.width
                dragOffY = Math.min(normal.height / 2, Math.max(12, dragOffY))
                restorePending = false
            }
        }
        // Normalize cursor offset inside the window so restoring from
        // maximized keeps the pointer under the same horizontal ratio.
        var nx = Math.round(p.x - dragOffX)
        var ny = Math.round(p.y - dragOffY)
        if (targetWindow.x !== nx)
            targetWindow.x = nx
        if (targetWindow.y !== ny)
            targetWindow.y = ny
        updateSnap(p)
    }

    onReleased: (mouse) => {
        var wasDragging = draggingFlag
        draggingFlag = false
        restorePending = false
        var kind = snapKind
        var target = snapTarget
        clearPreview()
        if (!wasDragging || !targetWindow || kind.length === 0) {
            setSyncSuppressed(false)
            scheduleSync()
            return
        }
        if (kind === "max") {
            if (!targetWindow.maximized && targetWindow.toggleMaximize)
                targetWindow.toggleMaximize()
        } else if (targetWindow.applySnapGeometry) {
            targetWindow.applySnapGeometry(target)
            if (kind === "left" || kind === "right")
                App.showSnapAssist(targetWindow, kind)
        }
        setSyncSuppressed(false)
        scheduleSync()
    }

    onCanceled: {
        draggingFlag = false
        restorePending = false
        clearPreview()
        setSyncSuppressed(false)
        scheduleSync()
    }

    onDoubleClicked: {
        if (targetWindow && targetWindow.toggleMaximize)
            targetWindow.toggleMaximize()
    }

    Connections {
        target: root.targetWindow
        function onVisibleChanged() {
            if (!root.targetWindow || !root.targetWindow.visible) {
                root.draggingFlag = false
                root.restorePending = false
                root.clearPreview()
                root.setSyncSuppressed(false)
            }
        }
    }
}
