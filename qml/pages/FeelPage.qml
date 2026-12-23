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
            page.setSection(Feel.initialSection)
    }
    property int sectionDir: 1
    property bool fullscreenMode: false
    property bool drawerOpen: false
    property var pendingDeletePaths: []
    property string pendingDeleteName: ""
    property string renamingPath: ""
    property string renameDraft: ""
    property string renameOriginal: ""
    property string toastText: ""
    readonly property bool editingText: page.renamingPath.length > 0
        || (librarySection.visible && searchBox.inputActiveFocus)
    signal fullscreenToggleRequested()

    readonly property var sectionOrder: ["play", "library", "settings", "help"]

    function sectionIndexFor(name) {
        var i = page.sectionOrder.indexOf(name)
        return i < 0 ? 0 : i
    }
    property real panX: 0
    property real panY: 0
    property bool dragging: false
    property bool isGif: Feel.filePath.toLowerCase().endsWith(".gif")
    readonly property real dragThreshold: 6

    function setSection(name) {
        if (page.section === name)
            return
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
    }

    function handleEsc() {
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
        if (Feel.mediaKind !== "image") {
            page.panX = 0
            page.panY = 0
            return
        }
        var img = page.isGif ? gifImage : stillImage
        var pw = Math.max(1, img.paintedWidth) * Feel.zoom
        var ph = Math.max(1, img.paintedHeight) * Feel.zoom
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
            onClicked: tb.clicked()
        }

        Rectangle {
            visible: tb.tip.length > 0 && tbMouse.containsMouse
            z: 300
            x: (tb.width - width) / 2
            y: tb.tipAbove ? -height - 6 : tb.height + 6
            width: tipLabel.implicitWidth + 18
            height: 26
            radius: 8
            color: Expressive.surfaceContainerHighest
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)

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

    component KeyCap: Rectangle {
        property string label: ""
        implicitWidth: keyLabel.implicitWidth + 18
        implicitHeight: 26
        radius: 8
        color: Expressive.surfaceContainerHigh
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)
        Text {
            id: keyLabel
            anchors.centerIn: parent
            text: parent.label
            color: Expressive.content
            font.family: "Consolas"
            font.pixelSize: 12
            font.weight: 600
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
            else if (id === "lib.back") {
                if (page.section === "library")
                    Feel.goBack()
            }
            else if (id === "lib.forward") {
                if (page.section === "library")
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
        function onCurrentChanged() {
            page.panX = 0
            page.panY = 0
            page.dragging = false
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
                visible: page.renamingPath.length === 0 || page.renamingPath !== Feel.filePath
                elide: Text.ElideRight
                text: Feel.fileName.length > 0 ? Feel.fileName : "未打开文件"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: 500

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.IBeamCursor
                    enabled: Feel.filePath.length > 0
                    onClicked: page.startRename(Feel.filePath, Feel.fileName)
                }
            }

            Rectangle {
                visible: Feel.filePath.length > 0 && page.renamingPath === Feel.filePath
                anchors.fill: parent
                radius: Expressive.shapeMd
                color: Expressive.surfaceContainerHigh
                border.width: 1
                border.color: App.accentColor

                TextInput {
                    id: titleRenameInput
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    verticalAlignment: TextInput.AlignVCenter
                    selectByMouse: true
                    color: Expressive.content
                    selectionColor: App.accentColor
                    selectedTextColor: App.onAccentColor
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    text: page.renameDraft
                    onTextEdited: (value) => { page.renameDraft = value }
                    onVisibleChanged: if (visible)
                        Qt.callLater(function() { titleRenameInput.forceActiveFocus(); titleRenameInput.selectAll() })
                    onActiveFocusChanged: if (!activeFocus && page.renamingPath === Feel.filePath)
                        page.commitRename()
                    Keys.onPressed: (event) => {
                        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            page.commitRename()
                            event.accepted = true
                        } else if (event.key === Qt.Key_Escape) {
                            page.cancelRename()
                            event.accepted = true
                        }
                    }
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
            anchors.bottom: imageBar.visible ? imageBar.top : parent.bottom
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

            // Video / audio placeholder (M3)
            Column {
                visible: Feel.mediaKind === "video" || Feel.mediaKind === "audio"
                anchors.centerIn: parent
                spacing: 8
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: Feel.mediaKind === "video" ? "视频播放即将接入" : "音频播放即将接入"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.subtitle.size
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: Feel.fileName
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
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
                    cursorShape: page.dragging ? Qt.ClosedHandCursor
                                               : (Feel.zoom > 1.001 ? Qt.OpenHandCursor : Qt.ArrowCursor)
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
                        if (wheel.angleDelta.y === 0)
                            return
                        Feel.setZoom(Feel.zoom * (wheel.angleDelta.y > 0 ? 1.1 : 1.0 / 1.1))
                        page.clampPan()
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

            Column {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10

                Row {
                    width: parent.width
                    height: 36

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "播放列表 · " + Feel.playlist.length
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: 600
                    }
                    Item { width: parent.width - 140; height: 1 }
                    FeelToolButton {
                        anchors.verticalCenter: parent.verticalCenter
                        icon: "close"
                        tip: "收起 (I)"
                        onClicked: page.drawerOpen = false
                    }
                }

                Text {
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: Feel.folderPath.length > 0 ? Feel.folderPath : "未打开文件夹"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }

                ListView {
                    id: playlistList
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
            }
        }
    }

    // ---------------- Library section (M1: flat list + toolbar sort dropdown; M2 replaces with grid) ----------------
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
        property bool extMenuOpen: false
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
            extMenuOpen = false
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
            anchors.topMargin: 28
            spacing: 10

            Row {
                z: 3
                width: parent.width
                height: 46

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "资料库"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.title.size
                    font.weight: 500
                }
                Item { width: Math.max(0, parent.width - 84 - sortButton.width); height: 1 }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    // Sort dropdown lives in the library toolbar (same placement as the file manager).
                    Rectangle {
                        id: sortButton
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
                            x: (sortButton.width - width) / 2
                            y: sortButton.height + 6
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
                            width: 216
                            height: sortMenuCol.height + 12
                            radius: Expressive.shapeLg
                            color: Expressive.surfaceContainerHigh
                            border.width: 1
                            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)

                            Column {
                                id: sortMenuCol
                                x: 6
                                y: 6
                                width: parent.width - 12
                                spacing: 2

                                Repeater {
                                    model: [
                                        { id: "name", label: "名称（自然序）" },
                                        { id: "time_desc", label: "时间新→旧" },
                                        { id: "time_asc", label: "时间旧→新" }
                                    ]
                                    delegate: Rectangle {
                                        width: sortMenuCol.width
                                        height: 40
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
                            }
                        }
                    }

                }
            }

            Row {
                width: parent.width
                height: 36
                spacing: 4

                FeelToolButton {
                    icon: "prev"
                    tip: "返回 (Alt+←)"
                    enabled: Feel.canGoBack
                    onClicked: Feel.goBack()
                }
                FeelToolButton {
                    icon: "next"
                    tip: "前进 (Alt+→)"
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
                    id: extButton
                    anchors.verticalCenter: parent.verticalCenter
                    width: extLabelRow.implicitWidth + 28
                    height: 36
                    radius: Expressive.shapeFull
                    color: librarySection.extMenuOpen || extMouse.containsMouse
                           ? Expressive.surfaceContainerHigh : Expressive.surfaceContainerLow
                    border.width: 1
                    border.color: librarySection.extMenuOpen
                        ? Expressive.primary : Expressive.withAlpha(Expressive.outlineVariant, 0.5)

                    Row {
                        id: extLabelRow
                        anchors.centerIn: parent
                        spacing: 6
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "扩展名：" + (Feel.filterExtension.length > 0 ? Feel.filterExtension.toUpperCase() : "全部")
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "▾"
                            color: Expressive.contentVariant
                            font.pixelSize: 12
                        }
                    }

                    MouseArea {
                        id: extMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            librarySection.sortMenuOpen = false
                            librarySection.extMenuOpen = !librarySection.extMenuOpen
                        }
                    }

                    Rectangle {
                        id: extMenu
                        visible: librarySection.extMenuOpen
                        z: 60
                        x: extButton.width - width
                        y: extButton.height + 6
                        width: 200
                        height: Math.min(extMenuCol.implicitHeight, 320) + 12
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerHigh
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
                        clip: true

                        Flickable {
                            anchors.fill: parent
                            anchors.margins: 6
                            contentHeight: extMenuCol.implicitHeight
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds

                            Column {
                                id: extMenuCol
                                width: parent.width
                                spacing: 2

                                Repeater {
                                    model: [""].concat(Feel.extensionOptions)
                                    delegate: Rectangle {
                                        width: extMenuCol.width
                                        height: 38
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
                                                librarySection.extMenuOpen = false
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
                    width: parent.width - libraryGrid.gap
                    height: libraryGrid.cardHeight
                    radius: Expressive.shapeXl
                    color: cardCell.selected || cardCell.isCurrent
                           ? Expressive.secondaryContainer
                           : (cardMouse.containsMouse ? Expressive.surfaceContainerHigh
                                                      : Expressive.surfaceContainerLow)
                    border.width: cardCell.selected || cardCell.isCurrent || cardMouse.containsMouse ? 1 : 0
                    border.color: cardCell.selected || cardCell.isCurrent
                                  ? Expressive.primary
                                  : Expressive.withAlpha(Expressive.outlineVariant, 0.55)
                    clip: true

                    MouseArea {
                        id: cardMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: (mouse) => {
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
                                    ? modelData.url
                                    : (modelData.kind === "video" && modelData.thumb === true ? modelData.url : "")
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
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            verticalAlignment: Text.AlignTop
                            color: cardCell.isCurrent
                                   ? Expressive.contentSecondaryContainer : Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            font.weight: cardCell.isCurrent ? 600 : 400
                        }

                        Rectangle {
                            visible: page.renamingPath === modelData.path
                            anchors.fill: parent
                            radius: Expressive.shapeMd
                            color: Expressive.surfaceContainerHighest
                            border.width: 1
                            border.color: App.accentColor

                            TextInput {
                                id: cardRenameInput
                                anchors.fill: parent
                                anchors.leftMargin: 6
                                anchors.rightMargin: 6
                                verticalAlignment: TextInput.AlignTop
                                selectByMouse: true
                                color: Expressive.content
                                selectionColor: App.accentColor
                                selectedTextColor: App.onAccentColor
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                                text: page.renameDraft
                                onTextEdited: (value) => { page.renameDraft = value }
                                onVisibleChanged: if (visible)
                                    Qt.callLater(function() { cardRenameInput.forceActiveFocus(); cardRenameInput.selectAll() })
                                onActiveFocusChanged: if (!activeFocus && page.renamingPath === modelData.path)
                                    page.commitRename()
                                Keys.onPressed: (event) => {
                                    if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                        page.commitRename()
                                        event.accepted = true
                                    } else if (event.key === Qt.Key_Escape) {
                                        page.cancelRename()
                                        event.accepted = true
                                    }
                                }
                            }
                        }
                    }

                    // Persistent favorite toggle (top-right).
                    Rectangle {
                        visible: modelData.kind !== "folder"
                        z: 6
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.topMargin: 8
                        anchors.rightMargin: 8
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
                        visible: cardMouse.containsMouse
                        z: 5
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.topMargin: 8
                        anchors.leftMargin: 8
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
                var maxY = Math.max(0, libraryGrid.contentHeight - libraryGrid.height)
                libraryGrid.contentY = Math.max(0, Math.min(maxY, libraryGrid.contentY - wheel.angleDelta.y * 0.6))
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

        // Click-catching backdrop to dismiss the sort / extension dropdowns.
        MouseArea {
            visible: librarySection.sortMenuOpen || librarySection.extMenuOpen
            anchors.fill: parent
            z: 40
            onClicked: {
                librarySection.sortMenuOpen = false
                librarySection.extMenuOpen = false
            }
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
                                KeyCap { label: modelData.sequence }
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
                    text: "滚轮缩放 · 按住拖拽平移（图像放大后） · 100% 重置并归位平移 · 旋转按钮每次 90°"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }

                Text {
                    text: "当前阶段说明"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: 500
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: "图片查看、目录队列、缩放平移旋转、全屏与快捷键框架已接入；视频/音频播放、资料库网格与文件操作、收藏/书签、OCR 搜索与键位改绑将在后续阶段接入。HEIC、在线流媒体与字幕不支持。"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                    lineHeight: 1.25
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
        anchors.bottomMargin: 28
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
