import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "pickerWindow"
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden
    width: 920
    height: 640
    minimumWidth: 720
    minimumHeight: 480
    title: Picker.title

    property bool closingOut: false
    property bool maximized: false
    property bool maxAnimating: false
    property bool snapped: false
    property rect normalGeometry: Qt.rect(0, 0, 920, 640)
    property string pendingAction: ""
    property bool pendingDeletePermanent: false
    property var pendingDropPaths: []
    property int cardMinWidth: 124
    property int cardHeight: 142
    property int historyIndex: -1
    property int historyMenuIndex: -1
    property string renamePath: ""
    property string renameOriginal: ""
    property string renameNewName: ""
    property string lastClickPath: ""
    property double lastClickAt: 0
    property bool pendingNewFolderRename: false
    property Item draggingCard: null
    property string dragTargetLabel: ""
    property bool marqueePressed: false
    property bool marqueeActive: false
    property string marqueeMode: ""
    property real marqueePressX: 0
    property real marqueePressY: 0
    property real marqueeMouseX: 0
    property real marqueeMouseY: 0
    property real marqueeStartX: 0
    property real marqueeStartY: 0
    property real marqueeCurrentX: 0
    property real marqueeCurrentY: 0
    property var marqueeBase: []
    property int marqueeModifiers: 0
    property bool marqueeAdditive: false
    property int smudgeAnchorRow: -1
    property bool smudgeRemove: false
    property bool marqueePressOnCard: false
    property int marqueePressRow: -1
    property bool menuBackdrop: false
    property string menuPath: ""
    property var menuItems: []
    property string hoverCardPath: ""
    property string hoverCardName: ""
    property string hoverCardSize: ""
    property string hoverCardCreated: ""
    property string hoverCardModified: ""
    property real hoverCardX: 0
    property real hoverCardY: 0
    property bool hoverCardActive: false
    property string typeAheadBuffer: ""
    property double typeAheadAt: 0
    property int focusRow: -1

    readonly property bool historyView: Picker.view === "history"
    readonly property bool menuOpen: sortMenu.open || sortMenu.closing
                                 || historyMenu.open || historyMenu.closing
                                 || filterMenu.open || filterMenu.closing
                                 || contextMenu.open || contextMenu.closing
    readonly property bool shortcutsBlocked: breadcrumb.editing || menuOpen
                                             || saveNameInput.activeFocus
                                             || filterInput.activeFocus
                                             || renamePath.length > 0
                                             || confirmDialog.open
                                             || marqueePressed || marqueeActive
    readonly property bool previewAvailable: !historyView
        && (Picker.mode === "pickImage" || Picker.mode === "pickIcon"
            || Picker.mode === "openFile" || Picker.mode === "saveFile")
    readonly property bool previewShown: previewAvailable && Picker.previewVisible
    readonly property string hoverCardCreatedLabel: hoverCardName.length > 0
        ? hoverCardName : "—"
    readonly property string hoverCardModifiedLabel: "大小："
        + (hoverCardSize.length > 0 ? hoverCardSize : "—")

    function playOpen() {
        motion.stop()
        win.closingOut = false
        motion.playOpen(false)
    }

    // Called by ShellController after a picker result (accept/cancel) so the
    // window fades out before hiding instead of vanishing instantly.
    function fadeOutToHide() {
        motion.stop()
        if (App.reducedMotion) {
            surface.opacity = 1
            surface.scale = 1
            App.finishHidePicker()
            return
        }
        if (win.closingOut)
            return
        win.closingOut = true
        motion.playClose()
    }

    WindowMotion {
        id: motion
        target: surface
        openDuration: 220
        closeDuration: 150
        onCloseFinished: {
            if (win.closingOut) {
                win.closingOut = false
                App.finishHidePicker()
            }
        }
    }

    Timer {
        id: dragHintEndTimer
        interval: 120
        repeat: false
        onTriggered: App.endExternalDragHint()
    }

    Timer {
        id: focusTimer
        interval: 90
        repeat: false
        onTriggered: win.ensureGridFocus()
    }

    function ensureGridFocus() {
        if (!win.visible || win.historyView || Picker.mode === "saveFile"
                || win.renamePath.length > 0 || win.menuOpen || confirmDialog.open
                || marqueePressed || marqueeActive)
            return
        if (filterInput.activeFocus || saveNameInput.activeFocus || breadcrumb.editing)
            return
        grid.forceActiveFocus()
    }

    Timer {
        id: newFolderRenameTimer
        interval: 2500
        onTriggered: win.pendingNewFolderRename = false
    }

    Timer {
        id: marqueeScrollTimer
        interval: 30
        repeat: true
        onTriggered: {
            if (!win.marqueeActive || !win.marqueePressed) {
                stop()
                return
            }
            var edge = 34
            var maxY = Math.max(0, grid.contentHeight - grid.height)
            var ny = grid.contentY
            if (win.marqueeMouseY < edge)
                ny -= 16
            else if (win.marqueeMouseY > grid.height - edge)
                ny += 16
            ny = Math.max(0, Math.min(maxY, ny))
            if (ny !== grid.contentY) {
                grid.contentY = ny
                win.applyMarqueeSelection()
            }
        }
    }

    function selectSaveStem() {
        var name = saveNameInput.text
        var dot = name.lastIndexOf(".")
        if (dot > 0)
            saveNameInput.select(0, dot)
        else
            saveNameInput.selectAll()
    }

    onActiveChanged: {
        if (active && visible)
            focusTimer.restart()
    }

    onVisibleChanged: {
        if (visible) {
            win.pendingAction = ""
            win.historyIndex = -1
            win.historyMenuIndex = -1
            win.renamePath = ""
            win.renameOriginal = ""
            win.pendingNewFolderRename = false
            win.focusRow = -1
            win.typeAheadBuffer = ""
            win.hideCardTooltip()
            filterInput.text = Picker.filter
            saveNameInput.text = Picker.fileName
            win.playOpen()
            if (Picker.mode === "saveFile") {
                Qt.callLater(function() {
                    if (win.visible && Picker.mode === "saveFile") {
                        saveNameInput.forceActiveFocus()
                        win.selectSaveStem()
                    }
                })
            } else if (!win.historyView) {
                focusTimer.restart()
            }
        } else {
            focusTimer.stop()
            win.hideCardTooltip()
            win.cancelMarquee()
            if (win.renamePath.length > 0)
                win.cancelRename()
        }
    }

    Connections {
        target: Picker
        function onPathChanged() {
            win.hideCardTooltip()
            win.lastClickPath = ""
            win.pendingNewFolderRename = false
            win.focusRow = -1
            win.typeAheadBuffer = ""
            if (win.renamePath.length > 0)
                win.cancelRename()
        }
        function onSelectionChanged() {
            if (win.pendingNewFolderRename && Picker.selectedCount === 1
                    && !Picker.recycleView && win.renamePath.length === 0) {
                win.pendingNewFolderRename = false
                newFolderRenameTimer.stop()
                win.startRename(Picker.selectedPath)
            }
            if (Picker.selectedCount > 0 && win.renamePath.length === 0) {
                var r = Picker.selectedRow()
                if (r >= 0)
                    win.focusRow = r
            }
        }
        function onSortChanged() {
            win.hideCardTooltip()
        }
        function onModeChanged() {
            filterInput.text = Picker.filter
            saveNameInput.text = Picker.fileName
        }
        function onFilterChanged() {
            if (!filterInput.activeFocus)
                filterInput.text = Picker.filter
        }
        function onFileNameChanged() {
            if (!saveNameInput.activeFocus)
                saveNameInput.text = Picker.fileName
        }
    }

    onClosing: function(close) {
        close.accepted = false
        Picker.cancel()
    }

    // ---------------- card hover tooltip ----------------
    function hideCardTooltip() {
        fileHoverTip.stopTimer()
        hoverCardPath = ""
        hoverCardActive = false
    }

    function cardHoverEntered(path, name, sizeText, gx, gy) {
        if (win.renamePath.length > 0 || win.menuOpen || win.marqueePressed
                || win.marqueeActive || win.draggingCard !== null)
            return
        if (hoverCardPath === path) {
            hoverCardX = gx
            hoverCardY = gy
            return
        }
        hoverCardPath = path
        hoverCardName = name ? name : ""
        hoverCardSize = sizeText ? sizeText : ""
        hoverCardX = gx
        hoverCardY = gy
        hoverCardActive = false
        fileHoverTip.restartTimer()
    }

    function cardHoverMoved(path, gx, gy) {
        if (path !== hoverCardPath)
            return
        hoverCardX = gx
        hoverCardY = gy
    }

    function cardHoverExited(path) {
        if (path !== hoverCardPath)
            return
        hideCardTooltip()
    }

    // ---------------- rename / new folder / delete ----------------
    function startRename(path) {
        hideCardTooltip()
        if (Picker.recycleView || path.length === 0)
            return
        var fname = path.replace(/[\\/]+$/, "")
        var idx = Math.max(fname.lastIndexOf("\\"), fname.lastIndexOf("/"))
        if (idx >= 0)
            fname = fname.substring(idx + 1)
        win.renameOriginal = fname
        win.renameNewName = fname
        win.renamePath = path
        win.lastClickPath = ""
        Picker.setWatching(false)
    }

    function cancelRename() {
        if (win.renamePath.length === 0)
            return
        win.renamePath = ""
        win.renameOriginal = ""
        Picker.setWatching(true)
    }

    function commitRename() {
        if (win.renamePath.length === 0)
            return
        var path = win.renamePath
        var name = win.renameNewName.trim()
        if (name.length === 0 || name === win.renameOriginal) {
            win.cancelRename()
            return
        }
        if (!Picker.isValidNewName(name))
            return
        win.renamePath = ""
        win.renameOriginal = ""
        Picker.setWatching(true)
        Picker.requestRename(path, name)
    }

    function handleNameClick(path) {
        if (Picker.recycleView || win.renamePath.length > 0)
            return
        var now = Date.now()
        var delta = now - win.lastClickAt
        if (path === win.lastClickPath && delta > App.doubleClickInterval && delta <= 1500) {
            win.lastClickPath = ""
            win.startRename(path)
            return
        }
        win.lastClickPath = path
        win.lastClickAt = now
    }

    function triggerNewFolder() {
        if (Picker.recycleView || Picker.path.length === 0)
            return
        win.pendingNewFolderRename = true
        newFolderRenameTimer.restart()
        Picker.createNewFolder()
    }

    function requestDelete(permanent) {
        if (Picker.selectedCount <= 0)
            return
        var effPermanent = permanent || Picker.recycleView
        if (Picker.confirmDelete()) {
            win.pendingAction = "delete"
            win.pendingDeletePermanent = effPermanent
            confirmDialog.hasCancel = true
            confirmDialog.show(effPermanent ? "永久删除" : "删除到回收站",
                effPermanent
                    ? "将永久删除选中的 " + Picker.selectedCount + " 个项目，此操作不可恢复。"
                    : "将把选中的 " + Picker.selectedCount + " 个项目移入回收站。",
                effPermanent ? "永久删除" : "删除", "取消")
        } else {
            Picker.deleteSelection(effPermanent)
        }
    }

    function confirmAccepted() {
        var action = win.pendingAction
        win.pendingAction = ""
        if (action === "delete")
            Picker.deleteSelection(win.pendingDeletePermanent)
        else if (action === "dropRecycle") {
            Picker.dropPaths(win.pendingDropPaths, "shell:RecycleBinFolder", "move")
            win.pendingDropPaths = []
        }
    }

    function runMenuAction(action, path) {
        if (action === "delete")
            return win.requestDelete(false)
        if (action === "deletePermanent")
            return win.requestDelete(true)
        if (action === "rename") {
            win.startRename(path.length > 0 ? path : Picker.selectedPath)
            return
        }
        if (action === "newFolder") {
            win.triggerNewFolder()
            return
        }
        Picker.invokeContextMenu(action, path)
    }

    function showContextMenu(path, backdrop, x, y) {
        sortMenu.close()
        filterMenu.close()
        hideCardTooltip()
        win.menuPath = path
        win.menuBackdrop = backdrop
        win.menuItems = Picker.contextMenuItems(path, backdrop)
        contextMenu.show(x, y)
    }

    function openSelectionMenuFromKeyboard() {
        var p = grid.mapToItem(surface, grid.width / 2, Math.min(grid.height - 40, 120))
        if (Picker.selectedCount > 0 && Picker.selectedPath.length > 0)
            win.showContextMenu(Picker.selectedPath, false, p.x, p.y)
        else
            win.showContextMenu("", true, p.x, p.y)
    }

    // ---------------- drag / drop ----------------
    function currentFolderLabel() {
        if (Picker.recycleView)
            return "回收站"
        if (Picker.breadcrumb && Picker.breadcrumb.length > 0)
            return Picker.breadcrumb[Picker.breadcrumb.length - 1].name
        return "当前目录"
    }

    function externalActionName(proposed) {
        if (proposed === Qt.CopyAction)
            return "copy"
        if (proposed === Qt.LinkAction)
            return "link"
        return "move"
    }

    function dragHintTarget(label, proposed) {
        App.updateExternalDragHint(label || "", externalActionName(proposed))
        dragHintEndTimer.restart()
    }

    function dragHintRecycle() {
        App.updateExternalDragHint("", "delete")
        dragHintEndTimer.restart()
    }

    function dragHintExited() {
        dragHintEndTimer.restart()
    }

    function dragHintEnded() {
        dragHintEndTimer.stop()
        App.endExternalDragHint()
    }

    function handleDroppedPaths(paths, targetPath, recycleTarget, action) {
        if (!paths || paths.length === 0)
            return
        var isRecycle = recycleTarget
            || String(targetPath).toLowerCase() === "shell:recyclebinfolder"
        if (isRecycle) {
            Picker.dropPaths(paths, "shell:RecycleBinFolder", "move")
            return
        }
        Picker.dropPaths(paths, targetPath,
                         action === "copy" || action === "link" ? action : "move")
    }

    function acceptDrop(drop, targetPath, recycleTarget) {
        win.dragHintEnded()
        var paths = []
        if (drop.source && drop.source.dragPaths && drop.source.dragPaths.length > 0) {
            paths = drop.source.dragPaths
        } else if (drop.hasUrls) {
            for (var i = 0; i < drop.urls.length; ++i) {
                var p = Picker.localPathFromUrl(String(drop.urls[i]))
                if (p.length > 0 && paths.indexOf(p) < 0)
                    paths.push(p)
            }
        }
        if (paths.length === 0)
            return
        var action = "move"
        if (drop.proposedAction === Qt.CopyAction)
            action = "copy"
        else if (drop.proposedAction === Qt.LinkAction)
            action = "link"
        drop.acceptProposedAction()
        win.handleDroppedPaths(paths, targetPath, recycleTarget, action)
    }

    // ---------------- marquee / Ctrl+drag smudge selection ----------------
    function copyPathList(list) {
        var out = []
        if (!list)
            return out
        for (var i = 0; i < list.length; ++i)
            out.push(String(list[i]))
        return out
    }

    function nearestRowAt(viewX, viewY) {
        if (grid.count <= 0 || grid.cellWidth <= 0 || grid.cellHeight <= 0)
            return -1
        var px = viewX + grid.contentX
        var py = viewY + grid.contentY
        var col = Math.floor(px / grid.cellWidth)
        var row = Math.floor(py / grid.cellHeight)
        if (col < 0)
            col = 0
        if (col >= grid.cols)
            col = grid.cols - 1
        if (row < 0)
            row = 0
        var idx = row * grid.cols + col
        if (idx >= grid.count)
            idx = grid.count - 1
        return idx < 0 ? 0 : idx
    }

    function rowsIntersectingMarquee(sx, sy, cx, cy) {
        var rows = []
        if (grid.count <= 0 || grid.cellWidth <= 0 || grid.cellHeight <= 0)
            return rows
        var x1 = Math.min(sx, cx)
        var x2 = Math.max(sx, cx)
        var y1 = Math.min(sy, cy)
        var y2 = Math.max(sy, cy)
        var cw = grid.cellWidth
        var ch = grid.cellHeight
        for (var i = 0; i < grid.count; ++i) {
            if (!Picker.rowSelectable(i))
                continue
            var col = i % grid.cols
            var row = Math.floor(i / grid.cols)
            var rx = col * cw + 6
            var ry = row * ch + 6
            var rw = cw - 12
            var rh = win.cardHeight
            if (rx < x2 && rx + rw > x1 && ry < y2 && ry + rh > y1)
                rows.push(i)
        }
        return rows
    }

    function beginMarqueePress(mouse) {
        win.marqueePressed = true
        win.marqueeActive = false
        win.marqueeMode = ""
        win.marqueePressRow = win.rowIndexAt(mouse.x, mouse.y)
        win.marqueePressOnCard = win.marqueePressRow >= 0
        win.marqueePressX = mouse.x
        win.marqueePressY = mouse.y
        win.marqueeMouseX = mouse.x
        win.marqueeMouseY = mouse.y
        win.marqueeStartX = mouse.x + grid.contentX
        win.marqueeStartY = mouse.y + grid.contentY
        win.marqueeCurrentX = win.marqueeStartX
        win.marqueeCurrentY = win.marqueeStartY
        win.marqueeBase = win.copyPathList(Picker.selectedPaths())
        win.marqueeModifiers = mouse.modifiers
        win.marqueeAdditive = (mouse.modifiers & Qt.ShiftModifier) !== 0
        win.smudgeAnchorRow = -1
        win.smudgeRemove = false
        marqueeScrollTimer.stop()
    }

    function updateMarquee(mouse) {
        if (!win.marqueePressed)
            return
        win.marqueeMouseX = mouse.x
        win.marqueeMouseY = mouse.y
        if (!win.marqueeActive) {
            if (Math.abs(mouse.x - win.marqueePressX) <= 4
                    && Math.abs(mouse.y - win.marqueePressY) <= 4)
                return
            if ((win.marqueeModifiers & Qt.ControlModifier) !== 0 && Picker.multi) {
                if (grid.count <= 0)
                    return
                win.marqueeMode = "smudge"
                var anchor = win.nearestRowAt(win.marqueePressX, win.marqueePressY)
                win.smudgeAnchorRow = anchor
                var anchorPath = anchor >= 0 ? Picker.rowPath(anchor) : ""
                win.smudgeRemove = anchorPath.length > 0
                        && win.marqueeBase.indexOf(anchorPath) >= 0
            } else {
                win.marqueeMode = "rect"
            }
            win.marqueeActive = true
        }
        win.updateMarqueeAutoScroll()
        win.applyMarqueeSelection()
    }

    function updateMarqueeAutoScroll() {
        if (!win.marqueeActive) {
            marqueeScrollTimer.stop()
            return
        }
        var edge = 34
        var near = win.marqueeMouseY < edge || win.marqueeMouseY > grid.height - edge
        if (near && grid.contentHeight > grid.height + 1)
            marqueeScrollTimer.restart()
        else
            marqueeScrollTimer.stop()
    }

    function applyMarqueeSelection() {
        if (!win.marqueeActive)
            return
        var curX = win.marqueeMouseX + grid.contentX
        var curY = win.marqueeMouseY + grid.contentY
        win.marqueeCurrentX = curX
        win.marqueeCurrentY = curY
        var result = []
        var seen = {}
        if (win.marqueeMode === "smudge") {
            var idx = win.nearestRowAt(win.marqueeMouseX, win.marqueeMouseY)
            if (idx < 0 || win.smudgeAnchorRow < 0)
                return
            var lo = Math.min(win.smudgeAnchorRow, idx)
            var hi = Math.max(win.smudgeAnchorRow, idx)
            var rangePaths = {}
            for (var r = lo; r <= hi; ++r) {
                if (!Picker.rowSelectable(r))
                    continue
                var rp = Picker.rowPath(r)
                if (rp.length > 0)
                    rangePaths[rp] = true
            }
            if (win.smudgeRemove) {
                for (var i = 0; i < win.marqueeBase.length; ++i) {
                    var bp = win.marqueeBase[i]
                    if (!rangePaths[bp] && !seen[bp]) {
                        seen[bp] = true
                        result.push(bp)
                    }
                }
            } else {
                for (var j = 0; j < win.marqueeBase.length; ++j) {
                    var basePath = win.marqueeBase[j]
                    if (!seen[basePath]) {
                        seen[basePath] = true
                        result.push(basePath)
                    }
                }
                for (var rr = lo; rr <= hi; ++rr) {
                    if (!Picker.rowSelectable(rr))
                        continue
                    var addPath = Picker.rowPath(rr)
                    if (addPath.length > 0 && !seen[addPath]) {
                        seen[addPath] = true
                        result.push(addPath)
                    }
                }
            }
        } else {
            var hits = win.rowsIntersectingMarquee(win.marqueeStartX, win.marqueeStartY,
                                                   curX, curY)
            if (win.marqueeAdditive && Picker.multi) {
                for (var b = 0; b < win.marqueeBase.length; ++b) {
                    var p = win.marqueeBase[b]
                    if (!seen[p]) {
                        seen[p] = true
                        result.push(p)
                    }
                }
            }
            for (var h = 0; h < hits.length; ++h) {
                var hp = Picker.rowPath(hits[h])
                if (hp.length > 0 && !seen[hp]) {
                    seen[hp] = true
                    result.push(hp)
                }
            }
        }
        if (!Picker.multi) {
            if (result.length > 0)
                result = [result[result.length - 1]]
            else
                result = win.marqueeAdditive ? win.marqueeBase : []
        }
        Picker.setSelectedPaths(result)
    }

    function endMarquee() {
        if (!win.marqueePressed)
            return
        var wasActive = win.marqueeActive
        win.marqueePressed = false
        win.marqueeActive = false
        win.marqueeMode = ""
        marqueeScrollTimer.stop()
        if (!wasActive) {
            if (win.marqueePressOnCard && win.marqueePressRow >= 0) {
                Picker.selectRow(win.marqueePressRow, true, false)
            } else {
                Picker.clearSelection()
                win.lastClickPath = ""
            }
        }
        win.marqueePressOnCard = false
        win.marqueePressRow = -1
        grid.forceActiveFocus()
    }

    function cancelMarquee() {
        if (!win.marqueePressed && !win.marqueeActive)
            return
        win.marqueePressed = false
        win.marqueeActive = false
        win.marqueeMode = ""
        win.marqueePressOnCard = false
        win.marqueePressRow = -1
        marqueeScrollTimer.stop()
        Picker.setSelectedPaths(win.marqueeBase)
    }

    // ---------------- keyboard navigation ----------------
    function selectableRowAtOrAfter(start, step) {
        var row = start
        while (row >= 0 && row < grid.count) {
            if (Picker.rowSelectable(row))
                return row
            row += step
        }
        return -1
    }

    function moveGridSelection(delta, extend, toggle) {
        if (grid.count <= 0)
            return
        var cur = win.focusRow
        if (cur < 0 || cur >= grid.count)
            cur = Picker.selectedRow()
        var row = -1
        if (cur < 0) {
            // No focus/selection yet: first arrow press selects the first
            // selectable item instead of offsetting from a virtual -1.
            row = win.selectableRowAtOrAfter(delta > 0 ? 0 : grid.count - 1,
                                             delta > 0 ? 1 : -1)
        } else {
            var step = delta > 0 ? 1 : -1
            row = win.selectableRowAtOrAfter(cur + delta, step)
        }
        if (row < 0)
            return
        Picker.selectRow(row, toggle, extend)
        win.focusRow = row
        grid.currentIndex = row
        grid.positionViewAtIndex(row, GridView.Contain)
        grid.forceActiveFocus()
    }

    function gridStepRows() {
        var ch = grid.cellHeight > 0 ? grid.cellHeight : 154
        return Math.max(1, Math.floor(grid.height / ch))
    }

    function jumpGridSelection(targetRow, extend) {
        if (grid.count <= 0)
            return
        var row = targetRow
        if (row >= grid.count)
            row = grid.count - 1
        if (row < 0)
            row = 0
        var cur = win.focusRow >= 0 ? win.focusRow : Picker.selectedRow()
        var step = row < cur ? -1 : 1
        var found = win.selectableRowAtOrAfter(row, step)
        if (found < 0)
            found = win.selectableRowAtOrAfter(row, -step)
        if (found < 0)
            return
        Picker.selectRow(found, false, extend)
        win.focusRow = found
        grid.currentIndex = found
        grid.positionViewAtIndex(found, GridView.Contain)
        grid.forceActiveFocus()
    }

    function typeAhead(text) {
        var now = Date.now()
        if (now - win.typeAheadAt > 800)
            win.typeAheadBuffer = ""
        win.typeAheadAt = now
        win.typeAheadBuffer += text.toLowerCase()
        var n = grid.count
        if (n <= 0)
            return
        var start = (win.focusRow >= 0 ? win.focusRow : Picker.selectedRow()) + 1
        if (start < 0)
            start = 0
        for (var k = 0; k < n; ++k) {
            var r = (start + k) % n
            if (!Picker.rowSelectable(r))
                continue
            if (Picker.rowName(r).toLowerCase().indexOf(win.typeAheadBuffer) === 0) {
                Picker.selectRow(r, false, false)
                win.focusRow = r
                grid.currentIndex = r
                grid.positionViewAtIndex(r, GridView.Contain)
                return
            }
        }
    }

    function handleGridKey(event) {
        var ctrl = (event.modifiers & Qt.ControlModifier) !== 0
        var shift = (event.modifiers & Qt.ShiftModifier) !== 0
        var cols = grid.cols
        switch (event.key) {
        case Qt.Key_Left:
            win.moveGridSelection(-1, shift, ctrl)
            event.accepted = true
            return
        case Qt.Key_Right:
            win.moveGridSelection(1, shift, ctrl)
            event.accepted = true
            return
        case Qt.Key_Up:
            win.moveGridSelection(-cols, shift, ctrl)
            event.accepted = true
            return
        case Qt.Key_Down:
            win.moveGridSelection(cols, shift, ctrl)
            event.accepted = true
            return
        case Qt.Key_Home:
            win.jumpGridSelection(shift ? win.focusRow : 0, shift)
            event.accepted = true
            return
        case Qt.Key_End:
            win.jumpGridSelection(grid.count - 1, shift)
            event.accepted = true
            return
        case Qt.Key_PageUp:
            win.moveGridSelection(-cols * win.gridStepRows(), shift, ctrl)
            event.accepted = true
            return
        case Qt.Key_PageDown:
            win.moveGridSelection(cols * win.gridStepRows(), shift, ctrl)
            event.accepted = true
            return
        case Qt.Key_Space:
            if (win.previewAvailable) {
                Picker.setPreviewVisible(!Picker.previewVisible)
                event.accepted = true
                return
            }
            break
        case Qt.Key_Menu:
            win.openSelectionMenuFromKeyboard()
            event.accepted = true
            return
        case Qt.Key_F2:
            if (Picker.selectedCount === 1 && !Picker.recycleView) {
                win.startRename(Picker.selectedPath)
                event.accepted = true
                return
            }
            break
        }
        if (!ctrl && !(event.modifiers & Qt.AltModifier)
                && !(event.modifiers & Qt.MetaModifier)
                && event.text.length === 1 && event.text.charCodeAt(0) >= 32) {
            win.typeAhead(event.text)
            event.accepted = true
        }
    }

    function sortLabel(key) {
        switch (key) {
        case "type": return "类型"
        case "size": return "大小"
        case "modified": return "修改时间"
        case "created": return "创建时间"
        default: return "名称"
        }
    }

    function buildSortItems() {
        return [
            { id: "name", label: "名称", checked: Picker.sortKey === "name" },
            { id: "type", label: "类型", checked: Picker.sortKey === "type" },
            { id: "size", label: "大小", checked: Picker.sortKey === "size" },
            { id: "modified", label: "修改时间", checked: Picker.sortKey === "modified" },
            { id: "created", label: "创建时间", checked: Picker.sortKey === "created" },
            { id: "", separator: true },
            { id: "asc", label: "升序", checked: !Picker.sortDescending },
            { id: "desc", label: "降序", checked: Picker.sortDescending }
        ]
    }

    function toggleSortMenu() {
        if (sortMenu.open) {
            sortMenu.close()
            return
        }
        var p = sortButton.mapToItem(surface, 0, sortButton.height + 6)
        sortMenu.show(p.x, p.y)
    }

    function runSortAction(id) {
        if (id === "asc")
            Picker.setSortDescending(false)
        else if (id === "desc")
            Picker.setSortDescending(true)
        else if (id.length > 0)
            Picker.setSortKey(id)
    }

    function buildFilterItems() {
        var presets = Picker.filterPresets
        var out = []
        for (var i = 0; i < presets.length; ++i)
            out.push({ id: String(i), label: presets[i].label })
        return out
    }

    function toggleFilterMenu() {
        if (filterMenu.open) {
            filterMenu.close()
            return
        }
        var items = buildFilterItems()
        var h = items.length * 36 + 20
        var p = filterBox.mapToItem(surface, 0, 0)
        filterMenu.menuWidth = 340
        filterMenu.show(p.x, Math.max(8, p.y - h))
    }

    function applyFilterPreset(index) {
        var presets = Picker.filterPresets
        if (index < 0 || index >= presets.length)
            return
        var value = presets[index].value
        filterInput.text = value
        Picker.setFilter(value)
    }

    function rowIndexAt(x, y) {
        var cw = grid.cellWidth
        var ch = grid.cellHeight
        if (cw <= 0 || ch <= 0)
            return -1
        var px = x + grid.contentX
        var py = y + grid.contentY
        var col = Math.floor(px / cw)
        var row = Math.floor(py / ch)
        if (col < 0 || col >= grid.cols || row < 0)
            return -1
        var idx = row * grid.cols + col
        return idx < grid.count ? idx : -1
    }

    function cancelMaxAnimation() {
        App.cancelWindowGeometryAnimation(win)
        maxAnim.stop()
        win.maxAnimating = false
        surface.scale = 1
        surface.opacity = 1
    }

    function animateGeometryTo(target, settleKind) {
        win.maxAnimating = true
        App.animateWindowGeometry(win, target.x, target.y, target.width, target.height,
                                  App.reducedMotion ? 1 : 120)
        if (App.reducedMotion) {
            maxAnim.stop()
            surface.scale = 1
            surface.opacity = 1
            return
        }
        maxAnim.stop()
        surface.scale = settleKind === "maximize" ? 0.97 : 1.03
        surface.opacity = 0.9
        maxAnim.start()
    }

    function applySnapGeometry(target) {
        if (!win.snapped && !win.maximized)
            win.normalGeometry = Qt.rect(win.x, win.y, win.width, win.height)
        win.maximized = false
        win.snapped = true
        animateGeometryTo(target, "restore")
    }

    function snapWindow(direction) {
        if (direction === "left" || direction === "right") {
            const avail = App.screenAvailableGeometry(win.x + win.width / 2,
                                                      win.y + win.height / 2)
            const w = Math.max(win.minimumWidth, Math.floor(avail.width / 2))
            const h = Math.max(win.minimumHeight, avail.height)
            const target = Qt.rect(direction === "left" ? avail.x : avail.x + avail.width - w,
                                   avail.y, w, h)
            win.applySnapGeometry(target)
        } else if (direction === "up") {
            if (!win.maximized)
                win.toggleMaximize()
        } else if (direction === "down") {
            if (win.maximized || win.snapped) {
                const target = win.normalGeometry
                win.maximized = false
                win.snapped = false
                animateGeometryTo(target, "restore")
            }
        }
    }

    function toggleMaximize() {
        const oldRect = Qt.rect(win.x, win.y, win.width, win.height)
        if (!win.maximized) {
            const target = App.screenAvailableGeometry(oldRect.x + oldRect.width / 2,
                                                       oldRect.y + oldRect.height / 2)
            if (!win.snapped)
                win.normalGeometry = oldRect
            win.maximized = true
            win.snapped = false
            animateGeometryTo(target, "maximize")
        } else {
            const target = win.normalGeometry
            win.maximized = false
            win.snapped = false
            animateGeometryTo(target, "restore")
        }
    }

    Connections {
        target: App
        function onWindowGeometryAnimationFinished(targetWindow) {
            if (targetWindow === win)
                win.maxAnimating = false
        }
    }

    ParallelAnimation {
        id: maxAnim
        NumberAnimation {
            target: surface
            property: "scale"
            to: 1
            duration: 90
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: surface
            property: "opacity"
            to: 1
            duration: 90
            easing.type: Easing.OutCubic
        }
    }

    Rectangle {
        id: surface
        anchors.fill: parent
        focus: true
        Keys.onPressed: (event) => {
            if (!win.shortcutsBlocked && !win.historyView)
                win.handleGridKey(event)
        }
        radius: win.maximized ? 0 : Expressive.shapeXl
        Behavior on radius {
            enabled: !App.reducedMotion
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }
        color: Expressive.surface
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
        clip: true
        opacity: 0
        scale: 1
        transformOrigin: Item.Center

        // ---------------- title bar ----------------
        Rectangle {
            id: titleBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 44
            color: "transparent"

            WindowSnapDrag {
                anchors.fill: parent
                targetWindow: win
            }

            Row {
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.right: closeButton.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                FileGlyph {
                    width: 20
                    height: 20
                    anchors.verticalCenter: parent.verticalCenter
                    kind: "tender"
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 30
                    text: Picker.title
                    elide: Text.ElideRight
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                    font.weight: 500
                }
            }

            Rectangle {
                id: closeButton
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: 36
                height: 32
                radius: Expressive.shapeFull
                color: closeMouse.containsMouse ? Expressive.error : "transparent"
                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Text {
                    anchors.centerIn: parent
                    text: "✕"
                    color: closeMouse.containsMouse ? Expressive.contentError : Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 14
                }
                MouseArea {
                    id: closeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: Picker.cancel()
                }
            }
        }

        // ---------------- toolbar ----------------
        Item {
            id: toolbar
            visible: !win.historyView
            anchors.top: titleBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 52

            Row {
                id: navRow
                anchors.left: parent.left
                anchors.leftMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                NavButton {
                    glyph: "‹"
                    enabled: Picker.canBack
                    onClicked: Picker.back()
                }
                NavButton {
                    glyph: "›"
                    enabled: Picker.canForward
                    onClicked: Picker.forward()
                }
                NavButton {
                    glyph: "↑"
                    enabled: Picker.canUp
                    onClicked: Picker.up()
                }
            }

            Row {
                id: rightRow
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                PreviewToggleButton {
                    id: previewButton
                    visible: win.previewAvailable
                    checked: Picker.previewVisible
                    onToggled: Picker.setPreviewVisible(!Picker.previewVisible)
                }

                Rectangle {
                    id: sortButton
                    width: sortButtonRow.implicitWidth + 28
                    height: 36
                    radius: Expressive.shapeFull
                    color: sortButtonMouse.containsMouse || sortMenu.open
                        ? Expressive.surfaceContainerHigh
                        : Expressive.surfaceContainerLow
                    Behavior on color {
                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                    }
                    Row {
                        id: sortButtonRow
                        anchors.centerIn: parent
                        spacing: 6
                        Text {
                            text: "排序 · " + win.sortLabel(Picker.sortKey)
                                + (Picker.sortDescending ? " ▼" : " ▲")
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            font.weight: 500
                        }
                        Text {
                            text: "▾"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                        }
                    }
                    MouseArea {
                        id: sortButtonMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: win.toggleSortMenu()
                    }
                }

                NavButton {
                    id: refreshButton
                    glyph: "⟳"
                    onClicked: Picker.refresh()
                }
            }

            FileBreadcrumb {
                id: breadcrumb
                anchors.left: navRow.right
                anchors.leftMargin: 8
                anchors.right: rightRow.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                height: 38
                segments: Picker.breadcrumb
                path: Picker.recycleView ? "shell:RecycleBinFolder" : Picker.path
                onNavigateRequested: (target) => Picker.navigate(target)
                onPathsDropped: (paths, target, action) => {
                    var isRecycle = String(target).toLowerCase() === "shell:recyclebinfolder"
                    if (!win.recycleView || isRecycle)
                        win.handleDroppedPaths(paths, target, isRecycle, action)
                }
                onDragTargetEntered: (name) => { win.dragTargetLabel = name }
                onDragTargetMoved: (name, proposed) => {
                    if (win.recycleView && name === "回收站")
                        win.dragHintRecycle()
                    else
                        win.dragHintTarget(name, proposed)
                }
                onDragTargetExited: (name) => {
                    if (win.dragTargetLabel === name)
                        win.dragTargetLabel = ""
                    win.dragHintExited()
                }
            }
        }

        // ---------------- body ----------------
        Item {
            id: body
            visible: !win.historyView
            anchors.top: toolbar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: footer.top

            Rectangle {
                id: sidebar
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

                        Repeater {
                            model: Picker.quickAccess
                            delegate: FileSideRow {
                                host: win
                                dropEnabled: true
                                width: sideColumn.width
                                rowData: modelData
                                current: modelData && modelData.path === Picker.path
                                onActivated: {
                                    if (modelData)
                                        Picker.navigate(modelData.path)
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
                            model: Picker.frequent
                            delegate: FileSideRow {
                                host: win
                                dropEnabled: true
                                width: sideColumn.width
                                rowData: modelData
                                current: modelData && modelData.path === Picker.path
                                onActivated: {
                                    if (modelData)
                                        Picker.navigate(modelData.path)
                                }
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
                            model: Picker.locations
                            delegate: FileSideRow {
                                host: win
                                dropEnabled: true
                                width: sideColumn.width
                                rowData: modelData
                                current: modelData && modelData.path === Picker.path
                                onActivated: {
                                    if (modelData)
                                        Picker.navigate(modelData.path)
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

            Rectangle {
                id: divider
                width: 1
                anchors.left: sidebar.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
            }

            // Preview panel for image/icon/openFile/saveFile pickers.
            PreviewSidebar {
                id: previewSidebar
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                shown: win.previewShown
                preview: Picker.preview
                mode: Picker.mode
            }

            Item {
                id: mainArea
                anchors.left: divider.right
                anchors.right: previewSidebar.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom

                Item {
                    id: gridHost
                    anchors.fill: parent
                    anchors.margins: 12

                    // Blank-area drop target (current directory). Sits under the
                    // GridView so folder-card drop areas take priority.
                    DropArea {
                        anchors.fill: parent
                        onEntered: (drag) => {
                            win.dragTargetLabel = win.currentFolderLabel()
                            if (Picker.recycleView)
                                win.dragHintRecycle()
                            else
                                win.dragHintTarget(win.dragTargetLabel, drag.proposedAction)
                        }
                        onPositionChanged: (drag) => {
                            if (Picker.recycleView)
                                win.dragHintRecycle()
                            else
                                win.dragHintTarget(win.currentFolderLabel(), drag.proposedAction)
                        }
                        onExited: {
                            if (win.dragTargetLabel === win.currentFolderLabel())
                                win.dragTargetLabel = ""
                            win.dragHintExited()
                        }
                        onDropped: (drop) => win.acceptDrop(drop, Picker.path, Picker.recycleView)
                    }

                    GridView {
                        id: grid
                        anchors.fill: parent
                        clip: true
                        model: Picker.model
                        activeFocusOnTab: true
                        readonly property int cols: Math.max(1,
                            Math.floor((width + 12) / (win.cardMinWidth + 12)))
                        cellWidth: Math.floor(width / cols)
                        cellHeight: win.cardHeight + 12
                        boundsBehavior: Flickable.StopAtBounds
                        cacheBuffer: 300
                        onCountChanged: {
                            win.hideCardTooltip()
                            if (win.focusRow >= grid.count)
                                win.focusRow = grid.count - 1
                        }
                        onContentYChanged: win.hideCardTooltip()
                        Keys.onPressed: (event) => win.handleGridKey(event)

                        delegate: Item {
                            id: cardSlot
                            required property string name
                            required property string path
                            required property bool isDir
                            required property string iconKind
                            required property string iconFile
                            required property string iconKey
                            required property string extension
                            required property string createdText
                            required property string modifiedText
                            required property string sizeText
                            required property bool selected
                            required property bool hidden
                            required property bool cut
                            required property string deletedText
                            required property int index
                            width: grid.cellWidth
                            height: grid.cellHeight

                            FileCard {
                                id: card
                                x: 6
                                y: 6
                                width: parent.width - 12
                                height: win.cardHeight
                                name: cardSlot.name
                                path: cardSlot.path
                                iconKind: cardSlot.iconKind.length > 0 ? cardSlot.iconKind : "file"
                                iconFile: cardSlot.iconFile
                                iconKey: cardSlot.iconKey
                                isLnk: String(cardSlot.extension || "").toLowerCase() === "lnk"
                                       || String(cardSlot.path || "").toLowerCase().endsWith(".lnk")
                                selected: cardSlot.selected
                                hidden: cardSlot.hidden
                                cut: cardSlot.cut
                                showDeleted: false
                                deletedText: cardSlot.deletedText
                                renaming: win.renamePath === cardSlot.path
                                dragEnabled: win.renamePath.length === 0 && !win.marqueeActive
                                             && !win.marqueePressed && !Picker.recycleView
                                dragPaths: cardSlot.selected ? Picker.selectedPaths()
                                                             : [cardSlot.path]
                                onHoverEntered: (gx, gy) => win.cardHoverEntered(
                                    cardSlot.path, cardSlot.name, cardSlot.sizeText, gx, gy)
                                onHoverMoved: (gx, gy) => win.cardHoverMoved(cardSlot.path, gx, gy)
                                onHoverExited: win.cardHoverExited(cardSlot.path)
                                onDragStarting: {
                                    win.hideCardTooltip()
                                    win.draggingCard = card
                                    win.dragTargetLabel = ""
                                }
                                onDragRequested: {
                                    var dragPathsCopy = card.dragPaths
                                    var dragAction = App.dragActionModifier()
                                    Qt.callLater(function() {
                                        if (card.dragging && dragPathsCopy
                                                && dragPathsCopy.length > 0)
                                            App.startFileDrag(win, dragPathsCopy, dragAction)
                                        if (win.draggingCard === card) {
                                            win.draggingCard = null
                                            win.dragTargetLabel = ""
                                        }
                                        card.dragging = false
                                        card.dragged = true
                                    })
                                }
                                onDraggingChanged: {
                                    if (!card.dragging && win.draggingCard === card) {
                                        win.draggingCard = null
                                        win.dragTargetLabel = ""
                                    }
                                }
                                onClicked: (ctrl, shift, onName) => {
                                    win.hideCardTooltip()
                                    if (Picker.mode === "saveFile" && saveNameInput.activeFocus)
                                        saveNameInput.focus = false
                                    Picker.selectRow(cardSlot.index, ctrl, shift)
                                    win.focusRow = cardSlot.index
                                    grid.currentIndex = cardSlot.index
                                    grid.forceActiveFocus()
                                }
                                onNameClicked: (ctrl, shift) => {
                                    win.handleNameClick(cardSlot.path)
                                }
                                onDoubleClicked: (ctrl, shift) => {
                                    win.hideCardTooltip()
                                    win.lastClickPath = ""
                                    Picker.selectRow(cardSlot.index, false, false)
                                    win.focusRow = cardSlot.index
                                    Picker.activateRow(cardSlot.index)
                                }
                            }

                            // Folder card as a drop target.
                            Rectangle {
                                z: 8
                                x: 6
                                y: 6
                                width: parent.width - 12
                                height: win.cardHeight
                                radius: Expressive.shapeLgInc
                                color: "transparent"
                                border.width: 2
                                border.color: App.accentColor
                                visible: cardDrop.containsDrag
                            }
                            DropArea {
                                id: cardDrop
                                z: 9
                                anchors.fill: parent
                                enabled: cardSlot.isDir && !Picker.recycleView
                                    && win.renamePath.length === 0
                                onEntered: (drag) => {
                                    win.dragTargetLabel = cardSlot.name
                                    win.dragHintTarget(cardSlot.name, drag.proposedAction)
                                }
                                onPositionChanged: (drag) => win.dragHintTarget(
                                    cardSlot.name, drag.proposedAction)
                                onExited: {
                                    if (win.dragTargetLabel === cardSlot.name)
                                        win.dragTargetLabel = ""
                                    win.dragHintExited()
                                }
                                onDropped: (drop) => win.acceptDrop(drop, cardSlot.path, false)
                            }

                            // Inline rename editor (F2 / slow double-click / new folder).
                            Rectangle {
                                id: renameBox
                                visible: win.renamePath === cardSlot.path
                                z: 20
                                x: 10
                                y: 6 + win.cardHeight - 50
                                width: cardSlot.width - 20
                                height: 36
                                radius: Expressive.shapeSm
                                color: Expressive.surfaceContainerHigh
                                border.width: 1.5
                                border.color: App.accentColor
                                onVisibleChanged: {
                                    if (visible) {
                                        Qt.callLater(function() {
                                            if (win.renamePath === cardSlot.path) {
                                                renameInput.text = win.renameNewName
                                                renameInput.forceActiveFocus()
                                                var dot = win.renameNewName.lastIndexOf(".")
                                                renameInput.select(0, dot > 0 ? dot
                                                                    : win.renameNewName.length)
                                            }
                                        })
                                    }
                                }
                                TextInput {
                                    id: renameInput
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    horizontalAlignment: TextInput.AlignHCenter
                                    verticalAlignment: TextInput.AlignVCenter
                                    color: Expressive.content
                                    selectionColor: App.accentColor
                                    selectedTextColor: Expressive.content
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.bodyMedium.size
                                    clip: true
                                    selectByMouse: true
                                    onTextEdited: win.renameNewName = text
                                    Keys.onReturnPressed: win.commitRename()
                                    Keys.onEnterPressed: win.commitRename()
                                    Keys.onEscapePressed: win.cancelRename()
                                    onActiveFocusChanged: {
                                        if (!activeFocus && win.renamePath === cardSlot.path)
                                            win.commitRename()
                                    }
                                }
                            }
                        }
                    }

                    // Right click: on a card selects + opens its menu, on blank opens the backdrop menu.
                    // Left drag on blank: marquee (Shift = additive); Ctrl+drag = smudge paint
                    // selection when multi-select is active; plain left click clears selection.
                    MouseArea {
                        id: gridRightClick
                        z: 5
                        anchors.fill: parent
                        hoverEnabled: false
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onPressed: (mouse) => {
                            win.hideCardTooltip()
                            var idx = win.rowIndexAt(mouse.x, mouse.y)
                            if (mouse.button === Qt.LeftButton) {
                                if ((mouse.modifiers & Qt.ControlModifier) !== 0) {
                                    if (win.renamePath.length > 0)
                                        win.commitRename()
                                    win.beginMarqueePress(mouse)
                                    mouse.accepted = true
                                    return
                                }
                                if (idx >= 0) {
                                    mouse.accepted = false
                                    return
                                }
                                if (win.renamePath.length > 0)
                                    win.commitRename()
                                win.beginMarqueePress(mouse)
                                mouse.accepted = true
                                return
                            }
                            if (mouse.button !== Qt.RightButton)
                                return
                            var p = mapToItem(surface, mouse.x, mouse.y)
                            if (idx >= 0) {
                                var clickPath = Picker.rowPath(idx)
                                var already = win.copyPathList(Picker.selectedPaths())
                                        .indexOf(clickPath) >= 0
                                if (!already) {
                                    Picker.selectRow(idx, false, false)
                                    win.focusRow = idx
                                    grid.currentIndex = idx
                                }
                                win.showContextMenu(clickPath, false, p.x, p.y)
                            } else {
                                if (win.renamePath.length > 0)
                                    win.commitRename()
                                Picker.clearSelection()
                                win.showContextMenu("", true, p.x, p.y)
                            }
                            mouse.accepted = true
                        }
                        onPositionChanged: (mouse) => {
                            if (win.marqueePressed)
                                win.updateMarquee(mouse)
                        }
                        onReleased: (mouse) => {
                            if (mouse.button === Qt.LeftButton && win.marqueePressed)
                                win.endMarquee()
                        }
                        onCanceled: win.cancelMarquee()
                    }

                    Item {
                        id: marqueeLayer
                        z: 7
                        anchors.fill: parent
                        clip: true
                        visible: win.marqueeActive && win.marqueeMode === "rect"

                        Rectangle {
                            x: Math.min(win.marqueeStartX, win.marqueeCurrentX) - grid.contentX
                            y: Math.min(win.marqueeStartY, win.marqueeCurrentY) - grid.contentY
                            width: Math.abs(win.marqueeCurrentX - win.marqueeStartX)
                            height: Math.abs(win.marqueeCurrentY - win.marqueeStartY)
                            radius: 4
                            color: Expressive.withAlpha(App.accentColor, 0.14)
                            border.width: 1.5
                            border.color: App.accentColor
                        }
                    }

                    ScrollBar {
                        z: 6
                        target: grid
                        anchors.right: parent.right
                        anchors.rightMargin: -4
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        active: grid.count > 0
                    }

                    Column {
                        anchors.centerIn: parent
                        spacing: 6
                        visible: Picker.loading || Picker.error.length > 0 || grid.count === 0
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: Math.min(parent.parent.width - 40, 480)
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: Picker.loading
                                ? "正在加载…"
                                : (Picker.error.length > 0
                                    ? Picker.error
                                    : (Picker.recycleView ? "回收站为空" : "此文件夹为空"))
                            color: Picker.error.length > 0 ? Expressive.error : Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                    }
                }
            }
        }

        // ---------------- open-with history view ----------------
        Item {
            id: historyPanel
            visible: win.historyView
            anchors.top: titleBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: footer.top

            Text {
                id: historyTitle
                x: 24
                y: 12
                text: "最近使用的应用"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.labelLarge.size
                font.weight: 600
            }

            Text {
                anchors.right: parent.right
                anchors.rightMargin: 24
                anchors.verticalCenter: historyTitle.verticalCenter
                text: "点击直接打开 · 右键可删除"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            ListView {
                id: historyList
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: historyTitle.bottom
                anchors.bottom: parent.bottom
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                anchors.topMargin: 10
                anchors.bottomMargin: 12
                clip: true
                spacing: 6
                model: Picker.history
                boundsBehavior: Flickable.StopAtBounds

                delegate: Rectangle {
                    id: historyRow
                    property var entry: modelData
                    property int rowIndex: index
                    readonly property bool selected: win.historyIndex === historyRow.rowIndex
                    readonly property bool missing: historyRow.entry
                        && historyRow.entry.exists === false
                    width: historyList.width
                    height: 58
                    radius: Expressive.shapeMd
                    color: historyRow.selected
                        ? Expressive.withAlpha(App.accentColor, 0.22)
                        : (hMouse.containsMouse
                            ? Expressive.surfaceContainerHigh
                            : Expressive.surfaceContainerLow)
                    border.width: historyRow.selected ? 1.5 : 0
                    border.color: App.accentColor
                    opacity: historyRow.missing ? 0.5 : 1.0

                    Behavior on color {
                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                    }

                    FileGlyph {
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        width: 26
                        height: 26
                        kind: historyRow.entry && historyRow.entry.iconKind
                            ? historyRow.entry.iconKind : "exe"
                    }

                    Column {
                        anchors.left: parent.left
                        anchors.leftMargin: 54
                        anchors.right: parent.right
                        anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        Text {
                            width: parent.width
                            text: historyRow.entry && historyRow.entry.name
                                ? historyRow.entry.name : ""
                            elide: Text.ElideRight
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.body.size
                            font.weight: 500
                        }

                        Text {
                            width: parent.width
                            text: historyRow.entry && historyRow.entry.path
                                ? historyRow.entry.path : ""
                            elide: Text.ElideMiddle
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }

                    MouseArea {
                        id: hMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: (mouse) => {
                            win.historyIndex = historyRow.rowIndex
                            if (mouse.button === Qt.RightButton) {
                                win.historyMenuIndex = historyRow.rowIndex
                                var p = mapToItem(surface, mouse.x, mouse.y)
                                historyMenu.show(p.x, p.y)
                            } else if (historyRow.entry
                                       && historyRow.entry.exists !== false) {
                                Picker.activateHistory(historyRow.rowIndex)
                            }
                        }
                    }
                }
            }

            Column {
                anchors.centerIn: parent
                spacing: 6
                visible: Picker.history.length === 0
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "还没有使用过的应用"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                    font.weight: 500
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "点击下方「选择文件」选择程序"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
            }
        }

        // ---------------- footer ----------------
        Item {
            id: footer
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 58

            Rectangle {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
            }

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 18
                anchors.right: filterBox.visible ? filterBox.left
                    : (saveNameBox.visible ? saveNameBox.left : buttonsRow.left)
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: win.historyView ? "最近使用的应用" : Picker.statusText
                elide: Text.ElideRight
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Item {
                id: saveNameBox
                visible: !win.historyView && Picker.mode === "saveFile"
                anchors.right: buttonsRow.left
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                width: 360
                height: 34

                Text {
                    id: saveNameLabel
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: "文件名"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }

                Rectangle {
                    id: saveNameField
                    anchors.left: saveNameLabel.right
                    anchors.leftMargin: 6
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    height: 34
                    radius: Expressive.shapeFull
                    color: Expressive.surfaceContainerLow
                    border.width: saveNameInput.activeFocus ? 1.5 : 0
                    border.color: App.accentColor

                    Behavior on border.width {
                        NumberAnimation { duration: App.reducedMotion ? 1 : 120 }
                    }

                    TextInput {
                        id: saveNameInput
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        verticalAlignment: TextInput.AlignVCenter
                        color: Expressive.content
                        selectionColor: Expressive.withAlpha(App.accentColor, 0.35)
                        selectedTextColor: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                        selectByMouse: true
                        clip: true
                        onTextEdited: Picker.setFileName(text)
                        onAccepted: {
                            if (Picker.confirmEnabled)
                                Picker.accept()
                        }
                        Keys.onEscapePressed: function(event) {
                            Picker.cancel()
                            event.accepted = true
                        }
                    }
                }
            }

            Item {
                id: filterBox
                visible: !win.historyView && Picker.mode !== "pickFolder"
                    && Picker.mode !== "saveFile"
                anchors.right: buttonsRow.left
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                width: 280
                height: 34

                Text {
                    id: filterLabel
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: "扩展名"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }

                Rectangle {
                    id: filterField
                    anchors.left: filterLabel.right
                    anchors.leftMargin: 6
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    height: 34
                    radius: Expressive.shapeFull
                    color: Expressive.surfaceContainerLow
                    border.width: filterInput.activeFocus ? 1.5 : 0
                    border.color: App.accentColor

                    Behavior on border.width {
                        NumberAnimation { duration: App.reducedMotion ? 1 : 120 }
                    }

                    Text {
                        visible: filterInput.text.length === 0
                        x: 12
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 50
                        elide: Text.ElideRight
                        text: Picker.filterHint
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }

                    TextInput {
                        id: filterInput
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.right: filterDrop.left
                        anchors.rightMargin: 2
                        anchors.verticalCenter: parent.verticalCenter
                        height: parent.height
                        verticalAlignment: TextInput.AlignVCenter
                        color: Expressive.content
                        selectionColor: Expressive.withAlpha(App.accentColor, 0.35)
                        selectedTextColor: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                        selectByMouse: true
                        clip: true
                        onAccepted: Picker.setFilter(text)
                        onActiveFocusChanged: {
                            if (!activeFocus)
                                Picker.setFilter(text)
                        }
                    }

                    Rectangle {
                        id: filterDrop
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: 30
                        radius: Expressive.shapeFull
                        color: filterDropMouse.containsMouse
                            ? Expressive.withAlpha(Expressive.content, 0.08) : "transparent"

                        Text {
                            anchors.centerIn: parent
                            text: "▾"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                        }

                        MouseArea {
                            id: filterDropMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: win.toggleFilterMenu()
                        }
                    }
                }
            }

            Row {
                id: buttonsRow
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Button {
                    visible: !win.historyView && Picker.historyFirst
                    text: "返回历史"
                    buttonRole: 2
                    onClicked: {
                        win.historyIndex = -1
                        Picker.showHistory()
                    }
                }

                Button {
                    text: "取消"
                    buttonRole: 2
                    onClicked: Picker.cancel()
                }

                Button {
                    visible: win.historyView
                    text: "选择文件"
                    buttonRole: 1
                    onClicked: Picker.showBrowser()
                }

                Button {
                    visible: !win.historyView
                    text: Picker.primaryText
                    buttonRole: 1
                    enabled: Picker.confirmEnabled
                    onClicked: Picker.accept()
                }
            }
        }

        // ---------------- sort dropdown overlay ----------------
        Item {
            id: sortOverlay
            anchors.fill: parent
            z: 890
            visible: sortMenu.open || sortMenu.closing

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                onPressed: (mouse) => {
                    sortMenu.close()
                    mouse.accepted = true
                }
            }

            FileMenu {
                id: sortMenu
                menuWidth: 220
                items: win.buildSortItems()
                onTriggered: (id) => win.runSortAction(id)
            }
        }

        // ---------------- history context menu ----------------
        Item {
            id: historyOverlay
            anchors.fill: parent
            z: 900
            visible: historyMenu.open || historyMenu.closing

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                onPressed: (mouse) => {
                    historyMenu.close()
                    mouse.accepted = true
                }
            }

            FileMenu {
                id: historyMenu
                menuWidth: 180
                items: [{ id: "remove", label: "删除" }]
                onTriggered: (id) => {
                    if (id === "remove")
                        Picker.removeHistory(win.historyMenuIndex)
                }
            }
        }

        // ---------------- extension filter dropdown ----------------
        Item {
            id: filterOverlay
            anchors.fill: parent
            z: 895
            visible: filterMenu.open || filterMenu.closing

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                onPressed: (mouse) => {
                    filterMenu.close()
                    mouse.accepted = true
                }
            }

            FileMenu {
                id: filterMenu
                menuWidth: 340
                items: win.buildFilterItems()
                onTriggered: (id) => win.applyFilterPreset(parseInt(id))
            }
        }

        // ---------------- card hover tooltip: size / modified / created ----------------
        FileHoverTip {
            id: fileHoverTip
            host: win
            maxWidth: 460
        }

        // ---------------- context menu overlay ----------------
        Item {
            id: contextOverlay
            anchors.fill: parent
            z: 910
            visible: contextMenu.open || contextMenu.closing

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                onPressed: (mouse) => {
                    contextMenu.close()
                    if (!win.historyView)
                        surface.forceActiveFocus()
                    mouse.accepted = true
                }
            }

            FileMenu {
                id: contextMenu
                items: win.menuItems
                onTriggered: (id) => win.runMenuAction(id, win.menuPath)
            }
        }

        ConfirmDialog {
            id: confirmDialog
            anchors.fill: parent
            z: 1000
            onAccepted: win.confirmAccepted()
            onCancelled: win.pendingAction = ""
        }

        // ---------------- resize handles ----------------
        WindowResizeFrame {
            z: 850
            anchors.fill: parent
            blocked: win.maximized || win.maxAnimating
        }
    }

    // ---------------- keyboard ----------------
    Shortcut {
        sequence: "Ctrl+L"
        enabled: !win.menuOpen && !win.historyView && !confirmDialog.open
            && win.renamePath.length === 0
        onActivated: breadcrumb.startEdit()
    }
    Shortcut {
        sequence: "F5"
        enabled: !win.menuOpen && !win.historyView && !confirmDialog.open
            && win.renamePath.length === 0
        onActivated: Picker.refresh()
    }
    Shortcut {
        sequence: "Alt+Left"
        enabled: !win.shortcutsBlocked && !win.historyView
        onActivated: Picker.back()
    }
    Shortcut {
        sequence: "Alt+Right"
        enabled: !win.shortcutsBlocked && !win.historyView
        onActivated: Picker.forward()
    }
    Shortcut {
        sequence: "Alt+Up"
        enabled: !win.shortcutsBlocked && !win.historyView
        onActivated: Picker.up()
    }
    Shortcut {
        sequence: "Backspace"
        enabled: !win.shortcutsBlocked && !win.historyView
        onActivated: Picker.up()
    }
    Shortcut {
        sequence: "Return"
        enabled: !win.shortcutsBlocked && !filterInput.activeFocus
            && !saveNameInput.activeFocus
            && (win.historyView ? win.historyIndex >= 0 : Picker.confirmEnabled)
        onActivated: {
            if (win.historyView) {
                if (win.historyIndex >= 0)
                    Picker.activateHistory(win.historyIndex)
            } else {
                Picker.accept()
            }
        }
    }
    Shortcut {
        sequence: "Ctrl+A"
        enabled: !win.shortcutsBlocked && !win.historyView && Picker.multi
            && !filterInput.activeFocus
        onActivated: Picker.selectAll()
    }
    Shortcut {
        sequence: "Esc"
        enabled: !win.menuOpen && !confirmDialog.open && win.renamePath.length === 0
        onActivated: {
            if (win.marqueePressed || win.marqueeActive) {
                win.cancelMarquee()
            } else if (filterInput.activeFocus) {
                filterInput.focus = false
                filterInput.text = Picker.filter
            } else {
                Picker.cancel()
            }
        }
    }
    Shortcut {
        sequence: "Ctrl+W"
        onActivated: Picker.cancel()
    }
    Shortcut {
        sequence: "F2"
        enabled: !win.shortcutsBlocked && !win.historyView && Picker.selectedCount === 1
            && !Picker.recycleView
        onActivated: win.startRename(Picker.selectedPath)
    }
    Shortcut {
        sequence: "Delete"
        enabled: !win.shortcutsBlocked && !win.historyView && Picker.selectedCount > 0
        onActivated: win.requestDelete(false)
    }
    Shortcut {
        sequence: "Shift+Delete"
        enabled: !win.shortcutsBlocked && !win.historyView && Picker.selectedCount > 0
        onActivated: win.requestDelete(true)
    }
    Shortcut {
        sequence: "Ctrl+C"
        enabled: !win.shortcutsBlocked && !win.historyView && Picker.selectedCount > 0
            && !Picker.recycleView
        onActivated: Picker.copySelection()
    }
    Shortcut {
        sequence: "Ctrl+X"
        enabled: !win.shortcutsBlocked && !win.historyView && Picker.selectedCount > 0
            && !Picker.recycleView
        onActivated: Picker.cutSelection()
    }
    Shortcut {
        sequence: "Ctrl+V"
        enabled: !win.shortcutsBlocked && !win.historyView && !Picker.recycleView
        onActivated: Picker.paste()
    }
    Shortcut {
        sequence: "Ctrl+Shift+C"
        enabled: !win.shortcutsBlocked && !win.historyView && Picker.selectedCount > 0
        onActivated: Picker.copyPath("")
    }
    Shortcut {
        sequence: "Ctrl+Shift+N"
        enabled: !win.shortcutsBlocked && !win.historyView && !Picker.recycleView
        onActivated: win.triggerNewFolder()
    }
    Shortcut {
        sequence: "F10"
        enabled: !win.shortcutsBlocked && !win.historyView
        onActivated: win.openSelectionMenuFromKeyboard()
    }

}
