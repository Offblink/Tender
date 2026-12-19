import QtQuick
import QtQuick.Window
import Tender

// Windowed ConPTY terminal (Task-Manager style floating window, not a
// full-screen PageWindow page). Frameless custom title bar, 8 resize edges,
// Tender open/close/minimize/maximize/snap animations and Win+Arrow snap.
Window {
    id: win
    objectName: "terminalWindow"
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    visibility: Window.Hidden
    width: 960
    height: 620
    minimumWidth: 560
    minimumHeight: 360
    title: "终端"

    property bool maximized: false
    property bool snapped: false
    property bool maxAnimating: false
    property bool closingRequested: false
    property bool minimizeRequested: false
    property bool wasMinimized: false
    property int openDuration: 280
    property rect normalGeometry: Qt.rect(0, 0, 960, 620)
    property real dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1.0
    property int desiredCols: 80
    property int desiredRows: 24

    function cancelMaxAnimation() {
        if (!win.maxAnimating)
            return
        maxAnim.stop()
        win.maxAnimating = false
        surface.scale = 1
        surface.opacity = 1
    }

    function applyMaxGeometry(newMax, target, oldRect) {
        if (newMax)
            win.normalGeometry = oldRect
        win.maximized = newMax
        win.snapped = false
        win.x = target.x
        win.y = target.y
        win.width = target.width
        win.height = target.height
    }

    function applySnapGeometry(target) {
        win.cancelMaxAnimation()
        if (!win.snapped && !win.maximized)
            win.normalGeometry = Qt.rect(win.x, win.y, win.width, win.height)
        win.maximized = false
        win.snapped = true
        win.x = target.x
        win.y = target.y
        win.width = target.width
        win.height = target.height
    }

    // Win+Left/Right: snap to half; Win+Up: maximize; Win+Down: restore /
    // un-snap / minimize — same semantics as the Tender file window.
    function snapWindow(direction) {
        if (direction === "left" || direction === "right") {
            if (win.maxAnimating)
                return
            const avail = App.screenAvailableGeometry(win.x + win.width / 2,
                                                      win.y + win.height / 2)
            const w = Math.max(win.minimumWidth, Math.floor(avail.width / 2))
            const h = Math.max(win.minimumHeight, avail.height)
            const target = Qt.rect(direction === "left" ? avail.x : avail.x + avail.width - w,
                                   avail.y, w, h)
            win.applySnapGeometry(target)
            if (!App.reducedMotion) {
                win.maxAnimating = true
                maxAnim.stop()
                surface.scale = 1.02
                surface.opacity = 0.92
                maxAnim.start()
            }
        } else if (direction === "up") {
            if (!win.maximized) {
                const prevNormal = win.normalGeometry
                const wasSnapped = win.snapped
                win.toggleMaximize()
                if (wasSnapped) {
                    win.normalGeometry = prevNormal
                    win.snapped = false
                }
            }
        } else if (direction === "down") {
            if (win.maximized) {
                win.toggleMaximize()
            } else if (win.snapped) {
                const target = win.normalGeometry
                win.cancelMaxAnimation()
                win.snapped = false
                win.maximized = false
                win.x = target.x
                win.y = target.y
                win.width = target.width
                win.height = target.height
            } else {
                win.playMinimize()
            }
        }
        win.syncMetrics()
    }

    function toggleMaximize() {
        if (win.maxAnimating)
            return
        const oldRect = Qt.rect(win.x, win.y, win.width, win.height)
        const newMax = !win.maximized
        let target
        if (newMax)
            target = App.screenAvailableGeometry(oldRect.x + oldRect.width / 2,
                                                 oldRect.y + oldRect.height / 2)
        else
            target = win.normalGeometry
        applyMaxGeometry(newMax, target, oldRect)
        win.syncMetrics()
        if (App.reducedMotion)
            return
        win.maxAnimating = true
        maxAnim.stop()
        surface.scale = newMax ? 0.97 : 1.03
        surface.opacity = 0.9
        maxAnim.start()
    }

    // Pure scene-graph settle (<=130ms): geometry already landed in one step.
    ParallelAnimation {
        id: maxAnim
        NumberAnimation {
            target: surface
            property: "scale"
            to: 1
            duration: 120
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: surface
            property: "opacity"
            to: 1
            duration: 120
            easing.type: Easing.OutCubic
        }
        onStopped: win.maxAnimating = false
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
            App.finishCloseTerminal()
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
                App.finishCloseTerminal()
        }
    }

    onVisibleChanged: {
        if (visible) {
            win.closingRequested = false
            if (!win.wasMinimized)
                win.playOpen(false)
            Terminal.dpr = win.dpr
            syncMetrics()
            if (termFocus)
                termFocus.forceActiveFocus()
        } else {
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
            win.cancelMaxAnimation()
            win.playOpen(true)
        }
    }
    onActiveChanged: {
        if (active && termFocus)
            termFocus.forceActiveFocus()
    }
    onWidthChanged: syncMetrics()
    onHeightChanged: syncMetrics()
    onClosing: function(close) {
        close.accepted = false
        App.closeTerminal()
    }

    Component.onCompleted: {
        Terminal.dpr = win.dpr
        syncMetrics()
    }

    function syncMetrics() {
        if (termHost.width <= 0 || termHost.height <= 0)
            return
        var cw = Math.max(1, Terminal.cellWidth)
        var ch = Math.max(1, Terminal.cellHeight)
        var c = Math.max(20, Math.floor((termHost.width - 8) / cw))
        var r = Math.max(5, Math.floor((termHost.height - 8) / ch))
        if (c !== desiredCols || r !== desiredRows
                || c !== Terminal.columns || r !== Terminal.rows) {
            desiredCols = c
            desiredRows = r
            Terminal.resize(c, r)
        }
    }

    function restart() {
        Terminal.start("", "")
        if (termFocus)
            termFocus.forceActiveFocus()
        syncMetrics()
    }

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

    component TitleButton: MouseArea {
        id: tb
        property string label: ""
        property bool isClose: false
        property bool showGlyphOnly: false
        width: showGlyphOnly ? 36 : Math.max(44, tbLabel.implicitWidth + 20)
        height: 30
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeFull
            color: tb.containsMouse
                ? (tb.isClose ? Expressive.error
                              : Expressive.withAlpha(Expressive.content, 0.10))
                : "transparent"
            Behavior on color {
                ColorAnimation {
                    duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                }
            }
        }
        Text {
            id: tbLabel
            anchors.centerIn: parent
            text: tb.label
            color: tb.containsMouse && tb.isClose
                ? Expressive.contentError
                : Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: tb.showGlyphOnly ? 14 : Expressive.type.labelMedium.size
        }
    }

    Item {
        id: root
        anchors.fill: parent

        Rectangle {
            id: surface
            anchors.fill: parent
            radius: (win.maximized || win.snapped) ? 0 : Expressive.shapeXl
            color: Expressive.surface
            border.width: 1
            border.color: win.active
                ? Expressive.withAlpha(App.accentColor, 0.45)
                : Expressive.withAlpha(Expressive.outlineVariant, 0.55)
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

                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    onPressed: (mouse) => {
                        if (mouse.button === Qt.LeftButton && !win.maximized
                                && !win.maxAnimating)
                            win.startSystemMove()
                    }
                    onDoubleClicked: {
                        if (!win.maxAnimating)
                            win.toggleMaximize()
                    }
                }

                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 14
                    anchors.right: windowButtons.left
                    anchors.rightMargin: 10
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
                        text: "终端"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                        font.weight: 600
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(0, parent.width - 90)
                        text: (Terminal.title.length > 0 ? Terminal.title : "cmd.exe")
                              + " · " + Terminal.columns + "×" + Terminal.rows
                              + (Terminal.running ? "" : " · 已退出")
                        elide: Text.ElideMiddle
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }

                Row {
                    id: windowButtons
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    TitleButton {
                        label: "重启"
                        onClicked: win.restart()
                    }
                    TitleButton {
                        label: "复制"
                        onClicked: Terminal.copyScreenText()
                    }
                    TitleButton {
                        label: "—"
                        showGlyphOnly: true
                        onClicked: win.playMinimize()
                    }
                    TitleButton {
                        label: win.maximized ? "❐" : "□"
                        showGlyphOnly: true
                        onClicked: win.toggleMaximize()
                    }
                    TitleButton {
                        label: "✕"
                        showGlyphOnly: true
                        isClose: true
                        onClicked: App.closeTerminal()
                    }
                }
            }

            // ---------------- terminal surface ----------------
            Rectangle {
                id: termHost
                anchors.top: titleBar.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                anchors.bottomMargin: 12
                anchors.topMargin: 2
                radius: 10
                color: "#0c0c0c"
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.45)
                clip: true
                onWidthChanged: win.syncMetrics()
                onHeightChanged: win.syncMetrics()

                Image {
                    id: termImage
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.verticalCenter: parent.verticalCenter
                    width: Terminal.columns * Terminal.cellWidth
                    height: Terminal.rows * Terminal.cellHeight
                    source: "image://terminal/screen?" + Terminal.revision
                    cache: false
                    asynchronous: false
                    smooth: true
                }

                Item {
                    id: termFocus
                    anchors.fill: parent
                    focus: true
                    Keys.onPressed: (event) => {
                        if (event.isAutoRepeat && (event.key === Qt.Key_Control
                                                   || event.key === Qt.Key_Shift
                                                   || event.key === Qt.Key_Alt))
                            return
                        if (Terminal.handleKey(event.key, event.modifiers, event.text))
                            event.accepted = true
                    }
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        hoverEnabled: false
                        onClicked: termFocus.forceActiveFocus()
                        onWheel: (wheel) => {
                            Terminal.scrollBy(wheel.angleDelta.y > 0 ? 3 : -3)
                        }
                    }
                }

                Rectangle {
                    visible: Terminal.scrollOffset > 0
                    z: 5
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.rightMargin: 14
                    anchors.bottomMargin: 14
                    width: scrollLabel.implicitWidth + 24
                    height: 28
                    radius: 14
                    color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.92)
                    border.width: 1
                    border.color: Expressive.withAlpha(App.accentColor, 0.5)

                    Text {
                        id: scrollLabel
                        anchors.centerIn: parent
                        text: "历史 +" + Terminal.scrollOffset + " 行 · 滚轮向下回到末尾"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }
                }

                Rectangle {
                    visible: !Terminal.running && Terminal.error.length === 0
                    z: 5
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 16
                    width: exitRow.implicitWidth + 28
                    height: 32
                    radius: 16
                    color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.94)
                    border.width: 1
                    border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.7)

                    Row {
                        id: exitRow
                        anchors.centerIn: parent
                        spacing: 10
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "终端进程已退出"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "重新启动"
                            color: App.accentColor
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                            font.weight: 600
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: win.restart()
                            }
                        }
                    }
                }

                Rectangle {
                    visible: Terminal.error.length > 0
                    z: 6
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 60, errLabel.implicitWidth + 40)
                    height: errLabel.implicitHeight + 30
                    radius: 12
                    color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.96)
                    border.width: 1
                    border.color: Expressive.error

                    Text {
                        id: errLabel
                        anchors.centerIn: parent
                        width: parent.width - 36
                        text: Terminal.error
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                        color: Expressive.error
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                }
            }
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
            height: 4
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
            height: 5
            edges: Qt.BottomEdge
            resizeCursor: Qt.SizeVerCursor
        }
        ResizeHandle {
            z: 860
            x: 0
            y: 0
            width: 8
            height: 8
            edges: Qt.LeftEdge | Qt.TopEdge
            resizeCursor: Qt.SizeFDiagCursor
        }
        ResizeHandle {
            z: 860
            anchors.right: parent.right
            y: 0
            width: 8
            height: 8
            edges: Qt.RightEdge | Qt.TopEdge
            resizeCursor: Qt.SizeBDiagCursor
        }
        ResizeHandle {
            z: 860
            x: 0
            anchors.bottom: parent.bottom
            width: 8
            height: 8
            edges: Qt.LeftEdge | Qt.BottomEdge
            resizeCursor: Qt.SizeBDiagCursor
        }
        ResizeHandle {
            z: 860
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            width: 8
            height: 8
            edges: Qt.RightEdge | Qt.BottomEdge
            resizeCursor: Qt.SizeFDiagCursor
        }
    }
}
