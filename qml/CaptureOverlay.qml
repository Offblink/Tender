import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win

    component OverlayButton: Rectangle {
        id: b
        property string label: ""
        property bool active: false
        property bool enabled: true
        property string colorHex: ""
        signal clicked()

        implicitWidth: Math.max(36, lbl.implicitWidth + (colorHex.length > 0 ? 40 : 22))
        implicitHeight: 34
        radius: 17
        opacity: enabled ? 1.0 : 0.42
        color: active ? App.accentColor
                      : (mouse.containsMouse ? Expressive.surfaceContainerHighest
                                             : Expressive.surfaceContainerHigh)
        border.width: 1
        border.color: active ? "transparent" : Expressive.withAlpha(Expressive.outlineVariant, 0.55)

        Rectangle {
            visible: b.colorHex.length > 0
            width: 14
            height: 14
            radius: 7
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            color: b.colorHex
            border.width: 1
            border.color: Expressive.withAlpha("#000000", 0.45)
        }

        Text {
            id: lbl
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: b.colorHex.length > 0 ? 7 : 0
            text: b.label
            color: b.active ? App.onAccentColor : Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
            Behavior on color { ColorAnimation { duration: App.reducedMotion ? 1 : 160 } }
        }

        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: if (b.enabled) b.clicked()
        }
    }

    // M3 Expressive "droplet" segmented bar: a shared indicator stretches
    // toward the newly selected segment and settles with a small overshoot.
    component DropletBar: Rectangle {
        id: db
        property var labels: []
        property var glyphs: []
        property var badges: []
        property int current: 0
        signal selected(int index)
        signal hovered(int index)

        function glyphAt(i) {
            return (i >= 0 && i < glyphs.length && glyphs[i]) ? String(glyphs[i]) : ""
        }
        function badgeAt(i) {
            return (i >= 0 && i < badges.length && badges[i]) ? String(badges[i]) : ""
        }

        implicitWidth: row.implicitWidth + 8
        implicitHeight: 38
        radius: 19
        color: Expressive.surfaceContainer
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.4)

        property real targetX: 4
        property real targetW: 60

        function itemFor(i) {
            var kids = row.children
            for (var k = 0; k < kids.length; ++k) {
                if (kids[k] && kids[k].idx === i)
                    return kids[k]
            }
            return null
        }

        function refreshTargets(animate) {
            var it = itemFor(current)
            if (!it)
                return
            var nx = row.x + it.x
            var nw = it.width
            targetX = nx
            targetW = nw
            if (!animate || App.reducedMotion) {
                drop.x = nx
                drop.width = nw
                return
            }
            dropAnim.restart()
        }

        onCurrentChanged: Qt.callLater(function() { refreshTargets(true) })
        onLabelsChanged: Qt.callLater(function() { refreshTargets(false) })
        Component.onCompleted: Qt.callLater(function() { refreshTargets(false) })

        Rectangle {
            id: drop
            height: 30
            y: 4
            radius: 15
            color: App.accentColor
            x: 4
            width: 60
        }

        SequentialAnimation {
            id: dropAnim
            ParallelAnimation {
                NumberAnimation {
                    target: drop; property: "x"; duration: 260
                    easing.type: Easing.OutCubic; to: db.targetX
                }
                NumberAnimation {
                    target: drop; property: "width"; duration: 170
                    easing.type: Easing.OutCubic; to: db.targetW * 1.22
                }
            }
            NumberAnimation {
                target: drop; property: "width"; duration: 120
                easing.type: Easing.OutBack; easing.overshoot: 1.04; to: db.targetW
            }
        }

        Row {
            id: row
            anchors.centerIn: parent
            spacing: 4
            Repeater {
                model: db.labels
                Item {
                    property int idx: index
                    width: db.glyphAt(index).length > 0 ? 44 : Math.max(44, lbl.implicitWidth + 24)
                    height: 30
                    Text {
                        id: lbl
                        anchors.centerIn: parent
                        visible: db.glyphAt(index).length === 0
                        text: modelData
                        color: db.current === index ? App.onAccentColor : Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        Behavior on color { ColorAnimation { duration: App.reducedMotion ? 1 : 160 } }
                    }
                    Item {
                        visible: db.glyphAt(index).length > 0
                        anchors.centerIn: parent
                        width: 24
                        height: 24
                        Text {
                            anchors.centerIn: parent
                            text: db.glyphAt(index)
                            color: db.current === index ? App.onAccentColor : Expressive.content
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 16
                            Behavior on color { ColorAnimation { duration: App.reducedMotion ? 1 : 160 } }
                        }
                        Text {
                            visible: db.badgeAt(index).length > 0
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.rightMargin: -3
                            anchors.bottomMargin: -3
                            text: db.badgeAt(index)
                            color: db.current === index ? App.onAccentColor : Expressive.content
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 9
                            Behavior on color { ColorAnimation { duration: App.reducedMotion ? 1 : 160 } }
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: db.selected(index)
                        onEntered: db.hovered(index)
                        onExited: db.hovered(-1)
                    }
                }
            }
        }
    }

    objectName: "captureOverlayWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden
    onVisibleChanged: if (!win.visible) {
        win.scrollShrunk = false
        win.discardConfirmOpen = false
    }
    x: 0
    y: 0
    width: 800
    height: 600

    // Set by ShellController from CaptureService screen layout (physical px).
    property int overlayScreenIndex: 0
    property int physX: 0
    property int physY: 0
    property int physW: 1920
    property int physH: 1080
    property real overlayDpr: 1.0

    readonly property bool isPrimary: Capture.primaryScreenIndex === overlayScreenIndex
    readonly property string captureState: Capture.state
    readonly property bool isSelecting: captureState === "selecting"
    readonly property bool isEditing: captureState === "editing"
    readonly property bool isCountdown: captureState === "countdown"
    readonly property bool isRecording: captureState === "recording"
    readonly property bool isOcrRunning: captureState === "ocrRunning"
    readonly property bool isOcrResult: captureState === "ocrResult"
    readonly property bool isScrolling: captureState === "scrolling"
    readonly property var modeHints: ["截屏", "录屏", "OCR", "滚动截屏"]
    property int hoveredModeIndex: -1
    property bool scrollShrunk: false

    // Selection / tool drag state (physical coordinates).
    property string selDragMode: ""
    property var selDragStart: null
    property var selDragCurrent: null
    property string toolDragMode: ""
    property var dragStart: null
    property var dragCurrent: null
    property var penPoints: []
    property var eraseLast: null
    property int textDragIndex: -1
    property bool textDragFromTool: false
    property var textDragStart: null
    property var textDragDelta: ({ x: 0, y: 0 })
    property var mousePhys: ({ x: 0, y: 0 })

    // Floating bar drag state: selecting top capsule (persisted via
    // Capture.topBarPos) and editing toolbar (offset from its selection dock,
    // reset when leaving editing).
    property real topBarDragX: NaN
    property real topBarDragY: NaN
    property bool editorBarDragging: false
    property real editorBarPressX: 0
    property real editorBarPressY: 0
    property real editorBarStartX: 4
    property real editorBarStartY: 4
    property real editorBarOffX: 0
    property real editorBarOffY: 0
    readonly property real screenLogicalX: physX / overlayDpr
    readonly property real screenLogicalY: physY / overlayDpr

    property int pressedHwnd: 0
    property bool pressedMoved: false

    property bool textEditing: false
    property int textEditIndex: -1
    property real textPhysX: 0
    property real textPhysY: 0

    property bool windowDropdownOpen: false
    property string windowFilter: ""
    property string popover: ""
    // Esc while recording no longer discards silently: it opens a confirm
    // card under the rec bar (Enter discards, Esc resumes).
    property bool discardConfirmOpen: false

    // During recording the desktop must stay interactive: shrink this
    // topmost window to just the floating control bar so the rest of the
    // screen routes clicks to whatever is underneath.
    function fitToRecordingBar() {
        if (!win.isRecording)
            return
        if (!win.isPrimary) {
            win.hide()
            return
        }
        var sx = win.physX / win.overlayDpr
        var sy = win.physY / win.overlayDpr
        var sw = win.physW / win.overlayDpr
        var sh = win.physH / win.overlayDpr
        // Esc-while-recording confirmation: park the window exactly on the
        // card and center the card in the recorded region (both axes).
        if (win.discardConfirmOpen) {
            var cw = Math.ceil(discardConfirm.width)
            var ch = Math.ceil(discardConfirm.height)
            if (cw < 80 || ch < 24)
                return
            var sel = Capture.selection
            var selCx = win.toLocalX(sel.x + sel.width / 2)
            var selCy = win.toLocalY(sel.y + sel.height / 2)
            var cmaxX = Math.round(sx + Math.max(0, sw - cw))
            var cmaxY = Math.round(sy + Math.max(0, sh - ch))
            var cxPos = Math.round(sx + selCx - cw / 2)
            var cyPos = Math.round(sy + selCy - ch / 2)
            cxPos = Math.min(Math.max(cxPos, Math.round(sx)), cmaxX)
            cyPos = Math.min(Math.max(cyPos, Math.round(sy)), cmaxY)
            win.minimumWidth = cw
            win.maximumWidth = cw
            win.minimumHeight = ch
            win.maximumHeight = ch
            win.width = cw
            win.height = ch
            win.x = cxPos
            win.y = cyPos
            return
        }
        var bw = Math.ceil(recBar.width)
        var bh = Math.ceil(recBar.height)
        if (bw < 80 || bh < 24)
            return
        var maxX = Math.round(sx + Math.max(0, sw - bw))
        var maxY = Math.round(sy + Math.max(0, sh - bh))
        var x = Math.round(sx + (sw - bw) / 2)
        var y = Math.round(sy + 20)
        var saved = Capture.recordBarPos
        if (saved && saved.x > -90000 && saved.y > -90000) {
            x = Math.min(Math.max(Math.round(saved.x), Math.round(sx)), maxX)
            y = Math.min(Math.max(Math.round(saved.y), Math.round(sy)), maxY)
        }
        win.minimumWidth = bw
        win.maximumWidth = bw
        win.minimumHeight = bh
        win.maximumHeight = bh
        win.width = bw
        win.height = bh
        win.x = x
        win.y = y
    }

    // While a long screenshot scrolls, the full-screen overlay shrinks to the
    // progress bar so the target window is visible and stays interactive.
    function fitToScrollBar() {
        if (!win.isScrolling)
            return
        win.scrollShrunk = true
        if (!win.isPrimary) {
            win.hide()
            return
        }
        var bw = Math.ceil(scrollBar.width)
        var bh = Math.ceil(scrollBar.height)
        if (bw < 80 || bh < 24)
            return
        var sx = win.physX / win.overlayDpr
        var sy = win.physY / win.overlayDpr
        var sw = win.physW / win.overlayDpr
        var sh = win.physH / win.overlayDpr
        var x = Math.round(sx + Math.max(0, (sw - bw) / 2))
        var y = Math.round(sy + 20)
        win.minimumWidth = bw
        win.maximumWidth = bw
        win.minimumHeight = bh
        win.maximumHeight = bh
        win.width = bw
        win.height = bh
        win.x = x
        win.y = y
    }

    function restoreFromScrollBar() {
        if (!win.scrollShrunk)
            return
        win.scrollShrunk = false
        var sx = win.physX / win.overlayDpr
        var sy = win.physY / win.overlayDpr
        var sw = win.physW / win.overlayDpr
        var sh = win.physH / win.overlayDpr
        win.minimumWidth = 0
        win.maximumWidth = 16777215
        win.minimumHeight = 0
        win.maximumHeight = 16777215
        win.x = Math.round(sx)
        win.y = Math.round(sy)
        win.width = Math.round(sw)
        win.height = Math.round(sh)
        win.show()
        win.raise()
        rootItem.forceActiveFocus()
    }

    readonly property bool hasSelection: Capture.hasSelection
    readonly property real selCenterLocalX: Capture.hasSelection
        ? toLocalX(Capture.selection.x + Capture.selection.width / 2) : -1
    readonly property real selCenterLocalY: Capture.hasSelection
        ? toLocalY(Capture.selection.y + Capture.selection.height / 2) : -1
    readonly property bool selectionCenterHere: Capture.hasSelection
        && selCenterLocalX >= 0 && selCenterLocalX <= width
        && selCenterLocalY >= 0 && selCenterLocalY <= height
    readonly property bool selectionOnThisScreen: Capture.hasSelection
        && Capture.selection.x + Capture.selection.width > physX
        && Capture.selection.x < physX + physW
        && Capture.selection.y + Capture.selection.height > physY
        && Capture.selection.y < physY + physH
    property real pressPhysX: 0
    property real pressPhysY: 0

    function editorBarTargetX(barWidth) {
        if (!Capture.hasSelection)
            return Math.max(8, (width - barWidth) / 2)
        var cx = toLocalX(Capture.selection.x + Capture.selection.width / 2)
        return Math.max(8, Math.min(width - barWidth - 8, cx - barWidth / 2))
    }

    function editorBarTargetY(barHeight) {
        if (!Capture.hasSelection)
            return Math.max(8, height - barHeight - 24)
        var top = toLocalY(Capture.selection.y)
        var bottom = toLocalY(Capture.selection.y + Capture.selection.height)
        var gap = 10
        var below = bottom + gap
        if (below + barHeight <= height - 8)
            return below
        var above = top - barHeight - gap
        if (above >= 8)
            return above
        return Math.max(8, Math.min(height - barHeight - 8, below))
    }

    function popoverTargetY(barY, barH, popH) {
        var above = barY - popH - 10
        if (above >= 8)
            return above
        return Math.min(height - popH - 8, barY + barH + 10)
    }

    property var filteredWindows: {
        var out = []
        var list = Capture.windowList || []
        var q = windowFilter.trim().toLowerCase()
        for (var i = 0; i < list.length; ++i) {
            var w = list[i]
            if (q.length === 0
                || (w.title || "").toLowerCase().indexOf(q) >= 0
                || (w.process || "").toLowerCase().indexOf(q) >= 0) {
                out.push(w)
            }
        }
        return out
    }

    function toPhysX(lx) { return physX + lx * overlayDpr }
    function toPhysY(ly) { return physY + ly * overlayDpr }
    function toLocalX(px) { return (px - physX) / overlayDpr }
    function toLocalY(py) { return (py - physY) / overlayDpr }

    function formatDuration(ms) {
        var total = Math.max(0, Math.floor(ms / 1000))
        var h = Math.floor(total / 3600)
        var m = Math.floor((total % 3600) / 60)
        var s = total % 60
        var mm = (m < 10 ? "0" : "") + m
        var ss = (s < 10 ? "0" : "") + s
        if (h > 0)
            return h + ":" + mm + ":" + ss
        return mm + ":" + ss
    }

    function cycleMode() {
        var modes = ["screenshot", "record", "ocr", "scroll"]
        var i = modes.indexOf(Capture.mode)
        Capture.setMode(modes[(i + 1) % modes.length])
    }

    function pointInSelection(px, py) {
        if (!Capture.hasSelection)
            return false
        var s = Capture.selection
        return px >= s.x && px <= s.x + s.width && py >= s.y && py <= s.y + s.height
    }

    function clampToSelection(px, py) {
        if (!Capture.hasSelection)
            return { x: px, y: py }
        var s = Capture.selection
        return {
            x: Math.max(s.x, Math.min(s.x + s.width, px)),
            y: Math.max(s.y, Math.min(s.y + s.height, py))
        }
    }

    function rectFromDrag(a, b, keepAspect) {
        var x1 = Math.min(a.x, b.x)
        var x2 = Math.max(a.x, b.x)
        var y1 = Math.min(a.y, b.y)
        var y2 = Math.max(a.y, b.y)
        if (keepAspect) {
            var side = Math.max(x2 - x1, y2 - y1)
            if (b.x >= a.x)
                x2 = x1 + side
            else
                x1 = x2 - side
            if (b.y >= a.y)
                y2 = y1 + side
            else
                y1 = y2 - side
        }
        return { x: x1, y: y1, w: x2 - x1, h: y2 - y1 }
    }

    function resetToolDrag() {
        toolDragMode = ""
        dragStart = null
        dragCurrent = null
        penPoints = []
        eraseLast = null
        textDragIndex = -1
        textDragDelta = ({ x: 0, y: 0 })
    }

    function resetSelectionDrag() {
        selDragMode = ""
        selDragStart = null
        selDragCurrent = null
    }

    function resizeCursorFor(mode) {
        if (mode === "top-left" || mode === "bottom-right")
            return Qt.SizeFDiagCursor
        if (mode === "top-right" || mode === "bottom-left")
            return Qt.SizeBDiagCursor
        if (mode === "left" || mode === "right")
            return Qt.SizeHorCursor
        if (mode === "top" || mode === "bottom")
            return Qt.SizeVerCursor
        return Qt.SizeAllCursor
    }

    function cursorFor(px, py) {
        if (isSelecting) {
            if (Capture.selectMode === "window")
                return Qt.PointingHandCursor
            if (selDragMode === "move")
                return Qt.SizeAllCursor
            if (selDragMode !== "" && selDragMode !== "new")
                return resizeCursorFor(selDragMode)
            var hit = Capture.selectionHitName(px, py)
            if (hit === "move")
                return Qt.SizeAllCursor
            if (hit.length > 0)
                return resizeCursorFor(hit)
            return Qt.CrossCursor
        }
        if (isEditing) {
            if (textEditing)
                return Qt.IBeamCursor
            if (textDragIndex >= 0)
                return Qt.SizeAllCursor
            var tool = Capture.activeTool
            if (tool === "text")
                return Qt.IBeamCursor
            if (tool === "none") {
                if (selDragMode === "move")
                    return Qt.SizeAllCursor
                if (selDragMode !== "" && selDragMode !== "new"
                        && Capture.selectMode === "rect")
                    return resizeCursorFor(selDragMode)
                if (Capture.selectMode === "rect") {
                    var hitE = Capture.selectionHitName(px, py)
                    if (hitE === "move")
                        return Qt.SizeAllCursor
                    if (hitE.length > 0)
                        return resizeCursorFor(hitE)
                }
                return Qt.ArrowCursor
            }
            return Qt.CrossCursor
        }
        return Qt.ArrowCursor
    }

    // ---------------- Text editing ----------------

    function openNewText(px, py) {
        if (!pointInSelection(px, py))
            return
        Capture.beginTextEdit(-1)
        textEditIndex = -1
        textPhysX = px
        textPhysY = py
        inlineText.text = ""
        textEditing = true
        canvas.requestPaint()
        Qt.callLater(function() { inlineText.forceActiveFocus() })
    }

    function openExistingText(index) {
        var list = Capture.annotations || []
        if (index < 0 || index >= list.length)
            return
        var item = list[index]
        Capture.beginTextEdit(index)
        textEditIndex = index
        textPhysX = item.points[0]
        textPhysY = item.points[1]
        inlineText.text = item.text || ""
        textEditing = true
        canvas.requestPaint()
        Qt.callLater(function() {
            inlineText.forceActiveFocus()
            inlineText.cursorPosition = inlineText.text.length
        })
    }

    function commitText() {
        if (!textEditing)
            return
        textEditing = false
        var value = inlineText.text
        var idx = textEditIndex
        var px = textPhysX
        var py = textPhysY
        textEditIndex = -1
        inlineText.text = ""
        inlineText.focus = false
        Capture.commitTextEdit(idx, px, py, value)
        Qt.callLater(function() {
            inlineText.focus = false
            rootItem.forceActiveFocus()
        })
        canvas.requestPaint()
    }

    function cancelText() {
        if (!textEditing)
            return
        textEditing = false
        textEditIndex = -1
        inlineText.text = ""
        inlineText.focus = false
        Capture.cancelTextEdit()
        // inlineText becomes hidden; focus must be restored after the visible
        // binding settles or Qt keeps the hidden TextEdit as focus object.
        Qt.callLater(function() {
            inlineText.focus = false
            rootItem.forceActiveFocus()
        })
        canvas.requestPaint()
    }

    // ---------------- Toolbar layout ----------------

    readonly property bool compactToolbar: width < 760

    function makeToolbarItems(compact) {
        var items = []
        function add(id, label, opts) {
            var o = opts || {}
            o.id = id
            o.label = label
            o.sep = false
            items.push(o)
        }
        function sep() { items.push({ id: "sep", sep: true }) }

        add("grip", "", { grip: true })
        add("save", "保存")
        add("saveAs", "另存")
        add("copy", "仅复制")
        sep()
        add("select", "选择", { active: Capture.activeTool === "none" })
        add("text", "文字", { active: Capture.activeTool === "text" })
        add("pen", "画笔", { active: Capture.activeTool === "pen" })
        add("arrow", "箭头", { active: Capture.activeTool === "arrow" })
        add("rect", "方框", { active: Capture.activeTool === "rect" })
        add("ellipse", "圆框", { active: Capture.activeTool === "ellipse" })
        add("eraser", "橡皮", { active: Capture.activeTool === "eraser" })
        if (Capture.activeTool === "text" || Capture.activeTool === "pen"
                || Capture.activeTool === "arrow" || Capture.activeTool === "rect"
                || Capture.activeTool === "ellipse") {
            add("color", "颜色", { color: Capture.activeColor, active: popover === "color" })
        }
        if (!compact) {
            add("width", "线宽 " + Capture.penWidth)
            if (Capture.activeTool === "text")
                add("size", "字号 " + Capture.textSize)
            sep()
            add("undo", "撤销", { enabled: Capture.canUndo })
            add("redo", "前进", { enabled: Capture.canRedo })
            add("ocr", "OCR")
        } else {
            add("more", "更多", { active: popover === "more" })
        }
        sep()
        add("discard", "放弃")
        return items
    }

    property var barItems: makeToolbarItems(compactToolbar)

    // barData reads a hidden measurement Row (never writes to it), so the
    // binding has no cycle. Widths come from the measured children.
    property var barData: {
        var items = win.barItems
        var maxInner = Math.max(200, win.width - 48 - 24)
        var natural = measureRow.implicitWidth
        var widths = []
        var kids = measureRow.children
        for (var i = 0; i < items.length; ++i) {
            var w = 0
            for (var k = 0; k < kids.length; ++k) {
                if (kids[k] && kids[k].idx === i) {
                    w = kids[k].width
                    break
                }
            }
            if (w <= 0)
                w = items[i].sep ? 1 : 48
            widths.push(w)
        }
        var rows = 1
        var cur = 0
        for (var j = 0; j < widths.length; ++j) {
            var ww = widths[j]
            var add = (cur > 0 ? 6 : 0) + ww
            if (cur > 0 && cur + add > maxInner) {
                rows++
                cur = ww
            } else {
                cur += add
            }
        }
        var innerW = Math.min(natural, maxInner)
        return {
            items: items, widths: widths, natural: natural,
            width: innerW + 24, innerWidth: innerW,
            height: rows * 34 + (rows - 1) * 6 + 16
        }
    }

    function toolbarAction(id) {
        var keepEditing = (id === "color" || id === "width" || id === "size")
        if (!keepEditing && id !== "discard" && textEditing)
            commitText()
        switch (id) {
        case "save": Capture.save(); break
        case "saveAs": App.pickCaptureSaveDir(); break
        case "copy": Capture.copyOnly(); break
        case "select": Capture.setTool("none"); resetToolDrag(); popover = ""; canvas.requestPaint(); rootItem.forceActiveFocus(); break
        case "text": Capture.setTool(Capture.activeTool === "text" ? "none" : "text"); popover = ""; rootItem.forceActiveFocus(); break
        case "pen": Capture.setTool(Capture.activeTool === "pen" ? "none" : "pen"); popover = ""; rootItem.forceActiveFocus(); break
        case "arrow": Capture.setTool(Capture.activeTool === "arrow" ? "none" : "arrow"); popover = ""; rootItem.forceActiveFocus(); break
        case "rect": Capture.setTool(Capture.activeTool === "rect" ? "none" : "rect"); popover = ""; rootItem.forceActiveFocus(); break
        case "ellipse": Capture.setTool(Capture.activeTool === "ellipse" ? "none" : "ellipse"); popover = ""; rootItem.forceActiveFocus(); break
        case "eraser": Capture.setTool(Capture.activeTool === "eraser" ? "none" : "eraser"); popover = ""; rootItem.forceActiveFocus(); break
        case "width": popover = (popover === "width" ? "" : "width"); break
        case "size": popover = (popover === "size" ? "" : "size"); break
        case "color": popover = (popover === "color" ? "" : "color"); break
        case "more": popover = (popover === "more" ? "" : "more"); break
        case "undo": Capture.undo(); rootItem.forceActiveFocus(); break
        case "redo": Capture.redo(); rootItem.forceActiveFocus(); break
        case "ocr": Capture.startOcrFromEditor(); break
        case "discard": Capture.discard(); break
        }
    }

    // ---------------- Keyboard ----------------

    function lineEditFocusFallback() {
        if (textEditing)
            inlineText.forceActiveFocus()
        else
            rootItem.forceActiveFocus()
    }

    function askDiscardRecording() {
        if (!win.isRecording)
            return
        win.discardConfirmOpen = true
        rootItem.forceActiveFocus()
        win.fitToRecordingBar()
        Qt.callLater(win.fitToRecordingBar)
    }

    function cancelDiscardRecording() {
        if (!win.discardConfirmOpen)
            return
        win.discardConfirmOpen = false
        win.fitToRecordingBar()
        Qt.callLater(win.fitToRecordingBar)
        rootItem.forceActiveFocus()
    }

    function confirmDiscardRecording() {
        if (!win.discardConfirmOpen)
            return
        win.discardConfirmOpen = false
        Capture.discardRecording()
        rootItem.forceActiveFocus()
    }

    function handleKey(event) {
        if (win.discardConfirmOpen) {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                win.confirmDiscardRecording()
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_Escape) {
                win.cancelDiscardRecording()
                event.accepted = true
                return
            }
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Escape && textEditing) {
            cancelText()
            event.accepted = true
            return
        }
        if (textEditing)
            return
        var ctrl = (event.modifiers & Qt.ControlModifier) !== 0
        var shift = (event.modifiers & Qt.ShiftModifier) !== 0
        if (event.key === Qt.Key_Escape) {
            // 2. cancel active drag (text move / annotation drag / eraser / selection drag)
            if (selDragMode !== "") {
                Capture.cancelSelectionDrag()
                resetSelectionDrag()
                canvas.requestPaint()
                event.accepted = true
                return
            }
            if (toolDragMode === "eraser") {
                Capture.cancelEraseStroke()
                resetToolDrag()
                canvas.requestPaint()
                event.accepted = true
                return
            }
            if (toolDragMode !== "") {
                resetToolDrag()
                canvas.requestPaint()
                event.accepted = true
                return
            }
            // 3. close popovers / dropdown
            if (popover !== "") { popover = ""; event.accepted = true; return }
            if (windowDropdownOpen) { windowDropdownOpen = false; event.accepted = true; return }
            // 4..10: service resolves clear selection / cancel / discard / close
            if (win.isRecording) {
                win.askDiscardRecording()
                event.accepted = true
                return
            }
            Capture.escape()
            event.accepted = true
            return
        }
        if (isSelecting) {
            // R24: W always toggles 矩形/窗口 (closing an open window list via
            // onSelectModeChanged) even while the list is showing.
            if (event.key === Qt.Key_W && popover === "") {
                Capture.setSelectMode(Capture.selectMode === "rect" ? "window" : "rect")
                event.accepted = true
                return
            }
            if (popover !== "" || windowDropdownOpen)
                return
            if (event.key === Qt.Key_Tab) { cycleMode(); event.accepted = true; return }
            if (Capture.selectMode === "rect" && Capture.hasSelection) {
                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    Capture.confirmSelection()
                    event.accepted = true
                    return
                }
                var step = shift ? 10 : 1
                if (event.key === Qt.Key_Left) { Capture.nudgeSelection(-step, 0); event.accepted = true; return }
                if (event.key === Qt.Key_Right) { Capture.nudgeSelection(step, 0); event.accepted = true; return }
                if (event.key === Qt.Key_Up) { Capture.nudgeSelection(0, -step); event.accepted = true; return }
                if (event.key === Qt.Key_Down) { Capture.nudgeSelection(0, step); event.accepted = true; return }
            }
            return
        }
        if (isEditing) {
            if (popover !== "")
                return
            if (ctrl && event.key === Qt.Key_Z) {
                if (shift) Capture.redo(); else Capture.undo()
                event.accepted = true
                return
            }
            if (ctrl && event.key === Qt.Key_Y) { Capture.redo(); event.accepted = true; return }
            if (ctrl)
                return
            if (Capture.hasSelection && Capture.selectMode === "rect") {
                var estep = shift ? 10 : 1
                if (event.key === Qt.Key_Left) { Capture.nudgeSelection(-estep, 0); event.accepted = true; return }
                if (event.key === Qt.Key_Right) { Capture.nudgeSelection(estep, 0); event.accepted = true; return }
                if (event.key === Qt.Key_Up) { Capture.nudgeSelection(0, -estep); event.accepted = true; return }
                if (event.key === Qt.Key_Down) { Capture.nudgeSelection(0, estep); event.accepted = true; return }
            }
            if (event.key === Qt.Key_S) { Capture.save(); event.accepted = true; return }
            if (event.key === Qt.Key_C) { Capture.copyOnly(); event.accepted = true; return }
            if (event.key === Qt.Key_V) { Capture.setTool("none"); event.accepted = true; return }
            if (event.key === Qt.Key_T) { Capture.setTool(Capture.activeTool === "text" ? "none" : "text"); event.accepted = true; return }
            if (event.key === Qt.Key_P) { Capture.setTool(Capture.activeTool === "pen" ? "none" : "pen"); event.accepted = true; return }
            if (event.key === Qt.Key_A) { Capture.setTool(Capture.activeTool === "arrow" ? "none" : "arrow"); event.accepted = true; return }
            if (event.key === Qt.Key_E) { Capture.setTool(Capture.activeTool === "eraser" ? "none" : "eraser"); event.accepted = true; return }
            if (event.key === Qt.Key_R) { Capture.setTool(Capture.activeTool === "rect" ? "none" : "rect"); event.accepted = true; return }
            if (event.key === Qt.Key_Q) { Capture.setTool(Capture.activeTool === "ellipse" ? "none" : "ellipse"); event.accepted = true; return }
            if (event.key === Qt.Key_O) { Capture.startOcrFromEditor(); event.accepted = true; return }
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                return
        }
    }

    // ---------------- Canvas preview ----------------

    function arrowHead(ctx, x1, y1, x2, y2, width) {
        var angle = Math.atan2(y2 - y1, x2 - x1)
        var size = Math.max(10, width * 3.5)
        ctx.beginPath()
        ctx.moveTo(x2, y2)
        ctx.lineTo(x2 - size * Math.cos(angle - Math.PI / 7), y2 - size * Math.sin(angle - Math.PI / 7))
        ctx.lineTo(x2 - size * Math.cos(angle + Math.PI / 7), y2 - size * Math.sin(angle + Math.PI / 7))
        ctx.closePath()
        ctx.fill()
    }

    function drawAnnotation(ctx, item, dx, dy) {
        var ox = dx || 0
        var oy = dy || 0
        var pts = item.points || []
        ctx.strokeStyle = item.color
        ctx.fillStyle = item.color
        ctx.lineWidth = item.width
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        if (item.type === "pen") {
            if (pts.length < 4)
                return
            ctx.beginPath()
            ctx.moveTo(pts[0] + ox, pts[1] + oy)
            for (var i = 2; i + 1 < pts.length; i += 2)
                ctx.lineTo(pts[i] + ox, pts[i + 1] + oy)
            ctx.stroke()
        } else if (item.type === "arrow") {
            if (pts.length < 4)
                return
            var x1 = pts[0] + ox
            var y1 = pts[1] + oy
            var x2 = pts[2] + ox
            var y2 = pts[3] + oy
            var ang = Math.atan2(y2 - y1, x2 - x1)
            var headSize = Math.max(10, item.width * 3.5)
            var bx = x2 - headSize * Math.cos(ang)
            var by = y2 - headSize * Math.sin(ang)
            ctx.beginPath()
            ctx.moveTo(x1, y1)
            ctx.lineTo(bx, by)
            ctx.stroke()
            arrowHead(ctx, x1, y1, x2, y2, item.width)
        } else if (item.type === "rect") {
            if (pts.length < 4)
                return
            var rx = Math.min(pts[0], pts[2]) + ox
            var ry = Math.min(pts[1], pts[3]) + oy
            ctx.strokeRect(rx, ry, Math.abs(pts[2] - pts[0]), Math.abs(pts[3] - pts[1]))
        } else if (item.type === "ellipse") {
            if (pts.length < 4)
                return
            // Qt Context2D::ellipse(x, y, w, h) takes the bounding rect (not
            // center + radii), so draw the ellipse from start/end diagonal.
            var ex = Math.min(pts[0], pts[2]) + ox
            var ey = Math.min(pts[1], pts[3]) + oy
            ctx.beginPath()
            ctx.ellipse(ex, ey, Math.abs(pts[2] - pts[0]), Math.abs(pts[3] - pts[1]))
            ctx.stroke()
        } else if (item.type === "text") {
            if (pts.length < 2 || !item.text)
                return
            var fs = item.fontSize
            ctx.font = "600 " + fs + "px 'Segoe UI', 'Microsoft YaHei UI'"
            ctx.textBaseline = "top"
            var lines = String(item.text).split("\n")
            var lh = fs * 1.33
            for (var li = 0; li < lines.length; ++li) {
                var tx = pts[0] + ox
                var ty = pts[1] + oy + li * lh
                ctx.fillStyle = "rgba(0,0,0,0.55)"
                ctx.fillText(lines[li], tx + 1.5, ty + 1.5)
                ctx.fillStyle = item.color
                ctx.fillText(lines[li], tx, ty)
            }
        }
    }

    function drawPhysical(ctx) {
        if (!Capture.hasSelection)
            return
        ctx.save()
        ctx.scale(1 / overlayDpr, 1 / overlayDpr)
        ctx.translate(-physX, -physY)
        // Double insurance: annotations never paint outside the selection.
        ctx.beginPath()
        ctx.rect(Capture.selection.x, Capture.selection.y,
                 Capture.selection.width, Capture.selection.height)
        ctx.clip()

        var list = Capture.annotations || []
        for (var i = 0; i < list.length; ++i) {
            if (textDragIndex === i)
                continue
            drawAnnotation(ctx, list[i], 0, 0)
        }
        if (textDragIndex >= 0 && textDragIndex < list.length) {
            drawAnnotation(ctx, list[textDragIndex], textDragDelta.x, textDragDelta.y)
        }

        // Selected / dragged text outline (never exported).
        var selIdx = textDragIndex >= 0 ? textDragIndex : Capture.selectedTextIndex
        if (selIdx >= 0 && selIdx < list.length && list[selIdx].type === "text" && !textEditing) {
            var it = list[selIdx]
            var offX = textDragIndex === selIdx ? textDragDelta.x : 0
            var offY = textDragIndex === selIdx ? textDragDelta.y : 0
            ctx.font = "600 " + it.fontSize + "px 'Segoe UI', 'Microsoft YaHei UI'"
            var slines = String(it.text).split("\n")
            var tw = 0
            for (var si = 0; si < slines.length; ++si)
                tw = Math.max(tw, ctx.measureText(slines[si]).width)
            var th = Math.max(it.fontSize * 1.33, slines.length * it.fontSize * 1.33)
            ctx.save()
            ctx.setLineDash([6, 4])
            ctx.strokeStyle = App.accentColor
            ctx.lineWidth = 2
            ctx.strokeRect(it.points[0] + offX - 4, it.points[1] + offY - 4, tw + 8, th + 8)
            ctx.restore()
        }

        if (isEditing) {
            var tool = Capture.activeTool
            if (toolDragMode === "pen" && penPoints.length >= 2) {
                ctx.strokeStyle = Capture.colorPen
                ctx.lineWidth = Capture.penWidth
                ctx.lineCap = "round"
                ctx.lineJoin = "round"
                ctx.beginPath()
                ctx.moveTo(penPoints[0].x, penPoints[0].y)
                for (var p = 1; p < penPoints.length; ++p)
                    ctx.lineTo(penPoints[p].x, penPoints[p].y)
                ctx.stroke()
            } else if (dragStart && dragCurrent) {
                if (tool === "arrow") {
                    ctx.strokeStyle = Capture.colorArrow
                    ctx.fillStyle = Capture.colorArrow
                    ctx.lineWidth = Capture.penWidth
                    var ang = Math.atan2(dragCurrent.y - dragStart.y, dragCurrent.x - dragStart.x)
                    var hs = Math.max(10, Capture.penWidth * 3.5)
                    var bx = dragCurrent.x - hs * Math.cos(ang)
                    var by = dragCurrent.y - hs * Math.sin(ang)
                    ctx.beginPath()
                    ctx.moveTo(dragStart.x, dragStart.y)
                    ctx.lineTo(bx, by)
                    ctx.stroke()
                    arrowHead(ctx, dragStart.x, dragStart.y, dragCurrent.x, dragCurrent.y,
                              Capture.penWidth)
                } else if (tool === "rect" || tool === "ellipse") {
                    ctx.strokeStyle = Capture.colorPen
                    ctx.lineWidth = Capture.penWidth
                    var x = Math.min(dragStart.x, dragCurrent.x)
                    var y = Math.min(dragStart.y, dragCurrent.y)
                    var w = Math.abs(dragCurrent.x - dragStart.x)
                    var h = Math.abs(dragCurrent.y - dragStart.y)
                    if (tool === "rect") {
                        ctx.strokeRect(x, y, w, h)
                    } else {
                        ctx.beginPath()
                        ctx.ellipse(x, y, w, h)
                        ctx.stroke()
                    }
                }
            }
        }
        ctx.restore()
    }

    function paintCanvas() {
        var ctx = canvas.getContext("2d")
        ctx.reset()
        var w = canvas.width
        var h = canvas.height
        if (w <= 0 || h <= 0)
            return

        var dimStates = isSelecting || isEditing || isCountdown || isOcrRunning || isOcrResult
        if (dimStates) {
            ctx.fillStyle = "rgba(16, 16, 20, 0.55)"
            if (!Capture.hasSelection) {
                ctx.fillRect(0, 0, w, h)
            } else {
                var ix = Math.max(0, toLocalX(Capture.selection.x))
                var iy = Math.max(0, toLocalY(Capture.selection.y))
                var iw = Math.min(w, toLocalX(Capture.selection.x + Capture.selection.width)) - ix
                var ih = Math.min(h, toLocalY(Capture.selection.y + Capture.selection.height)) - iy
                if (iw <= 0 || ih <= 0) {
                    ctx.fillRect(0, 0, w, h)
                } else {
                    ctx.fillRect(0, 0, w, iy)
                    ctx.fillRect(0, iy + ih, w, h - iy - ih)
                    ctx.fillRect(0, iy, ix, ih)
                    ctx.fillRect(ix + iw, iy, w - ix - iw, ih)
                    ctx.strokeStyle = App.accentColor
                    ctx.lineWidth = 2
                    ctx.strokeRect(ix, iy, iw, ih)
                }
                var showHandles = (isSelecting && Capture.selectMode === "rect")
                    || (isEditing && Capture.selectMode === "rect"
                        && Capture.activeTool === "none")
                if (showHandles) {
                    var hs2 = 9
                    var handlePts = [
                        [ix, iy], [ix + iw, iy], [ix, iy + ih], [ix + iw, iy + ih],
                        [ix + iw / 2, iy], [ix + iw / 2, iy + ih],
                        [ix, iy + ih / 2], [ix + iw, iy + ih / 2]
                    ]
                    for (var hi = 0; hi < handlePts.length; ++hi) {
                        var hx = handlePts[hi][0]
                        var hy = handlePts[hi][1]
                        ctx.fillStyle = "#FFFFFF"
                        ctx.fillRect(hx - hs2 / 2, hy - hs2 / 2, hs2, hs2)
                        ctx.strokeStyle = App.accentColor
                        ctx.lineWidth = 2
                        ctx.strokeRect(hx - hs2 / 2, hy - hs2 / 2, hs2, hs2)
                    }
                }
            }
        }
        if (isRecording && Capture.hasSelection) {
            var rx = toLocalX(Capture.selection.x)
            var ry = toLocalY(Capture.selection.y)
            ctx.strokeStyle = App.accentColor
            ctx.lineWidth = 1
            ctx.strokeRect(rx, ry, Capture.selection.width / overlayDpr,
                           Capture.selection.height / overlayDpr)
        }

        if (isSelecting && Capture.selectMode === "window" && Capture.hoverWindowIndex >= 0) {
            var hr = Capture.hoverRect
            var hx2 = toLocalX(hr.x)
            var hy2 = toLocalY(hr.y)
            var hw2 = hr.width / overlayDpr
            var hh2 = hr.height / overlayDpr
            ctx.fillStyle = "rgba(76, 141, 246, 0.12)"
            ctx.fillRect(hx2, hy2, hw2, hh2)
            ctx.strokeStyle = "#FFFFFF"
            ctx.lineWidth = 2
            ctx.strokeRect(hx2, hy2, hw2, hh2)
        }

        if (isEditing)
            drawPhysical(ctx)
    }

    // ---------------- Mouse interaction ----------------

    function onPhysicalPressed(px, py) {
        if (isSelecting) {
            if (Capture.selectMode === "rect") {
                var mode = Capture.beginSelectionDrag(px, py)
                if (mode === "new") {
                    selDragMode = "new"
                    selDragStart = { x: px, y: py }
                    selDragCurrent = { x: px, y: py }
                } else if (mode.length > 0) {
                    selDragMode = mode
                    selDragStart = { x: px, y: py }
                }
                canvas.requestPaint()
            } else {
                pressPhysX = px
                pressPhysY = py
                pressedMoved = false
                // Hit-test at the press point so a fast click never reuses a
                // stale hover index from another window.
                var hit = Capture.hoverWindowAt(Math.round(px), Math.round(py))
                pressedHwnd = hit.hwnd || 0
            }
            return
        }
        if (!isEditing)
            return
        if (textEditing) {
            commitText()
            return
        }
        if (popover !== "") {
            popover = ""
            return
        }
        var tool = Capture.activeTool
        if (tool === "none") {
            var hit0 = Capture.hitText(px, py)
            if (hit0 >= 0 && pointInSelection(px, py)) {
                Capture.selectText(hit0)
                textDragIndex = hit0
                textDragFromTool = false
                textDragStart = { x: px, y: py }
                textDragDelta = ({ x: 0, y: 0 })
                toolDragMode = "textpress"
                canvas.requestPaint()
            } else if (Capture.selectMode === "rect" && Capture.hasSelection) {
                var smode = Capture.beginSelectionDrag(px, py)
                if (smode.length > 0) {
                    selDragMode = smode
                    selDragStart = { x: px, y: py }
                    selDragCurrent = { x: px, y: py }
                    canvas.requestPaint()
                }
            }
            return
        }
        if (tool === "text") {
            if (!pointInSelection(px, py)) {
                Capture.clearSelectedText()
                return
            }
            var hit = Capture.hitText(px, py)
            if (hit >= 0) {
                Capture.selectText(hit)
                textDragIndex = hit
                textDragFromTool = true
                textDragStart = { x: px, y: py }
                textDragDelta = ({ x: 0, y: 0 })
                toolDragMode = "textpress"
                canvas.requestPaint()
            } else {
                var p0 = clampToSelection(px, py)
                openNewText(p0.x, p0.y)
            }
            return
        }
        if (tool === "pen") {
            if (!pointInSelection(px, py))
                return
            var cp = clampToSelection(px, py)
            penPoints = [{ x: cp.x, y: cp.y }]
            toolDragMode = "pen"
            canvas.requestPaint()
        } else if (tool === "arrow" || tool === "rect" || tool === "ellipse") {
            if (!pointInSelection(px, py))
                return
            var cs = clampToSelection(px, py)
            dragStart = { x: cs.x, y: cs.y }
            dragCurrent = { x: cs.x, y: cs.y }
            toolDragMode = "shape"
            canvas.requestPaint()
        } else if (tool === "eraser") {
            if (!pointInSelection(px, py))
                return
            var ce = clampToSelection(px, py)
            eraseLast = { x: ce.x, y: ce.y }
            toolDragMode = "eraser"
            Capture.eraseAt(ce.x, ce.y)
            canvas.requestPaint()
        }
    }

    function onPhysicalMoved(px, py, dragging) {
        if (isSelecting) {
            if (Capture.selectMode === "window") {
                if (dragging) {
                    if (Math.hypot(px - pressPhysX, py - pressPhysY) > 4)
                        pressedMoved = true
                    return
                }
                Capture.hoverWindowAt(Math.round(px), Math.round(py))
                return
            }
            if (!dragging || selDragMode === "")
                return
            // Shift state is read from the live mouse event in the caller via lastShift.
            if (selDragMode === "new" && selDragStart) {
                var r = rectFromDrag(selDragStart, { x: px, y: py }, lastShift)
                selDragCurrent = { x: px, y: py }
                Capture.setSelectionRect(r.x, r.y, r.w, r.h)
                canvas.requestPaint()
            } else {
                Capture.dragSelectionTo(px, py, lastShift)
                canvas.requestPaint()
            }
            return
        }
        if (!isEditing)
            return
        if (!dragging)
            return
        if (selDragMode !== "") {
            if (selDragMode === "new" && selDragStart) {
                if (Math.hypot(px - selDragStart.x, py - selDragStart.y) < 4)
                    return
                var sr = rectFromDrag(selDragStart, { x: px, y: py }, lastShift)
                selDragCurrent = { x: px, y: py }
                Capture.setSelectionRect(sr.x, sr.y, sr.w, sr.h)
                canvas.requestPaint()
            } else {
                Capture.dragSelectionTo(px, py, lastShift)
                canvas.requestPaint()
            }
            return
        }
        var tool = Capture.activeTool
        if (toolDragMode === "textpress" || toolDragMode === "textmove") {
            var dx = px - textDragStart.x
            var dy = py - textDragStart.y
            if (toolDragMode === "textpress" && Math.hypot(dx, dy) > 4)
                toolDragMode = "textmove"
            if (toolDragMode === "textmove" && textDragIndex >= 0) {
                var list = Capture.annotations || []
                if (textDragIndex < list.length) {
                    var item = list[textDragIndex]
                    var s = Capture.selection
                    var nx = Math.max(s.x, Math.min(s.x + s.width - 1, item.points[0] + dx))
                    var ny = Math.max(s.y, Math.min(s.y + s.height - 1, item.points[1] + dy))
                    textDragDelta = ({ x: nx - item.points[0], y: ny - item.points[1] })
                    canvas.requestPaint()
                }
            }
            return
        }
        if (tool === "pen" && toolDragMode === "pen" && penPoints.length > 0) {
            var cp = clampToSelection(px, py)
            var last = penPoints[penPoints.length - 1]
            if (Math.abs(cp.x - last.x) + Math.abs(cp.y - last.y) >= 1) {
                var next = penPoints.slice()
                next.push({ x: cp.x, y: cp.y })
                penPoints = next
                canvas.requestPaint()
            }
        } else if (toolDragMode === "shape" && dragStart
                   && (tool === "arrow" || tool === "rect" || tool === "ellipse")) {
            var cc = clampToSelection(px, py)
            dragCurrent = { x: cc.x, y: cc.y }
            canvas.requestPaint()
        } else if (toolDragMode === "eraser" && eraseLast) {
            var ce = clampToSelection(px, py)
            Capture.eraseSegment(eraseLast.x, eraseLast.y, ce.x, ce.y)
            eraseLast = { x: ce.x, y: ce.y }
            canvas.requestPaint()
        }
    }

    function onPhysicalReleased(px, py) {
        if (isSelecting) {
            if (Capture.selectMode === "rect") {
                if (selDragMode === "new") {
                    if (selDragStart) {
                        var r = rectFromDrag(selDragStart, { x: px, y: py }, lastShift)
                        Capture.setSelectionRect(r.x, r.y, r.w, r.h)
                    }
                    Capture.endSelectionDrag()
                } else if (selDragMode !== "") {
                    Capture.endSelectionDrag()
                }
                resetSelectionDrag()
                canvas.requestPaint()
                // R18: screenshot selection goes straight into editing (toolbar
                // visible immediately); record/OCR keep explicit confirm.
                if (Capture.mode === "screenshot" && Capture.hasSelection
                        && Capture.selectMode === "rect")
                    Capture.confirmSelection()
            } else if (pressedHwnd !== 0) {
                pressedHwnd = 0
                if (!pressedMoved)
                    Capture.selectWindowAt(Math.round(px), Math.round(py))
            }
            return
        }
        if (!isEditing)
            return
        if (selDragMode !== "") {
            if (selDragMode === "new") {
                var sdist = selDragStart
                    ? Math.hypot(px - selDragStart.x, py - selDragStart.y) : 0
                if (sdist < 4 || !selDragStart) {
                    Capture.cancelSelectionDrag()
                } else {
                    var rr = rectFromDrag(selDragStart, { x: px, y: py }, lastShift)
                    if (rr.w < 8 || rr.h < 8) {
                        Capture.cancelSelectionDrag()
                    } else {
                        Capture.setSelectionRect(rr.x, rr.y, rr.w, rr.h)
                        Capture.endSelectionDrag()
                    }
                }
            } else {
                Capture.endSelectionDrag()
            }
            resetSelectionDrag()
            canvas.requestPaint()
            return
        }
        var tool = Capture.activeTool
        if (toolDragMode === "textpress" || toolDragMode === "textmove") {
            var idx = textDragIndex
            var moved = toolDragMode === "textmove"
            var dx = textDragDelta.x
            var dy = textDragDelta.y
            resetToolDrag()
            canvas.requestPaint()
            if (moved && idx >= 0) {
                var list = Capture.annotations || []
                if (idx < list.length) {
                    var item = list[idx]
                    Capture.moveTextItem(idx, item.points[0] + dx, item.points[1] + dy)
                }
            } else if (!moved && idx >= 0 && textDragFromTool) {
                openExistingText(idx)
            }
            return
        }
        if (tool === "pen" && penPoints.length >= 2) {
            var flat = []
            for (var i = 0; i < penPoints.length; ++i) {
                flat.push(penPoints[i].x)
                flat.push(penPoints[i].y)
            }
            var cp = clampToSelection(px, py)
            flat.push(cp.x)
            flat.push(cp.y)
            resetToolDrag()
            Capture.addPenStroke(flat)
            canvas.requestPaint()
        } else if (toolDragMode === "shape" && dragStart) {
            var s = dragStart
            var c = clampToSelection(px, py)
            resetToolDrag()
            if (tool === "arrow") {
                Capture.addArrow(s.x, s.y, c.x, c.y)
            } else if (tool === "rect" || tool === "ellipse") {
                if (Math.abs(c.x - s.x) >= 2 && Math.abs(c.y - s.y) >= 2)
                    Capture.addShape(s.x, s.y, c.x, c.y)
            }
            canvas.requestPaint()
        } else if (toolDragMode === "eraser") {
            Capture.endEraseStroke()
            resetToolDrag()
            canvas.requestPaint()
        }
    }

    property bool lastShift: false

    onActiveChanged: {
        if (active) {
            if (textEditing)
                inlineText.forceActiveFocus()
            else
                rootItem.forceActiveFocus()
            canvas.requestPaint()
        }
    }

    Connections {
        target: Capture
        function onAnnotationsChanged() { canvas.requestPaint() }
        function onSelectionChanged() { canvas.requestPaint() }
        function onPreviewPopoverChanged() {
            if (Capture.previewPopover.length > 0)
                win.popover = Capture.previewPopover
        }
        function onStateChanged() {
            win.hoveredModeIndex = -1
            if (win.captureState !== "selecting") {
                win.windowDropdownOpen = false
                win.resetSelectionDrag()
            }
            if (win.captureState !== "editing") {
                win.popover = ""
                win.resetToolDrag()
                win.editorBarDragging = false
                win.editorBarOffX = 0
                win.editorBarOffY = 0
                if (win.textEditing) {
                    win.textEditing = false
                    win.textEditIndex = -1
                    win.inlineText.text = ""
                    Qt.callLater(function() { rootItem.forceActiveFocus() })
                }
            }
            if (win.captureState !== "recording" && win.discardConfirmOpen)
                win.discardConfirmOpen = false
            if (win.captureState === "recording")
                Qt.callLater(win.fitToRecordingBar)
            if (win.captureState === "scrolling")
                Qt.callLater(win.fitToScrollBar)
            else if (win.scrollShrunk && (win.captureState === "editing"
                                          || win.captureState === "selecting"))
                win.restoreFromScrollBar()
            canvas.requestPaint()
        }
        function onToolChanged() { canvas.requestPaint() }
        function onHoverChanged() { canvas.requestPaint() }
        function onOcrChanged() { canvas.requestPaint() }
        function onModeChanged() { canvas.requestPaint() }
        function onSelectModeChanged() {
            // R24: leaving window mode always closes the window list and
            // clears any hover highlight.
            if (Capture.selectMode !== "window") {
                win.windowDropdownOpen = false
                Capture.clearHoverWindow()
            }
            canvas.requestPaint()
        }
    }

    FocusScope {
        id: rootItem
        objectName: "captureRootItem"
        anchors.fill: parent
        focus: true
        Keys.onPressed: function(event) { win.handleKey(event) }

        Rectangle {
            anchors.fill: parent
            visible: !win.isRecording && !win.isScrolling && win.captureState !== "idle"
            color: "#101014"
        }

        Image {
            anchors.fill: parent
            visible: !win.isRecording && !win.isScrolling
            source: (Capture.sessionToken > 0 && Capture.state !== "idle")
                ? ("image://capture/screen/" + win.overlayScreenIndex + "?t=" + Capture.sessionToken)
                : ""
            cache: false
            asynchronous: false
            fillMode: Image.Stretch
            smooth: true
        }

        Canvas {
            id: canvas
            anchors.fill: parent
            visible: !win.isRecording && !win.isScrolling
            renderStrategy: Canvas.Immediate
            onPaint: win.paintCanvas()
        }

        // Hidden measurement row matching editor toolbar button widths.
        Item {
            id: measureHost
            visible: false
            Row {
                id: measureRow
                spacing: 6
                Repeater {
                    model: win.barItems
                    delegate: Item {
                        property int idx: index
                        width: {
                            if (modelData.sep)
                                return 1
                            if (modelData.grip)
                                return 14
                            var hasColor = (modelData.color || "").length > 0
                            return Math.max(36, Math.ceil(measureLbl.implicitWidth)
                                                + (hasColor ? 40 : 22))
                        }
                        height: 34
                        Text {
                            id: measureLbl
                            text: modelData.sep ? "" : modelData.label
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }
                    }
                }
            }
        }

        // Input surface (below bars/panels which come later in z-order).
        MouseArea {
            id: surface
            anchors.fill: parent
            visible: !win.isRecording && !win.isScrolling
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton
            cursorShape: win.cursorFor(win.mousePhys.x, win.mousePhys.y)
            onPressed: function(mouse) {
                rootItem.forceActiveFocus()
                win.lastShift = (mouse.modifiers & Qt.ShiftModifier) !== 0
                if (win.textEditing) {
                    win.commitText()
                    if (win.popover !== "")
                        win.popover = ""
                    return
                }
                if (win.popover !== "") {
                    win.popover = ""
                    return
                }
                if (win.windowDropdownOpen) {
                    win.windowDropdownOpen = false
                    return
                }
                win.onPhysicalPressed(win.toPhysX(mouse.x), win.toPhysY(mouse.y))
            }
            onPositionChanged: function(mouse) {
                win.mousePhys = { x: win.toPhysX(mouse.x), y: win.toPhysY(mouse.y) }
                win.lastShift = (mouse.modifiers & Qt.ShiftModifier) !== 0
                win.onPhysicalMoved(win.mousePhys.x, win.mousePhys.y, surface.pressed)
            }
            onReleased: function(mouse) {
                win.lastShift = (mouse.modifiers & Qt.ShiftModifier) !== 0
                win.onPhysicalReleased(win.toPhysX(mouse.x), win.toPhysY(mouse.y))
            }
            onDoubleClicked: function(mouse) {
                if (!win.isSelecting || Capture.selectMode !== "rect")
                    return
                var px = win.toPhysX(mouse.x)
                var py = win.toPhysY(mouse.y)
                if (Capture.hasSelection && win.pointInSelection(px, py))
                    Capture.confirmSelection()
            }
            onExited: {
                if (win.isSelecting && Capture.selectMode === "window")
                    Capture.clearHoverWindow()
            }
        }

        // ---------------- Selection size badge ----------------

        Rectangle {
            visible: win.isSelecting && win.isPrimary && Capture.hasSelection
                && Capture.selectMode === "rect"
            x: Math.max(8, Math.min(parent.width - width - 8,
                                   win.toLocalX(Capture.selection.x)))
            y: Math.max(8, win.toLocalY(Capture.selection.y) - height - 8)
            width: badgeText.implicitWidth + 16
            height: 24
            radius: 8
            color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.95)
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)
            z: 12
            Text {
                id: badgeText
                anchors.centerIn: parent
                text: Capture.selection.width + " × " + Capture.selection.height
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
        }

        // ---------------- Window hover label ----------------

        Rectangle {
            visible: win.isSelecting && Capture.selectMode === "window"
                && Capture.hoverWindowIndex >= 0 && Capture.hoverWindowIndex < Capture.windowList.length
            x: Math.max(8, Math.min(parent.width - width - 8,
                                   win.toLocalX(Capture.hoverRect.x)))
            y: Math.max(8, win.toLocalY(Capture.hoverRect.y) - height - 6)
            width: hoverLabel.implicitWidth + 20
            height: 30
            radius: 10
            color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.96)
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
            Text {
                id: hoverLabel
                anchors.centerIn: parent
                text: {
                    var idx = Capture.hoverWindowIndex
                    if (idx < 0 || idx >= Capture.windowList.length)
                        return ""
                    var w = Capture.windowList[idx]
                    return (w.process ? w.process + " — " : "") + (w.title || "")
                }
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 12
                elide: Text.ElideMiddle
            }
        }

        // ---------------- Top capsule (selecting) ----------------

        Rectangle {
            id: topBar
            objectName: "captureTopBar"
            visible: win.isSelecting && win.isPrimary
            x: {
                if (!isNaN(win.topBarDragX))
                    return Math.max(8, Math.min(win.width - width - 8, win.topBarDragX))
                var saved = Capture.topBarPos
                if (saved && saved.x > -90000 && saved.y > -90000)
                    return Math.max(8, Math.min(win.width - width - 8,
                                               Math.round(saved.x - win.screenLogicalX)))
                return Math.max(8, (win.width - width) / 2)
            }
            y: {
                var maxY = Math.max(8, win.height - height - 8)
                if (!isNaN(win.topBarDragY))
                    return Math.max(8, Math.min(maxY, win.topBarDragY))
                var saved = Capture.topBarPos
                if (saved && saved.x > -90000 && saved.y > -90000)
                    return Math.max(8, Math.min(maxY,
                                               Math.round(saved.y - win.screenLogicalY)))
                return 20
            }
            width: topRow.implicitWidth + 20
            height: topRow.implicitHeight + 16
            radius: 24
            color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.96)
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
            z: 7

            MouseArea {
                id: topBarDrag
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                hoverEnabled: true
                preventStealing: true
                cursorShape: Qt.SizeAllCursor
                property bool moved: false
                property real pressX: 0
                property real pressY: 0
                property real startX: 0
                property real startY: 0
                onPressed: function(mouse) {
                    var p = mapToItem(rootItem, mouse.x, mouse.y)
                    pressX = p.x
                    pressY = p.y
                    startX = topBar.x
                    startY = topBar.y
                    moved = false
                    win.topBarDragX = startX
                    win.topBarDragY = startY
                }
                onPositionChanged: function(mouse) {
                    if (!topBarDrag.pressed)
                        return
                    var p = mapToItem(rootItem, mouse.x, mouse.y)
                    moved = true
                    win.topBarDragX = Math.max(8, Math.min(win.width - topBar.width - 8,
                                                           startX + p.x - pressX))
                    win.topBarDragY = Math.max(8, Math.min(win.height - topBar.height - 8,
                                                           startY + p.y - pressY))
                }
                onReleased: {
                    if (moved)
                        Capture.topBarPos = Qt.point(
                            Math.round(win.screenLogicalX + topBar.x),
                            Math.round(win.screenLogicalY + topBar.y))
                    win.topBarDragX = NaN
                    win.topBarDragY = NaN
                }
                onCanceled: {
                    win.topBarDragX = NaN
                    win.topBarDragY = NaN
                }
            }

            Row {
                id: topRow
                anchors.centerIn: parent
                spacing: 8

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\uE784"
                    color: Expressive.withAlpha(Expressive.contentVariant, 0.8)
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 13
                }

                DropletBar {
                    id: modeBar
                    labels: win.modeHints
                    glyphs: ["\uE7A8", "\uE7C8", "\uE8D2", "\uE7C3"]
                    badges: ["", "", "", "\uE70D"]
                    current: Capture.mode === "screenshot" ? 0
                        : (Capture.mode === "record" ? 1
                        : (Capture.mode === "ocr" ? 2 : 3))
                    onSelected: function(index) {
                        Capture.setMode(index === 0 ? "screenshot"
                                        : (index === 1 ? "record"
                                        : (index === 2 ? "ocr" : "scroll")))
                    }
                    onHovered: function(index) { win.hoveredModeIndex = index }
                }

                DropletBar {
                    labels: ["矩形", "窗口"]
                    current: Capture.selectMode === "rect" ? 0 : 1
                    onSelected: function(index) {
                        if (index === 0) {
                            win.windowDropdownOpen = false
                            Capture.clearHoverWindow()
                        }
                        Capture.setSelectMode(index === 0 ? "rect" : "window")
                    }
                }

                OverlayButton {
                    visible: Capture.selectMode === "window"
                    label: win.windowDropdownOpen ? "收起窗口列表" : "窗口列表"
                    active: win.windowDropdownOpen
                    onClicked: {
                        win.windowDropdownOpen = !win.windowDropdownOpen
                        rootItem.forceActiveFocus()
                    }
                }

                OverlayButton {
                    visible: Capture.selectMode === "rect" && Capture.hasSelection
                    label: Capture.mode === "scroll" ? "开始滚动" : "确认"
                    active: true
                    onClicked: Capture.confirmSelection()
                }
            }
        }

        // Hover hint for the icon-only mode switcher.
        Rectangle {
            visible: win.isSelecting && win.isPrimary && win.hoveredModeIndex >= 0
            x: Math.max(8, Math.min(parent.width - width - 8,
                                    topBar.x + (topBar.width - width) / 2))
            y: topBar.y + topBar.height + 8
            width: modeHintText.implicitWidth + 20
            height: 26
            radius: 9
            color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.96)
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
            z: 8
            Text {
                id: modeHintText
                anchors.centerIn: parent
                text: (win.hoveredModeIndex >= 0 && win.hoveredModeIndex < win.modeHints.length)
                      ? win.modeHints[win.hoveredModeIndex] : ""
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 12
                font.weight: Font.Medium
            }
        }

        // ---------------- Window dropdown ----------------

        Rectangle {
            visible: win.isSelecting && win.isPrimary && win.windowDropdownOpen
            anchors.horizontalCenter: parent.horizontalCenter
            y: 84
            width: 520
            height: 340
            radius: 16
            color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.98)
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)
            z: 9

            Column {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                Rectangle {
                    width: parent.width
                    height: 36
                    radius: 12
                    color: Expressive.surfaceContainer
                    border.width: 1
                    border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.45)
                    TextInput {
                        id: windowFilterInput
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        verticalAlignment: TextInput.AlignVCenter
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 13
                        clip: true
                        text: win.windowFilter
                        onTextChanged: win.windowFilter = text
                        Keys.onEscapePressed: function(event) {
                            win.windowDropdownOpen = false
                            windowFilterInput.focus = false
                            Qt.callLater(function() { rootItem.forceActiveFocus() })
                            event.accepted = true
                        }
                        Text {
                            visible: windowFilterInput.text.length === 0
                            anchors.verticalCenter: parent.verticalCenter
                            text: "筛选窗口…"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                        }
                    }
                }

                ListView {
                    width: parent.width
                    height: parent.height - 52
                    clip: true
                    spacing: 4
                    model: win.filteredWindows
                    delegate: Rectangle {
                        width: ListView.view.width
                        height: 40
                        radius: 10
                        color: itemMouse.containsMouse ? Expressive.surfaceContainerHighest
                                                       : "transparent"
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.right: parent.right
                            anchors.rightMargin: 10
                            spacing: 1
                            Text {
                                width: parent.width
                                text: modelData.title || ""
                                color: Expressive.content
                                font.family: Expressive.fontFamily
                                font.pixelSize: 13
                                elide: Text.ElideRight
                            }
                            Text {
                                width: parent.width
                                text: modelData.process || ""
                                color: Expressive.contentVariant
                                font.family: Expressive.fontFamily
                                font.pixelSize: 11
                                elide: Text.ElideRight
                            }
                        }
                        MouseArea {
                            id: itemMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                win.windowDropdownOpen = false
                                Capture.selectWindowHwnd(modelData.hwnd)
                            }
                        }
                    }
                }
            }
        }

        // ---------------- Inline multi-line text editor ----------------

        TextEdit {
            id: inlineText
            objectName: "captureInlineText"
            visible: win.textEditing
            z: 8
            x: win.toLocalX(win.textPhysX)
            y: win.toLocalY(win.textPhysY)
            width: Capture.hasSelection
                ? Math.max(40, win.toLocalX(Capture.selection.x + Capture.selection.width) - x)
                : 240
            height: Math.max(font.pixelSize * 1.4, contentHeight + 4)
            color: Capture.colorText
            selectionColor: App.accentColor
            selectedTextColor: App.onAccentColor
            font.family: Expressive.fontFamily
            font.pixelSize: Capture.textSize / win.overlayDpr
            font.weight: Font.DemiBold
            selectByMouse: true
            selectByKeyboard: true
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            clip: true
            onActiveFocusChanged: {
                if (!activeFocus && win.textEditing && visible)
                    win.commitText()
            }
            Keys.onEscapePressed: function(event) {
                win.cancelText()
                event.accepted = true
            }
        }

        // ---------------- Bottom editor toolbar ----------------

        Rectangle {
            id: editorBar
            objectName: "captureEditorBar"
            visible: win.isEditing && win.selectionOnThisScreen
            x: Math.max(8, Math.min(win.width - width - 8,
                                    win.editorBarTargetX(width) + win.editorBarOffX))
            y: Math.max(8, Math.min(win.height - height - 8,
                                    win.editorBarTargetY(height) + win.editorBarOffY))
            width: win.barData.width
            height: win.barData.height
            radius: 20
            color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.97)
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
            z: 5

            // Absorb clicks on the bar's own background so they never fall
            // through to the selection surface underneath; dragging the
            // background (or the grip) moves the bar.
            MouseArea {
                id: editorBarDrag
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                hoverEnabled: true
                preventStealing: true
                cursorShape: Qt.SizeAllCursor
                onPressed: function(mouse) {
                    if (mouse.button !== Qt.LeftButton)
                        return
                    var p = mapToItem(rootItem, mouse.x, mouse.y)
                    win.editorBarPressX = p.x
                    win.editorBarPressY = p.y
                    win.editorBarStartX = editorBar.x
                    win.editorBarStartY = editorBar.y
                    win.editorBarDragging = true
                }
                onPositionChanged: function(mouse) {
                    if (!win.editorBarDragging)
                        return
                    var p = mapToItem(rootItem, mouse.x, mouse.y)
                    var nx = Math.max(8, Math.min(win.width - editorBar.width - 8,
                                                   win.editorBarStartX + p.x - win.editorBarPressX))
                    var ny = Math.max(8, Math.min(win.height - editorBar.height - 8,
                                                   win.editorBarStartY + p.y - win.editorBarPressY))
                    win.editorBarOffX = nx - win.editorBarTargetX(editorBar.width)
                    win.editorBarOffY = ny - win.editorBarTargetY(editorBar.height)
                }
                onReleased: win.editorBarDragging = false
                onCanceled: win.editorBarDragging = false
            }

            Flow {
                id: barFlow
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                anchors.topMargin: 8
                width: win.barData.innerWidth
                spacing: 6
                Repeater {
                    model: win.barItems
                    delegate: Item {
                        width: (index < win.barData.widths.length) ? win.barData.widths[index] : 48
                        height: 34
                        Text {
                            visible: modelData.grip === true
                            anchors.centerIn: parent
                            text: "\uE784"
                            color: Expressive.withAlpha(Expressive.contentVariant, 0.8)
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 13
                        }
                        Rectangle {
                            visible: modelData.sep
                            width: 1
                            height: 26
                            anchors.centerIn: parent
                            color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
                        }
                        OverlayButton {
                            visible: !modelData.sep && modelData.grip !== true
                            anchors.fill: parent
                            label: modelData.sep ? "" : modelData.label
                            active: !modelData.sep && (modelData.active === true)
                            enabled: modelData.sep ? false : (modelData.enabled !== false)
                            colorHex: modelData.sep ? "" : (modelData.color || "")
                            onClicked: win.toolbarAction(modelData.id)
                        }
                    }
                }
            }
        }

        // ---------------- Popover (color / width / size / more) ----------------

        Rectangle {
            id: popoverBox
            visible: win.isEditing && win.selectionOnThisScreen && opacity > 0.01
            z: 6
            width: popContent.width + 28
            height: popContent.height + 24
            readonly property real openY: win.popoverTargetY(editorBar.y, editorBar.height, height)
            x: Math.max(12, Math.min(win.width - width - 12,
                                      editorBar.x + (editorBar.width - width) / 2))
            y: openY + (win.popover !== "" ? 0 : (openY < editorBar.y ? 8 : -8))
            opacity: win.popover !== "" ? 1 : 0
            scale: win.popover !== "" ? 1 : 0.94
            transformOrigin: Item.Bottom
            radius: 16
            color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.98)
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)

            Behavior on opacity {
                NumberAnimation {
                    duration: App.reducedMotion ? 1 : (win.popover !== "" ? 180 : 140)
                    easing.type: win.popover !== "" ? Easing.OutCubic : Easing.InCubic
                }
            }
            Behavior on scale {
                NumberAnimation {
                    duration: App.reducedMotion ? 1 : 180
                    easing.type: Easing.OutCubic
                }
            }
            Behavior on y {
                NumberAnimation {
                    duration: App.reducedMotion ? 1 : 180
                    easing.type: Easing.OutCubic
                }
            }

            // Absorb clicks inside the popover.
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                preventStealing: true
            }

            Item {
                id: popContent
                anchors.centerIn: parent
                width: win.popover === "color" ? 296
                    : (win.popover === "width" ? 216
                       : (win.popover === "size" ? 192
                          : (win.popover === "more" ? 232 : 200)))
                height: win.popover === "color" ? 76
                    : (win.popover === "width" ? 56
                       : (win.popover === "size" ? 62
                          : (win.popover === "more" ? 194 : 40)))

                // ---- Color ----
                Item {
                    visible: win.popover === "color"
                    anchors.fill: parent
                    Flow {
                        id: swatchGrid
                        width: parent.width
                        spacing: 8
                        Repeater {
                            model: ["#FFFFFF", "#101014", "#FF5A5F", "#FF9F0A",
                                    "#FFD60A", "#30D158", "#4C8DF6", "#BF5AF2"]
                            Rectangle {
                                width: 29
                                height: 29
                                radius: 15
                                color: modelData
                                border.width: Capture.activeColor.toUpperCase() === modelData.toUpperCase() ? 3 : 1
                                border.color: Capture.activeColor.toUpperCase() === modelData.toUpperCase()
                                    ? App.accentColor : Expressive.withAlpha("#000000", 0.35)
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: Capture.setActiveColor(modelData)
                                }
                            }
                        }
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 32
                        radius: 10
                        color: Expressive.surfaceContainer
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.45)
                        TextInput {
                            id: colorHexInput
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            verticalAlignment: TextInput.AlignVCenter
                            text: Capture.activeColor
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                            onEditingFinished: Capture.setActiveColor(text)
                            Keys.onEscapePressed: function(event) {
                                win.popover = ""
                                colorHexInput.focus = false
                                Qt.callLater(function() {
                                    if (win.textEditing)
                                        win.lineEditFocusFallback()
                                    else
                                        rootItem.forceActiveFocus()
                                })
                                event.accepted = true
                            }
                        }
                    }
                }

                // ---- Pen width: 3 / 6 / 10 ----
                Item {
                    visible: win.popover === "width"
                    anchors.fill: parent
                    Row {
                        anchors.centerIn: parent
                        spacing: 8
                        Repeater {
                            model: [{ w: 3, d: 8 }, { w: 6, d: 14 }, { w: 10, d: 22 }]
                            Rectangle {
                                width: 64
                                height: 48
                                radius: 12
                                color: Capture.penWidth === modelData.w
                                    ? App.accentColor : Expressive.surfaceContainer
                                border.width: 1
                                border.color: Capture.penWidth === modelData.w
                                    ? "transparent"
                                    : Expressive.withAlpha(Expressive.outlineVariant, 0.5)
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: modelData.d
                                    height: modelData.d
                                    radius: modelData.d / 2
                                    color: Capture.penWidth === modelData.w
                                        ? App.onAccentColor : Expressive.content
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        Capture.setPenWidth(modelData.w)
                                        win.popover = ""
                                    }
                                }
                            }
                        }
                    }
                }

                // ---- Font size: S / M / L = 16 / 24 / 36 ----
                Item {
                    visible: win.popover === "size"
                    anchors.fill: parent
                    Row {
                        anchors.centerIn: parent
                        spacing: 8
                        Repeater {
                            model: [{ label: "S", px: 16, preview: 14 },
                                    { label: "M", px: 24, preview: 18 },
                                    { label: "L", px: 36, preview: 24 }]
                            Rectangle {
                                width: 56
                                height: 54
                                radius: 12
                                color: Capture.textSize === modelData.px
                                    ? App.accentColor : Expressive.surfaceContainer
                                border.width: 1
                                border.color: Capture.textSize === modelData.px
                                    ? "transparent"
                                    : Expressive.withAlpha(Expressive.outlineVariant, 0.5)
                                Text {
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: Capture.textSize === modelData.px
                                        ? App.onAccentColor : Expressive.content
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: modelData.preview
                                    font.weight: Font.DemiBold
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        Capture.setTextSize(modelData.px)
                                        win.popover = ""
                                        if (win.textEditing)
                                            Qt.callLater(function() { inlineText.forceActiveFocus() })
                                    }
                                }
                            }
                        }
                    }
                }

                // ---- More menu (compact toolbar) ----
                Item {
                    visible: win.popover === "more"
                    anchors.fill: parent
                    Column {
                        anchors.fill: parent
                        spacing: 6
                        OverlayButton {
                            width: parent.width
                            label: "线宽 " + Capture.penWidth
                            onClicked: win.popover = "width"
                        }
                        OverlayButton {
                            width: parent.width
                            label: "字号 " + Capture.textSize
                            onClicked: win.popover = "size"
                        }
                        OverlayButton {
                            width: parent.width
                            label: "撤销"
                            enabled: Capture.canUndo
                            onClicked: { win.popover = ""; Capture.undo() }
                        }
                        OverlayButton {
                            width: parent.width
                            label: "前进"
                            enabled: Capture.canRedo
                            onClicked: { win.popover = ""; Capture.redo() }
                        }
                        OverlayButton {
                            width: parent.width
                            label: "OCR"
                            onClicked: { win.popover = ""; Capture.startOcrFromEditor() }
                        }
                    }
                }
            }
        }

        // ---------------- Countdown ----------------

        Item {
            visible: win.isCountdown && win.selectionCenterHere
            x: win.selCenterLocalX
            y: win.selCenterLocalY
            width: 1
            height: 1
            z: 8

            Column {
                anchors.centerIn: parent
                spacing: 6
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: Capture.countdownValue > 0 ? String(Capture.countdownValue) : ""
                    color: "#FFFFFF"
                    font.family: Expressive.fontFamily
                    font.pixelSize: 132
                    font.weight: Font.DemiBold
                    style: Text.Outline
                    styleColor: Qt.rgba(0, 0, 0, 0.45)
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: Capture.countdownValue + " 秒后开始录制"
                    color: "#FFFFFF"
                    font.family: Expressive.fontFamily
                    font.pixelSize: 15
                    font.weight: Font.Medium
                    style: Text.Outline
                    styleColor: Qt.rgba(0, 0, 0, 0.55)
                }
                OverlayButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    label: "取消"
                    onClicked: Capture.cancelCountdown()
                }
            }
        }

        // ---------------- Recording control bar ----------------

        Rectangle {
            id: recBar
            objectName: "captureRecBar"
            // R25 (clarified): the recording bar stays at the top center of
            // the screen, like the selecting capsule, not on the window top.
            visible: win.isRecording && win.isPrimary && !win.discardConfirmOpen
            x: win.isRecording ? 0
                               : Math.max(12, Math.min(parent.width - width - 12,
                                                       (parent.width - width) / 2))
            y: win.isRecording ? 0 : 20
            width: recRow.implicitWidth + 20
            height: recRow.implicitHeight + 16
            onWidthChanged: if (win.isRecording && win.isPrimary) Qt.callLater(win.fitToRecordingBar)
            onHeightChanged: if (win.isRecording && win.isPrimary) Qt.callLater(win.fitToRecordingBar)
            radius: 22
            color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.97)
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)
            z: 9

            MouseArea {
                id: recDrag
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                hoverEnabled: true
                preventStealing: true
                cursorShape: Qt.SizeAllCursor
                onPressed: App.beginCaptureBarDrag()
                onPositionChanged: {
                    if (recDrag.pressed)
                        App.dragCaptureBarToCursor()
                }
                onReleased: App.endCaptureBarDrag()
                onCanceled: App.endCaptureBarDrag()
            }

            Row {
                id: recRow
                anchors.centerIn: parent
                spacing: 8
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\uE784"
                    color: Expressive.withAlpha(Expressive.contentVariant, 0.8)
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 13
                }
                OverlayButton {
                    label: Capture.recPaused ? "继续" : "暂停"
                    active: Capture.recPaused
                    onClicked: Capture.togglePauseRecording()
                }
                Rectangle {
                    width: 1; height: 24
                    color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: win.formatDuration(Capture.recElapsedMs)
                    color: Capture.recPaused ? Expressive.contentVariant : Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }
                Rectangle {
                    width: 1; height: 24
                    color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
                }
                OverlayButton {
                    label: "麦克风 " + (Capture.recMicOn ? "开" : "关")
                    active: Capture.recMicOn
                    enabled: Capture.recMicAvailable
                    onClicked: Capture.toggleMic()
                }
                OverlayButton {
                    label: "电脑声音 " + (Capture.recSystemAudioOn ? "开" : "关")
                    active: Capture.recSystemAudioOn
                    enabled: Capture.recSystemAudioAvailable
                    onClicked: Capture.toggleSystemAudio()
                }
                Rectangle {
                    width: 1; height: 24
                    color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
                }
                OverlayButton {
                    label: "截屏"
                    onClicked: Capture.recordingScreenshot()
                }
                OverlayButton {
                    label: "OCR"
                    onClicked: Capture.recordingOcr()
                }
                Rectangle {
                    width: 1; height: 24
                    color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
                }
                OverlayButton {
                    label: "结束"
                    active: true
                    onClicked: Capture.stopRecording()
                }
                OverlayButton {
                    label: "放弃"
                    onClicked: Capture.discardRecording()
                }
            }
        }

        // Confirmation card shown under the rec bar when Esc is pressed while
        // recording. Enter confirms discarding; Esc closes it and keeps going.
        Rectangle {
            id: discardConfirm
            objectName: "captureDiscardConfirm"
            visible: win.discardConfirmOpen && win.isRecording && win.isPrimary
            z: 20
            x: 0
            y: 0
            width: discardCol.implicitWidth + 40
            height: discardCol.implicitHeight + 26
            radius: 16
            color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.98)
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)

            Column {
                id: discardCol
                anchors.centerIn: parent
                spacing: 10
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "放弃本次录屏？"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "录制内容将被丢弃且不会保存 · Enter 确认放弃，Esc 继续录制"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 8
                    OverlayButton {
                        label: "继续录制"
                        onClicked: win.cancelDiscardRecording()
                    }
                    OverlayButton {
                        label: "放弃录屏"
                        active: true
                        onClicked: win.confirmDiscardRecording()
                    }
                }
            }
        }

        // ---------------- Scroll capture progress bar ----------------

        Rectangle {
            id: scrollBar
            objectName: "captureScrollBar"
            visible: win.isScrolling && win.isPrimary
            x: win.isScrolling ? 0
                               : Math.max(12, Math.min(parent.width - width - 12,
                                                       (parent.width - width) / 2))
            y: win.isScrolling ? 0 : 20
            width: scrollRow.implicitWidth + 20
            height: scrollRow.implicitHeight + 16
            onWidthChanged: if (win.isScrolling && win.isPrimary) Qt.callLater(win.fitToScrollBar)
            onHeightChanged: if (win.isScrolling && win.isPrimary) Qt.callLater(win.fitToScrollBar)
            radius: 22
            color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.97)
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)
            z: 9

            Row {
                id: scrollRow
                anchors.centerIn: parent
                spacing: 8
                Item {
                    width: 22
                    height: 22
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        anchors.centerIn: parent
                        text: "\uE7C3"
                        color: Expressive.content
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 14
                    }
                    Text {
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.rightMargin: -2
                        anchors.bottomMargin: -2
                        text: "\uE70D"
                        color: Expressive.content
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 8
                    }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "滚动截屏中 · 第 " + Capture.scrollStep + " 屏 · "
                          + Capture.scrollHeight + " px"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
                Rectangle {
                    width: 1; height: 22
                    anchors.verticalCenter: parent.verticalCenter
                    color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
                }
                OverlayButton {
                    label: "停止"
                    active: true
                    onClicked: Capture.stopScrollCapture()
                }
                OverlayButton {
                    label: "取消"
                    onClicked: Capture.discard()
                }
            }
        }

        // ---------------- OCR panel ----------------

        Rectangle {
            id: ocrPanel
            visible: (win.isOcrRunning || win.isOcrResult) && win.isPrimary
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 24
            width: Math.min(parent.width - 64, 720)
            height: win.isOcrRunning ? 124 : 300
            radius: 20
            color: Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.98)
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)
            z: 10

            Column {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10

                Text {
                    text: win.isOcrRunning ? "正在识别文字…"
                                           : (Capture.ocrError.length > 0 ? "识别失败"
                                                                          : "识别结果")
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }

                Text {
                    visible: win.isOcrResult && Capture.ocrError.length > 0
                    width: parent.width
                    text: Capture.ocrError
                    color: Expressive.error
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }

                Rectangle {
                    visible: win.isOcrResult && Capture.ocrError.length === 0
                    width: parent.width
                    height: 196
                    radius: 12
                    color: Expressive.surfaceContainer
                    border.width: 1
                    border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.4)

                    Flickable {
                        id: ocrFlick
                        anchors.fill: parent
                        anchors.margins: 10
                        clip: true
                        contentWidth: width
                        contentHeight: ocrTextOutput.implicitHeight
                        boundsBehavior: Flickable.StopAtBounds
                        Text {
                            id: ocrTextOutput
                            width: ocrFlick.width
                            text: Capture.ocrText.length > 0 ? Capture.ocrText : "未识别到文字"
                            color: Capture.ocrText.length > 0 ? Expressive.content
                                                              : Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                            lineHeight: 1.35
                            wrapMode: Text.Wrap
                        }
                    }
                }

                Item { width: 1; height: 1 }

                Row {
                    anchors.right: parent.right
                    spacing: 8
                    OverlayButton {
                        visible: win.isOcrRunning
                        label: "取消"
                        onClicked: Capture.escape()
                    }
                    OverlayButton {
                        visible: win.isOcrResult && Capture.ocrError.length === 0
                        label: "复制全部"
                        active: true
                        enabled: Capture.ocrText.length > 0
                        onClicked: Capture.ocrCopyAll()
                    }
                    OverlayButton {
                        visible: win.isOcrResult && Capture.ocrFromEditor
                        label: "返回编辑"
                        onClicked: Capture.ocrBack()
                    }
                    OverlayButton {
                        visible: win.isOcrResult
                        label: "关闭"
                        onClicked: Capture.ocrClose()
                    }
                }
            }
        }
    }
}
