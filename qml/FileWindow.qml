import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "fileWindow"
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    visibility: Window.Hidden
    width: 1120
    height: 720
    minimumWidth: 760
    minimumHeight: 480
    title: File.windowTitle

    property bool closingRequested: false
    property bool minimizeRequested: false
    property bool wasMinimized: false
    property bool maximized: false
    property bool maxAnimating: false
    property bool snapped: false
    property rect normalGeometry: Qt.rect(0, 0, 1120, 720)
    property bool geometrySyncSuppressed: false
    property Item draggingCard: null
    property string dragTargetLabel: ""
    property int openDuration: 280
    property string pendingAction: ""
    property bool pendingDeletePermanent: false
    property var pendingDropPaths: []
    property string renamePath: ""
    property string renameOriginal: ""
    property string renameNewName: ""
    property string lastClickPath: ""
    property double lastClickAt: 0
    property bool pendingNewFolderRename: false
    property int pendingRevealRow: -1
    property int revealRow: -1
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
    property var sideMenuItems: []
    property string sideMenuPath: ""
    property string sideMenuSection: ""
    property bool menuBackdrop: false
    property string menuPath: ""
    property var menuItems: []
    property var menuBaseItems: []
    property int menuRequestId: 0
    property int cardMinWidth: 124
    property int cardHeight: 142
    // Card hover tooltip: created + modified time, follows the pointer.
    property string hoverCardPath: ""
    property string hoverCardCreated: ""
    property string hoverCardModified: ""
    property real hoverCardX: 0
    property real hoverCardY: 0
    property bool hoverCardActive: false

    readonly property bool recycleView: File.recycleView
    readonly property bool menuOpen: contextMenu.open || contextMenu.closing
                                 || sortMenu.open || sortMenu.closing
    readonly property bool shortcutsBlocked: breadcrumb.editing || menuOpen || confirmDialog.open
                                 || sideMenu.open || sideMenu.closing
                                 || renamePath.length > 0 || marqueePressed || marqueeActive
    readonly property string hoverCardCreatedLabel: "创建时间："
        + (hoverCardCreated.length > 0 ? hoverCardCreated : "—")
    readonly property string hoverCardModifiedLabel: "修改时间："
        + (hoverCardModified.length > 0 ? hoverCardModified : "—")

    function hideCardTooltip() {
        cardHoverTimer.stop()
        hoverCardPath = ""
        hoverCardActive = false
    }

    function cardHoverEntered(path, created, modified, gx, gy) {
        if (win.renamePath.length > 0 || win.menuOpen || win.marqueePressed
                || win.marqueeActive || win.draggingCard !== null)
            return
        if (hoverCardPath === path) {
            hoverCardX = gx
            hoverCardY = gy
            return
        }
        hoverCardPath = path
        hoverCardCreated = created ? created : ""
        hoverCardModified = modified ? modified : ""
        hoverCardX = gx
        hoverCardY = gy
        hoverCardActive = false
        cardHoverTimer.restart()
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

    function startRename(path) {
        hideCardTooltip()
        if (win.recycleView || path.length === 0)
            return
        var fname = path.replace(/[\\/]+$/, "")
        var idx = Math.max(fname.lastIndexOf("\\"), fname.lastIndexOf("/"))
        if (idx >= 0)
            fname = fname.substring(idx + 1)
        win.renameOriginal = fname
        win.renameNewName = fname
        win.renamePath = path
        win.lastClickPath = ""
        File.setWatching(false)
    }

    function cancelRename() {
        if (win.renamePath.length === 0)
            return
        win.renamePath = ""
        win.renameOriginal = ""
        File.setWatching(true)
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
        if (!File.isValidNewName(name))
            return
        win.renamePath = ""
        win.renameOriginal = ""
        File.setWatching(true)
        File.requestRename(path, name)
    }

    function applyRevealRow(row) {
        if (row < 0)
            return
        if (row >= grid.count) {
            win.pendingRevealRow = row
            return
        }
        win.pendingRevealRow = -1
        grid.currentIndex = row
        grid.positionViewAtIndex(row, GridView.PositionAtCenter)
        win.revealRow = -1
        Qt.callLater(function() {
            if (win.pendingRevealRow < 0 && row < grid.count)
                win.revealRow = row
        })
        revealPulseTimer.restart()
    }

    function navigateFromBreadcrumb(target) {
        var segs = File.breadcrumb || []
        var select = ""
        for (var i = 0; i < segs.length - 1; ++i) {
            if (String(segs[i].path || "").toLowerCase() === String(target).toLowerCase()) {
                select = String(segs[i + 1].name || "")
                break
            }
        }
        if (select.length > 0 && File.navigateSelect)
            File.navigateSelect(target, select)
        else
            File.navigate(target)
    }

    function handleNameClick(path) {
        if (win.recycleView || win.renamePath.length > 0)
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
        if (win.recycleView)
            return
        win.pendingNewFolderRename = true
        newFolderRenameTimer.restart()
        File.invokeContextMenu("newFolder", "")
    }

    function handleDroppedPaths(paths, targetPath, recycleTarget, action) {
        if (!paths || paths.length === 0)
            return
        var isRecycle = recycleTarget
            || String(targetPath).toLowerCase() === "shell:recyclebinfolder"
        if (isRecycle) {
            // Round 12: dropping onto the recycle target is immediate (no
            // confirm dialog); keyboard Delete keeps its existing confirm.
            File.dropPaths(paths, "shell:RecycleBinFolder", "move")
            return
        }
        File.dropPaths(paths, targetPath,
                       action === "copy" || action === "link" ? action : "move")
    }

    function acceptDrop(drop, targetPath, recycleTarget) {
        win.dragHintEnded()
        var paths = []
        if (drop.source && drop.source.dragPaths && drop.source.dragPaths.length > 0) {
            paths = drop.source.dragPaths
        } else if (drop.hasUrls) {
            for (var i = 0; i < drop.urls.length; ++i) {
                var p = File.localPathFromUrl(String(drop.urls[i]))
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

    function currentFolderLabel() {
        if (File.recycleView)
            return "回收站"
        if (File.breadcrumb && File.breadcrumb.length > 0)
            return File.breadcrumb[File.breadcrumb.length - 1].name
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

    function cancelMaxAnimation() {
        App.cancelWindowGeometryAnimation(win)
        maxAnim.stop()
        win.maxAnimating = false
        surface.scale = 1
        surface.opacity = 1
    }

    function geometryNear(a, b, tol) {
        return Math.abs(a.x - b.x) <= tol && Math.abs(a.y - b.y) <= tol
            && Math.abs(a.width - b.width) <= tol && Math.abs(a.height - b.height) <= tol
    }

    // Windows native Snap Assist snaps to the native work area (48px taskbar
    // reservation), while Tender's AppBar reserves 40px, so native-snapped
    // halves are ~8 logical px shorter at the bottom than Tender's own snap
    // targets. Full-height half matches allow that extra bottom slack.
    function geometryNearHalf(a, b, tol) {
        return Math.abs(a.x - b.x) <= tol && Math.abs(a.y - b.y) <= tol
            && Math.abs(a.width - b.width) <= tol
            && Math.abs(a.height - b.height) <= Math.max(tol, 12)
    }

    // Tender's own snap targets (Win+Left/Right, drag-to-edge half/quarter/
    // bottom, SnapAssist opposite half) plus native Windows snap halves, all
    // clamped the same way the C++ geometry animator clamps them.
    function isSnapGeometry(avail, cur) {
        const tol = 6
        const minW = win.minimumWidth
        const minH = win.minimumHeight
        const halfW = Math.max(160, Math.floor(avail.width / 2))
        const halfH = Math.max(120, Math.floor(avail.height / 2))
        const winW = Math.max(minW, Math.floor(avail.width / 2))
        const winH = Math.max(minH, avail.height)
        const assistHalfW = Math.max(760, Math.floor(avail.width / 2))
        const assistW = Math.max(minW, avail.width - assistHalfW)
        const dragW = Math.max(minW, halfW)
        const dragH = Math.max(minH, halfH)
        const fullH = Math.max(minH, avail.height)
        const fullW = Math.max(minW, avail.width)
        const halfTargets = [
            // Win+Left / Win+Right (snapWindow)
            Qt.rect(avail.x, avail.y, winW, winH),
            Qt.rect(avail.x + avail.width - winW, avail.y, winW, winH),
            // Tender drag-edge left/right half (updateSnap + C++ min clamp)
            Qt.rect(avail.x, avail.y, dragW, fullH),
            Qt.rect(avail.x + avail.width - halfW, avail.y, dragW, fullH),
            // SnapAssist opposite half
            Qt.rect(avail.x, avail.y, assistW, winH),
            Qt.rect(avail.x + assistHalfW, avail.y, assistW, winH),
            // Native Windows snap halves (DPI-rounded physical split)
            Qt.rect(avail.x, avail.y, halfW, fullH),
            Qt.rect(avail.x + avail.width - halfW, avail.y, halfW, fullH)
        ]
        for (let i = 0; i < halfTargets.length; ++i) {
            if (geometryNearHalf(cur, halfTargets[i], tol))
                return true
        }
        const targets = [
            // Drag-edge top-left / top-right quarter and bottom half
            Qt.rect(avail.x, avail.y, dragW, dragH),
            Qt.rect(avail.x + avail.width - halfW, avail.y, dragW, dragH),
            Qt.rect(avail.x, avail.y + avail.height - halfH, fullW, dragH)
        ]
        for (let i = 0; i < targets.length; ++i) {
            if (geometryNear(cur, targets[i], tol))
                return true
        }
        return false
    }

    function leaveNativeMaximize() {
        App.restoreWindowFromMaximize(win)
    }

    // Reconcile Tender's snap/maximize state with OS-driven geometry changes
    // (native Win+Arrow, Windows Snap Assist selection, native maximize).
    // Tender's own animations/drags set maxAnimating or
    // geometrySyncSuppressed so they are never misread as external changes.
    function syncNativeGeometryState() {
        if (!win.visible || win.closingRequested || win.maxAnimating
                || win.geometrySyncSuppressed)
            return
        if (win.visibility === Window.Minimized)
            return
        const cur = Qt.rect(win.x, win.y, win.width, win.height)
        const avail = App.screenAvailableGeometry(Math.round(win.x + win.width / 2),
                                                  Math.round(win.y + win.height / 2))
        if (!avail || avail.width < 200 || avail.height < 160)
            return
        if (win.visibility === Window.Maximized) {
            win.maximized = true
            win.snapped = false
            return
        }
        if (isSnapGeometry(avail, cur)) {
            if (!win.snapped || win.maximized) {
                win.maximized = false
                win.snapped = true
            }
            return
        }
        if (win.maximized
                && geometryNear(cur, Qt.rect(avail.x, avail.y, avail.width, avail.height), 4))
            return
        if (win.maximized || win.snapped) {
            win.maximized = false
            win.snapped = false
        }
        if (cur.width >= win.minimumWidth && cur.height >= win.minimumHeight)
            win.normalGeometry = cur
    }

    function scheduleGeometrySync() {
        geometrySyncTimer.restart()
    }

    // Every geometry transition (snap, Win+Arrow, maximize/restore, title-bar
    // double-click, drag release) goes through this one entry. State
    // (maximized/snapped/normalGeometry) is decided by the caller first; the
    // C++ animator interpolates the top-level rect and supports interruption.
    // Returns true when the requested target actually changes the geometry.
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

    function applyMaxGeometry(newMax, target, oldRect) {
        if (newMax)
            win.normalGeometry = oldRect
        win.maximized = newMax
        win.snapped = false
        animateGeometryTo(target, newMax ? "maximize" : "restore")
    }

    // Win+Left/Right snap to the left/right half of the current screen,
    // Win+Up maximizes and Win+Down restores/un-snaps or minimizes —
    // matching Explorer's Win+Arrow behavior for the Tender file window.
    function applySnapGeometry(target) {
        if (!win.snapped && !win.maximized && !win.maxAnimating)
            win.normalGeometry = Qt.rect(win.x, win.y, win.width, win.height)
        leaveNativeMaximize()
        win.maximized = false
        win.snapped = true
        animateGeometryTo(target, "restore")
    }

    // Which full-height side half the window currently occupies (left/right),
    // or "" when it is normal, maximized or in a quarter/bottom snap.
    function horizontalSnapSide(avail, cur) {
        const tol = 6
        const minW = win.minimumWidth
        const minH = win.minimumHeight
        const halfW = Math.max(160, Math.floor(avail.width / 2))
        const winW = Math.max(minW, Math.floor(avail.width / 2))
        const winH = Math.max(minH, avail.height)
        const assistHalfW = Math.max(760, Math.floor(avail.width / 2))
        const assistW = Math.max(minW, avail.width - assistHalfW)
        const dragW = Math.max(minW, halfW)
        const fullH = Math.max(minH, avail.height)
        const leftTargets = [
            Qt.rect(avail.x, avail.y, winW, winH),
            Qt.rect(avail.x, avail.y, dragW, fullH),
            Qt.rect(avail.x, avail.y, assistW, winH),
            Qt.rect(avail.x, avail.y, halfW, fullH)
        ]
        const rightTargets = [
            Qt.rect(avail.x + avail.width - winW, avail.y, winW, winH),
            Qt.rect(avail.x + avail.width - halfW, avail.y, dragW, fullH),
            Qt.rect(avail.x + assistHalfW, avail.y, assistW, winH),
            Qt.rect(avail.x + avail.width - halfW, avail.y, halfW, fullH)
        ]
        for (let i = 0; i < leftTargets.length; ++i) {
            if (geometryNearHalf(cur, leftTargets[i], tol))
                return "left"
        }
        for (let i = 0; i < rightTargets.length; ++i) {
            if (geometryNearHalf(cur, rightTargets[i], tol))
                return "right"
        }
        return ""
    }

    function snapWindow(direction) {
        if (direction === "left" || direction === "right") {
            const avail = App.screenAvailableGeometry(win.x + win.width / 2,
                                                      win.y + win.height / 2)
            const cur = Qt.rect(win.x, win.y, win.width, win.height)
            const side = (win.snapped && !win.maximized) ? horizontalSnapSide(avail, cur) : ""
            if (side.length > 0 && side !== direction) {
                // Native Windows: pressing the opposite horizontal arrow on a
                // side-snapped window restores its pre-snap size/position.
                const target = win.normalGeometry
                win.maximized = false
                win.snapped = false
                leaveNativeMaximize()
                animateGeometryTo(target, "restore")
                return ""
            }
            // Native Windows: pressing the same horizontal arrow on a side-
            // snapped window flips it to the opposite half.
            const snapSide = side === direction
                ? (direction === "left" ? "right" : "left")
                : direction
            const w = Math.max(win.minimumWidth, Math.floor(avail.width / 2))
            const h = Math.max(win.minimumHeight, avail.height)
            const target = Qt.rect(snapSide === "left" ? avail.x : avail.x + avail.width - w,
                                   avail.y, w, h)
            const sameGeom = !win.maximized && win.x === target.x && win.y === target.y
                && win.width === target.width && win.height === target.height
            win.applySnapGeometry(target)
            return sameGeom ? "" : snapSide
        } else if (direction === "up") {
            if (!win.maximized)
                win.toggleMaximize()
        } else if (direction === "down") {
            if (win.maximized || win.snapped) {
                const target = win.normalGeometry
                win.maximized = false
                win.snapped = false
                leaveNativeMaximize()
                animateGeometryTo(target, "restore")
            } else {
                win.playMinimize()
            }
        }
        return ""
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
            leaveNativeMaximize()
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

    Timer {
        id: geometrySyncTimer
        interval: 160
        repeat: false
        onTriggered: win.syncNativeGeometryState()
    }

    onXChanged: win.scheduleGeometrySync()
    onYChanged: win.scheduleGeometrySync()
    onWidthChanged: win.scheduleGeometrySync()
    onHeightChanged: win.scheduleGeometrySync()
    onWindowStateChanged: win.scheduleGeometrySync()
    onMaxAnimatingChanged: {
        if (!win.maxAnimating)
            win.scheduleGeometrySync()
    }

    // Scene-graph settle overlaying the geometry interpolation.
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

    // Frameless window resize handles (8 edges/corners). Thin strips so they
    // never cover title-bar buttons, the sort trigger or card clicks.
    component ResizeHandle: MouseArea {
        id: rh
        property var edges: Qt.LeftEdge
        property int resizeCursor: Qt.SizeHorCursor
        acceptedButtons: Qt.LeftButton
        hoverEnabled: true
        enabled: !win.maximized && !win.maxAnimating
        cursorShape: enabled ? resizeCursor : Qt.ArrowCursor
        onPressed: (mouse) => {
            if (mouse.button === Qt.LeftButton)
                win.startSystemResize(rh.edges)
        }
    }

    // ---------------- window open/close/minimize fade (Tender style) ----------------
    function playOpen(resume) {
        openAnim.stop()
        closeAnim.stop()
        minimizeAnim.stop()
        if (App.reducedMotion) {
            surface.opacity = 1
            surface.scale = 1
            return
        }
        if (!resume) {
            surface.opacity = 0
            surface.scale = 0.97
        }
        win.openDuration = resume ? 200 : 280
        openAnim.start()
    }

    function playClose() {
        win.cancelMaxAnimation()
        openAnim.stop()
        minimizeAnim.stop()
        if (App.reducedMotion) {
            App.finishCloseFileWindow(win)
            return
        }
        closeAnim.start()
    }

    function playMinimize() {
        if (win.visibility === Window.Minimized || win.minimizeRequested)
            return
        win.cancelMaxAnimation()
        openAnim.stop()
        closeAnim.stop()
        if (App.reducedMotion) {
            win.showMinimized()
            return
        }
        win.minimizeRequested = true
        minimizeAnim.start()
    }

    onVisibleChanged: {
        if (visible) {
            win.closingRequested = false
            if (!win.wasMinimized)
                win.playOpen(false)
            win.scheduleGeometrySync()
        } else {
            geometrySyncTimer.stop()
            win.cancelMaxAnimation()
        }
    }
    onVisibilityChanged: (visibility) => {
        if (visibility === Window.Minimized) {
            win.wasMinimized = true
            win.minimizeRequested = false
            if (surface.opacity > 0) {
                openAnim.stop()
                closeAnim.stop()
                minimizeAnim.stop()
                surface.opacity = 0
                surface.scale = 0.97
            }
        } else if (visibility === Window.Windowed || visibility === Window.Maximized) {
            if (win.wasMinimized) {
                win.wasMinimized = false
                win.playOpen(true)
            }
        }
    }
    onClosingRequestedChanged: {
        if (closingRequested) {
            win.playClose()
        } else if (visible) {
            win.playOpen(true)
        }
    }

    ParallelAnimation {
        id: minimizeAnim
        NumberAnimation {
            target: surface
            property: "opacity"
            to: 0
            duration: 160
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        NumberAnimation {
            target: surface
            property: "scale"
            to: 0.97
            duration: 160
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        onFinished: {
            if (win.minimizeRequested) {
                win.minimizeRequested = false
                win.showMinimized()
            }
        }
    }

    ParallelAnimation {
        id: openAnim
        NumberAnimation {
            target: surface
            property: "opacity"
            to: 1
            duration: win.openDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        NumberAnimation {
            target: surface
            property: "scale"
            to: 1
            duration: win.openDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
    }

    ParallelAnimation {
        id: closeAnim
        NumberAnimation {
            target: surface
            property: "opacity"
            to: 0
            duration: 180
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        NumberAnimation {
            target: surface
            property: "scale"
            to: 0.97
            duration: 180
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        onStopped: {
            if (win.closingRequested && surface.opacity < 0.05)
                App.finishCloseFileWindow(win)
        }
    }

    onClosing: function(close) {
        close.accepted = false
        App.closeFileWindow(win)
    }

    Timer {
        id: dragHintEndTimer
        interval: 120
        repeat: false
        onTriggered: App.endExternalDragHint()
    }

    Timer {
        id: revealPulseTimer
        interval: 900
        repeat: false
        onTriggered: win.revealRow = -1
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

    // ---------------- menus / dialogs ----------------
    function attachShellItems(baseItems, shellOut, loading) {
        var hasMore = false
        for (var i = 0; i < baseItems.length; ++i) {
            if (baseItems[i].id === "moreOptions" && baseItems[i].submenu)
                hasMore = true
        }
        if (!hasMore)
            return baseItems
        var out = []
        for (var m = 0; m < baseItems.length; ++m) {
            var it = baseItems[m]
            if (it.id === "moreOptions" && it.submenu) {
                var sub = []
                for (var j = 0; j < it.submenu.length; ++j)
                    sub.push(it.submenu[j])
                if (loading) {
                    sub.push({ id: "", label: "加载系统菜单…", shortcut: "", enabled: false,
                               checked: false, separator: false, submenu: [] })
                } else if (shellOut) {
                    for (var k = 0; k < shellOut.length; ++k) {
                        if (sub.length === 0 && shellOut[k].separator)
                            continue
                        sub.push(shellOut[k])
                    }
                }
                var copy = {}
                for (var key in it)
                    copy[key] = it[key]
                copy.submenu = sub
                out.push(copy)
            } else {
                out.push(it)
            }
        }
        return out
    }

    function showContextMenu(path, backdrop, x, y) {
        sortMenu.close()
        hideCardTooltip()
        menuPath = path
        menuBackdrop = backdrop
        var base = []
        var baseItems = File.contextMenuItems(path, backdrop)
        for (var i = 0; i < baseItems.length; ++i)
            base.push(baseItems[i])
        win.menuBaseItems = base
        win.menuRequestId = File.requestShellContextItems(path, backdrop)
        if (win.menuRequestId > 0)
            menuItems = attachShellItems(base, null, true)
        else
            menuItems = base
        contextMenu.show(x, y)
    }

    function closeContextMenu() {
        contextMenu.close()
    }

    function showSideMenu(item, section, x, y) {
        if (!item || !item.path)
            return
        contextMenu.close()
        sortMenu.close()
        win.sideMenuPath = item.path
        win.sideMenuSection = section
        if (section === "quick")
            win.sideMenuItems = [{ id: "unpinQuick", label: "取消固定", shortcut: "", enabled: true,
                                   checked: false, separator: false, submenu: [] }]
        else if (section === "frequent") {
            var pinnedQuick = File.isQuickAccessPinned(item.path)
            win.sideMenuItems = [
                { id: "pinQuick", label: pinnedQuick ? "取消固定快速访问" : "固定到快速访问",
                  shortcut: "", enabled: true, checked: false, separator: false, submenu: [] },
                { id: "removeFrequent", label: "从经常访问中移除", shortcut: "",
                  enabled: true, checked: false, separator: false, submenu: [] }]
        } else {
            win.sideMenuItems = []
        }
        if (win.sideMenuItems.length > 0)
            sideMenu.show(x, y)
    }

    function runSideMenuAction(action) {
        var path = win.sideMenuPath
        if (action === "unpinQuick")
            File.toggleQuickAccessPin(path)
        else if (action === "pinQuick")
            File.toggleQuickAccessPin(path)
        else if (action === "removeFrequent")
            File.removeFrequent(path)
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
            { id: "name", label: "名称", checked: File.sortKey === "name" },
            { id: "type", label: "类型", checked: File.sortKey === "type" },
            { id: "size", label: "大小", checked: File.sortKey === "size" },
            { id: "modified", label: "修改时间", checked: File.sortKey === "modified" },
            { id: "created", label: "创建时间", checked: File.sortKey === "created" },
            { id: "", separator: true },
            { id: "asc", label: "升序", checked: !File.sortDescending },
            { id: "desc", label: "降序", checked: File.sortDescending }
        ]
    }

    function toggleSortMenu() {
        contextMenu.close()
        if (sortMenu.open) {
            sortMenu.close()
            return
        }
        var p = sortButton.mapToItem(surface, 0, sortButton.height + 6)
        sortMenu.show(p.x, p.y)
    }

    function runSortAction(id) {
        if (id === "asc")
            File.setSortDescending(false)
        else if (id === "desc")
            File.setSortDescending(true)
        else if (id.length > 0)
            File.setSortKey(id)
    }

    function requestEmptyRecycle() {
        if (grid.count === 0)
            return
        pendingAction = "emptyRecycle"
        confirmDialog.hasCancel = true
        confirmDialog.show("清空回收站", "将永久删除回收站中的所有项目，此操作不可恢复。", "清空", "取消")
    }

    function requestDelete(permanent) {
        if (File.selectedCount <= 0)
            return
        var effPermanent = permanent || win.recycleView
        if (File.confirmDelete()) {
            pendingAction = "delete"
            pendingDeletePermanent = effPermanent
            confirmDialog.hasCancel = true
            confirmDialog.show(effPermanent ? "永久删除" : "删除到回收站",
                effPermanent
                    ? "将永久删除选中的 " + File.selectedCount + " 个项目，此操作不可恢复。"
                    : "将把选中的 " + File.selectedCount + " 个项目移入回收站。",
                effPermanent ? "永久删除" : "删除", "取消")
        } else {
            File.deleteSelection(effPermanent)
        }
    }

    function confirmAccepted() {
        var action = pendingAction
        pendingAction = ""
        if (action === "delete")
            File.deleteSelection(pendingDeletePermanent)
        else if (action === "emptyRecycle")
            File.invokeContextMenu("emptyRecycle", "")
        else if (action === "dropRecycle") {
            File.dropPaths(pendingDropPaths, "shell:RecycleBinFolder", "move")
            pendingDropPaths = []
        }
    }

    function runMenuAction(action, path) {
        if (action === "emptyRecycle") {
            requestEmptyRecycle()
            return
        }
        if (action === "delete") {
            requestDelete(true)
            return
        }
        if (action === "deletePermanent") {
            requestDelete(true)
            return
        }
        if (action === "restore") {
            File.restoreSelection()
            return
        }
        if (action === "rename") {
            startRename(path.length > 0 ? path : File.firstSelectedPath())
            return
        }
        if (action === "newFolder") {
            triggerNewFolder()
            return
        }
        if (action === "shellMore" || action.indexOf("shell:") === 0) {
            File.invokeShellContext(action, path, win.menuBackdrop)
            return
        }
        if (action === "dyn") {
            App.openDynForImage(path.length > 0 ? path : win.menuPath)
            return
        }
        File.invokeContextMenu(action, path)
    }

    Timer {
        id: newFolderRenameTimer
        interval: 2000
        onTriggered: win.pendingNewFolderRename = false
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
        win.marqueeBase = win.copyPathList(File.selectedPaths())
        win.marqueeModifiers = mouse.modifiers
        // Ctrl+拖动 = 涂抹多选（Feel shelf 语义），Shift = 追加框选。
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
            if ((win.marqueeModifiers & Qt.ControlModifier) !== 0) {
                if (grid.count <= 0)
                    return
                win.marqueeMode = "smudge"
                var anchor = win.nearestRowAt(win.marqueePressX, win.marqueePressY)
                win.smudgeAnchorRow = anchor
                var anchorPath = anchor >= 0 ? File.rowPath(anchor) : ""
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
                var rp = File.rowPath(r)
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
                    var addPath = File.rowPath(rr)
                    if (addPath.length > 0 && !seen[addPath]) {
                        seen[addPath] = true
                        result.push(addPath)
                    }
                }
            }
        } else {
            var hits = win.rowsIntersectingMarquee(win.marqueeStartX, win.marqueeStartY,
                                                   curX, curY)
            if (win.marqueeAdditive) {
                for (var b = 0; b < win.marqueeBase.length; ++b) {
                    var p = win.marqueeBase[b]
                    if (!seen[p]) {
                        seen[p] = true
                        result.push(p)
                    }
                }
            }
            for (var h = 0; h < hits.length; ++h) {
                var hp = File.rowPath(hits[h])
                if (hp.length > 0 && !seen[hp]) {
                    seen[hp] = true
                    result.push(hp)
                }
            }
        }
        File.setSelectedPaths(result)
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
                // Ctrl + click on a card (no drag) toggles that card, matching
                // the normal Ctrl+click multi-select semantics.
                File.selectRow(win.marqueePressRow, true, false)
            } else {
                File.clearSelection()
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
        File.setSelectedPaths(win.marqueeBase)
    }

    // ---------------- shared small components ----------------
    component NavButton: Rectangle {
        id: nb
        property string glyph: ""
        signal clicked()
        width: 36
        height: 36
        radius: Expressive.shapeFull
        color: nbMouse.containsMouse && nb.enabled
            ? Expressive.withAlpha(Expressive.content, 0.08)
            : "transparent"
        opacity: nb.enabled ? 1.0 : 0.35
        Behavior on color {
            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
        }
        Text {
            anchors.centerIn: parent
            text: nb.glyph
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 18
        }
        MouseArea {
            id: nbMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: nb.enabled
            cursorShape: Qt.PointingHandCursor
            onClicked: nb.clicked()
        }
    }

    component SideRow: Item {
        id: sr
        property var rowData: ({})
        property bool current: false
        property bool highlighted: false
        readonly property bool recycleRow: !!(rowData && rowData.path
            && String(rowData.path).toLowerCase() === "shell:recyclebinfolder")
        signal activated()
        signal rightClicked(real x, real y)
        height: 38

        Rectangle {
            x: 4
            y: 2
            width: parent.width - 8
            height: parent.height - 4
            radius: Expressive.shapeFull
            color: sr.current
                ? Expressive.withAlpha(App.accentColor, 0.22)
                : (srMouse.containsMouse
                    ? Expressive.withAlpha(Expressive.content, 0.06)
                    : "transparent")
            Behavior on color {
                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
            }
        }
        FileGlyph {
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            width: 18
            height: 18
            kind: sr.rowData && sr.rowData.iconKind ? sr.rowData.iconKind : "folder"
        }
        Text {
            anchors.left: parent.left
            anchors.leftMargin: 42
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: sr.rowData && sr.rowData.name ? sr.rowData.name : ""
            elide: Text.ElideRight
            color: sr.current ? Expressive.content : Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
            font.weight: sr.current ? 600 : 400
        }
        MouseArea {
            id: srMouse
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: Qt.PointingHandCursor
            onClicked: (mouse) => {
                if (mouse.button === Qt.RightButton) {
                    var p = srMouse.mapToItem(null, mouse.x, mouse.y)
                    sr.rightClicked(p.x, p.y)
                } else {
                    sr.activated()
                }
            }
        }
        Rectangle {
            anchors.fill: parent
            anchors.margins: 2
            radius: Expressive.shapeFull
            color: "transparent"
            border.width: 2
            border.color: App.accentColor
            visible: srDrop.containsDrag
        }
        DropArea {
            id: srDrop
            anchors.fill: parent
            enabled: !!(sr.rowData && sr.rowData.path) && (!sr.current || sr.recycleRow)
            onEntered: (drag) => {
                if (sr.rowData)
                    win.dragTargetLabel = sr.rowData.name
                if (sr.recycleRow)
                    win.dragHintRecycle()
                else
                    win.dragHintTarget(sr.rowData ? sr.rowData.name : "", drag.proposedAction)
            }
            onPositionChanged: (drag) => {
                if (sr.recycleRow)
                    win.dragHintRecycle()
                else
                    win.dragHintTarget(sr.rowData ? sr.rowData.name : "", drag.proposedAction)
            }
            onExited: {
                if (sr.rowData && win.dragTargetLabel === sr.rowData.name)
                    win.dragTargetLabel = ""
                win.dragHintExited()
            }
            onDropped: (drop) => {
                if (sr.rowData && sr.rowData.path)
                    win.acceptDrop(drop, sr.rowData.path, sr.recycleRow)
            }
        }
    }

    // ---------------- surface ----------------
    Rectangle {
        id: surface
        anchors.fill: parent
        radius: (win.maximized || win.snapped) ? 0 : Expressive.shapeXl
        color: Expressive.surface
        clip: true
        opacity: 0
        scale: 1
        transformOrigin: Item.Center
        Behavior on radius {
            enabled: !App.reducedMotion
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }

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
                anchors.right: windowButtons.left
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
                    text: win.title
                    elide: Text.ElideRight
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                    font.weight: 500
                }
            }

            Row {
                id: windowButtons
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                spacing: 2
                Repeater {
                    model: [
                        { glyph: "—", action: "min" },
                        { glyph: win.maximized ? "❐" : "□", action: "max" },
                        { glyph: "✕", action: "close" }
                    ]
                    delegate: Rectangle {
                        id: winBtn
                        required property var modelData
                        width: 36
                        height: 32
                        anchors.verticalCenter: parent.verticalCenter
                        radius: Expressive.shapeFull
                        color: winBtnMouse.containsMouse
                            ? (winBtn.modelData.action === "close"
                                ? Expressive.error
                                : Expressive.withAlpha(Expressive.content, 0.10))
                            : "transparent"
                        Behavior on color {
                            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                        }
                        Text {
                            anchors.centerIn: parent
                            text: winBtn.modelData.glyph
                            color: winBtnMouse.containsMouse && winBtn.modelData.action === "close"
                                ? Expressive.contentError
                                : Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 14
                        }
                        MouseArea {
                            id: winBtnMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (winBtn.modelData.action === "min")
                                    win.playMinimize()
                                else if (winBtn.modelData.action === "max")
                                    win.toggleMaximize()
                                else
                                    App.closeFileWindow(win)
                            }
                        }
                    }
                }
            }
        }

        // ---------------- toolbar ----------------
        Item {
            id: toolbar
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
                    enabled: File.canBack
                    onClicked: File.back()
                }
                NavButton {
                    glyph: "›"
                    enabled: File.canForward
                    onClicked: File.forward()
                }
                NavButton {
                    glyph: "↑"
                    enabled: File.canUp
                    onClicked: File.up()
                }
            }

            Row {
                id: rightRow
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                // Sort dropdown trigger.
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
                            text: "排序 · " + win.sortLabel(File.sortKey)
                                + (File.sortDescending ? " ▼" : " ▲")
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

                // Recycle bin: always-on clear button in the toolbar.
                Rectangle {
                    id: emptyRecycleButton
                    visible: win.recycleView
                    width: clearText.implicitWidth + 28
                    height: 36
                    radius: Expressive.shapeFull
                    enabled: grid.count > 0
                    opacity: enabled ? 1.0 : 0.4
                    color: clearMouse.containsMouse && enabled
                        ? Expressive.withAlpha(Expressive.error, 0.26)
                        : Expressive.withAlpha(Expressive.error, 0.14)

                    Behavior on color {
                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                    }

                    Text {
                        id: clearText
                        anchors.centerIn: parent
                        text: "清空回收站"
                        color: Expressive.error
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                        font.weight: 600
                    }

                    MouseArea {
                        id: clearMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: emptyRecycleButton.enabled
                        cursorShape: Qt.PointingHandCursor
                        onClicked: win.requestEmptyRecycle()
                    }
                }

                NavButton {
                    id: refreshButton
                    glyph: "⟳"
                    onClicked: File.refresh()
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
                segments: File.breadcrumb
                path: File.recycleView ? "shell:RecycleBinFolder" : File.path
                dropEnabled: true
                onNavigateRequested: (target) => win.navigateFromBreadcrumb(target)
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
            anchors.top: toolbar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: statusBar.top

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
                                                    win.showSideMenu(quickSlot.item, "quick", sp.x, sp.y)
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
                                                    win.dragTargetLabel = quickSlot.item.name
                                                win.dragHintTarget(quickSlot.item ? quickSlot.item.name : "",
                                                                   drag.proposedAction)
                                            }
                                            onPositionChanged: (drag) => win.dragHintTarget(
                                                quickSlot.item ? quickSlot.item.name : "",
                                                drag.proposedAction)
                                            onExited: {
                                                if (quickSlot.item
                                                        && win.dragTargetLabel === quickSlot.item.name)
                                                    win.dragTargetLabel = ""
                                                win.dragHintExited()
                                            }
                                            onDropped: (drop) => {
                                                if (quickSlot.item && quickSlot.item.path)
                                                    win.acceptDrop(drop, quickSlot.item.path, false)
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
                            delegate: SideRow {
                                width: sideColumn.width
                                rowData: modelData
                                current: modelData && modelData.path === File.path
                                onActivated: {
                                    if (modelData)
                                        File.navigate(modelData.path)
                                }
                                onRightClicked: (lx, ly) => win.showSideMenu(modelData, "frequent", lx, ly)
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
                            delegate: SideRow {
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

            Rectangle {
                id: divider
                width: 1
                anchors.left: sidebar.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
            }

            Item {
                id: mainArea
                anchors.left: divider.right
                anchors.right: parent.right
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
                            if (win.recycleView)
                                win.dragHintRecycle()
                            else
                                win.dragHintTarget(win.dragTargetLabel, drag.proposedAction)
                        }
                        onPositionChanged: (drag) => {
                            if (win.recycleView)
                                win.dragHintRecycle()
                            else
                                win.dragHintTarget(win.currentFolderLabel(), drag.proposedAction)
                        }
                        onExited: {
                            if (win.dragTargetLabel === win.currentFolderLabel())
                                win.dragTargetLabel = ""
                            win.dragHintExited()
                        }
                        onDropped: (drop) => win.acceptDrop(drop, File.path, win.recycleView)
                    }

                    GridView {
                        id: grid
                        anchors.fill: parent
                        clip: true
                        model: File.model
                        readonly property int cols: Math.max(1,
                            Math.floor((width + 12) / (win.cardMinWidth + 12)))
                        cellWidth: Math.floor(width / cols)
                        cellHeight: win.cardHeight + 12
                        boundsBehavior: Flickable.StopAtBounds
                        cacheBuffer: 300
                        onCountChanged: {
                            win.hideCardTooltip()
                            if (win.pendingRevealRow >= 0) {
                                var r = win.pendingRevealRow
                                Qt.callLater(function() {
                                    if (win.pendingRevealRow === r)
                                        win.applyRevealRow(r)
                                })
                            }
                        }
                        onContentYChanged: win.hideCardTooltip()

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
                                showDeleted: win.recycleView
                                deletedText: cardSlot.deletedText
                                revealPulse: win.revealRow === cardSlot.index
                                renaming: win.renamePath === cardSlot.path
                                dragEnabled: win.renamePath.length === 0 && !win.marqueeActive
                                             && !win.marqueePressed
                                dragPaths: cardSlot.selected ? File.selectedPaths() : [cardSlot.path]
                                onHoverEntered: (gx, gy) => win.cardHoverEntered(cardSlot.path,
                                    cardSlot.createdText, cardSlot.modifiedText, gx, gy)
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
                                        if (card.dragging && dragPathsCopy && dragPathsCopy.length > 0)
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
                                    // §23.6: clicking the non-name area of an
                                    // already selected card deselects it; the
                                    // name area keeps slow-double-click rename.
                                    if (!ctrl && !shift && !onName
                                            && File.isPathSelected(cardSlot.path)) {
                                        File.deselectRow(cardSlot.index)
                                        return
                                    }
                                    File.selectRow(cardSlot.index, ctrl, shift)
                                    grid.currentIndex = cardSlot.index
                                    grid.forceActiveFocus()
                                }
                                onNameClicked: (ctrl, shift) => {
                                    win.handleNameClick(cardSlot.path)
                                }
                                onDoubleClicked: (ctrl, shift) => {
                                    win.hideCardTooltip()
                                    win.lastClickPath = ""
                                    // Ctrl+Shift+双击：仅本次以管理员身份运行（不改持久属性）。
                                    if (ctrl && shift && File.runAsAdminOnce(cardSlot.path))
                                        return
                                    File.selectRow(cardSlot.index, false, false)
                                    File.activateRow(cardSlot.index)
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
                                enabled: cardSlot.isDir && !win.recycleView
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
                    // selection (Feel shelf semantics); plain left click clears selection.
                    // Left press on a card falls through to FileCard (selection / drag / rename).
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
                                    // §23.7: Ctrl press on a card starts the
                                    // smudge paint selection and suppresses
                                    // FileCard drag/copy-drag entirely.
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
                                var clickPath = File.rowPath(idx)
                                if (!File.isPathSelected(clickPath)) {
                                    File.selectRow(idx, false, false)
                                    grid.currentIndex = idx
                                }
                                win.showContextMenu(clickPath, false, p.x, p.y)
                            } else {
                                if (win.renamePath.length > 0)
                                    win.commitRename()
                                File.clearSelection()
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
                        visible: File.loading || File.error.length > 0 || grid.count === 0
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: File.loading
                                ? "正在加载…"
                                : (File.error.length > 0
                                    ? File.error
                                    : (win.recycleView ? "回收站为空" : "此文件夹为空"))
                            color: File.error.length > 0 ? Expressive.error : Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                    }
                }
            }
        }

        // ---------------- status bar ----------------
        Item {
            id: statusBar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 30
            Text {
                id: statusLeft
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.right: parent.horizontalCenter
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: File.statusText
                elide: Text.ElideRight
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }
            Text {
                id: statusRight
                anchors.left: parent.horizontalCenter
                anchors.leftMargin: 8
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignRight
                text: File.selectedFullName.length > 0 ? File.selectedFullName : File.viewPathText
                elide: Text.ElideMiddle
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }
        }

        // ---------------- card hover tooltip: created / modified time ----------------
        Timer {
            id: cardHoverTimer
            interval: 300
            repeat: false
            onTriggered: {
                if (win.hoverCardPath.length === 0 || win.renamePath.length > 0
                        || win.menuOpen || win.marqueePressed || win.marqueeActive
                        || win.draggingCard !== null)
                    return
                win.hoverCardActive = true
            }
        }

        TextMetrics {
            id: fileTipCreatedMetrics
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
            font.weight: 500
            text: win.hoverCardCreatedLabel
        }
        TextMetrics {
            id: fileTipModifiedMetrics
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
            font.weight: 400
            text: win.hoverCardModifiedLabel
        }

        Rectangle {
            id: fileHoverTip
            visible: win.hoverCardActive && win.hoverCardPath.length > 0
                     && win.renamePath.length === 0 && !win.menuOpen
                     && !win.marqueePressed && !win.marqueeActive
                     && win.draggingCard === null
            z: 950
            width: Math.ceil(Math.min(300, Math.max(112,
                       Math.max(fileTipCreatedMetrics.advanceWidth,
                                fileTipModifiedMetrics.advanceWidth) + 24)))
            height: fileTipCol.implicitHeight + 20
            radius: Expressive.shapeMd
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
            x: (win.hoverCardX + 16 + width > surface.width - 8)
                ? Math.max(8, win.hoverCardX - width - 16)
                : Math.max(8, Math.min(win.hoverCardX + 16, surface.width - width - 8))
            y: (win.hoverCardY + 20 + height > surface.height - 8)
                ? Math.max(8, win.hoverCardY - height - 20)
                : Math.max(8, Math.min(win.hoverCardY + 20, surface.height - height - 8))

            Column {
                id: fileTipCol
                x: 12
                y: 10
                width: fileHoverTip.width - 24
                spacing: 4

                Text {
                    width: parent.width
                    text: win.hoverCardCreatedLabel
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                    font.weight: 500
                }

                Text {
                    width: parent.width
                    text: win.hoverCardModifiedLabel
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
            }
        }

        // ---------------- sidebar context menu (unpin / remove frequent) ----------------
        Item {
            id: sideMenuOverlay
            anchors.fill: parent
            z: 880
            visible: sideMenu.open || sideMenu.closing

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                onPressed: (mouse) => {
                    sideMenu.close()
                    mouse.accepted = true
                }
            }

            FileMenu {
                id: sideMenu
                menuWidth: 200
                items: win.sideMenuItems
                onTriggered: (id) => win.runSideMenuAction(id)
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
                onTriggered: (id) => win.runMenuAction(id, win.menuPath)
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

        Dialog {
            id: confirmDialog
            anchors.fill: parent
            z: 1000
            onAccepted: win.confirmAccepted()
            onCancelled: win.pendingAction = ""
        }

        // ---------------- frameless resize hot zones ----------------
        ResizeHandle {
            z: 850
            x: 0
            anchors.top: parent.top
            anchors.topMargin: 8
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 8
            width: 6
            edges: Qt.LeftEdge
            resizeCursor: Qt.SizeHorCursor
        }
        ResizeHandle {
            z: 850
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: 8
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 8
            width: 6
            edges: Qt.RightEdge
            resizeCursor: Qt.SizeHorCursor
        }
        ResizeHandle {
            z: 850
            y: 0
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.right: parent.right
            anchors.rightMargin: 8
            height: 5
            edges: Qt.TopEdge
            resizeCursor: Qt.SizeVerCursor
        }
        ResizeHandle {
            z: 850
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.right: parent.right
            anchors.rightMargin: 8
            height: 6
            edges: Qt.BottomEdge
            resizeCursor: Qt.SizeVerCursor
        }
        ResizeHandle {
            z: 850
            x: 0
            y: 0
            width: 8
            height: 8
            edges: Qt.LeftEdge | Qt.TopEdge
            resizeCursor: Qt.SizeFDiagCursor
        }
        ResizeHandle {
            z: 850
            anchors.right: parent.right
            y: 0
            width: 8
            height: 8
            edges: Qt.RightEdge | Qt.TopEdge
            resizeCursor: Qt.SizeBDiagCursor
        }
        ResizeHandle {
            z: 850
            x: 0
            anchors.bottom: parent.bottom
            width: 8
            height: 8
            edges: Qt.LeftEdge | Qt.BottomEdge
            resizeCursor: Qt.SizeBDiagCursor
        }
        ResizeHandle {
            z: 850
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            width: 8
            height: 8
            edges: Qt.RightEdge | Qt.BottomEdge
            resizeCursor: Qt.SizeFDiagCursor
        }

        // Visible window edge: one plain 1px boundary line so overlapping
        // white windows stay distinguishable. Drawn inside the window rect
        // (never eats snap/maximize geometry).
        Rectangle {
            id: windowEdge
            anchors.fill: parent
            z: 860
            enabled: false
            visible: !win.maximized
            radius: surface.radius
            color: "transparent"
            border.width: 1
            border.color: win.active
                ? Expressive.withAlpha(Expressive.content, 0.38)
                : Expressive.withAlpha(Expressive.content, 0.22)
        }
    }

    Connections {
        target: File
        function onPathChanged() {
            win.hideCardTooltip()
            win.lastClickPath = ""
            win.pendingNewFolderRename = false
            win.pendingRevealRow = -1
            win.revealRow = -1
            revealPulseTimer.stop()
            if (win.renamePath.length > 0)
                win.cancelRename()
        }
        function onRevealRequested(row) {
            win.applyRevealRow(row)
        }
        function onSortChanged() {
            win.hideCardTooltip()
        }
        function onSelectionChanged() {
            if (win.pendingNewFolderRename && File.selectedCount === 1
                    && !win.recycleView && win.renamePath.length === 0) {
                win.pendingNewFolderRename = false
                newFolderRenameTimer.stop()
                win.startRename(File.firstSelectedPath())
            }
        }
        function onShellContextItemsReady(requestId, items) {
            if (requestId !== win.menuRequestId)
                return
            if (!(contextMenu.open || contextMenu.closing))
                return
            win.menuItems = win.attachShellItems(win.menuBaseItems, items, false)
        }
    }

    // ---------------- shortcuts ----------------
    Shortcut {
        sequence: "Ctrl+L"
        enabled: !confirmDialog.open
        onActivated: breadcrumb.startEdit()
    }
    Shortcut {
        sequence: "F5"
        enabled: !confirmDialog.open
        onActivated: File.refresh()
    }
    Shortcut {
        sequence: "Alt+Left"
        enabled: !win.shortcutsBlocked
        onActivated: File.back()
    }
    Shortcut {
        sequence: "Alt+Right"
        enabled: !win.shortcutsBlocked
        onActivated: File.forward()
    }
    Shortcut {
        sequence: "Alt+Up"
        enabled: !win.shortcutsBlocked
        onActivated: File.up()
    }
    Shortcut {
        sequence: "Backspace"
        enabled: !win.shortcutsBlocked
        onActivated: File.up()
    }
    Shortcut {
        sequence: "Ctrl+A"
        enabled: !win.shortcutsBlocked
        onActivated: File.selectAll()
    }
    Shortcut {
        sequence: "Return"
        enabled: !win.shortcutsBlocked
        onActivated: File.openSelected()
    }
    Shortcut {
        sequence: "F2"
        enabled: !win.shortcutsBlocked && File.selectedCount === 1 && !win.recycleView
        onActivated: win.startRename(File.firstSelectedPath())
    }
    Shortcut {
        sequence: "Esc"
        enabled: !confirmDialog.open && win.renamePath.length === 0
        onActivated: {
            if (win.marqueePressed || win.marqueeActive)
                win.cancelMarquee()
            else if (sideMenu.open || sideMenu.closing)
                sideMenu.close()
            else if (contextMenu.open || contextMenu.closing)
                contextMenu.close()
            else if (sortMenu.open || sortMenu.closing)
                sortMenu.close()
            else if (quickArea.dragIndex >= 0)
                quickArea.cancelDrag()
            else
                File.clearSelection()
        }
    }
    Shortcut {
        sequence: "Ctrl+W"
        onActivated: App.closeFileWindow(win)
    }
    Shortcut {
        sequence: "Ctrl+Shift+C"
        enabled: !win.shortcutsBlocked
        onActivated: File.copyPath("")
    }
    Shortcut {
        sequence: "Ctrl+Shift+Return"
        enabled: !win.shortcutsBlocked && File.selectedCount > 0 && !win.recycleView
        onActivated: File.runAsAdminOnce(File.firstSelectedPath())
    }
    Shortcut {
        sequence: "Ctrl+Shift+N"
        enabled: !win.shortcutsBlocked && !win.recycleView
        onActivated: win.triggerNewFolder()
    }

    // Required clipboard / delete shortcuts (R0).
    Shortcut {
        sequence: "Ctrl+C"
        enabled: !win.shortcutsBlocked && File.selectedCount > 0 && !win.recycleView
        onActivated: File.copySelection()
    }
    Shortcut {
        sequence: "Ctrl+X"
        enabled: !win.shortcutsBlocked && File.selectedCount > 0 && !win.recycleView
        onActivated: File.cutSelection()
    }
    Shortcut {
        sequence: "Ctrl+V"
        enabled: !win.shortcutsBlocked && !win.recycleView
        onActivated: File.paste()
    }
    Shortcut {
        sequence: "Delete"
        enabled: !win.shortcutsBlocked && File.selectedCount > 0
        onActivated: win.requestDelete(false)
    }
    Shortcut {
        sequence: "Shift+Delete"
        enabled: !win.shortcutsBlocked && File.selectedCount > 0
        onActivated: win.requestDelete(true)
    }
    Shortcut {
        sequence: "Ctrl+Z"
        enabled: !win.shortcutsBlocked && File.canUndo
        onActivated: File.undoLastAction()
    }
}
