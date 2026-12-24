import QtQuick
import QtQuick.Window
import Tender

Rectangle {
    id: page
    color: Expressive.paper
    focus: true

    property string section: "play"
    property int sectionIndex: 0
    property int prevSectionIndex: -1

    Component.onCompleted: {
        if (Feel.initialSection.length > 0 && Feel.initialSection !== "play")
            page.setSection(Feel.initialSection, true)
    }
    property int sectionDir: 1
    property bool fullscreenMode: false
    property bool drawerOpen: false
    property var pendingDeletePaths: []
    property string pendingDeleteName: ""
    property string renamingPath: ""
    property string renameDraft: ""
    property string renameOriginal: ""
    property var renameInputItem: null
    property string toastText: ""
    property string drawerTab: "playlist"
    property bool bookmarkDialogOpen: false
    property string bookmarkLabel: ""
    property bool scrubbing: false
    property real scrubValue: 0
    property string osdText: ""
    property bool modeMenuOpen: false
    property bool rateMenuOpen: false
    property string captureActionId: ""
    property string captureActionLabel: ""
    property bool contextMenuOpen: false
    property real contextMenuX: 0
    property real contextMenuY: 0
    property var contextMenuItem: null
    property int contextMenuIndex: -1
    property bool previewVisible: false
    property real previewFrac: 0
    property real previewX: 0
    readonly property bool editingText: page.renamingPath.length > 0
        || (librarySection.visible && searchBox.inputActiveFocus)
        || page.bookmarkDialogOpen || page.captureActionId.length > 0
        || page.contextMenuOpen
    signal fullscreenToggleRequested()

    onBookmarkDialogOpenChanged: if (bookmarkDialogOpen)
        Qt.callLater(function() { bmInput.forceActiveFocus() })
    onCaptureActionIdChanged: if (captureActionId.length > 0)
        Qt.callLater(function() { captureOverlay.forceActiveFocus() })
    onDrawerTabChanged: if (drawerTab === "info")
        Feel.refreshCurrentInfo()

    readonly property var sectionOrder: ["play", "library", "settings", "help"]

    function sectionIndexFor(name) {
        var i = page.sectionOrder.indexOf(name)
        return i < 0 ? 0 : i
    }
    property real panX: 0
    property real panY: 0
    property bool dragging: false
    property bool isGif: Feel.filePath.toLowerCase().endsWith(".gif")
    readonly property real dragThreshold: 5
    readonly property int clickDelay: 300

    function setSection(name, fromHistory) {
        if (page.section === name)
            return
        if (page.renamingPath.length > 0)
            page.commitRename()
        page.closeContextMenu()
        page.previewVisible = false
        previewTimer.stop()
        if (name !== "play") {
            if (page.fullscreenMode)
                page.fullscreenToggleRequested()
            page.drawerOpen = false
        }
        if (name !== "library")
            librarySection.sortMenuOpen = false
        var idx = page.sectionIndexFor(name)
        page.sectionDir = idx > page.sectionIndex ? 1 : -1
        page.prevSectionIndex = page.sectionIndex
        page.sectionIndex = idx
        page.section = name
        page.modeMenuOpen = false
        page.rateMenuOpen = false
        if (!fromHistory && typeof Feel.recordSectionChange === "function")
            Feel.recordSectionChange(name)
        sectionSettleTimer.restart()
    }

    function toggleFullscreen() {
        if (page.section !== "play")
            return
        page.fullscreenToggleRequested()
    }

    function requestDelete(path, name) {
        if (!path || path.length === 0)
            return
        if (Feel.directDelete) {
            Feel.deleteFile(path)
            return
        }
        page.pendingDeletePaths = [path]
        page.pendingDeleteName = name && name.length > 0 ? name : path
    }

    function requestDeleteSelected() {
        var arr = Feel.selectedPaths
        if (!arr || arr.length === 0)
            return
        if (Feel.directDelete) {
            Feel.deleteSelected()
            return
        }
        var copy = []
        for (var i = 0; i < arr.length; ++i)
            copy.push(arr[i])
        page.pendingDeletePaths = copy
        page.pendingDeleteName = arr.length === 1 ? arr[0] : (arr.length + " 个项目")
    }

    function confirmDelete() {
        var paths = page.pendingDeletePaths
        page.pendingDeletePaths = []
        page.pendingDeleteName = ""
        if (!paths || paths.length === 0)
            return
        if (paths.length > 1)
            Feel.deleteSelected()
        else
            Feel.deleteFile(paths[0])
    }

    function cancelDelete() {
        page.pendingDeletePaths = []
        page.pendingDeleteName = ""
    }

    function startRenameSelected() {
        var arr = Feel.selectedPaths
        if (!arr || arr.length !== 1)
            return
        var target = arr[0]
        var name = ""
        var items = Feel.libraryItems
        for (var i = 0; i < items.length; ++i) {
            if (items[i].path.toLowerCase() === target.toLowerCase()) {
                name = items[i].name
                break
            }
        }
        if (name.length > 0)
            page.startRename(target, name)
    }

    function showToast(message) {
        page.toastText = message
        toastTimer.restart()
    }

    function showOsd(message) {
        page.osdText = message
        osdTimer.restart()
    }

    function formatTime(ms) {
        var total = Math.max(0, Math.floor(ms / 1000))
        var h = Math.floor(total / 3600)
        var m = Math.floor((total % 3600) / 60)
        var s = total % 60
        var ss = s < 10 ? "0" + s : "" + s
        if (h > 0)
            return h + ":" + (m < 10 ? "0" + m : m) + ":" + ss
        return m + ":" + ss
    }

    function formatSize(bytes) {
        var b = Number(bytes)
        if (!(b >= 0))
            return ""
        if (b < 1024)
            return b + " B"
        var kb = b / 1024
        if (kb < 1024)
            return kb.toFixed(1) + " KB"
        var mb = kb / 1024
        if (mb < 1024)
            return mb.toFixed(1) + " MB"
        return (mb / 1024).toFixed(2) + " GB"
    }

    function playModeLabel(mode) {
        if (mode === "once")
            return "单次"
        if (mode === "one")
            return "单曲"
        if (mode === "shuffle")
            return "随机"
        return "列表"
    }

    function rateLabel(rate) {
        if (Math.abs(rate - 1.0) < 0.001)
            return "1.0×"
        return ("" + rate).replace(/0$/, "") + "×"
    }

    function openBookmarkDialog() {
        if (Feel.filePath.length === 0 || Feel.mediaKind === "image")
            return
        page.bookmarkLabel = ""
        page.bookmarkDialogOpen = true
    }

    function saveBookmark() {
        if (!page.bookmarkDialogOpen)
            return
        Feel.addBookmark(Feel.positionMs, page.bookmarkLabel)
        page.bookmarkDialogOpen = false
        page.bookmarkLabel = ""
    }

    function cancelBookmark() {
        page.bookmarkDialogOpen = false
        page.bookmarkLabel = ""
    }

    function openContextMenu(item, index, px, py) {
        if (!item)
            return
        if (page.renamingPath.length > 0)
            page.commitRename()
        page.contextMenuItem = item
        page.contextMenuIndex = index
        page.contextMenuX = px
        page.contextMenuY = py
        page.contextMenuOpen = true
    }

    function closeContextMenu() {
        page.contextMenuOpen = false
        page.contextMenuItem = null
        page.contextMenuIndex = -1
    }

    function handleContextAction(action) {
        var item = page.contextMenuItem
        var index = page.contextMenuIndex
        page.closeContextMenu()
        if (!item)
            return
        if (action === "open") {
            if (item.kind === "folder") {
                Feel.navigateLibrary(item.path)
            } else {
                Feel.openLibraryIndex(index)
                page.setSection("play")
            }
        } else if (action === "move") {
            Feel.clearSelection()
            Feel.toggleSelectionAt(index)
            Feel.requestMoveTarget()
        } else if (action === "rename") {
            page.startRename(item.path, item.name)
        } else if (action === "delete") {
            page.requestDelete(item.path, item.name)
        }
    }

    function bookmarkMarks() {
        var out = []
        var dur = Feel.durationMs
        var list = Feel.bookmarks || []
        if (!(dur > 0))
            return out
        for (var i = 0; i < list.length; ++i) {
            var pos = Number(list[i].posMs)
            if (pos > 0 && pos < dur)
                out.push(pos / dur)
        }
        return out
    }

    function sequenceFromKey(event) {
        var key = ""
        var k = event.key
        if (k >= Qt.Key_A && k <= Qt.Key_Z)
            key = String.fromCharCode(k)
        else if (k >= Qt.Key_0 && k <= Qt.Key_9)
            key = String.fromCharCode(k)
        else if (k >= Qt.Key_F1 && k <= Qt.Key_F12)
            key = "F" + (k - Qt.Key_F1 + 1)
        else {
            var map = {}
            map[Qt.Key_Space] = "Space"
            map[Qt.Key_Return] = "Return"
            map[Qt.Key_Enter] = "Enter"
            map[Qt.Key_Tab] = "Tab"
            map[Qt.Key_Backtab] = "Backtab"
            map[Qt.Key_Backspace] = "Backspace"
            map[Qt.Key_Delete] = "Del"
            map[Qt.Key_Left] = "Left"
            map[Qt.Key_Right] = "Right"
            map[Qt.Key_Up] = "Up"
            map[Qt.Key_Down] = "Down"
            map[Qt.Key_Home] = "Home"
            map[Qt.Key_End] = "End"
            map[Qt.Key_PageUp] = "PgUp"
            map[Qt.Key_PageDown] = "PgDown"
            map[Qt.Key_BracketLeft] = "["
            map[Qt.Key_BracketRight] = "]"
            map[Qt.Key_Minus] = "-"
            map[Qt.Key_Equal] = "="
            map[Qt.Key_Comma] = ","
            map[Qt.Key_Period] = "."
            map[Qt.Key_Slash] = "/"
            map[Qt.Key_Backslash] = "\\"
            map[Qt.Key_Semicolon] = ";"
            map[Qt.Key_Apostrophe] = "'"
            key = map[k] || ""
        }
        if (key.length === 0)
            return ""
        var mods = ""
        if (event.modifiers & Qt.ControlModifier)
            mods += "Ctrl+"
        if (event.modifiers & Qt.AltModifier)
            mods += "Alt+"
        if (event.modifiers & Qt.ShiftModifier)
            mods += "Shift+"
        if (event.modifiers & Qt.MetaModifier)
            mods += "Meta+"
        return mods + key
    }

    function startRename(path, name) {
        if (!path || path.length === 0)
            return
        page.renameOriginal = name
        page.renameDraft = name
        page.renamingPath = path
    }

    function commitRename() {
        if (page.renamingPath.length === 0)
            return
        var target = page.renamingPath
        var name = page.renameDraft.trimmed()
        var original = page.renameOriginal
        page.renamingPath = ""
        page.renameDraft = ""
        page.renameOriginal = ""
        page.renameInputItem = null
        if (name.length === 0 || name === original)
            return
        if (Feel.renameFile(target, name))
            page.showToast("已重命名为 " + name)
        else
            page.showToast("重命名失败：" + (Feel.lastError.length > 0 ? Feel.lastError : "未知错误"))
    }

    function cancelRename() {
        page.renamingPath = ""
        page.renameDraft = ""
        page.renameOriginal = ""
        page.renameInputItem = null
    }

    function handleEsc() {
        if (page.captureActionId.length > 0) {
            page.captureActionId = ""
            return
        }
        if (page.bookmarkDialogOpen) {
            page.cancelBookmark()
            return
        }
        if (page.contextMenuOpen) {
            page.closeContextMenu()
            return
        }
        if (librarySection.visible && searchBox.inputActiveFocus) {
            searchBox.clear()
            page.forceActiveFocus()
            return
        }
        if (page.renamingPath.length > 0) {
            page.cancelRename()
            page.forceActiveFocus()
            return
        }
        if (page.pendingDeletePaths.length > 0) {
            page.cancelDelete()
            return
        }
        if (page.fullscreenMode) {
            page.fullscreenToggleRequested()
            return
        }
        if (page.drawerOpen) {
            page.drawerOpen = false
            return
        }
        if (page.section === "library" && Feel.selectionMode) {
            Feel.setSelectionMode(false)
            return
        }
        App.closeFeelWindow(Window.window)
    }

    function clampPan() {
        if (Feel.mediaKind !== "image" && Feel.mediaKind !== "video") {
            page.panX = 0
            page.panY = 0
            return
        }
        var pw = 1
        var ph = 1
        if (Feel.mediaKind === "image") {
            var img = page.isGif ? gifImage : stillImage
            pw = Math.max(1, img.paintedWidth) * Feel.zoom
            ph = Math.max(1, img.paintedHeight) * Feel.zoom
        } else {
            pw = Math.max(1, canvas.width) * Feel.zoom
            ph = Math.max(1, canvas.height) * Feel.zoom
        }
        if (Feel.rotation % 180 !== 0) {
            var t = pw
            pw = ph
            ph = t
        }
        var maxX = Math.max(0, (pw - canvas.width) / 2)
        var maxY = Math.max(0, (ph - canvas.height) / 2)
        page.panX = Math.max(-maxX, Math.min(maxX, page.panX))
        page.panY = Math.max(-maxY, Math.min(maxY, page.panY))
    }

    function cycleInt(prop, min, max, delta) {
        var v = Number(Feel[prop]) + delta
        if (v < min)
            v = min
        if (v > max)
            v = max
        Feel[prop] = v
    }

    component ChipButton: Rectangle {
        id: chip
        property string label: ""
        property bool selected: false
        signal clicked()
        implicitWidth: chipLabel.implicitWidth + 24
        implicitHeight: 30
        radius: Expressive.shapeFull
        color: chip.selected ? Expressive.secondaryContainer
                             : (chipMouse.containsMouse ? Expressive.hover : Expressive.surfaceContainerHigh)
        border.width: 1
        border.color: chip.selected ? Expressive.primary : Expressive.withAlpha(Expressive.outlineVariant, 0.5)
        Text {
            id: chipLabel
            anchors.centerIn: parent
            text: chip.label
            color: chip.selected ? Expressive.contentSecondaryContainer : Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.labelMedium.size
            font.weight: chip.selected ? 600 : 400
        }
        MouseArea {
            id: chipMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: chip.clicked()
        }
    }

    component FeelToolButton: Rectangle {
        id: tb
        property string icon: ""
        property string tip: ""
        property bool tipAbove: false
        property bool active: false
        property bool danger: false
        signal clicked()
        signal wheeled(int delta)
        implicitWidth: 36
        implicitHeight: 36
        radius: Expressive.shapeFull
        opacity: enabled ? 1.0 : 0.4
        color: tb.active ? Expressive.secondaryContainer
                         : (tbMouse.pressed ? Expressive.surfaceContainerHighest
                            : (tbMouse.containsMouse ? Expressive.surfaceContainerHigh : "transparent"))
        border.width: tb.active ? 1 : 0
        border.color: Expressive.primary

        FeelIcon {
            anchors.centerIn: parent
            width: 20
            height: 20
            kind: tb.icon
            color: tb.danger ? Expressive.error
                             : (tb.active ? Expressive.contentSecondaryContainer : Expressive.content)
        }

        MouseArea {
            id: tbMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                if (page.renamingPath.length > 0)
                    page.commitRename()
                tb.clicked()
            }
            onWheel: (wheel) => {
                var d = wheel.angleDelta.y !== 0 ? wheel.angleDelta.y : wheel.pixelDelta.y
                if (d !== 0) {
                    tb.wheeled(d)
                    wheel.accepted = true
                }
            }
        }

        Rectangle {
            id: tipBubble
            visible: tb.tip.length > 0 && tbMouse.containsMouse
            z: 300
            width: tipLabel.implicitWidth + 18
            height: 26
            radius: 8
            color: Expressive.surfaceContainerHighest
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)

            x: {
                var pos = tb.mapToItem(page, 0, 0)
                var desired = (tb.width - width) / 2
                var minX = 8 - pos.x
                var maxX = page.width - 8 - width - pos.x
                return Math.max(minX, Math.min(maxX, desired))
            }
            y: {
                var pos = tb.mapToItem(page, 0, 0)
                var above = -height - 6
                var below = tb.height + 6
                var first = tb.tipAbove ? above : below
                if (pos.y + first < 4)
                    first = below
                if (pos.y + first + height > page.height - 4)
                    first = above
                return first
            }

            Text {
                id: tipLabel
                anchors.centerIn: parent
                text: tb.tip
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 11
            }
        }
    }

    component StageAction: Rectangle {
        id: sa
        property string text: ""
        property string icon: ""
        property int role: 0
        signal clicked()
        implicitWidth: saRow.implicitWidth + 32
        implicitHeight: 40
        radius: Expressive.shapeFull
        opacity: enabled ? 1.0 : 0.4
        color: sa.role === 1 ? App.accentColor
                             : (saMouse.pressed ? Expressive.surfaceContainerHighest
                                : (saMouse.containsMouse ? Expressive.surfaceContainerHigh : Expressive.surfaceContainerLow))
        border.width: sa.role === 1 ? 0 : 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)

        Row {
            id: saRow
            anchors.centerIn: parent
            spacing: 8
            FeelIcon {
                anchors.verticalCenter: parent.verticalCenter
                width: 18
                height: 18
                kind: sa.icon
                color: sa.role === 1 ? App.onAccentColor : Expressive.content
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: sa.text
                color: sa.role === 1 ? App.onAccentColor : Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.labelLarge.size
                font.weight: 600
            }
        }
        MouseArea {
            id: saMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: sa.clicked()
        }
    }

    component FeelSlider: Item {
        id: sl
        property real value: 0
        property bool dragging: false
        property real dragValue: 0
        property var marks: []
        signal scrubStarted(real frac)
        signal scrubMoved(real frac)
        signal scrubFinished(real frac)
        signal hovered(real frac)
        signal hoverExited()

        function fracAt(px) {
            return Math.max(0, Math.min(1, px / Math.max(1, width)))
        }

        readonly property real shown: sl.dragging ? sl.dragValue : Math.max(0, Math.min(1, sl.value))

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: 4
            radius: 2
            color: Expressive.surfaceContainerHighest
            Rectangle {
                width: parent.width * sl.shown
                height: parent.height
                radius: 2
                color: App.accentColor
            }
        }
        Repeater {
            model: sl.marks
            delegate: Rectangle {
                width: 2
                height: 9
                radius: 1
                color: App.accentColor
                opacity: 0.9
                anchors.verticalCenter: parent.verticalCenter
                x: Math.max(0, Math.min(1, Number(modelData))) * (sl.width - width)
            }
        }
        Rectangle {
            width: 12
            height: 12
            radius: 6
            color: App.accentColor
            anchors.verticalCenter: parent.verticalCenter
            x: sl.shown * (sl.width - width)
        }
        MouseArea {
            anchors.fill: parent
            anchors.topMargin: -8
            anchors.bottomMargin: -8
            acceptedButtons: Qt.LeftButton
            hoverEnabled: true
            onPressed: (mouse) => {
                sl.dragging = true
                sl.dragValue = sl.fracAt(mouse.x)
                sl.scrubStarted(sl.dragValue)
            }
            onPositionChanged: (mouse) => {
                if (sl.dragging) {
                    sl.dragValue = sl.fracAt(mouse.x)
                    sl.scrubMoved(sl.dragValue)
                    return
                }
                sl.hovered(sl.fracAt(mouse.x))
            }
            onReleased: (mouse) => {
                if (!sl.dragging)
                    return
                var f = sl.fracAt(mouse.x)
                sl.dragValue = f
                sl.dragging = false
                sl.scrubFinished(f)
            }
            onExited: sl.hoverExited()
            onCanceled: {
                sl.dragging = false
            }
        }
    }

    component KeyCap: Rectangle {
        id: keycap
        property string label: ""
        property bool clickable: false
        signal clicked()
        implicitWidth: keyLabel.implicitWidth + 18
        implicitHeight: 26
        radius: 8
        color: keyMouse.containsMouse && clickable ? Expressive.secondaryContainer : Expressive.surfaceContainerHigh
        border.width: 1
        border.color: clickable && keyMouse.containsMouse ? Expressive.primary
                                                          : Expressive.withAlpha(Expressive.outlineVariant, 0.55)
        Text {
            id: keyLabel
            anchors.centerIn: parent
            text: parent.label
            color: Expressive.content
            font.family: "Consolas"
            font.pixelSize: 12
            font.weight: 600
        }
        MouseArea {
            id: keyMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: clickable
            cursorShape: clickable ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: keycap.clicked()
        }
    }

    component Breadcrumb: Item {
        id: bc
        property string path: ""
        property var segments: []
        property var shown: []
        property bool truncated: false

        function buildSegments(p) {
            var out = []
            if (!p)
                return out
            var s = p.replace(/\//g, "\\")
            var start = 0
            var acc = ""
            if (/^[A-Za-z]:/.test(s)) {
                acc = s.substring(0, 2) + "\\"
                out.push({ label: s.substring(0, 2), path: acc })
                start = 3
            }
            var parts = s.substring(start).split("\\")
            for (var i = 0; i < parts.length; ++i) {
                if (!parts[i])
                    continue
                if (acc.length > 0 && acc.charAt(acc.length - 1) !== "\\")
                    acc += "\\"
                acc += parts[i]
                out.push({ label: parts[i], path: acc })
            }
            return out
        }

        function textWidth(t) {
            measure.text = t
            return measure.advanceWidth
        }

        function recompute() {
            var segs = buildSegments(path)
            segments = segs
            if (segs.length === 0) {
                shown = []
                truncated = false
                return
            }
            var avail = Math.max(0, width - 6)
            var total = 0
            for (var i = 0; i < segs.length; ++i)
                total += textWidth(segs[i].label) + 26
            if (total <= avail) {
                shown = segs
                truncated = false
                return
            }
            var out = []
            var used = textWidth("…") + 30
            for (var j = segs.length - 1; j >= 0; --j) {
                var w = textWidth(segs[j].label) + 26
                if (used + w > avail && out.length > 0)
                    break
                out.unshift(segs[j])
                used += w
            }
            shown = out
            truncated = out.length < segs.length
        }

        onPathChanged: recompute()
        onWidthChanged: recompute()

        TextMetrics {
            id: measure
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
        }

        Row {
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            spacing: 2

            Rectangle {
                visible: bc.truncated
                width: 26
                height: 28
                radius: Expressive.shapeMd
                color: "transparent"
                Text {
                    anchors.centerIn: parent
                    text: "…"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }
            }

            Repeater {
                model: bc.shown
                delegate: Row {
                    spacing: 2

                    Rectangle {
                        height: 28
                        width: segLabel.implicitWidth + 16
                        radius: Expressive.shapeMd
                        color: segMouse.containsMouse ? Expressive.hover : "transparent"

                        Text {
                            id: segLabel
                            anchors.centerIn: parent
                            text: modelData.label
                            color: index === bc.shown.length - 1 ? Expressive.content : Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            font.weight: index === bc.shown.length - 1 ? 600 : 400
                        }
                        MouseArea {
                            id: segMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: Feel.navigateLibrary(modelData.path)
                        }
                    }
                    Text {
                        visible: index < bc.shown.length - 1
                        anchors.verticalCenter: parent.verticalCenter
                        text: "›"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                }
            }
        }
    }

    component StageEmptyState: Column {
        id: emptyRoot
        property string title: ""
        property string subtitle: ""
        property string primaryText: "打开文件"
        property string secondaryText: "打开文件夹"
        property string primaryIcon: "openFile"
        property string secondaryIcon: "openFolder"
        signal primaryClicked()
        signal secondaryClicked()
        spacing: 14

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: emptyRoot.title
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.subtitle.size
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: emptyRoot.subtitle.length > 0
            width: Math.min(implicitWidth, emptyRoot.parent ? emptyRoot.parent.width - 48 : implicitWidth)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: emptyRoot.subtitle
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 10
            StageAction {
                text: emptyRoot.primaryText
                icon: emptyRoot.primaryIcon
                role: 1
                onClicked: emptyRoot.primaryClicked()
            }
            StageAction {
                text: emptyRoot.secondaryText
                icon: emptyRoot.secondaryIcon
                role: 0
                onClicked: emptyRoot.secondaryClicked()
            }
        }
    }

    Timer {
        id: sectionSettleTimer
        interval: 240
        repeat: false
        onTriggered: page.prevSectionIndex = -1
    }

    Timer {
        id: toastTimer
        interval: 1800
        repeat: false
        onTriggered: page.toastText = ""
    }

    Timer {
        id: osdTimer
        interval: 1200
        repeat: false
        onTriggered: page.osdText = ""
    }

    Timer {
        id: previewTimer
        interval: 70
        repeat: false
        onTriggered: {
            if (page.previewVisible && Feel.mediaKind === "video" && Feel.durationMs > 0)
                Feel.requestPreview(Math.round(page.previewFrac * Feel.durationMs))
        }
    }

    // Shortcut host driven by FeelService's action registry.
    Instantiator {
        model: Feel.shortcuts
        delegate: QtObject {
            id: shortcutDelegate
            required property var modelData
            property bool textInputFocused: page.editingText
            property bool contextActive: {
                var ctx = shortcutDelegate.modelData.context
                if (ctx === "global")
                    return true
                if (ctx === "play")
                    return page.section === "play"
                if (ctx === "library")
                    return page.section === "library"
                return true
            }
            property var binding: Shortcut {
                sequence: shortcutDelegate.modelData.sequence
                enabled: shortcutDelegate.modelData.implemented
                         && shortcutDelegate.contextActive
                         && (!shortcutDelegate.textInputFocused
                             || shortcutDelegate.modelData.id === "global.esc")
                onActivated: Feel.invokeAction(shortcutDelegate.modelData.id)
            }
        }
    }

    Connections {
        target: Feel
        function onActionTriggered(id) {
            if (id === "global.tabPlay")
                page.setSection("play")
            else if (id === "global.tabLibrary")
                page.setSection("library")
            else if (id === "global.tabSettings")
                page.setSection("settings")
            else if (id === "global.tabHelp")
                page.setSection("help")
            else if (id === "global.fullscreen")
                page.toggleFullscreen()
            else if (id === "global.esc")
                page.handleEsc()
            else if (id === "lib.search") {
                page.setSection("library")
                Qt.callLater(function() { searchBox.forceFocus() })
            }
            else if (id === "play.favorite") {
                page.showToast(Feel.currentFavorite ? "已收藏" : "已取消收藏")
            }
            else if (id === "play.bookmark") {
                page.openBookmarkDialog()
            }
            else if (id === "play.bookmarkAdded") {
                page.showToast("已添加书签")
            }
            else if (id === "play.mode") {
                page.showToast("播放模式：" + page.playModeLabel(Feel.playMode))
            }
            else if (id === "play.speed") {
                page.showToast("倍速：" + page.rateLabel(Feel.playbackRate))
            }
            else if (id === "play.volumeUp" || id === "play.volumeDown") {
                page.showOsd(Feel.mediaMuted ? "静音" : ("音量 " + Feel.mediaVolume + "%"))
            }
            else if (id === "lib.back") {
                if (page.section === "library" || page.section === "play")
                    Feel.goBack()
            }
            else if (id === "lib.forward") {
                if (page.section === "library" || page.section === "play")
                    Feel.goForward()
            }
            else if (id === "lib.selectAll") {
                if (page.section === "library")
                    Feel.toggleSelectAll()
            }
            else if (id === "lib.move") {
                if (page.section === "library")
                    Feel.requestMoveTarget()
            }
            else if (id === "lib.delete") {
                if (page.section === "library") {
                    if (Feel.selectedCount > 0)
                        page.requestDeleteSelected()
                    else if (Feel.filePath.length > 0)
                        page.requestDelete(Feel.filePath, Feel.fileName)
                }
            }
            else if (id === "lib.rename") {
                if (page.section === "library")
                    page.startRenameSelected()
            }
            else if (id === "lib.open") {
                if (page.section === "library") {
                    var opened = Feel.openSelected()
                    if (opened === "media")
                        page.setSection("play")
                }
            }
            else if (id === "play.drawer") {
                if (page.section === "play")
                    page.drawerOpen = !page.drawerOpen
            }
            else if (id === "play.delete") {
                if (Feel.filePath.length > 0)
                    page.requestDelete(Feel.filePath, Feel.fileName)
            }
        }
        function onSectionRequested(section) {
            page.setSection(section, true)
        }
        function onCurrentChanged() {
            page.panX = 0
            page.panY = 0
            page.dragging = false
            page.scrubbing = false
            page.scrubValue = 0
            page.modeMenuOpen = false
            page.rateMenuOpen = false
            page.previewVisible = false
            previewTimer.stop()
            page.closeContextMenu()
            if (page.bookmarkDialogOpen)
                page.cancelBookmark()
        }
        function onZoomChanged() {
            page.clampPan()
        }
        function onRotationChanged() {
            page.clampPan()
        }
    }

    // ---------------- Top bar ----------------
    Rectangle {
        id: topBar
        z: 100
        visible: !page.fullscreenMode
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 64
        color: Expressive.surfaceContainerLow

        MouseArea {
            anchors.fill: parent
            z: -1
            acceptedButtons: Qt.LeftButton
            onPressed: {
                if (page.renamingPath.length > 0)
                    page.commitRename()
            }
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: Expressive.withAlpha(Expressive.outlineVariant, 0.4)
        }

        Item {
            id: titleBox
            anchors.left: parent.left
            anchors.leftMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            width: 220
            height: 34

            Text {
                id: titleText
                anchors.fill: parent
                verticalAlignment: Text.AlignVCenter
                visible: page.section === "library"
                         || page.renamingPath.length === 0 || page.renamingPath !== Feel.filePath
                elide: Text.ElideRight
                text: Feel.fileName.length > 0 ? Feel.fileName : "未打开文件"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: 500

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.IBeamCursor
                    enabled: Feel.filePath.length > 0 && page.section !== "library"
                    onClicked: page.startRename(Feel.filePath, Feel.fileName)
                }
            }

            Rectangle {
                id: titleRenameBox
                visible: page.section !== "library"
                         && Feel.filePath.length > 0 && page.renamingPath === Feel.filePath
                anchors.fill: parent
                radius: Expressive.shapeMd
                color: Expressive.surfaceContainerHigh
                border.width: 1
                border.color: App.accentColor
                clip: true

                onVisibleChanged: {
                    if (visible) {
                        page.renameInputItem = titleRenameInput
                        Qt.callLater(function() {
                            if (page.renamingPath === Feel.filePath) {
                                titleRenameInput.forceActiveFocus()
                                var dot = page.renameDraft.lastIndexOf(".")
                                titleRenameInput.select(0, dot > 0 ? dot : page.renameDraft.length)
                            }
                        })
                    } else if (page.renameInputItem === titleRenameInput) {
                        page.renameInputItem = null
                    }
                }

                TextInput {
                    id: titleRenameInput
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    horizontalAlignment: TextInput.AlignHCenter
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    selectByMouse: true
                    color: Expressive.content
                    selectionColor: App.accentColor
                    selectedTextColor: App.onAccentColor
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    text: page.renameDraft
                    onTextEdited: (value) => { page.renameDraft = value }
                    onActiveFocusChanged: if (!activeFocus && page.renamingPath === Feel.filePath)
                        page.commitRename()
                    Keys.onReturnPressed: page.commitRename()
                    Keys.onEnterPressed: page.commitRename()
                    Keys.onEscapePressed: page.cancelRename()
                }
            }
        }

        Item {
            id: tabsHost
            anchors.left: titleBox.right
            anchors.leftMargin: 12
            anchors.right: rightBar.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            height: 34

            Row {
                id: tabsRow
                anchors.centerIn: parent
                spacing: 4

                Repeater {
                    model: [
                        { id: "play", label: "播放" },
                        { id: "library", label: "资料库" },
                        { id: "settings", label: "设置" },
                        { id: "help", label: "帮助" }
                    ]
                    delegate: Rectangle {
                        readonly property bool selected: page.section === modelData.id
                        implicitWidth: tabLabel.implicitWidth + 28
                        implicitHeight: 34
                        radius: Expressive.shapeFull
                        color: selected ? Expressive.secondaryContainer
                                        : (tabMouse.containsMouse ? Expressive.hover : "transparent")
                        Behavior on color {
                            ColorAnimation { duration: App.reducedMotion ? 1 : 160 }
                        }
                        Text {
                            id: tabLabel
                            anchors.centerIn: parent
                            text: modelData.label
                            color: parent.selected ? Expressive.contentSecondaryContainer : Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                            font.weight: parent.selected ? 600 : 400
                        }
                        MouseArea {
                            id: tabMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: page.setSection(modelData.id)
                        }
                    }
                }
            }
        }

        Row {
            id: rightBar
            anchors.right: parent.right
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            FeelToolButton {
                icon: "openFile"
                tip: "打开文件 (Ctrl+O)"
                onClicked: Feel.requestOpenFile()
            }
            FeelToolButton {
                icon: "openFolder"
                tip: "打开文件夹 (Ctrl+Shift+O)"
                onClicked: Feel.requestOpenFolder()
            }
            FeelToolButton {
                visible: page.section === "library"
                icon: "select"
                tip: Feel.selectionMode ? "退出选择模式 (Esc)" : "选择模式"
                active: Feel.selectionMode
                onClicked: Feel.setSelectionMode(!Feel.selectionMode)
            }
            FeelToolButton {
                visible: page.section === "library"
                icon: "refresh"
                tip: "刷新 (F5)"
                onClicked: Feel.refresh()
            }
            FeelToolButton {
                visible: page.section === "play"
                icon: "playlist"
                tip: "播放列表 (I)"
                active: page.drawerOpen
                onClicked: page.drawerOpen = !page.drawerOpen
            }
            FeelToolButton {
                visible: Feel.filePath.length > 0
                icon: Feel.currentFavorite ? "favoriteFilled" : "favorite"
                tip: "收藏 (E)"
                active: Feel.currentFavorite
                onClicked: {
                    var now = Feel.toggleFavorite(Feel.filePath)
                    page.showToast(now ? "已收藏" : "已取消收藏")
                }
            }
            FeelToolButton {
                visible: Feel.filePath.length > 0
                icon: "delete"
                tip: "删除当前文件 (Del)"
                danger: true
                onClicked: page.requestDelete(Feel.filePath, Feel.fileName)
            }
            FeelToolButton {
                icon: page.fullscreenMode ? "fullscreenExit" : "fullscreen"
                tip: page.fullscreenMode ? "退出全屏 (Esc)" : "全屏 (F)"
                onClicked: page.toggleFullscreen()
            }
        }
    }

    // ---------------- Play section ----------------
    Item {
        id: playSection
        visible: page.sectionIndex === 0 || page.prevSectionIndex === 0
        enabled: page.sectionIndex === 0
        opacity: page.sectionIndex === 0 ? 1 : 0
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: topBar.visible ? topBar.bottom : parent.top
        anchors.bottom: parent.bottom
        transform: Translate {
            x: page.sectionIndex === 0 ? 0
               : (page.prevSectionIndex === 0 ? -page.sectionDir * 24 : page.sectionDir * 36)
            Behavior on x {
                enabled: !App.reducedMotion
                NumberAnimation {
                    duration: 220
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Expressive.curveMain
                }
            }
        }
        Behavior on opacity {
            enabled: !App.reducedMotion
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }

        Rectangle {
            id: stage
            anchors.fill: parent
            color: Expressive.surfaceContainerLowest
        }

        MouseArea {
            id: playMenuBackdrop
            visible: page.modeMenuOpen || page.rateMenuOpen
            enabled: visible
            anchors.fill: parent
            z: 5
            acceptedButtons: Qt.LeftButton
            onPressed: {
                page.modeMenuOpen = false
                page.rateMenuOpen = false
            }
        }

        // Clicking the stage/toolbar area while the title rename editor is
        // open commits the rename. Sits below the drawer (z 30) so drawer
        // tabs and lists stay clickable.
        MouseArea {
            id: playTitleRenameArea
            visible: page.section === "play" && page.renamingPath.length > 0
                     && page.renamingPath === Feel.filePath
            enabled: visible
            anchors.fill: parent
            z: 15
            acceptedButtons: Qt.LeftButton
            onPressed: page.commitRename()
        }

        // Dedicated image toolbar strip (never overlays the picture).
        Rectangle {
            id: playToolbar
            z: 20
            visible: Feel.mediaKind === "image" && !page.fullscreenMode
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 46
            color: Expressive.surfaceContainerLow

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Expressive.withAlpha(Expressive.outlineVariant, 0.4)
            }

            Row {
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                FeelToolButton {
                    icon: "prev"
                    tip: "上一页 (Alt+←)"
                    enabled: Feel.canGoBack
                    onClicked: {
                        Feel.goBack()
                        page.setSection("library")
                    }
                }
                FeelToolButton {
                    icon: "next"
                    tip: "下一页 (Alt+→)"
                    enabled: Feel.canGoForward
                    onClicked: {
                        Feel.goForward()
                        page.setSection("library")
                    }
                }
                Rectangle {
                    width: 1
                    height: 20
                    color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
                }
                FeelToolButton {
                    icon: "rotateLeft"
                    tip: "向左旋转 (Ctrl+L)"
                    onClicked: Feel.rotateLeft()
                }
                FeelToolButton {
                    icon: "rotateRight"
                    tip: "向右旋转 (Ctrl+R)"
                    onClicked: Feel.rotateRight()
                }
                Rectangle {
                    width: 1
                    height: 20
                    color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
                }
                FeelToolButton {
                    icon: "zoomOut"
                    tip: "缩小 (-)"
                    onClicked: Feel.zoomOut()
                }
                Rectangle {
                    width: 62
                    height: 30
                    radius: Expressive.shapeFull
                    color: Expressive.surfaceContainerHigh
                    Text {
                        anchors.centerIn: parent
                        text: Math.round(Feel.zoom * 100) + "%"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                        font.weight: 600
                    }
                }
                FeelToolButton {
                    icon: "zoomIn"
                    tip: "放大 (=)"
                    onClicked: Feel.zoomIn()
                }
                FeelToolButton {
                    icon: "zoomReset"
                    tip: "重置缩放 (Ctrl+0)"
                    onClicked: Feel.resetZoom()
                }
            }
        }

        Item {
            id: canvas
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: playToolbar.visible ? playToolbar.bottom : parent.top
            anchors.bottom: mediaBar.visible ? mediaBar.top
                                             : (imageBar.visible ? imageBar.top : parent.bottom)
            clip: true

            // Empty state (shared StageEmptyState component)
            StageEmptyState {
                visible: Feel.filePath.length === 0 && !Feel.loading
                anchors.centerIn: parent
                title: Feel.folderPath.length > 0 ? "此文件夹没有可播放的项目" : "未打开文件"
                subtitle: Feel.folderPath.length > 0 ? Feel.folderPath : ""
                primaryText: "打开文件"
                secondaryText: "打开文件夹"
                onPrimaryClicked: Feel.requestOpenFile()
                onSecondaryClicked: Feel.requestOpenFolder()
            }

            // Video layer
            Item {
                id: videoLayer
                visible: Feel.mediaKind === "video" && Feel.filePath.length > 0
                anchors.fill: parent

                Item {
                    id: videoHolder
                    width: canvas.width
                    height: canvas.height
                    x: page.panX
                    y: page.panY
                    transformOrigin: Item.Center
                    scale: Feel.zoom
                    rotation: Feel.rotation

                    Behavior on rotation {
                        enabled: !App.reducedMotion
                        NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                    }

                    FeelVideoItem {
                        anchors.fill: parent
                        service: Feel
                    }
                }

                MouseArea {
                    id: videoMouse
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    hoverEnabled: true
                    cursorShape: (page.dragging || Feel.zoom > 1.001) ? Qt.SizeAllCursor : Qt.ArrowCursor
                    property real pressX: 0
                    property real pressY: 0
                    property real panStartX: 0
                    property real panStartY: 0
                    property bool pressed: false
                    property bool dragMoved: false

                    onPressed: (mouse) => {
                        clickTimer.stop()
                        pressed = true
                        dragMoved = false
                        pressX = mouse.x
                        pressY = mouse.y
                        panStartX = page.panX
                        panStartY = page.panY
                        page.dragging = false
                    }
                    onPositionChanged: (mouse) => {
                        if (!pressed)
                            return
                        var dx = mouse.x - pressX
                        var dy = mouse.y - pressY
                        if (!page.dragging && Math.sqrt(dx * dx + dy * dy) >= page.dragThreshold) {
                            page.dragging = true
                            dragMoved = true
                        }
                        if (page.dragging) {
                            page.panX = panStartX + dx
                            page.panY = panStartY + dy
                            page.clampPan()
                        }
                    }
                    onReleased: {
                        if (!pressed)
                            return
                        pressed = false
                        var wasDrag = dragMoved
                        page.dragging = false
                        if (!wasDrag)
                            clickTimer.restart()
                    }
                    onDoubleClicked: {
                        clickTimer.stop()
                        page.toggleFullscreen()
                    }
                    onWheel: (wheel) => {
                        var delta = wheel.angleDelta.y !== 0 ? wheel.angleDelta.y
                                                             : wheel.pixelDelta.y
                        if (delta === 0) {
                            delta = wheel.angleDelta.x !== 0 ? wheel.angleDelta.x
                                                             : wheel.pixelDelta.x
                        }
                        if (delta === 0)
                            return
                        if (delta > 0)
                            Feel.zoomIn()
                        else
                            Feel.zoomOut()
                        page.clampPan()
                        wheel.accepted = true
                    }
                }

                Timer {
                    id: clickTimer
                    interval: page.clickDelay
                    repeat: false
                    onTriggered: Feel.togglePlayback()
                }
            }

            // Audio stage
            Item {
                visible: Feel.mediaKind === "audio" && Feel.filePath.length > 0
                anchors.fill: parent

                Column {
                    anchors.centerIn: parent
                    spacing: 12
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "♪"
                        color: Expressive.primary
                        font.pixelSize: 72
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: Feel.fileName
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: 500
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: (Feel.playing ? "播放中" : "已暂停") + " · "
                              + (Feel.mediaMuted ? "静音" : ("音量 " + Feel.mediaVolume + "%"))
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                }
            }

            // Image layer
            Item {
                id: imageLayer
                visible: Feel.mediaKind === "image" && Feel.filePath.length > 0
                anchors.fill: parent

                Item {
                    id: imageHolder
                    width: canvas.width
                    height: canvas.height
                    x: page.panX
                    y: page.panY
                    transformOrigin: Item.Center
                    scale: Feel.zoom
                    rotation: Feel.rotation

                    Behavior on rotation {
                        enabled: !App.reducedMotion
                        NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                    }

                    Image {
                        id: stillImage
                        visible: !page.isGif
                        anchors.fill: parent
                        source: page.isGif ? "" : Feel.imageUrl
                        autoTransform: true
                        asynchronous: true
                        cache: false
                        smooth: true
                        mipmap: true
                        fillMode: Image.PreserveAspectFit
                    }

                    AnimatedImage {
                        id: gifImage
                        visible: page.isGif
                        anchors.fill: parent
                        source: page.isGif ? Feel.imageUrl : ""
                        cache: false
                        fillMode: Image.PreserveAspectFit
                        playing: true
                    }
                }

                MouseArea {
                    id: canvasMouse
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    hoverEnabled: true
                    cursorShape: (page.dragging || Feel.zoom > 1.001) ? Qt.SizeAllCursor : Qt.ArrowCursor
                    property real pressX: 0
                    property real pressY: 0
                    property real panStartX: 0
                    property real panStartY: 0
                    property bool pressed: false

                    onPressed: (mouse) => {
                        pressed = true
                        pressX = mouse.x
                        pressY = mouse.y
                        panStartX = page.panX
                        panStartY = page.panY
                        page.dragging = false
                    }
                    onPositionChanged: (mouse) => {
                        if (!pressed)
                            return
                        var dx = mouse.x - pressX
                        var dy = mouse.y - pressY
                        if (!page.dragging && Math.sqrt(dx * dx + dy * dy) >= page.dragThreshold)
                            page.dragging = true
                        if (page.dragging) {
                            page.panX = panStartX + dx
                            page.panY = panStartY + dy
                            page.clampPan()
                        }
                    }
                    onReleased: {
                        pressed = false
                        page.dragging = false
                    }
                    onCanceled: {
                        pressed = false
                        page.dragging = false
                    }
                    onWheel: (wheel) => {
                        var delta = wheel.angleDelta.y !== 0 ? wheel.angleDelta.y
                                                             : wheel.pixelDelta.y
                        if (delta === 0) {
                            delta = wheel.angleDelta.x !== 0 ? wheel.angleDelta.x
                                                             : wheel.pixelDelta.x
                        }
                        if (delta === 0)
                            return
                        if (delta > 0)
                            Feel.zoomIn()
                        else
                            Feel.zoomOut()
                        page.clampPan()
                        wheel.accepted = true
                    }
                }
            }

            ProgressRing5 {
                visible: Feel.loading
                anchors.centerIn: parent
                width: 56
                height: 56
                color: App.accentColor
            }

            // Inline error / status
            Rectangle {
                visible: Feel.error.length > 0
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 16
                width: Math.min(parent.width - 48, errorText.implicitWidth + 32)
                height: 38
                radius: Expressive.shapeFull
                color: Expressive.surfaceContainerHighest
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.error, 0.5)
                Text {
                    id: errorText
                    anchors.centerIn: parent
                    text: Feel.error
                    color: Expressive.error
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.labelMedium.size
                }
            }
        }

        // Image bottom bar (prev / next + i/N)
        Rectangle {
            id: imageBar
            visible: Feel.mediaKind === "image" && !page.fullscreenMode
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 48
            color: Expressive.surfaceContainerLow

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: Expressive.withAlpha(Expressive.outlineVariant, 0.4)
            }

            Row {
                anchors.centerIn: parent
                spacing: 14

                FeelToolButton {
                    icon: "prev"
                    tipAbove: true
                    tip: "上一个 (← / Ctrl+←)"
                    enabled: Feel.playlist.length > 1
                    onClicked: Feel.previous()
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: Feel.currentLabel.length > 0 ? Feel.currentLabel : "0 / 0"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.labelLarge.size
                    font.weight: 600
                }
                FeelToolButton {
                    icon: "next"
                    tipAbove: true
                    tip: "下一个 (→ / Ctrl+→)"
                    enabled: Feel.playlist.length > 1
                    onClicked: Feel.next()
                }
            }
        }

        // Audio / video playback bar
        Rectangle {
            id: mediaBar
            z: 10
            visible: (Feel.mediaKind === "video" || Feel.mediaKind === "audio")
                     && Feel.filePath.length > 0 && !page.fullscreenMode
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 98
            color: Expressive.surfaceContainerLow

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: Expressive.withAlpha(Expressive.outlineVariant, 0.4)
            }

            Column {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                anchors.topMargin: 8
                anchors.bottomMargin: 8
                spacing: 8

                Row {
                    width: parent.width
                    spacing: 10
                    height: 24

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 58
                        horizontalAlignment: Text.AlignRight
                        text: page.formatTime(page.scrubbing ? page.scrubValue * Math.max(0, Feel.durationMs)
                                                             : Feel.positionMs)
                        color: Expressive.contentVariant
                        font.family: "Consolas"
                        font.pixelSize: 12
                    }
                    FeelSlider {
                        id: progressSlider
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(80, parent.width - 58 - 58 - 20)
                        height: 22
                        value: Feel.durationMs > 0
                               ? Math.max(0, Math.min(1, Feel.positionMs / Feel.durationMs)) : 0
                        marks: page.bookmarkMarks()
                        onScrubStarted: (frac) => {
                            page.scrubbing = true
                            page.scrubValue = frac
                            page.previewVisible = false
                            previewTimer.stop()
                        }
                        onScrubMoved: (frac) => { page.scrubValue = frac }
                        onScrubFinished: (frac) => {
                            page.scrubValue = frac
                            page.scrubbing = false
                            if (Feel.durationMs > 0)
                                Feel.seekTo(Math.round(frac * Feel.durationMs))
                        }
                        onHovered: (frac) => {
                            if (Feel.mediaKind !== "video" || page.scrubbing || page.fullscreenMode)
                                return
                            page.previewFrac = frac
                            page.previewX = progressSlider.mapToItem(page, frac * progressSlider.width, 0).x
                            page.previewVisible = true
                            previewTimer.restart()
                        }
                        onHoverExited: {
                            page.previewVisible = false
                            previewTimer.stop()
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 58
                        text: page.formatTime(Feel.durationMs)
                        color: Expressive.contentVariant
                        font.family: "Consolas"
                        font.pixelSize: 12
                    }
                }

                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 6

                    FeelToolButton {
                        icon: "prev"
                        tip: "上一个 (Ctrl+←)"
                        onClicked: Feel.previous()
                    }
                    FeelToolButton {
                        icon: Feel.playing ? "pause" : "play"
                        tip: "播放 / 暂停 (Space)"
                        active: Feel.playing
                        onClicked: Feel.togglePlayback()
                    }
                    FeelToolButton {
                        icon: "next"
                        tip: "下一个 (Ctrl+→)"
                        onClicked: Feel.next()
                    }

                    Rectangle {
                        width: modeText.implicitWidth + 22
                        height: 32
                        z: page.modeMenuOpen ? 50 : 0
                        radius: Expressive.shapeFull
                        color: page.modeMenuOpen ? Expressive.secondaryContainer
                             : (modeMouse.containsMouse ? Expressive.surfaceContainerHigh
                                                        : Expressive.surfaceContainerLow)
                        border.width: 1
                        border.color: page.modeMenuOpen ? Expressive.primary
                                                        : Expressive.withAlpha(Expressive.outlineVariant, 0.4)
                        Text {
                            id: modeText
                            anchors.centerIn: parent
                            text: page.playModeLabel(Feel.playMode)
                            color: page.modeMenuOpen ? Expressive.contentSecondaryContainer : Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                        }
                        MouseArea {
                            id: modeMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                page.modeMenuOpen = !page.modeMenuOpen
                                page.rateMenuOpen = false
                            }
                        }
                        Rectangle {
                            visible: page.modeMenuOpen
                            z: 200
                            x: (parent.width - width) / 2
                            y: -height - 8
                            width: 132
                            height: modeMenuCol.implicitHeight + 12
                            radius: Expressive.shapeLg
                            color: Expressive.surfaceContainerHigh
                            border.width: 1
                            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
                            Column {
                                id: modeMenuCol
                                x: 6
                                y: 6
                                width: parent.width - 12
                                spacing: 2
                                Repeater {
                                    model: [
                                        { id: "once", label: "单次" },
                                        { id: "list", label: "列表" },
                                        { id: "one", label: "单曲" },
                                        { id: "shuffle", label: "随机" }
                                    ]
                                    delegate: Rectangle {
                                        width: modeMenuCol.width
                                        height: 34
                                        radius: Expressive.shapeMd
                                        color: modelData.id === Feel.playMode
                                               ? Expressive.secondaryContainer
                                               : (modeOptMouse.containsMouse ? Expressive.hover : "transparent")
                                        Text {
                                            anchors.left: parent.left
                                            anchors.leftMargin: 10
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: modelData.label
                                            color: modelData.id === Feel.playMode
                                                   ? Expressive.contentSecondaryContainer : Expressive.content
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: 12
                                            font.weight: modelData.id === Feel.playMode ? 600 : 400
                                        }
                                        MouseArea {
                                            id: modeOptMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                Feel.playMode = modelData.id
                                                page.modeMenuOpen = false
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        width: rateText.implicitWidth + 22
                        height: 32
                        z: page.rateMenuOpen ? 50 : 0
                        radius: Expressive.shapeFull
                        color: page.rateMenuOpen ? Expressive.secondaryContainer
                             : (rateMouse.containsMouse ? Expressive.surfaceContainerHigh
                                                        : Expressive.surfaceContainerLow)
                        border.width: 1
                        border.color: page.rateMenuOpen ? Expressive.primary
                                                        : Expressive.withAlpha(Expressive.outlineVariant, 0.4)
                        Text {
                            id: rateText
                            anchors.centerIn: parent
                            text: page.rateLabel(Feel.playbackRate)
                            color: page.rateMenuOpen ? Expressive.contentSecondaryContainer : Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                        }
                        MouseArea {
                            id: rateMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                page.rateMenuOpen = !page.rateMenuOpen
                                page.modeMenuOpen = false
                            }
                        }
                        Rectangle {
                            visible: page.rateMenuOpen
                            z: 200
                            x: (parent.width - width) / 2
                            y: -height - 8
                            width: 120
                            height: rateMenuCol.implicitHeight + 12
                            radius: Expressive.shapeLg
                            color: Expressive.surfaceContainerHigh
                            border.width: 1
                            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
                            Column {
                                id: rateMenuCol
                                x: 6
                                y: 6
                                width: parent.width - 12
                                spacing: 2
                                Repeater {
                                    model: [0.5, 0.75, 1.0, 1.25, 1.5, 2.0]
                                    delegate: Rectangle {
                                        readonly property bool supported: Feel.isRateSupported(modelData)
                                        width: rateMenuCol.width
                                        height: 34
                                        radius: Expressive.shapeMd
                                        color: Math.abs(modelData - Feel.playbackRate) < 0.001
                                               ? Expressive.secondaryContainer
                                               : (rateOptMouse.containsMouse && supported ? Expressive.hover : "transparent")
                                        opacity: supported ? 1.0 : 0.35
                                        Text {
                                            anchors.left: parent.left
                                            anchors.leftMargin: 10
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: page.rateLabel(modelData)
                                            color: Math.abs(modelData - Feel.playbackRate) < 0.001
                                                   ? Expressive.contentSecondaryContainer : Expressive.content
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: 12
                                            font.weight: Math.abs(modelData - Feel.playbackRate) < 0.001 ? 600 : 400
                                        }
                                        MouseArea {
                                            id: rateOptMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            enabled: parent.supported
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                Feel.playbackRate = modelData
                                                page.rateMenuOpen = false
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        width: 1
                        height: 18
                        color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
                    }

                    FeelToolButton {
                        icon: "bookmark"
                        tip: "添加书签 (B)"
                        onClicked: page.openBookmarkDialog()
                    }
                    FeelToolButton {
                        icon: (Feel.mediaMuted || Feel.mediaVolume === 0) ? "muted" : "volume"
                        tip: "静音 / 取消静音（滚轮调音量）"
                        onClicked: {
                            Feel.mediaMuted = !Feel.mediaMuted
                            page.showOsd(Feel.mediaMuted ? "静音" : ("音量 " + Feel.mediaVolume + "%"))
                        }
                        onWheeled: (delta) => {
                            var step = Feel.volumeStepPct * (delta > 0 ? 1 : -1)
                            Feel.mediaVolume = Math.max(0, Math.min(100, Feel.mediaVolume + step))
                            page.showOsd(Feel.mediaMuted ? "静音" : ("音量 " + Feel.mediaVolume + "%"))
                        }
                    }
                    Item {
                        width: 100
                        height: 32
                        FeelSlider {
                            anchors.verticalCenter: parent.verticalCenter
                            x: 8
                            width: parent.width - 16
                            height: 22
                            value: Feel.mediaVolume / 100
                            onScrubMoved: (frac) => {
                                page.scrubValue = frac
                                Feel.mediaVolume = Math.round(frac * 100)
                                page.showOsd(Feel.mediaMuted ? "静音" : ("音量 " + Feel.mediaVolume + "%"))
                            }
                            onScrubFinished: (frac) => {
                                Feel.mediaVolume = Math.round(frac * 100)
                                page.showOsd(Feel.mediaMuted ? "静音" : ("音量 " + Feel.mediaVolume + "%"))
                            }
                        }
                    }
                }
            }
        }

        FeelToolButton {
            id: fullscreenExitButton
            visible: page.fullscreenMode && page.section === "play"
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: 16
            anchors.rightMargin: 16
            z: 60
            icon: "fullscreenExit"
            tip: "退出全屏 (Esc)"
            onClicked: page.toggleFullscreen()
        }

        // Playlist drawer (390px, 180ms slide)
        Item {
            id: drawer
            width: 390
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            x: page.drawerOpen ? parent.width - width : parent.width
            visible: page.drawerOpen || x < parent.width
            z: 30
            clip: true

            Behavior on x {
                enabled: !App.reducedMotion
                NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
            }

            Rectangle {
                anchors.fill: parent
                color: Expressive.surfaceContainerLow
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
            }

            // Swallow wheel events over the drawer background so they never
            // scroll/zoom the playback stage underneath (lists still scroll).
            WheelHandler {
                onWheel: (event) => { event.accepted = true }
            }

            Column {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10

                Row {
                    width: parent.width
                    height: 36
                    spacing: 4

                    Repeater {
                        model: [
                            { id: "playlist", label: "播放列表" },
                            { id: "bookmarks", label: "书签" },
                            { id: "info", label: "文件信息" }
                        ]
                        delegate: Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: tabText.implicitWidth + 20
                            height: 30
                            radius: Expressive.shapeFull
                            color: page.drawerTab === modelData.id
                                   ? Expressive.secondaryContainer
                                   : (drawerTabMouse.containsMouse ? Expressive.hover : "transparent")
                            Text {
                                id: tabText
                                anchors.centerIn: parent
                                text: modelData.label
                                color: page.drawerTab === modelData.id
                                       ? Expressive.contentSecondaryContainer : Expressive.contentVariant
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.labelMedium.size
                                font.weight: page.drawerTab === modelData.id ? 600 : 400
                            }
                            MouseArea {
                                id: drawerTabMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    page.drawerTab = modelData.id
                                    if (modelData.id === "info")
                                        Feel.refreshCurrentInfo()
                                }
                            }
                        }
                    }
                    Item { width: Math.max(0, parent.width - 250); height: 1 }
                    FeelToolButton {
                        anchors.verticalCenter: parent.verticalCenter
                        icon: "close"
                        tip: "收起 (I)"
                        onClicked: page.drawerOpen = false
                    }
                }

                Text {
                    visible: page.drawerTab === "playlist"
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: Feel.folderPath.length > 0 ? Feel.folderPath : "未打开文件夹"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }

                ListView {
                    id: playlistList
                    visible: page.drawerTab === "playlist"
                    width: parent.width
                    height: parent.height - 96
                    clip: true
                    spacing: 4
                    model: Feel.playlist

                    onCountChanged: {
                        if (page.drawerOpen && Feel.currentIndex >= 0)
                            positionViewAtIndex(Feel.currentIndex, ListView.Center)
                    }

                    delegate: Rectangle {
                        id: rowItem
                        width: playlistList.width
                        height: 52
                        radius: Expressive.shapeMd
                        color: index === Feel.currentIndex
                               ? Expressive.secondaryContainer
                               : (rowMouse.containsMouse ? Expressive.hover : "transparent")

                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 16
                                visible: index === Feel.currentIndex
                                text: "▶"
                                color: Expressive.contentSecondaryContainer
                                font.pixelSize: 12
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 34
                                elide: Text.ElideRight
                                text: modelData.name
                                color: index === Feel.currentIndex
                                       ? Expressive.contentSecondaryContainer : Expressive.content
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                                font.weight: index === Feel.currentIndex ? 700 : 400
                            }
                        }

                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                Feel.openIndex(index)
                                page.setSection("play")
                            }
                        }
                    }
                }

                ListView {
                    id: bookmarkList
                    visible: page.drawerTab === "bookmarks"
                    width: parent.width
                    height: parent.height - 56
                    clip: true
                    spacing: 4
                    model: Feel.bookmarks

                    delegate: Rectangle {
                        width: bookmarkList.width
                        height: 46
                        radius: Expressive.shapeMd
                        color: bmMouse.containsMouse ? Expressive.hover : "transparent"

                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 6
                            spacing: 10
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 54
                                text: page.formatTime(modelData.posMs)
                                color: Expressive.primary
                                font.family: "Consolas"
                                font.pixelSize: 12
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 54 - 34
                                elide: Text.ElideRight
                                text: modelData.label.length > 0 ? modelData.label : "书签"
                                color: Expressive.content
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                            }
                        }
                        MouseArea {
                            id: bmMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: Feel.jumpBookmark(modelData.posMs)
                        }
                        Rectangle {
                            anchors.right: parent.right
                            anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            width: 26
                            height: 26
                            radius: 13
                            color: bmDel.containsMouse ? Expressive.error : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: "✕"
                                color: bmDel.containsMouse ? Expressive.contentError : Expressive.contentVariant
                                font.pixelSize: 11
                            }
                            MouseArea {
                                id: bmDel
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: Feel.removeBookmark(modelData.id)
                            }
                        }
                    }
                }
                Text {
                    visible: page.drawerTab === "bookmarks" && Feel.bookmarks.length === 0
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.topMargin: 60
                    text: "暂无书签（按 B 添加）"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }

                Column {
                    visible: page.drawerTab === "info"
                    width: parent.width
                    spacing: 8

                    Repeater {
                        model: {
                            var info = Feel.currentInfo || {}
                            var rows = []
                            var labels = [
                                ["name", "文件名"], ["path", "路径"], ["folder", "文件夹"],
                                ["size", "大小"], ["kind", "类型"], ["modified", "修改时间"],
                                ["resolution", "分辨率"], ["durationMs", "时长"]
                            ]
                            for (var i = 0; i < labels.length; ++i) {
                                var v = info[labels[i][0]]
                                if (v === undefined || v === null || v === "")
                                    continue
                                if (labels[i][0] === "durationMs" && !(Number(v) > 0))
                                    continue
                                if (labels[i][0] === "size")
                                    rows.push({ label: labels[i][1], value: page.formatSize(Number(v)) })
                                else if (labels[i][0] === "durationMs")
                                    rows.push({ label: labels[i][1], value: page.formatTime(Number(v)) })
                                else if (labels[i][0] === "kind")
                                    rows.push({ label: labels[i][1], value: (v === "video" ? "视频" : (v === "audio" ? "音频" : "图片")) })
                                else
                                    rows.push({ label: labels[i][1], value: "" + v })
                            }
                            return rows
                        }
                        delegate: Row {
                            width: parent.width
                            spacing: 8
                            Text {
                                width: 68
                                horizontalAlignment: Text.AlignRight
                                text: modelData.label
                                color: Expressive.contentVariant
                                font.family: Expressive.fontFamily
                                font.pixelSize: 12
                            }
                            Text {
                                width: parent.width - 76
                                wrapMode: Text.WrapAnywhere
                                text: modelData.value
                                color: Expressive.content
                                font.family: Expressive.fontFamily
                                font.pixelSize: 12
                            }
                        }
                    }
                }
            }
        }
    }

    // ---------------- Library section (flat list + toolbar sort dropdown; M2 replaces with grid) ----------------
    Item {
        id: librarySection
        visible: page.sectionIndex === 1 || page.prevSectionIndex === 1
        enabled: page.sectionIndex === 1
        opacity: page.sectionIndex === 1 ? 1 : 0
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: topBar.visible ? topBar.bottom : parent.top
        anchors.bottom: parent.bottom
        property bool sortMenuOpen: false
        readonly property bool filtersActive: Feel.searchQuery.length > 0 || Feel.filterExtension.length > 0
        readonly property bool hasFolder: Feel.libraryPath.length > 0
        readonly property bool folderEmpty: hasFolder && Feel.mediaCount === 0 && Feel.folderCount === 0
        function clearFilters() {
            Feel.filterKind = "all"
            Feel.filterExtension = ""
            Feel.searchQuery = ""
            searchBox.clear()
        }
        transform: Translate {
            x: page.sectionIndex === 1 ? 0
               : (page.prevSectionIndex === 1 ? -page.sectionDir * 24 : page.sectionDir * 36)
            Behavior on x {
                enabled: !App.reducedMotion
                NumberAnimation {
                    duration: 220
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Expressive.curveMain
                }
            }
        }
        Behavior on opacity {
            enabled: !App.reducedMotion
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }

        onVisibleChanged: if (!visible) {
            sortMenuOpen = false
        }

        function sortLabel(mode) {
            if (mode === "time_desc")
                return "时间新→旧"
            if (mode === "time_asc")
                return "时间旧→新"
            return "名称（自然序）"
        }

        Column {
            id: libraryHeader
            z: 50
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 32
            anchors.rightMargin: 32
            anchors.topMargin: 18
            spacing: 10

            Row {
                z: 6
                width: parent.width
                height: 36
                spacing: 4

                FeelToolButton {
                    icon: "prev"
                    tip: "上一页 (Alt+←)"
                    enabled: Feel.canGoBack
                    onClicked: Feel.goBack()
                }
                FeelToolButton {
                    icon: "next"
                    tip: "下一页 (Alt+→)"
                    enabled: Feel.canGoForward
                    onClicked: Feel.goForward()
                }
                Breadcrumb {
                    visible: Feel.libraryPath.length > 0
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(0, parent.width - 88)
                    height: 32
                    path: Feel.libraryPath
                }
                Text {
                    visible: Feel.libraryPath.length === 0
                    anchors.verticalCenter: parent.verticalCenter
                    text: "未打开文件夹"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }
            }

            Item {
                id: selectionBar
                visible: Feel.selectionMode
                z: 2
                width: parent.width
                height: 40

                Row {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "已选 " + Feel.selectedCount + " 项"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelLarge.size
                        font.weight: 600
                    }
                    Rectangle {
                        width: 1
                        height: 18
                        color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
                    }
                    StageAction {
                        text: (Feel.selectedCount > 0 && Feel.selectedCount === Feel.libraryItems.length)
                              ? "取消全选" : "全选"
                        icon: "check"
                        role: 0
                        onClicked: Feel.toggleSelectAll()
                    }
                    StageAction {
                        text: "移入"
                        icon: "move"
                        role: 0
                        enabled: Feel.selectedCount > 0
                        onClicked: Feel.requestMoveTarget()
                    }
                    StageAction {
                        text: "删除"
                        icon: "delete"
                        role: 0
                        enabled: Feel.selectedCount > 0
                        onClicked: page.requestDeleteSelected()
                    }
                    StageAction {
                        text: "取消"
                        icon: "close"
                        role: 0
                        onClicked: Feel.setSelectionMode(false)
                    }
                }
            }

            Item {
                id: filterRow
                visible: !Feel.selectionMode
                z: 2
                width: parent.width
                height: 40

                Row {
                    id: chipsRow
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Repeater {
                        model: [
                            { id: "all", label: "全部" },
                            { id: "image", label: "图片" },
                            { id: "video", label: "视频" },
                            { id: "audio", label: "音频" },
                            { id: "favorite", label: "收藏" }
                        ]
                        delegate: ChipButton {
                            label: modelData.label
                            selected: Feel.filterKind === modelData.id
                            onClicked: Feel.filterKind = modelData.id
                        }
                    }
                }

                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                Rectangle {
                    id: sortButton
                    anchors.verticalCenter: parent.verticalCenter
                    width: 36
                    height: 36
                    radius: Expressive.shapeFull
                    color: librarySection.sortMenuOpen || sortMouse.containsMouse
                           ? Expressive.surfaceContainerHigh : "transparent"
                    border.width: librarySection.sortMenuOpen ? 1 : 0
                    border.color: Expressive.primary

                    FeelIcon {
                        anchors.centerIn: parent
                        width: 20
                        height: 20
                        kind: "sort"
                        color: Expressive.content
                    }

                    MouseArea {
                        id: sortMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: librarySection.sortMenuOpen = !librarySection.sortMenuOpen
                    }

                    Rectangle {
                        visible: sortMouse.containsMouse && !librarySection.sortMenuOpen
                        z: 300
                        x: {
                            var pos = sortButton.mapToItem(page, 0, 0)
                            var desired = (sortButton.width - width) / 2
                            return Math.max(8 - pos.x, Math.min(page.width - 8 - width - pos.x, desired))
                        }
                        y: {
                            var pos = sortButton.mapToItem(page, 0, 0)
                            var below = sortButton.height + 6
                            if (pos.y + below + height > page.height - 4)
                                return -height - 6
                            return below
                        }
                        width: sortTip.implicitWidth + 18
                        height: 26
                        radius: 8
                        color: Expressive.surfaceContainerHighest
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)
                        Text {
                            id: sortTip
                            anchors.centerIn: parent
                            text: "排序：" + librarySection.sortLabel(Feel.sortMode)
                                  + (Feel.filterExtension.length > 0
                                     ? " · 扩展名：" + Feel.filterExtension.toUpperCase() : "")
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 11
                        }
                    }

                    Rectangle {
                        id: sortMenu
                        visible: librarySection.sortMenuOpen
                        z: 60
                        x: sortButton.width - width
                        y: sortButton.height + 6
                        width: 220
                        height: Math.min(sortMenuCol.implicitHeight + 12, 360)
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerHigh
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
                        clip: true

                        Flickable {
                            anchors.fill: parent
                            anchors.margins: 6
                            contentHeight: sortMenuCol.implicitHeight
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds

                            Column {
                                id: sortMenuCol
                                width: parent.width
                                spacing: 2

                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 10
                                    height: 26
                                    verticalAlignment: Text.AlignVCenter
                                    text: "排序"
                                    color: Expressive.contentVariant
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: 11
                                }

                                Repeater {
                                    model: [
                                        { id: "name", label: "名称（自然序）" },
                                        { id: "time_desc", label: "时间新→旧" },
                                        { id: "time_asc", label: "时间旧→新" }
                                    ]
                                    delegate: Rectangle {
                                        width: sortMenuCol.width
                                        height: 38
                                        radius: Expressive.shapeMd
                                        color: modelData.id === Feel.sortMode
                                               ? Expressive.secondaryContainer
                                               : (sortOptMouse.containsMouse ? Expressive.hover : "transparent")
                                        Text {
                                            anchors.left: parent.left
                                            anchors.leftMargin: 12
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: modelData.label
                                            color: modelData.id === Feel.sortMode
                                                   ? Expressive.contentSecondaryContainer : Expressive.content
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: Expressive.type.bodyMedium.size
                                            font.weight: modelData.id === Feel.sortMode ? 600 : 400
                                        }
                                        MouseArea {
                                            id: sortOptMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                Feel.sortMode = modelData.id
                                                librarySection.sortMenuOpen = false
                                            }
                                        }
                                    }
                                }

                                Rectangle {
                                    width: parent.width
                                    height: 1
                                    color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
                                }

                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 10
                                    height: 26
                                    verticalAlignment: Text.AlignVCenter
                                    text: "扩展名"
                                    color: Expressive.contentVariant
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: 11
                                }

                                Repeater {
                                    model: [""].concat(Feel.extensionOptions)
                                    delegate: Rectangle {
                                        width: sortMenuCol.width
                                        height: 36
                                        radius: Expressive.shapeMd
                                        color: modelData === Feel.filterExtension
                                               ? Expressive.secondaryContainer
                                               : (extOptMouse.containsMouse ? Expressive.hover : "transparent")
                                        Text {
                                            anchors.left: parent.left
                                            anchors.leftMargin: 12
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: modelData === "" ? "全部扩展名" : modelData.toUpperCase()
                                            color: modelData === Feel.filterExtension
                                                   ? Expressive.contentSecondaryContainer : Expressive.content
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: Expressive.type.bodyMedium.size
                                            font.weight: modelData === Feel.filterExtension ? 600 : 400
                                        }
                                        MouseArea {
                                            id: extOptMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                Feel.filterExtension = modelData
                                                librarySection.sortMenuOpen = false
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                SearchBox {
                    id: searchBox
                    visible: Feel.ocrEnabled
                    anchors.verticalCenter: parent.verticalCenter
                    width: 236
                    height: 36
                    placeholderText: "搜索（Ctrl+F）"
                    onEdited: (value) => { Feel.searchQuery = value }
                }
                }
            }

            Text {
                visible: Feel.libraryPath.length > 0
                text: {
                    var parts = []
                    if (Feel.folderCount > 0)
                        parts.push(Feel.folderCount + " 个文件夹")
                    if (Feel.libraryItems.length !== Feel.mediaCount + Feel.folderCount) {
                        parts.push((Feel.libraryItems.length - Math.min(Feel.folderCount, Feel.libraryItems.length)) + " / " + Feel.mediaCount + " 个媒体文件")
                    } else {
                        parts.push(Feel.mediaCount + " 个媒体文件")
                    }
                    return parts.join(" · ")
                }
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }
        }

        GridView {
            id: libraryGrid
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: libraryHeader.bottom
            anchors.bottom: parent.bottom
            anchors.leftMargin: 32
            anchors.rightMargin: 32
            anchors.topMargin: 12
            clip: true
            model: Feel.libraryItems
            cacheBuffer: 300
            boundsBehavior: Flickable.StopAtBounds

            readonly property int cardMinWidth: 184
            readonly property int gap: 12
            readonly property int cardHeight: 168
            readonly property int cols: Math.max(1, Math.floor((width + gap) / (cardMinWidth + gap)))
            cellWidth: Math.floor(width / cols)
            cellHeight: cardHeight + gap

            delegate: Item {
                id: cardCell
                readonly property bool isCurrent: modelData.path.toLowerCase() === Feel.filePath.toLowerCase()
                readonly property bool fav: {
                    if (modelData.kind === "folder")
                        return false
                    var p = modelData.path.toLowerCase()
                    var arr = Feel.favoritePaths
                    for (var i = 0; i < arr.length; ++i) {
                        if (arr[i].toLowerCase() === p)
                            return true
                    }
                    return false
                }
                readonly property bool selected: {
                    var p = modelData.path.toLowerCase()
                    var sel = Feel.selectedPaths
                    for (var i = 0; i < sel.length; ++i) {
                        if (sel[i].toLowerCase() === p)
                            return true
                    }
                    return false
                }
                width: libraryGrid.cellWidth
                height: libraryGrid.cellHeight

                Rectangle {
                    id: card
                    readonly property bool hovered: cardMouse.containsMouse
                                                     || renameMouse.containsMouse
                                                     || deleteMouse.containsMouse
                                                     || favMouse.containsMouse
                    width: parent.width - libraryGrid.gap
                    height: libraryGrid.cardHeight
                    radius: Expressive.shapeXl
                    color: cardCell.selected || cardCell.isCurrent
                           ? Expressive.secondaryContainer
                           : (card.hovered ? Expressive.surfaceContainerHigh
                                           : Expressive.surfaceContainerLow)
                    border.width: cardCell.selected || cardCell.isCurrent || card.hovered ? 1 : 0
                    border.color: cardCell.selected || cardCell.isCurrent
                                  ? Expressive.primary
                                  : Expressive.withAlpha(Expressive.outlineVariant, 0.55)
                    clip: true

                    MouseArea {
                        id: cardMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: (mouse) => {
                            if (page.renamingPath.length > 0) {
                                page.commitRename()
                                return
                            }
                            if (mouse.button === Qt.RightButton) {
                                var gp = cardMouse.mapToItem(page, mouse.x, mouse.y)
                                page.openContextMenu(modelData, index, gp.x, gp.y)
                                return
                            }
                            var ctrl = (mouse.modifiers & Qt.ControlModifier) !== 0
                            if (ctrl || Feel.selectionMode) {
                                if (modelData.kind === "folder" && !ctrl) {
                                    Feel.navigateLibrary(modelData.path)
                                    return
                                }
                                Feel.toggleSelectionAt(index)
                                return
                            }
                            if (modelData.kind === "folder") {
                                Feel.navigateLibrary(modelData.path)
                            } else {
                                Feel.openLibraryIndex(index)
                                page.setSection("play")
                            }
                        }
                    }

                    Rectangle {
                        id: thumb
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        anchors.topMargin: 8
                        height: 110
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerHighest
                        clip: true

                        Image {
                            anchors.fill: parent
                            visible: modelData.kind === "image"
                                     || (modelData.kind === "video" && modelData.thumb === true)
                            source: modelData.kind === "image"
                                    ? Feel.thumbUrl(modelData.url)
                                    : (modelData.kind === "video" && modelData.thumb === true ? Feel.thumbUrl(modelData.url) : "")
                            asynchronous: true
                            cache: true
                            sourceSize.width: 320
                            sourceSize.height: 180
                            fillMode: Image.PreserveAspectCrop
                            smooth: true
                        }

                        FileGlyph {
                            visible: modelData.kind === "folder"
                            anchors.centerIn: parent
                            width: 58
                            height: 58
                            kind: "folder"
                        }

                        Column {
                            visible: modelData.kind !== "image" && modelData.kind !== "folder"
                                     && !(modelData.kind === "video" && modelData.thumb === true)
                            anchors.centerIn: parent
                            spacing: 4
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: modelData.kind === "video" ? "▶" : "♪"
                                color: Expressive.primary
                                font.pixelSize: 30
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: modelData.kind === "video" ? "视频" : "音频"
                                color: Expressive.contentVariant
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                            }
                        }
                    }

                    Item {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: thumb.bottom
                        anchors.bottom: parent.bottom
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        anchors.topMargin: 8
                        anchors.bottomMargin: 8

                        Text {
                            visible: page.renamingPath !== modelData.path
                            anchors.fill: parent
                            text: modelData.name
                            wrapMode: Text.WrapAnywhere
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            clip: true
                            verticalAlignment: Text.AlignTop
                            color: cardCell.isCurrent
                                   ? Expressive.contentSecondaryContainer : Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            font.weight: cardCell.isCurrent ? 600 : 400
                        }

                        Rectangle {
                            id: cardRenameBox
                            visible: page.renamingPath === modelData.path
                            anchors.fill: parent
                            radius: Expressive.shapeMd
                            color: Expressive.surfaceContainerHighest
                            border.width: 1
                            border.color: App.accentColor
                            clip: true

                            onVisibleChanged: {
                                if (visible) {
                                    page.renameInputItem = cardRenameInput
                                    Qt.callLater(function() {
                                        if (page.renamingPath === modelData.path) {
                                            cardRenameInput.forceActiveFocus()
                                            var dot = page.renameDraft.lastIndexOf(".")
                                            cardRenameInput.select(0, dot > 0 ? dot : page.renameDraft.length)
                                        }
                                    })
                                } else if (page.renameInputItem === cardRenameInput) {
                                    page.renameInputItem = null
                                }
                            }

                            TextInput {
                                id: cardRenameInput
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                horizontalAlignment: TextInput.AlignHCenter
                                verticalAlignment: TextInput.AlignVCenter
                                clip: true
                                selectByMouse: true
                                color: Expressive.content
                                selectionColor: App.accentColor
                                selectedTextColor: App.onAccentColor
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                                text: page.renameDraft
                                onTextEdited: (value) => { page.renameDraft = value }
                                onActiveFocusChanged: if (!activeFocus && page.renamingPath === modelData.path)
                                    page.commitRename()
                                Keys.onReturnPressed: page.commitRename()
                                Keys.onEnterPressed: page.commitRename()
                                Keys.onEscapePressed: page.cancelRename()
                            }
                        }
                    }

                    // Persistent favorite toggle (top-right).
                    Rectangle {
                        visible: modelData.kind !== "folder"
                        z: 6
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.topMargin: 12
                        anchors.rightMargin: 12
                        width: 28
                        height: 28
                        radius: Expressive.shapeFull
                        color: cardCell.fav ? Expressive.secondaryContainer
                                            : (favMouse.containsMouse ? Expressive.surfaceContainerHighest : "transparent")

                        FeelIcon {
                            anchors.centerIn: parent
                            width: 17
                            height: 17
                            kind: cardCell.fav ? "favoriteFilled" : "favorite"
                            color: cardCell.fav ? Expressive.primary : Expressive.content
                        }
                        MouseArea {
                            id: favMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                var now = Feel.toggleFavorite(modelData.path)
                                page.showToast(now ? "已收藏" : "已取消收藏")
                            }
                        }
                    }

                    // Hover actions: rename / delete (top-left).
                    Row {
                        visible: card.hovered
                        z: 5
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.topMargin: 12
                        anchors.leftMargin: 12
                        spacing: 4

                        Rectangle {
                            width: 28
                            height: 28
                            radius: Expressive.shapeFull
                            color: renameMouse.containsMouse ? Expressive.secondaryContainer : Expressive.surfaceContainerHighest

                            FeelIcon {
                                anchors.centerIn: parent
                                width: 16
                                height: 16
                                kind: "rename"
                                color: Expressive.content
                            }
                            MouseArea {
                                id: renameMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: page.startRename(modelData.path, modelData.name)
                            }
                        }

                        Rectangle {
                            width: 28
                            height: 28
                            radius: Expressive.shapeFull
                            color: deleteMouse.containsMouse ? Expressive.error : Expressive.surfaceContainerHighest

                            FeelIcon {
                                anchors.centerIn: parent
                                width: 15
                                height: 15
                                kind: "close"
                                color: deleteMouse.containsMouse ? Expressive.contentError : Expressive.content
                            }
                            MouseArea {
                                id: deleteMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: page.requestDelete(modelData.path, modelData.name)
                            }
                        }
                    }
                }
            }
        }

        // Smudge/marquee selection in selection mode (1D range between anchor and current).
        MouseArea {
            id: marqueeArea
            visible: Feel.selectionMode
            enabled: Feel.selectionMode
            z: 20
            anchors.fill: libraryGrid
            acceptedButtons: Qt.LeftButton
            preventStealing: true

            property bool pressed: false
            property bool dragging: false
            property int anchorIndex: -1
            property real pressX: 0
            property real pressY: 0

            function indexAt(px, py) {
                if (libraryGrid.count <= 0 || libraryGrid.cellWidth <= 0 || libraryGrid.cellHeight <= 0)
                    return -1
                var cx = px + libraryGrid.contentX
                var cy = py + libraryGrid.contentY
                var col = Math.max(0, Math.min(libraryGrid.cols - 1, Math.floor(cx / libraryGrid.cellWidth)))
                var row = Math.max(0, Math.floor(cy / libraryGrid.cellHeight))
                var idx = row * libraryGrid.cols + col
                if (idx >= libraryGrid.count)
                    idx = libraryGrid.count - 1
                return Math.max(0, idx)
            }

            onPressed: (mouse) => {
                if (page.renamingPath.length > 0) {
                    page.commitRename()
                    return
                }
                pressed = true
                dragging = false
                pressX = mouse.x
                pressY = mouse.y
                anchorIndex = indexAt(mouse.x, mouse.y)
            }
            onPositionChanged: (mouse) => {
                if (!pressed)
                    return
                if (!dragging) {
                    var dx = mouse.x - pressX
                    var dy = mouse.y - pressY
                    if (Math.sqrt(dx * dx + dy * dy) > 6) {
                        dragging = true
                        Feel.beginMarquee(anchorIndex)
                    }
                }
                if (dragging)
                    Feel.updateMarquee(indexAt(mouse.x, mouse.y))
            }
            onReleased: (mouse) => {
                if (!pressed)
                    return
                pressed = false
                var wasDragging = dragging
                dragging = false
                if (wasDragging) {
                    Feel.endMarquee()
                    return
                }
                var idx = anchorIndex
                if (idx < 0 || idx >= Feel.libraryItems.length)
                    return
                var item = Feel.libraryItems[idx]
                if (item.kind === "folder" && (mouse.modifiers & Qt.ControlModifier) === 0)
                    Feel.navigateLibrary(item.path)
                else
                    Feel.toggleSelectionAt(idx)
            }
            onCanceled: {
                pressed = false
                dragging = false
                Feel.endMarquee()
            }
            onWheel: (wheel) => {
                var delta = wheel.angleDelta.y !== 0 ? wheel.angleDelta.y : wheel.pixelDelta.y
                if (delta === 0)
                    return
                var maxY = Math.max(0, libraryGrid.contentHeight - libraryGrid.height)
                libraryGrid.contentY = Math.max(0, Math.min(maxY, libraryGrid.contentY - delta * 0.6))
                wheel.accepted = true
            }
        }

        // Empty state: same StageEmptyState design as the play section.
        StageEmptyState {
            visible: Feel.libraryItems.length === 0
            anchors.horizontalCenter: libraryGrid.horizontalCenter
            anchors.verticalCenter: libraryGrid.verticalCenter
            title: {
                if (!librarySection.hasFolder)
                    return "未打开文件夹"
                if (librarySection.folderEmpty)
                    return "此文件夹为空"
                if (librarySection.filtersActive)
                    return "没有匹配的项目"
                if (Feel.filterKind === "image")
                    return "此文件夹没有图片"
                if (Feel.filterKind === "video")
                    return "此文件夹没有视频"
                if (Feel.filterKind === "audio")
                    return "此文件夹没有音频"
                if (Feel.filterKind === "favorite")
                    return "还没有收藏的项目"
                return "没有匹配的项目"
            }
            subtitle: {
                if (!librarySection.hasFolder)
                    return "选择一个文件夹浏览图片、视频与音频"
                if (librarySection.folderEmpty)
                    return Feel.libraryPath
                if (librarySection.filtersActive)
                    return "清除筛选或搜索条件后重试"
                return "可切换分类查看其他媒体"
            }
            primaryText: librarySection.hasFolder && !librarySection.folderEmpty ? "显示全部" : "打开文件夹"
            secondaryText: librarySection.hasFolder && !librarySection.folderEmpty ? "打开文件夹" : "打开文件"
            primaryIcon: librarySection.hasFolder && !librarySection.folderEmpty ? "grid" : "openFolder"
            secondaryIcon: librarySection.hasFolder && !librarySection.folderEmpty ? "openFolder" : "openFile"
            onPrimaryClicked: {
                if (librarySection.hasFolder && !librarySection.folderEmpty)
                    librarySection.clearFilters()
                else
                    Feel.requestOpenFolder()
            }
            onSecondaryClicked: {
                if (librarySection.hasFolder && !librarySection.folderEmpty)
                    Feel.requestOpenFolder()
                else
                    Feel.requestOpenFile()
            }
        }

        // Click outside the inline rename box cancels rename.
        MouseArea {
            id: renameCancelArea
            visible: page.renamingPath.length > 0
            enabled: visible
            anchors.fill: parent
            z: 200
            acceptedButtons: Qt.LeftButton
            onPressed: (mouse) => {
                var input = page.renameInputItem
                if (input) {
                    try {
                        var p = input.mapFromItem(renameCancelArea, mouse.x, mouse.y)
                        if (p.x >= 0 && p.y >= 0 && p.x < input.width && p.y < input.height) {
                            mouse.accepted = false
                            return
                        }
                    } catch (e) {}
                }
                page.commitRename()
                mouse.accepted = true
            }
        }

        // Click-catching backdrop to dismiss the sort / extension dropdown.
        MouseArea {
            visible: librarySection.sortMenuOpen
            anchors.fill: parent
            z: 40
            onClicked: librarySection.sortMenuOpen = false
        }
    }

    // ---------------- Settings section ----------------
    Item {
        id: settingsSection
        visible: page.sectionIndex === 2 || page.prevSectionIndex === 2
        enabled: page.sectionIndex === 2
        opacity: page.sectionIndex === 2 ? 1 : 0
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: topBar.visible ? topBar.bottom : parent.top
        anchors.bottom: parent.bottom
        transform: Translate {
            x: page.sectionIndex === 2 ? 0
               : (page.prevSectionIndex === 2 ? -page.sectionDir * 24 : page.sectionDir * 36)
            Behavior on x {
                enabled: !App.reducedMotion
                NumberAnimation {
                    duration: 220
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Expressive.curveMain
                }
            }
        }
        Behavior on opacity {
            enabled: !App.reducedMotion
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }

        Flickable {
            anchors.fill: parent
            clip: true
            contentHeight: settingsCol.height + 80

            Column {
                id: settingsCol
                x: 48
                y: 28
                width: parent.width - 96
                spacing: 20

                Text {
                    text: "设置"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.title.size
                    font.weight: 500
                }

                Text {
                    text: "播放"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: 500
                }

                Row {
                    spacing: 12
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 200
                        text: "跳转步长（秒）"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                    Button { text: "−"; buttonRole: 0; implicitWidth: 36; onClicked: page.cycleInt("seekStepSec", 1, 30, -1) }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 36
                        horizontalAlignment: Text.AlignHCenter
                        text: "" + Feel.seekStepSec
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.body.size
                        font.weight: 600
                    }
                    Button { text: "+"; buttonRole: 0; implicitWidth: 36; onClicked: page.cycleInt("seekStepSec", 1, 30, 1) }
                }

                Row {
                    spacing: 12
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 200
                        text: "音量步长（%）"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                    Button { text: "−"; buttonRole: 0; implicitWidth: 36; onClicked: page.cycleInt("volumeStepPct", 1, 25, -1) }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 36
                        horizontalAlignment: Text.AlignHCenter
                        text: "" + Feel.volumeStepPct
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.body.size
                        font.weight: 600
                    }
                    Button { text: "+"; buttonRole: 0; implicitWidth: 36; onClicked: page.cycleInt("volumeStepPct", 1, 25, 1) }
                }

                Column {
                    spacing: 8
                    Text {
                        text: "默认播放模式"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                    Row {
                        spacing: 8
                        Repeater {
                            model: [
                                { id: "list", label: "列表循环" },
                                { id: "once", label: "播完停止" },
                                { id: "one", label: "单曲循环" },
                                { id: "shuffle", label: "随机播放" }
                            ]
                            delegate: ChipButton {
                                label: modelData.label
                                selected: Feel.playMode === modelData.id
                                onClicked: Feel.playMode = modelData.id
                            }
                        }
                    }
                }

                Text {
                    text: "资料库"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: 500
                }

                Row {
                    spacing: 12
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 240
                        text: "图片搜索（OCR）"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                    Toggle {
                        anchors.verticalCenter: parent.verticalCenter
                        checked: Feel.ocrEnabled
                        onToggled: (c) => Feel.ocrEnabled = c
                    }
                }

                Text {
                    text: "文件"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: 500
                }

                Row {
                    spacing: 12
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 240
                        text: "直接删除（跳过确认）"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                    Toggle {
                        anchors.verticalCenter: parent.verticalCenter
                        checked: Feel.directDelete
                        onToggled: (c) => Feel.directDelete = c
                    }
                }

                Text {
                    text: "媒体文件接管"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: 500
                }

                Row {
                    spacing: 12
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 240
                        text: "接管媒体文件打开（双击用 Feel 打开）"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                    Toggle {
                        anchors.verticalCenter: parent.verticalCenter
                        checked: App.feelTakeoverEnabled
                        onToggled: (c) => App.setFeelTakeoverEnabled(c)
                    }
                }

                Row {
                    spacing: 12
                    Button {
                        text: "恢复原关联"
                        buttonRole: 0
                        enabled: App.feelTakeoverEnabled
                        onClicked: App.restoreFeelTakeover()
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "状态：" + (App.feelTakeoverStatus === "ok" ? "已接管"
                               : (App.feelTakeoverStatus === "repaired" ? "已接管（已修复）"
                               : (App.feelTakeoverStatus === "failed" ? "未生效" : "未启用")))
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }

                Text {
                    text: "日志"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: 500
                }

                Row {
                    spacing: 12
                    Button {
                        text: "打开日志文件"
                        buttonRole: 0
                        onClicked: Feel.openLogFile()
                    }
                    Button {
                        text: "打开日志目录"
                        buttonRole: 0
                        onClicked: Feel.openLogDir()
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: Feel.logFilePath()
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                        elide: Text.ElideMiddle
                        width: Math.min(360, settingsCol.width - 260)
                    }
                }
            }
        }
    }

    // ---------------- Help section ----------------
    Item {
        id: helpSection
        visible: page.sectionIndex === 3 || page.prevSectionIndex === 3
        enabled: page.sectionIndex === 3
        opacity: page.sectionIndex === 3 ? 1 : 0
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: topBar.visible ? topBar.bottom : parent.top
        anchors.bottom: parent.bottom
        transform: Translate {
            x: page.sectionIndex === 3 ? 0
               : (page.prevSectionIndex === 3 ? -page.sectionDir * 24 : page.sectionDir * 36)
            Behavior on x {
                enabled: !App.reducedMotion
                NumberAnimation {
                    duration: 220
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Expressive.curveMain
                }
            }
        }
        Behavior on opacity {
            enabled: !App.reducedMotion
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }

        Flickable {
            anchors.fill: parent
            clip: true
            contentHeight: helpCol.height + 80

            Column {
                id: helpCol
                x: 48
                y: 28
                width: parent.width - 96
                spacing: 14

                Text {
                    text: "帮助与快捷键"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.title.size
                    font.weight: 500
                }

                Repeater {
                    model: ["全局", "播放", "资料库"]
                    delegate: Column {
                        id: groupCol
                        property string groupName: modelData
                        width: helpCol.width
                        spacing: 8
                        topPadding: 6

                        Text {
                            text: groupCol.groupName
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.titleMedium.size
                            font.weight: 500
                        }

                        Repeater {
                            model: {
                                var all = Feel.shortcuts || []
                                var out = []
                                for (var i = 0; i < all.length; ++i) {
                                    if (all[i].group === groupCol.groupName)
                                        out.push(all[i])
                                }
                                return out
                            }
                            delegate: Row {
                                spacing: 10
                                KeyCap {
                                    label: modelData.sequence
                                    clickable: true
                                    onClicked: {
                                        page.captureActionId = modelData.id
                                        page.captureActionLabel = modelData.label
                                    }
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.label + (modelData.implemented ? "" : "（即将接入）")
                                    color: modelData.implemented ? Expressive.content : Expressive.contentVariant
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.bodyMedium.size
                                }
                            }
                        }
                    }
                }

                Text {
                    text: "鼠标与触摸板"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: 500
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: "滚轮缩放 · 按住拖拽平移 · 音量图标滚轮调音量 · 进度条悬停预览 · 长按 ←/→ 临时变速 · 资料库卡片右键菜单"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                    lineHeight: 1.25
                }
            }
        }
    }


    // ---------------- Progress hover preview (video) ----------------
    Rectangle {
        id: previewPopup
        visible: page.previewVisible && page.section === "play"
                 && Feel.mediaKind === "video" && !page.fullscreenMode && !page.scrubbing
        z: 150
        width: 188
        height: 140
        radius: 12
        color: "#000000"
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
        x: Math.max(8, Math.min(page.width - width - 8, page.previewX - width / 2))
        y: Math.max(8, page.height - 98 - height - 12)
        FeelPreviewItem {
            anchors.fill: parent
            anchors.margins: 4
            service: Feel
        }
    }

    // ---------------- Library context menu ----------------
    MouseArea {
        id: contextMenuBackdrop
        visible: page.contextMenuOpen
        enabled: visible
        anchors.fill: parent
        z: 240
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: page.closeContextMenu()
    }

    Rectangle {
        id: contextMenu
        visible: page.contextMenuOpen
        z: 250
        width: 168
        height: ctxColumn.implicitHeight + 12
        radius: Expressive.shapeLg
        color: Expressive.surfaceContainerHigh
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)
        readonly property var items: {
            var item = page.contextMenuItem
            if (!item)
                return []
            if (item.kind === "folder") {
                return [
                    { id: "open", label: "打开" },
                    { id: "rename", label: "重命名" },
                    { id: "delete", label: "删除", danger: true }
                ]
            }
            return [
                { id: "open", label: "打开" },
                { id: "move", label: "移入…" },
                { id: "rename", label: "重命名" },
                { id: "delete", label: "删除", danger: true }
            ]
        }
        x: Math.max(4, Math.min(page.width - width - 4, page.contextMenuX))
        y: Math.max(4, Math.min(page.height - height - 4, page.contextMenuY))

        Column {
            id: ctxColumn
            x: 6
            y: 6
            width: parent.width - 12
            spacing: 2

            Repeater {
                model: contextMenu.items
                delegate: Rectangle {
                    width: ctxColumn.width
                    height: 34
                    radius: Expressive.shapeMd
                    color: ctxItemMouse.containsMouse
                           ? (modelData.danger ? Expressive.error : Expressive.hover)
                           : "transparent"
                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.label
                        color: modelData.danger && ctxItemMouse.containsMouse
                               ? Expressive.contentError : Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 13
                    }
                    MouseArea {
                        id: ctxItemMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: page.handleContextAction(modelData.id)
                    }
                }
            }
        }
    }

    // ---------------- Toast (InfoBar) ----------------
    Rectangle {
        id: toast
        visible: page.toastText.length > 0
        z: 220
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: {
            if (page.section !== "play" || Feel.filePath.length === 0)
                return 28
            if (Feel.mediaKind === "video" || Feel.mediaKind === "audio")
                return 122
            if (Feel.mediaKind === "image")
                return 76
            return 28
        }
        width: toastTextItem.implicitWidth + 36
        height: 38
        radius: Expressive.shapeFull
        color: Expressive.surfaceContainerHighest
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)

        Text {
            id: toastTextItem
            anchors.centerIn: parent
            text: page.toastText
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.labelMedium.size
        }
    }

    // ---------------- Volume / mute OSD ----------------
    Rectangle {
        id: osd
        visible: page.osdText.length > 0
        z: 210
        anchors.centerIn: parent
        width: osdRow.implicitWidth + 40
        height: 54
        radius: 16
        color: Expressive.surfaceContainerHighest
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)

        Row {
            id: osdRow
            anchors.centerIn: parent
            spacing: 10
            FeelIcon {
                anchors.verticalCenter: parent.verticalCenter
                width: 20
                height: 20
                kind: (Feel.mediaMuted || Feel.mediaVolume === 0) ? "muted" : "volume"
                color: Expressive.content
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: page.osdText
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: 500
            }
        }
    }

    // ---------------- Bookmark dialog ----------------
    Rectangle {
        id: bookmarkDialog
        visible: page.bookmarkDialogOpen
        anchors.fill: parent
        z: 230
        color: Expressive.scrim

        MouseArea {
            anchors.fill: parent
            onClicked: page.cancelBookmark()
        }

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(440, parent.width - 64)
            height: 206
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)

            MouseArea { anchors.fill: parent }

            Column {
                anchors.fill: parent
                anchors.margins: 24
                spacing: 12

                Text {
                    text: "添加书签"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: 600
                }
                Text {
                    text: "位置 " + page.formatTime(Feel.positionMs)
                    color: Expressive.contentVariant
                    font.family: "Consolas"
                    font.pixelSize: 12
                }
                Rectangle {
                    width: parent.width
                    height: 40
                    radius: 12
                    color: Expressive.surfaceContainerHighest
                    border.width: 1
                    border.color: bmInput.activeFocus ? App.accentColor
                                                     : Expressive.withAlpha(Expressive.outlineVariant, 0.5)

                    TextInput {
                        id: bmInput
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        verticalAlignment: TextInput.AlignVCenter
                        selectByMouse: true
                        color: Expressive.content
                        selectionColor: App.accentColor
                        selectedTextColor: App.onAccentColor
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                        text: page.bookmarkLabel
                        onTextEdited: (value) => { page.bookmarkLabel = value }
                        Keys.onPressed: (event) => {
                            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                page.saveBookmark()
                                event.accepted = true
                            } else if (event.key === Qt.Key_Escape) {
                                page.cancelBookmark()
                                event.accepted = true
                            }
                        }
                    }
                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        visible: bmInput.text.length === 0
                        text: "内容（可选）"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                }
                Row {
                    anchors.right: parent.right
                    spacing: 10
                    Button {
                        text: "取消"
                        buttonRole: 0
                        onClicked: page.cancelBookmark()
                    }
                    Button {
                        text: "保存"
                        buttonRole: 1
                        onClicked: page.saveBookmark()
                    }
                }
            }
        }
    }

    // ---------------- Shortcut capture overlay ----------------
    Rectangle {
        id: captureOverlay
        visible: page.captureActionId.length > 0
        anchors.fill: parent
        z: 260
        color: Expressive.scrim
        focus: visible

        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Escape) {
                page.captureActionId = ""
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_Control || event.key === Qt.Key_Shift
                    || event.key === Qt.Key_Alt || event.key === Qt.Key_Meta
                    || event.key === Qt.Key_AltGr) {
                event.accepted = true
                return
            }
            var seq = page.sequenceFromKey(event)
            if (seq.length === 0) {
                event.accepted = true
                return
            }
            if (Feel.rebindAction(page.captureActionId, seq)) {
                page.showToast("已绑定：" + Feel.sequenceFor(page.captureActionId))
                page.captureActionId = ""
            } else {
                page.showToast("绑定失败：" + (Feel.lastError.length > 0 ? Feel.lastError : "快捷键冲突"))
            }
            event.accepted = true
        }

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(420, parent.width - 64)
            height: 132
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.primary

            Column {
                anchors.centerIn: parent
                spacing: 8
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "为「" + page.captureActionLabel + "」设置快捷键"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: 600
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "按下新的按键组合（Esc 取消）"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }
            }
        }
    }

    // ---------------- Delete confirmation dialog ----------------
    Rectangle {
        id: deleteDialog
        visible: page.pendingDeletePaths.length > 0
        anchors.fill: parent
        z: 200
        color: Expressive.scrim

        MouseArea {
            anchors.fill: parent
            onClicked: page.cancelDelete()
        }

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(440, parent.width - 64)
            height: 190
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)

            MouseArea { anchors.fill: parent }

            Column {
                anchors.fill: parent
                anchors.margins: 24
                spacing: 12

                Text {
                    text: page.pendingDeletePaths.length > 1
                          ? ("删除 " + page.pendingDeletePaths.length + " 个项目？")
                          : "删除文件？"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: 600
                }
                Text {
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: page.pendingDeleteName
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: "文件将移动到回收站。"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
                Item { width: 1; height: 6 }
                Row {
                    anchors.right: parent.right
                    spacing: 10
                    Button {
                        text: "取消"
                        buttonRole: 0
                        onClicked: page.cancelDelete()
                    }
                    Button {
                        text: "删除"
                        buttonRole: 1
                        onClicked: page.confirmDelete()
                    }
                }
            }
        }
    }
}
