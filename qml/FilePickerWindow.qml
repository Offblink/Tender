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

    property int openDuration: 220
    property bool closingOut: false
    property bool maximized: false
    property bool maxAnimating: false
    property bool snapped: false
    property rect normalGeometry: Qt.rect(0, 0, 920, 640)
    property string pendingAction: ""
    property bool pendingDeletePermanent: false
    property int cardMinWidth: 124
    property int cardHeight: 142
    property int historyIndex: -1
    property int historyMenuIndex: -1

    readonly property bool historyView: Picker.view === "history"
    readonly property bool menuOpen: sortMenu.open || sortMenu.closing
                                 || historyMenu.open || historyMenu.closing
                                 || filterMenu.open || filterMenu.closing
    readonly property bool shortcutsBlocked: breadcrumb.editing || menuOpen
                                             || saveNameInput.activeFocus
    readonly property bool previewPanel: Picker.mode === "pickImage" || Picker.mode === "pickIcon"

    function playOpen() {
        openAnim.stop()
        closeAnim.stop()
        win.closingOut = false
        if (App.reducedMotion) {
            surface.opacity = 1
            surface.scale = 1
            return
        }
        surface.opacity = 0
        surface.scale = 0.97
        openAnim.start()
    }

    // Called by ShellController after a picker result (accept/cancel) so the
    // window fades out before hiding instead of vanishing instantly.
    function fadeOutToHide() {
        openAnim.stop()
        if (App.reducedMotion) {
            surface.opacity = 1
            surface.scale = 1
            App.finishHidePicker()
            return
        }
        if (win.closingOut)
            return
        win.closingOut = true
        closeAnim.start()
    }

    function selectSaveStem() {
        var name = saveNameInput.text
        var dot = name.lastIndexOf(".")
        if (dot > 0)
            saveNameInput.select(0, dot)
        else
            saveNameInput.selectAll()
    }

    onVisibleChanged: {
        if (visible) {
            win.pendingAction = ""
            win.historyIndex = -1
            win.historyMenuIndex = -1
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
            }
        }
    }

    Connections {
        target: Picker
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
            duration: 150
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        NumberAnimation {
            target: surface
            property: "scale"
            to: 0.97
            duration: 150
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        onStopped: {
            if (win.closingOut && surface.opacity < 0.05) {
                win.closingOut = false
                App.finishHidePicker()
            }
        }
    }

    // Frameless window resize handles (8 edges/corners).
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
        signal activated()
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
            cursorShape: Qt.PointingHandCursor
            onClicked: sr.activated()
        }
    }

    Rectangle {
        id: surface
        anchors.fill: parent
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
                            delegate: SideRow {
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
                            delegate: SideRow {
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
                            delegate: SideRow {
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

            // Preview panel for image/icon pickers.
            Rectangle {
                id: previewPanel
                visible: win.previewPanel
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 248
                color: Expressive.surfaceContainerLow

                PreviewPane {
                    anchors.fill: parent
                    anchors.margins: 14
                    preview: Picker.preview
                    mode: Picker.mode
                }
            }

            Item {
                id: mainArea
                anchors.left: divider.right
                anchors.right: win.previewPanel ? previewPanel.left : parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom

                Item {
                    id: gridHost
                    anchors.fill: parent
                    anchors.margins: 12

                    GridView {
                        id: grid
                        anchors.fill: parent
                        clip: true
                        model: Picker.model
                        readonly property int cols: Math.max(1,
                            Math.floor((width + 12) / (win.cardMinWidth + 12)))
                        cellWidth: Math.floor(width / cols)
                        cellHeight: win.cardHeight + 12
                        boundsBehavior: Flickable.StopAtBounds
                        cacheBuffer: 300

                        delegate: Item {
                            id: cardSlot
                            required property string name
                            required property string path
                            required property string iconKind
                            required property string iconFile
                            required property string iconKey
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
                                iconKind: cardSlot.iconKind.length > 0 ? cardSlot.iconKind : "file"
                                iconFile: cardSlot.iconFile
                                iconKey: cardSlot.iconKey
                                selected: cardSlot.selected
                                hidden: cardSlot.hidden
                                cut: cardSlot.cut
                                showDeleted: false
                                deletedText: cardSlot.deletedText
                                onClicked: (ctrl, shift) => {
                                    if (Picker.mode === "saveFile" && saveNameInput.activeFocus)
                                        saveNameInput.focus = false
                                    Picker.selectRow(cardSlot.index, ctrl, shift)
                                    grid.currentIndex = cardSlot.index
                                    grid.forceActiveFocus()
                                }
                                onDoubleClicked: (ctrl, shift) => {
                                    Picker.activateRow(cardSlot.index)
                                }
                            }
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

        // ---------------- resize handles ----------------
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
    }

    // ---------------- keyboard ----------------
    Shortcut {
        sequence: "Ctrl+L"
        enabled: !win.menuOpen && !win.historyView
        onActivated: breadcrumb.startEdit()
    }
    Shortcut {
        sequence: "F5"
        enabled: !win.menuOpen && !win.historyView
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
        enabled: !win.menuOpen
        onActivated: {
            if (filterInput.activeFocus) {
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

    component PreviewPane: Item {
        id: mp
        property var preview: ({})
        property string mode: "pickImage"

        readonly property bool ready: preview && preview.ok === true
        readonly property string url: preview && preview.url ? preview.url : ""

        Column {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            spacing: 12

            Text {
                text: mp.mode === "pickIcon" ? "图标预览" : "图片预览"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.labelLarge.size
                font.weight: Expressive.type.labelLarge.weight
            }

            Rectangle {
                width: parent.width
                height: mp.mode === "pickIcon" ? 96 : 180
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLow
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)

                // Large image for wallpaper selection.
                Image {
                    visible: mp.mode !== "pickIcon" && mp.ready
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 16, 200)
                    height: Math.min(parent.height - 16, 164)
                    source: mp.url
                    sourceSize.width: 400
                    sourceSize.height: 400
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }

                // Multi-size icon previews (64 / 48 / 32) for the icon picker.
                Row {
                    visible: mp.mode === "pickIcon" && mp.ready
                    anchors.centerIn: parent
                    spacing: 14
                    Column {
                        spacing: 4
                        Image {
                            width: 64
                            height: 64
                            source: mp.url
                            sourceSize.width: 64
                            sourceSize.height: 64
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            anchors.horizontalCenter: parent.horizontalCenter
                        }
                        Text {
                            text: "64"
                            anchors.horizontalCenter: parent.horizontalCenter
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }
                    Column {
                        spacing: 4
                        Image {
                            width: 48
                            height: 48
                            source: mp.url
                            sourceSize.width: 48
                            sourceSize.height: 48
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            anchors.horizontalCenter: parent.horizontalCenter
                        }
                        Text {
                            text: "48"
                            anchors.horizontalCenter: parent.horizontalCenter
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }
                    Column {
                        spacing: 4
                        Image {
                            width: 32
                            height: 32
                            source: mp.url
                            sourceSize.width: 32
                            sourceSize.height: 32
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            anchors.horizontalCenter: parent.horizontalCenter
                        }
                        Text {
                            text: "32"
                            anchors.horizontalCenter: parent.horizontalCenter
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }
                }

                Text {
                    visible: !mp.ready
                    anchors.centerIn: parent
                    width: parent.width - 24
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: mp.preview && mp.preview.error ? mp.preview.error : "选择一个项目以预览"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }
            }

            Text {
                visible: !!(mp.preview && mp.preview.name)
                width: parent.width
                text: mp.preview && mp.preview.name ? mp.preview.name : ""
                elide: Text.ElideMiddle
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
                font.weight: 500
            }

            Text {
                visible: !!(mp.preview && mp.preview.name)
                width: parent.width
                wrapMode: Text.Wrap
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
                text: {
                    if (!mp.preview)
                        return ""
                    var parts = []
                    if (mp.preview.width > 0)
                        parts.push(mp.preview.width + " × " + mp.preview.height)
                    if (mp.preview.format)
                        parts.push(mp.preview.format)
                    if (mp.mode !== "pickIcon" && mp.preview.frames > 1)
                        parts.push(mp.preview.frames + " 帧")
                    if (mp.preview.sizeText)
                        parts.push(mp.preview.sizeText)
                    return parts.join(" · ")
                }
            }
        }
    }
}
