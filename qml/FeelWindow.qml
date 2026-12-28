import QtQuick
import QtQuick.Window
import Tender

// Standalone Feel media viewer window (mirrors FileWindow's window model:
// frameless surface, title-bar drag, edge snap preview, Win+Arrow snapWindow,
// maximize/fullscreen geometry interpolation via App.animateWindowGeometry).
Window {
    id: win
    objectName: "feelWindow"
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    visibility: Window.Hidden
    width: 1180
    height: 780
    minimumWidth: 760
    minimumHeight: 520
    title: "媒体查看器" + (Feel.fileName.length > 0 ? " — " + Feel.fileName : "")

    property bool closingRequested: false
    property bool minimizeRequested: false
    property bool wasMinimized: false
    property bool maximized: false
    property bool maxAnimating: false
    property bool snapped: false
    property bool fullscreen: false
    property rect normalGeometry: Qt.rect(0, 0, 1180, 780)
    property bool geometrySyncSuppressed: false
    property int openDuration: 280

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

    function geometryNearHalf(a, b, tol) {
        return Math.abs(a.x - b.x) <= tol && Math.abs(a.y - b.y) <= tol
            && Math.abs(a.width - b.width) <= tol
            && Math.abs(a.height - b.height) <= Math.max(tol, 12)
    }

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
            Qt.rect(avail.x, avail.y, winW, winH),
            Qt.rect(avail.x + avail.width - winW, avail.y, winW, winH),
            Qt.rect(avail.x, avail.y, dragW, fullH),
            Qt.rect(avail.x + avail.width - halfW, avail.y, dragW, fullH),
            Qt.rect(avail.x, avail.y, assistW, winH),
            Qt.rect(avail.x + assistHalfW, avail.y, assistW, winH),
            Qt.rect(avail.x, avail.y, halfW, fullH),
            Qt.rect(avail.x + avail.width - halfW, avail.y, halfW, fullH)
        ]
        for (let i = 0; i < halfTargets.length; ++i) {
            if (geometryNearHalf(cur, halfTargets[i], tol))
                return true
        }
        const targets = [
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

    function syncNativeGeometryState() {
        if (!win.visible || win.closingRequested || win.maxAnimating
                || win.geometrySyncSuppressed || win.fullscreen)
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
        surface.opacity = 1
        maxAnim.start()
    }

    function applyMaxGeometry(newMax, target, oldRect) {
        if (newMax)
            win.normalGeometry = oldRect
        win.maximized = newMax
        win.snapped = false
        win.fullscreen = false
        animateGeometryTo(target, newMax ? "maximize" : "restore")
    }

    function applySnapGeometry(target) {
        if (!win.snapped && !win.maximized && !win.maxAnimating && !win.fullscreen)
            win.normalGeometry = Qt.rect(win.x, win.y, win.width, win.height)
        leaveNativeMaximize()
        win.maximized = false
        win.snapped = true
        win.fullscreen = false
        animateGeometryTo(target, "restore")
    }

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
        if (win.fullscreen) {
            const restore = win.normalGeometry
            win.fullscreen = false
            win.maximized = false
            win.snapped = false
            animateGeometryTo(restore, "restore")
            return ""
        }
        if (direction === "left" || direction === "right") {
            const avail = App.screenAvailableGeometry(win.x + win.width / 2,
                                                      win.y + win.height / 2)
            const cur = Qt.rect(win.x, win.y, win.width, win.height)
            const side = (win.snapped && !win.maximized) ? horizontalSnapSide(avail, cur) : ""
            if (side.length > 0 && side !== direction) {
                const target = win.normalGeometry
                win.maximized = false
                win.snapped = false
                leaveNativeMaximize()
                animateGeometryTo(target, "restore")
                return ""
            }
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
        if (win.fullscreen) {
            win.toggleFullscreen()
            return
        }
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

    function toggleFullscreen() {
        const oldRect = Qt.rect(win.x, win.y, win.width, win.height)
        if (!win.fullscreen) {
            if (!win.maximized && !win.snapped)
                win.normalGeometry = oldRect
            else if (!win.normalGeometry || win.normalGeometry.width < 200)
                win.normalGeometry = oldRect
            const avail = App.screenAvailableGeometry(oldRect.x + oldRect.width / 2,
                                                      oldRect.y + oldRect.height / 2)
            win.leaveNativeMaximize()
            win.maximized = false
            win.snapped = false
            win.fullscreen = true
            animateGeometryTo(avail, "maximize")
        } else {
            const target = win.normalGeometry
            win.fullscreen = false
            win.maximized = false
            win.snapped = false
            win.leaveNativeMaximize()
            animateGeometryTo(target, "restore")
        }
    }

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
            App.finishCloseFeelWindow(win)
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

    onClosing: function(close) {
        close.accepted = false
        App.closeFeelWindow(win)
    }

    onFullscreenChanged: {
        if (contentLoader.item)
            contentLoader.item.fullscreenMode = win.fullscreen
    }

    Connections {
        target: Feel
        function onCurrentChanged() {
            if (win.width > 0)
                win.title = "媒体查看器" + (Feel.fileName.length > 0 ? " — " + Feel.fileName : "")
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
                App.finishCloseFeelWindow(win)
        }
    }

    Rectangle {
        id: surface
        anchors.fill: parent
        radius: (win.maximized || win.snapped || win.fullscreen) ? 0 : Expressive.shapeXl
        color: Expressive.surface
        clip: true
        opacity: 0
        scale: 1
        transformOrigin: Item.Center

        Behavior on radius {
            enabled: !App.reducedMotion
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }

        Rectangle {
            id: titleBar
            visible: !win.fullscreen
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
                    kind: "feel"
                }
                TenderText {
                    role: "bodyMedium"
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 30
                    text: win.title
                    elide: Text.ElideRight
                    color: Expressive.content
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
                        { glyph: (win.maximized || win.fullscreen) ? "❐" : "□", action: "max" },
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
                                    App.closeFeelWindow(win)
                            }
                        }
                    }
                }
            }
        }

        Loader {
            id: contentLoader
            anchors.top: win.fullscreen ? parent.top : titleBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            source: "pages/FeelPage.qml"
            onLoaded: {
                if (item) {
                    item.fullscreenMode = win.fullscreen
                    item.fullscreenToggleRequested.connect(win.toggleFullscreen)
                }
            }
        }

        // frameless resize hot zones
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
            blocked: win.maximized || win.fullscreen || win.maxAnimating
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
            blocked: win.maximized || win.fullscreen || win.maxAnimating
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
            blocked: win.maximized || win.fullscreen || win.maxAnimating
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
            blocked: win.maximized || win.fullscreen || win.maxAnimating
        }
        ResizeHandle {
            z: 850
            x: 0
            y: 0
            width: 8
            height: 8
            edges: Qt.LeftEdge | Qt.TopEdge
            resizeCursor: Qt.SizeFDiagCursor
            blocked: win.maximized || win.fullscreen || win.maxAnimating
        }
        ResizeHandle {
            z: 850
            anchors.right: parent.right
            y: 0
            width: 8
            height: 8
            edges: Qt.RightEdge | Qt.TopEdge
            resizeCursor: Qt.SizeBDiagCursor
            blocked: win.maximized || win.fullscreen || win.maxAnimating
        }
        ResizeHandle {
            z: 850
            x: 0
            anchors.bottom: parent.bottom
            width: 8
            height: 8
            edges: Qt.LeftEdge | Qt.BottomEdge
            resizeCursor: Qt.SizeBDiagCursor
            blocked: win.maximized || win.fullscreen || win.maxAnimating
        }
        ResizeHandle {
            z: 850
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            width: 8
            height: 8
            edges: Qt.RightEdge | Qt.BottomEdge
            resizeCursor: Qt.SizeFDiagCursor
            blocked: win.maximized || win.fullscreen || win.maxAnimating
        }

        Rectangle {
            id: windowEdge
            anchors.fill: parent
            z: 860
            enabled: false
            visible: !win.maximized && !win.fullscreen
            radius: surface.radius
            color: "transparent"
            border.width: 1
            border.color: win.active
                ? Expressive.withAlpha(Expressive.content, 0.38)
                : Expressive.withAlpha(Expressive.content, 0.20)
        }
    }

    Shortcut {
        sequence: "Ctrl+W"
        onActivated: App.closeFeelWindow(win)
    }
}
