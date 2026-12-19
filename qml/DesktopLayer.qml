import QtQuick
import QtQuick.Window
import Tender

// Tender desktop icon layer (D1–D4): full-screen tool window parked at the
// bottom of the z-order (owned by Progman by DesktopShellHost) while the native
// SHELLDLL_DefView is hidden. Every glyph is self-drawn (FileGlyph).
Window {
    id: win
    objectName: "desktopLayer"
    flags: Qt.Tool | Qt.FramelessWindowHint
    color: "transparent"
    visibility: Window.Hidden
    width: 1280
    height: 800

    readonly property int cellW: Desktop.cellWidth
    readonly property int cellH: Desktop.cellHeight
    readonly property int pad: Desktop.padding
    readonly property int cols: Desktop.columns
    readonly property var items: Desktop.items
    readonly property var positions: Desktop.positions
    readonly property var selectedPaths: Desktop.selectedPaths
    readonly property bool autoArrangeValue: Desktop.autoArrange

    // interaction state
    property string renamePath: ""
    property string renameInitial: ""
    property string lastClickPath: ""
    property double lastClickAt: 0

    // drag reorder
    property string dragPath: ""
    property real dragOffsetX: 0
    property real dragOffsetY: 0
    property real dragPressX: 0
    property real dragPressY: 0
    property real pointerX: 0
    property real pointerY: 0
    property bool dragMoved: false
    property bool draggingExternal: false
    property var previewMap: ({})
    property string settlePath: ""

    // marquee
    property bool marqueePressed: false
    property bool marqueeActive: false
    property real marqueePressX: 0
    property real marqueePressY: 0
    property real marqueeMouseX: 0
    property real marqueeMouseY: 0
    property var marqueeBase: []
    property bool marqueeAdditive: false

    // context menu
    property var menuItems: []
    property var menuBaseItems: []
    property string menuPath: ""
    property bool menuBackdrop: false
    property int menuRequestId: 0

    // dialogs
    property string pendingAction: ""
    property bool pendingDeletePermanent: false
    property var pendingDropPaths: []

    readonly property bool menuOpen: contextMenu.open || contextMenu.closing
    readonly property bool shortcutsBlocked: menuOpen || confirmDialog.open
                                                || renamePath.length > 0 || marqueePressed || marqueeActive
    readonly property real dragX: Math.max(0, Math.min(pointerX - dragOffsetX, Math.max(0, win.width - cellW)))
    readonly property real dragY: Math.max(0, Math.min(pointerY - dragOffsetY, Math.max(0, win.height - cellH)))

    // ---------------- helpers ----------------
    function itemFor(path) {
        for (var i = 0; i < items.length; ++i) {
            if (items[i].path === path)
                return items[i]
        }
        return null
    }

    function slotFor(path) {
        if (previewMap && previewMap[path])
            return previewMap[path]
        var p = positions[path]
        return p ? p : [0, 0]
    }

    function computePreview(dragP, targetSlot) {
        var c = Math.max(1, cols)
        var occ = ({})
        for (var i = 0; i < items.length; ++i) {
            var p = items[i].path
            if (p === dragP)
                continue
            var s = positions[p] || [items[i].col, items[i].row]
            occ[Math.max(0, s[1]) * c + Math.max(0, Math.min(c - 1, s[0]))] = p
        }
        var srcSlot = positions[dragP] || [0, 0]
        var src = Math.max(0, srcSlot[1]) * c + Math.max(0, Math.min(c - 1, srcSlot[0]))
        var tgt = Math.max(0, targetSlot[1]) * c + Math.max(0, Math.min(c - 1, targetSlot[0]))
        if (tgt === src)
            return {}
        if (occ[tgt] === undefined) {
            var only = {}
            only[dragP] = [tgt % c, Math.floor(tgt / c)]
            return only
        }
        var dir = tgt > src ? 1 : -1
        var chain = []
        for (var s = src + dir; dir > 0 ? s <= tgt : s >= tgt; s += dir) {
            if (occ[s] !== undefined)
                chain.push({ slot: s, path: occ[s] })
        }
        var out = {}
        var prevSlot = src
        for (var j = 0; j < chain.length; ++j) {
            out[chain[j].path] = [prevSlot % c, Math.floor(prevSlot / c)]
            prevSlot = chain[j].slot
        }
        out[dragP] = [tgt % c, Math.floor(tgt / c)]
        return out
    }

    function captureDragPaths(path) {
        var out = []
        if (Desktop.isSelected(path)) {
            var sel = Desktop.selectedPaths
            for (var i = 0; i < sel.length; ++i) {
                var it = itemFor(sel[i])
                if (it && !it.isRecycle)
                    out.push(sel[i])
            }
        }
        if (out.length === 0) {
            var self = itemFor(path)
            if (self && !self.isRecycle)
                out.push(path)
        }
        return out
    }

    function endDrag() {
        dragPath = ""
        dragMoved = false
        previewMap = ({})
    }

    // ---------------- card interactions ----------------
    function cardPressed(path, gx, gy) {
        pointerX = gx
        pointerY = gy
        var pos = positions[path] || [0, 0]
        var cardX = pad + pos[0] * cellW
        var cardY = pad + pos[1] * cellH
        dragPath = path
        dragMoved = false
        dragOffsetX = gx - cardX
        dragOffsetY = gy - cardY
        dragPressX = gx
        dragPressY = gy
        previewMap = ({})
    }

    function cardMoved(path, gx, gy) {
        if (dragPath !== path)
            return
        pointerX = gx
        pointerY = gy
        if (!dragMoved) {
            if (Math.abs(gx - dragPressX) > 5 || Math.abs(gy - dragPressY) > 5)
                dragMoved = true
            else
                return
        }
        if (gx < 0 || gy < 0 || gx > win.width || gy > win.height) {
            var paths = captureDragPaths(path)
            endDrag()
            if (paths.length > 0) {
                draggingExternal = true
                App.startDesktopFileDrag(paths)
                draggingExternal = false
            }
            return
        }
        if (autoArrangeValue)
            return
        var cx = gx - dragOffsetX + cellW / 2
        var cy = gy - dragOffsetY + cellH / 2
        var col = Math.max(0, Math.min(cols - 1, Math.floor((cx - pad) / cellW)))
        var row = Math.max(0, Math.floor((cy - pad) / cellH))
        previewMap = computePreview(path, [col, row])
    }

    function cardReleased(path) {
        if (dragPath !== path)
            return
        if (!dragMoved) {
            endDrag()
            return
        }
        if (draggingExternal) {
            endDrag()
            return
        }
        var preview = previewMap
        var dragged = path
        endDrag()
        if (preview && Object.keys(preview).length > 0 && !autoArrangeValue) {
            var entries = []
            for (var p in preview)
                entries.push({ path: p, col: preview[p][0], row: preview[p][1] })
            settlePath = dragged
            settleTimer.restart()
            Desktop.commitLayout(entries)
        }
    }

    function cardClicked(path, ctrl, shift, onName) {
        if (menuOpen || renamePath.length > 0)
            return
        Desktop.selectPath(path, ctrl, shift)
        if (rootItem)
            rootItem.forceActiveFocus()
    }

    function handleNameClick(path) {
        if (renamePath.length > 0)
            return
        if (menuOpen)
            return
        var now = Date.now()
        var delta = now - lastClickAt
        if (path === lastClickPath && delta > App.doubleClickInterval && delta <= 1500) {
            lastClickPath = ""
            startRename(path)
            return
        }
        lastClickPath = path
        lastClickAt = now
    }

    function cardRightClicked(path, gx, gy) {
        if (renamePath.length > 0)
            return
        if (!Desktop.isSelected(path))
            Desktop.selectPath(path, false, false)
        showContextMenu(path, false, gx, gy)
    }

    function startRename(path) {
        var it = itemFor(path)
        if (!it || it.isRecycle)
            return
        lastClickPath = ""
        renameInitial = it.isLnk ? it.name : (it.fileName.length > 0 ? it.fileName : it.name)
        renamePath = path
        Desktop.setWatching(false)
    }

    function commitRename(text) {
        if (renamePath.length === 0)
            return
        var path = renamePath
        renamePath = ""
        Desktop.setWatching(true)
        var name = String(text || "").trim()
        if (name.length === 0 || name === renameInitial)
            return
        if (!Desktop.isValidNewName(name))
            return
        Desktop.requestRename(path, name)
        if (rootItem)
            rootItem.forceActiveFocus()
    }

    function cancelRename() {
        if (renamePath.length === 0)
            return
        renamePath = ""
        Desktop.setWatching(true)
        if (rootItem)
            rootItem.forceActiveFocus()
    }

    function openSelected() {
        var sel = Desktop.selectedPaths
        for (var i = 0; i < sel.length; ++i)
            Desktop.activate(sel[i])
    }

    function moveSelection(key) {
        var sel = Desktop.selectedPaths
        if (sel.length === 0)
            return false
        var cur = sel[0]
        var curSlot = positions[cur]
        if (!curSlot)
            return false
        var best = ""
        var bestScore = 1e9
        for (var i = 0; i < items.length; ++i) {
            var p = items[i].path
            if (p === cur)
                continue
            var s = positions[p]
            if (!s)
                continue
            var dx = s[0] - curSlot[0]
            var dy = s[1] - curSlot[1]
            var ok = false
            if (key === Qt.Key_Left) ok = dy === 0 && dx < 0
            else if (key === Qt.Key_Right) ok = dy === 0 && dx > 0
            else if (key === Qt.Key_Up) ok = dx === 0 && dy < 0
            else if (key === Qt.Key_Down) ok = dx === 0 && dy > 0
            if (!ok)
                continue
            var score = Math.abs(dx) + Math.abs(dy)
            if (score < bestScore) {
                bestScore = score
                best = p
            }
        }
        if (best.length > 0) {
            Desktop.selectPath(best, false, false)
            return true
        }
        return false
    }

    // ---------------- menus ----------------
    function separatorObj() {
        return { id: "", label: "", shortcut: "", enabled: false, checked: false,
                 separator: true, submenu: [] }
    }

    function showContextMenu(path, backdrop, x, y) {
        menuPath = path
        menuBackdrop = backdrop
        var base = Desktop.contextMenuItems(path, backdrop)
        menuBaseItems = base
        menuRequestId = Desktop.requestShellContextItems(path, backdrop)
        var merged = []
        for (var i = 0; i < base.length; ++i)
            merged.push(base[i])
        if (menuRequestId > 0) {
            merged.push(separatorObj())
            merged.push({ id: "", label: "加载系统菜单…", shortcut: "", enabled: false,
                          checked: false, separator: false, submenu: [] })
        }
        menuItems = merged
        contextMenu.show(x, y)
    }

    function runMenuAction(id) {
        if (id === "shellMore" || id.indexOf("shell:") === 0) {
            Desktop.invokeShellContext(id, menuPath, menuBackdrop)
            return
        }
        if (id === "rename") {
            startRename(menuPath)
            return
        }
        if (id === "delete") {
            Desktop.deleteSelection(false)
            return
        }
        if (id === "deletePermanent") {
            requestDelete(true)
            return
        }
        Desktop.invokeContextMenu(id, menuPath)
    }

    // ---------------- marquee ----------------
    function applyMarqueeSelection() {
        var x1 = Math.min(marqueePressX, marqueeMouseX)
        var y1 = Math.min(marqueePressY, marqueeMouseY)
        var x2 = Math.max(marqueePressX, marqueeMouseX)
        var y2 = Math.max(marqueePressY, marqueeMouseY)
        var out = []
        if (marqueeAdditive) {
            for (var b = 0; b < marqueeBase.length; ++b)
                out.push(marqueeBase[b])
        }
        for (var i = 0; i < items.length; ++i) {
            var path = items[i].path
            var s = positions[path] || [items[i].col, items[i].row]
            var ix1 = pad + s[0] * cellW
            var iy1 = pad + s[1] * cellH
            var ix2 = ix1 + cellW
            var iy2 = iy1 + cellH
            if (ix2 >= x1 && ix1 <= x2 && iy2 >= y1 && iy1 <= y2) {
                if (out.indexOf(path) < 0)
                    out.push(path)
            }
        }
        Desktop.setSelectedPaths(out)
    }

    // ---------------- drops / delete ----------------
    function collectDropPaths(drop) {
        var paths = []
        if (drop.source && drop.source.dragPaths && drop.source.dragPaths.length > 0) {
            for (var i = 0; i < drop.source.dragPaths.length; ++i)
                paths.push(String(drop.source.dragPaths[i]))
        } else if (drop.hasUrls) {
            for (var j = 0; j < drop.urls.length; ++j) {
                var p = Desktop.localPathFromUrl(String(drop.urls[j]))
                if (p.length > 0 && paths.indexOf(p) < 0)
                    paths.push(p)
            }
        }
        return paths
    }

    function handleDroppedPaths(paths, targetPath, action) {
        if (!paths || paths.length === 0)
            return
        var isRecycle = String(targetPath).toLowerCase() === "shell:recyclebinfolder"
        if (isRecycle) {
            pendingDropPaths = paths
            pendingAction = "dropRecycle"
            confirmDialog.hasCancel = true
            confirmDialog.show("移入回收站", "将把选中的 " + paths.length + " 个项目移入回收站。",
                               "移入回收站", "取消")
            return
        }
        Desktop.dropPaths(paths, targetPath || "", action === "copy" ? "copy" : "move")
    }

    function requestDelete(permanent) {
        var sel = Desktop.selectedPaths
        var count = 0
        for (var i = 0; i < sel.length; ++i) {
            var it = itemFor(sel[i])
            if (it && !it.isRecycle)
                count++
        }
        if (count === 0)
            return
        if (permanent || Desktop.confirmDelete()) {
            pendingAction = "delete"
            pendingDeletePermanent = permanent
            confirmDialog.hasCancel = true
            confirmDialog.show(permanent ? "永久删除" : "删除到回收站",
                               permanent
                                   ? "将永久删除选中的 " + count + " 个项目，此操作不可恢复。"
                                   : "将把选中的 " + count + " 个项目移入回收站。",
                               permanent ? "永久删除" : "删除", "取消")
        } else {
            Desktop.deleteSelection(permanent)
        }
    }

    function confirmAccepted() {
        var action = pendingAction
        pendingAction = ""
        if (action === "delete")
            Desktop.deleteSelection(pendingDeletePermanent)
        else if (action === "emptyRecycle")
            Desktop.invokeContextMenu("emptyRecycle", "")
        else if (action === "dropRecycle") {
            Desktop.dropPaths(pendingDropPaths, "shell:RecycleBinFolder", "move")
            pendingDropPaths = []
        }
    }

    // ---------------- keyboard ----------------
    function handleKey(event) {
        if (confirmDialog.open)
            return false
        if (event.key === Qt.Key_Escape) {
            if (menuOpen) {
                contextMenu.close()
                return true
            }
            if (marqueePressed || marqueeActive) {
                marqueePressed = false
                marqueeActive = false
                return true
            }
            if (dragPath.length > 0) {
                endDrag()
                return true
            }
            if (renamePath.length > 0) {
                cancelRename()
                return true
            }
            if (Desktop.selectedPaths.length > 0)
                Desktop.clearSelection()
            return true
        }
        if (renamePath.length > 0)
            return false
        if (event.key === Qt.Key_F2) {
            if (Desktop.selectedPaths.length === 1) {
                startRename(Desktop.selectedPaths[0])
                return true
            }
            return false
        }
        if (event.key === Qt.Key_Delete) {
            requestDelete((event.modifiers & Qt.ShiftModifier) !== 0)
            return true
        }
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            openSelected()
            return true
        }
        if (event.key === Qt.Key_A && (event.modifiers & Qt.ControlModifier) !== 0) {
            Desktop.selectAll()
            return true
        }
        if (event.key === Qt.Key_C && (event.modifiers & Qt.ControlModifier) !== 0
                && (event.modifiers & Qt.ShiftModifier) !== 0) {
            Desktop.copyPath("")
            return true
        }
        if (event.key === Qt.Key_F5) {
            Desktop.refresh()
            return true
        }
        if (event.key === Qt.Key_Left || event.key === Qt.Key_Right
                || event.key === Qt.Key_Up || event.key === Qt.Key_Down)
            return moveSelection(event.key)
        return false
    }

    Timer {
        id: settleTimer
        interval: 260
        repeat: false
        onTriggered: win.settlePath = ""
    }

    onActiveChanged: {
        if (active && win.renamePath.length === 0 && rootItem)
            rootItem.forceActiveFocus()
    }

    Connections {
        target: Desktop
        function onShellContextItemsReady(requestId, items) {
            if (requestId !== win.menuRequestId)
                return
            if (!(contextMenu.open || contextMenu.closing))
                return
            var merged = []
            for (var i = 0; i < win.menuBaseItems.length; ++i)
                merged.push(win.menuBaseItems[i])
            for (var j = 0; j < items.length; ++j)
                merged.push(items[j])
            win.menuItems = merged
        }
        function onStartRenameRequested(path) {
            win.startRename(path)
        }
        function onItemsChanged() {
            win.lastClickPath = ""
            if (win.dragPath.length > 0 && !win.itemFor(win.dragPath))
                win.endDrag()
            if (win.renamePath.length > 0 && !win.itemFor(win.renamePath)) {
                win.renamePath = ""
                Desktop.setWatching(true)
            }
        }
    }

    Item {
        id: rootItem
        anchors.fill: parent
        focus: true

        Keys.onPressed: (event) => {
            if (win.handleKey(event))
                event.accepted = true
        }

        // Blank background: marquee selection / backdrop menu / blank drop.
        MouseArea {
            id: bgMouse
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            z: 0

            onPressed: (mouse) => {
                var g = mapToItem(null, mouse.x, mouse.y)
                if (mouse.button === Qt.RightButton) {
                    win.showContextMenu("", true, g.x, g.y)
                    return
                }
                if (win.renamePath.length > 0)
                    win.cancelRename()
                win.marqueePressed = true
                win.marqueeActive = false
                win.marqueePressX = g.x
                win.marqueePressY = g.y
                win.marqueeMouseX = g.x
                win.marqueeMouseY = g.y
                win.marqueeAdditive = (mouse.modifiers & Qt.ControlModifier) !== 0
                win.marqueeBase = win.marqueeAdditive ? Desktop.selectedPaths.slice() : []
                if (rootItem)
                    rootItem.forceActiveFocus()
            }
            onPositionChanged: (mouse) => {
                if (!win.marqueePressed || !pressed)
                    return
                var g = mapToItem(null, mouse.x, mouse.y)
                win.marqueeMouseX = g.x
                win.marqueeMouseY = g.y
                if (!win.marqueeActive) {
                    if (Math.abs(g.x - win.marqueePressX) > 4
                            || Math.abs(g.y - win.marqueePressY) > 4)
                        win.marqueeActive = true
                    else
                        return
                }
                win.applyMarqueeSelection()
            }
            onReleased: {
                if (!win.marqueePressed)
                    return
                if (!win.marqueeActive) {
                    if (!win.marqueeAdditive)
                        Desktop.clearSelection()
                } else {
                    win.applyMarqueeSelection()
                }
                win.marqueePressed = false
                win.marqueeActive = false
            }
            onCanceled: {
                win.marqueePressed = false
                win.marqueeActive = false
            }
        }

        // Blank-area drop target (desktop folder).
        DropArea {
            anchors.fill: parent
            z: 0
            onDropped: (drop) => {
                var paths = win.collectDropPaths(drop)
                if (paths.length === 0)
                    return
                var action = drop.proposedAction === Qt.CopyAction ? "copy" : "move"
                drop.acceptProposedAction()
                win.handleDroppedPaths(paths, "", action)
            }
        }

        Repeater {
            model: win.items
            delegate: DesktopIconCard {
                id: card
                readonly property string itemPath: modelData.path
                readonly property var slot: win.slotFor(itemPath)
                x: win.dragPath === itemPath && win.dragMoved
                    ? win.dragX
                    : win.pad + slot[0] * win.cellW
                y: win.dragPath === itemPath && win.dragMoved
                    ? win.dragY
                    : win.pad + slot[1] * win.cellH
                z: win.dragPath === itemPath ? 30 : 1

                name: modelData.name
                path: itemPath
                fileName: modelData.fileName || ""
                iconKind: modelData.iconKind && modelData.iconKind.length > 0
                    ? modelData.iconKind : "file"
                isDir: modelData.isDir
                isRecycle: modelData.isRecycle
                selected: win.selectedPaths.indexOf(itemPath) >= 0
                renaming: win.renamePath === itemPath
                initialEditText: win.renameInitial
                dragging: win.dragPath === itemPath && win.dragMoved
                dragActive: win.dragPath.length > 0

                Behavior on x {
                    enabled: win.dragPath !== itemPath
                        && (win.dragPath.length > 0 || win.settlePath === itemPath)
                    NumberAnimation {
                        duration: App.reducedMotion ? 1 : 180
                        easing.type: Easing.OutBack
                        easing.overshoot: 1.04
                    }
                }
                Behavior on y {
                    enabled: win.dragPath !== itemPath
                        && (win.dragPath.length > 0 || win.settlePath === itemPath)
                    NumberAnimation {
                        duration: App.reducedMotion ? 1 : 180
                        easing.type: Easing.OutBack
                        easing.overshoot: 1.04
                    }
                }

                onPressedAt: (gx, gy, mods) => win.cardPressed(itemPath, gx, gy)
                onMovedTo: (gx, gy, mods) => win.cardMoved(itemPath, gx, gy)
                onReleasedAt: win.cardReleased(itemPath)
                onClicked: (ctrl, shift, onName) => win.cardClicked(itemPath, ctrl, shift, onName)
                onNameClicked: (ctrl, shift) => win.handleNameClick(itemPath)
                onDoubleClicked: (ctrl, shift) => {
                    win.lastClickPath = ""
                    Desktop.activate(itemPath)
                }
                onRightClicked: (gx, gy) => win.cardRightClicked(itemPath, gx, gy)
                onRenameCommitted: (text) => win.commitRename(text)
                onRenameCancelled: win.cancelRename()
                onDroppedPaths: (paths, action) => win.handleDroppedPaths(paths, itemPath, action)
            }
        }

        Rectangle {
            visible: win.marqueeActive
            z: 25
            x: Math.min(win.marqueePressX, win.marqueeMouseX)
            y: Math.min(win.marqueePressY, win.marqueeMouseY)
            width: Math.abs(win.marqueeMouseX - win.marqueePressX)
            height: Math.abs(win.marqueeMouseY - win.marqueePressY)
            radius: 4
            color: Expressive.withAlpha(App.accentColor, 0.14)
            border.width: 1.5
            border.color: App.accentColor
        }
    }

    // ---------------- context menu overlay ----------------
    Item {
        id: contextOverlay
        anchors.fill: parent
        z: 900
        visible: contextMenu.open || contextMenu.closing

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
            onPressed: (mouse) => {
                contextMenu.close()
                mouse.accepted = true
            }
        }

        FileMenu {
            id: contextMenu
            items: win.menuItems
            onTriggered: (id) => win.runMenuAction(id)
        }
    }

    Dialog {
        id: confirmDialog
        anchors.fill: parent
        z: 1000
        onAccepted: win.confirmAccepted()
        onCancelled: win.pendingAction = ""
    }

    Component.onCompleted: {
        if (rootItem)
            rootItem.forceActiveFocus()
    }
}
