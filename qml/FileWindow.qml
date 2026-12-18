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
    title: App.fileWindowTitle

    readonly property bool recycleView: File.recycleView
    readonly property int rowHeight: 36
    readonly property int colOrigin: recycleView ? 170 : 0
    readonly property int colDate: 132
    readonly property int colCreated: recycleView ? 0 : 132
    readonly property int colType: 96
    readonly property int colSize: 88

    property bool menuVisible: false
    property string menuPath: ""
    property bool menuBackdrop: false
    property var menuItems: []
    property real menuX: 0
    property real menuY: 0

    function toggleMaximize() {
        if (win.visibility === Window.Maximized)
            win.showNormal()
        else
            win.showMaximized()
    }

    function showContextMenu(path, backdrop, x, y) {
        menuPath = path
        menuBackdrop = backdrop
        menuItems = File.contextMenuItems(path, backdrop)
        menuX = x
        menuY = y
        menuVisible = true
    }

    function closeContextMenu() {
        menuVisible = false
    }

    function runMenuAction(action, path) {
        closeContextMenu()
        if (action === "emptyRecycle") {
            confirmDialog.show("清空回收站", "将永久删除回收站中的所有项目，此操作不可恢复。", "清空", "取消")
            return
        }
        File.invokeContextMenu(action, path)
    }

    function sortArrow(key) {
        if (File.sortKey !== key)
            return ""
        return File.sortDescending ? " ▼" : " ▲"
    }

    onClosing: function(close) {
        close.accepted = false
        App.closeFileWindow()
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

    component FileIcon: Item {
        id: fi
        property string iconKey: ""
        width: 18
        height: 18
        readonly property bool glyph: iconKey === "file:folder" || iconKey === "file:recycle"
        FileGlyph {
            anchors.fill: parent
            visible: fi.glyph
            kind: fi.iconKey === "file:recycle" ? "recycle" : "folder"
        }
        Image {
            anchors.fill: parent
            visible: !fi.glyph && fi.iconKey.length > 0
            source: fi.iconKey.length > 0 ? "image://icon/" + fi.iconKey : ""
            sourceSize: Qt.size(18, 18)
            smooth: true
            fillMode: Image.PreserveAspectFit
        }
    }

    component HeaderCell: Item {
        id: hc
        property string label: ""
        property string sortKey: ""
        property bool rightAligned: false
        signal sortRequested()
        height: header.height
        Text {
            anchors.fill: parent
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: hc.rightAligned ? Text.AlignRight : Text.AlignLeft
            text: hc.label + (hc.sortKey.length > 0 ? win.sortArrow(hc.sortKey) : "")
            elide: Text.ElideRight
            color: hc.sortKey === File.sortKey ? Expressive.content : Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
            font.weight: 600
        }
        MouseArea {
            anchors.fill: parent
            enabled: hc.sortKey.length > 0
            hoverEnabled: true
            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: hc.sortRequested()
        }
    }

    Rectangle {
        id: surface
        anchors.fill: parent
        radius: win.visibility === Window.Maximized ? 0 : Expressive.shapeXl
        color: Expressive.surface
        border.width: 1
        border.color: Expressive.outlineVariant
        clip: true

        // ---------------- title bar ----------------
        Rectangle {
            id: titleBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 44
            color: Expressive.surface

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                onPressed: (mouse) => {
                    if (mouse.button === Qt.LeftButton && win.visibility !== Window.Maximized)
                        win.startSystemMove()
                }
                onDoubleClicked: win.toggleMaximize()
            }

            Row {
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.right: windowButtons.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Image {
                    width: 20
                    height: 20
                    anchors.verticalCenter: parent.verticalCenter
                    source: "image://icon/file:tender"
                    sourceSize: Qt.size(20, 20)
                    smooth: true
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
                        {glyph: "—", action: "min"},
                        {glyph: win.visibility === Window.Maximized ? "❐" : "□", action: "max"},
                        {glyph: "✕", action: "close"}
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
                                    win.showMinimized()
                                else if (winBtn.modelData.action === "max")
                                    win.toggleMaximize()
                                else
                                    App.closeFileWindow()
                            }
                        }
                    }
                }
            }
        }

        // ---------------- toolbar ----------------
        Rectangle {
            id: toolbar
            anchors.top: titleBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 52
            color: Expressive.surface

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

            NavButton {
                id: refreshButton
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                glyph: "⟳"
                onClicked: File.refresh()
            }

            FileBreadcrumb {
                id: breadcrumb
                anchors.left: navRow.right
                anchors.leftMargin: 8
                anchors.right: refreshButton.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                height: 38
                segments: File.breadcrumb
                path: File.recycleView ? "shell:RecycleBinFolder" : File.path
                onNavigateRequested: (target) => File.navigate(target)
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
                width: 204
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                color: Expressive.surfaceContainerLow

                ListView {
                    id: locationList
                    anchors.fill: parent
                    anchors.margins: 6
                    clip: true
                    model: File.sidebarModel
                    boundsBehavior: Flickable.StopAtBounds
                    delegate: Item {
                        id: sideDelegate
                        width: locationList.width
                        height: modelData.kind === "header" ? 28
                            : (modelData.kind === "divider" ? 11 : 38)

                        Text {
                            visible: modelData.kind === "header"
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.kind === "header" ? modelData.name : ""
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 11
                            font.weight: 600
                        }
                        Rectangle {
                            visible: modelData.kind === "divider"
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            height: 1
                            color: Expressive.outlineVariant
                        }
                        Item {
                            id: sideItem
                            visible: modelData.kind === "item"
                            anchors.fill: parent
                            readonly property bool current: modelData.kind === "item"
                                && modelData.path === File.path
                            Rectangle {
                                anchors.fill: parent
                                radius: Expressive.shapeFull
                                color: sideItem.current
                                    ? Expressive.withAlpha(App.accentColor, 0.22)
                                    : (locMouse.containsMouse
                                        ? Expressive.withAlpha(Expressive.content, 0.06)
                                        : "transparent")
                            }
                            FileIcon {
                                anchors.left: parent.left
                                anchors.leftMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                width: 18
                                height: 18
                                iconKey: modelData.kind === "item" ? modelData.iconKey : ""
                            }
                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 38
                                anchors.right: parent.right
                                anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.kind === "item" ? modelData.name : ""
                                elide: Text.ElideRight
                                color: sideItem.current ? Expressive.content : Expressive.contentVariant
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                                font.weight: sideItem.current ? 600 : 400
                            }
                            MouseArea {
                                id: locMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (modelData.kind === "item")
                                        File.navigate(modelData.path)
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                id: divider
                width: 1
                anchors.left: sidebar.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                color: Expressive.outlineVariant
            }

            Item {
                id: mainArea
                anchors.left: divider.right
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom

                readonly property real nameX: 12
                readonly property real nameW: Math.max(150,
                    width - win.colOrigin - win.colDate - win.colCreated - win.colType - win.colSize - 64)
                readonly property real originX: nameX + nameW + 8
                readonly property real dateX: originX + win.colOrigin + (win.colOrigin > 0 ? 8 : 0)
                readonly property real createdX: dateX + win.colDate + 8
                readonly property real typeX: win.recycleView ? dateX + win.colDate + 8
                                                            : createdX + win.colCreated + 8
                readonly property real sizeX: typeX + win.colType + 8

                Rectangle {
                    id: header
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    height: 34
                    color: Expressive.surfaceContainerLow

                    HeaderCell {
                        x: mainArea.nameX + 26
                        width: mainArea.nameW - 26
                        label: "名称"
                        sortKey: "name"
                        onSortRequested: File.setSort("name")
                    }
                    HeaderCell {
                        x: mainArea.originX
                        width: win.colOrigin
                        visible: win.recycleView
                        label: "原位置"
                    }
                    HeaderCell {
                        x: mainArea.dateX
                        width: win.colDate
                        label: win.recycleView ? "删除日期" : "修改日期"
                        sortKey: win.recycleView ? "" : "modified"
                        onSortRequested: File.setSort("modified")
                    }
                    HeaderCell {
                        x: mainArea.createdX
                        width: win.recycleView ? 0 : win.colCreated
                        visible: !win.recycleView
                        label: "创建日期"
                        sortKey: win.recycleView ? "" : "created"
                        onSortRequested: File.setSort("created")
                    }
                    HeaderCell {
                        x: mainArea.typeX
                        width: win.colType
                        label: "类型"
                        sortKey: "type"
                        onSortRequested: File.setSort("type")
                    }
                    HeaderCell {
                        x: mainArea.sizeX
                        width: win.colSize
                        label: "大小"
                        sortKey: "size"
                        rightAligned: true
                        onSortRequested: File.setSort("size")
                    }
                }

                Rectangle {
                    id: headerLine
                    anchors.top: header.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 1
                    color: Expressive.outlineVariant
                }

                ListView {
                    id: fileList
                    anchors.top: headerLine.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.bottom: parent.bottom
                    clip: true
                    model: File.model
                    boundsBehavior: Flickable.StopAtBounds
                    delegate: Rectangle {
                        id: row
                        property int rowIndex: index
                        width: fileList.width
                        height: win.rowHeight
                        radius: Expressive.shapeSm
                        color: selected
                            ? Expressive.withAlpha(App.accentColor, 0.22)
                            : (rowMouse.containsMouse
                                ? Expressive.withAlpha(Expressive.content, 0.06)
                                : "transparent")

                        FileIcon {
                            x: mainArea.nameX
                            anchors.verticalCenter: parent.verticalCenter
                            width: 18
                            height: 18
                            iconKey: iconKey
                        }
                        Text {
                            x: mainArea.nameX + 26
                            width: mainArea.nameW - 26
                            anchors.verticalCenter: parent.verticalCenter
                            text: name
                            elide: Text.ElideRight
                            color: hidden ? Expressive.contentVariant : Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                        Text {
                            x: mainArea.originX
                            width: win.colOrigin
                            anchors.verticalCenter: parent.verticalCenter
                            text: originalPath
                            visible: win.recycleView
                            elide: Text.ElideMiddle
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                        Text {
                            x: mainArea.dateX
                            width: win.colDate
                            anchors.verticalCenter: parent.verticalCenter
                            text: win.recycleView ? deletedText : modifiedText
                            elide: Text.ElideRight
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                        Text {
                            x: mainArea.createdX
                            width: win.colCreated
                            anchors.verticalCenter: parent.verticalCenter
                            text: createdText
                            visible: !win.recycleView
                            elide: Text.ElideRight
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                        Text {
                            x: mainArea.typeX
                            width: win.colType
                            anchors.verticalCenter: parent.verticalCenter
                            text: typeName
                            elide: Text.ElideRight
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                        Text {
                            x: mainArea.sizeX
                            width: win.colSize
                            anchors.verticalCenter: parent.verticalCenter
                            text: sizeText
                            horizontalAlignment: Text.AlignRight
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton
                            onClicked: (mouse) => {
                                var ctrl = (mouse.modifiers & Qt.ControlModifier) !== 0
                                var shift = (mouse.modifiers & Qt.ShiftModifier) !== 0
                                File.selectRow(row.rowIndex, ctrl, shift)
                                fileList.currentIndex = row.rowIndex
                                fileList.forceActiveFocus()
                                win.closeContextMenu()
                            }
                            onDoubleClicked: (mouse) => {
                                File.selectRow(row.rowIndex, false, false)
                                win.closeContextMenu()
                                File.activateRow(row.rowIndex)
                            }
                        }
                    }
                }

                // Right-click anywhere on the list (row or blank area).
                MouseArea {
                    id: listRightClick
                    z: 5
                    anchors.top: headerLine.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.bottom: parent.bottom
                    acceptedButtons: Qt.RightButton
                    onPressed: (mouse) => {
                        if (mouse.button !== Qt.RightButton)
                            return
                        var row = Math.floor((mouse.y + fileList.contentY) / win.rowHeight)
                        var path = ""
                        var backdrop = true
                        if (row >= 0 && row < fileList.count) {
                            path = File.rowPath(row)
                            backdrop = false
                            File.selectRow(row, false, false)
                            fileList.currentIndex = row
                        } else {
                            File.clearSelection()
                        }
                        var p = mapToItem(surface, mouse.x, mouse.y)
                        win.showContextMenu(path, backdrop, p.x, p.y)
                        mouse.accepted = true
                    }
                }

                ScrollBar {
                    z: 6
                    target: fileList
                    anchors.right: parent.right
                    anchors.rightMargin: 2
                    anchors.top: headerLine.bottom
                    anchors.bottom: parent.bottom
                    active: fileList.count > 0
                }

                Column {
                    anchors.centerIn: parent
                    spacing: 6
                    visible: File.loading || File.error.length > 0 || fileList.count === 0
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

        // ---------------- status bar ----------------
        Rectangle {
            id: statusBar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 30
            color: Expressive.surfaceContainerLow
            Text {
                anchors.left: parent.left
                anchors.leftMargin: 14
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                text: File.statusText
                elide: Text.ElideRight
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }
        }

        // ---------------- context menu ----------------
        Item {
            id: contextMenuOverlay
            anchors.fill: parent
            visible: win.menuVisible
            z: 900

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                onPressed: (mouse) => {
                    win.closeContextMenu()
                    mouse.accepted = true
                }
            }

            Rectangle {
                id: menuCard
                width: 272
                height: menuColumn.implicitHeight + 16
                x: Math.max(8, Math.min(win.menuX, surface.width - width - 8))
                y: Math.max(8, Math.min(win.menuY, surface.height - height - 8))
                radius: Expressive.shapeMd
                color: Expressive.surfaceContainerHigh
                border.width: 1
                border.color: Expressive.outlineVariant

                Column {
                    id: menuColumn
                    x: 8
                    y: 8
                    width: parent.width - 16
                    spacing: 2
                    Repeater {
                        model: win.menuItems
                        delegate: Item {
                            id: menuRow
                            property var item: modelData
                            width: menuColumn.width
                            height: item && item.separator ? 9 : 34

                            Rectangle {
                                visible: menuRow.item && menuRow.item.separator
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width
                                height: 1
                                color: Expressive.outlineVariant
                            }
                            Rectangle {
                                visible: menuRow.item && !menuRow.item.separator
                                anchors.fill: parent
                                radius: Expressive.shapeSm
                                color: menuMouse.containsMouse
                                    ? Expressive.withAlpha(App.accentColor, 0.18)
                                    : "transparent"
                                opacity: menuRow.item && menuRow.item.enabled === false ? 0.4 : 1.0
                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 10
                                    anchors.right: shortcutText.left
                                    anchors.rightMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: menuRow.item ? menuRow.item.label : ""
                                    elide: Text.ElideRight
                                    color: Expressive.content
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.bodyMedium.size
                                }
                                Text {
                                    id: shortcutText
                                    anchors.right: parent.right
                                    anchors.rightMargin: 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: menuRow.item ? menuRow.item.shortcut : ""
                                    color: Expressive.contentVariant
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.caption.size
                                }
                                MouseArea {
                                    id: menuMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    enabled: menuRow.item && menuRow.item.enabled !== false
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.runMenuAction(menuRow.item.id, win.menuPath)
                                }
                            }
                        }
                    }
                }
            }
        }

        Dialog {
            id: confirmDialog
            anchors.fill: parent
            z: 1000
            onAccepted: File.invokeContextMenu("emptyRecycle", "")
        }

        Shortcut {
            sequence: "Ctrl+L"
            onActivated: breadcrumb.startEdit()
        }
        Shortcut {
            sequence: "F5"
            onActivated: File.refresh()
        }
        Shortcut {
            sequence: "Alt+Left"
            onActivated: File.back()
        }
        Shortcut {
            sequence: "Alt+Right"
            onActivated: File.forward()
        }
        Shortcut {
            sequence: "Alt+Up"
            onActivated: File.up()
        }
        Shortcut {
            sequence: "Backspace"
            enabled: !breadcrumb.editing
            onActivated: File.up()
        }
        Shortcut {
            sequence: "Ctrl+A"
            enabled: !breadcrumb.editing
            onActivated: File.selectAll()
        }
        Shortcut {
            sequence: "Return"
            enabled: !breadcrumb.editing && !win.menuVisible
            onActivated: File.openSelected()
        }
        Shortcut {
            sequence: "Esc"
            enabled: !breadcrumb.editing
            onActivated: {
                if (win.menuVisible)
                    win.closeContextMenu()
                else
                    File.clearSelection()
            }
        }
        Shortcut {
            sequence: "Ctrl+W"
            onActivated: App.closeFileWindow()
        }
        Shortcut {
            sequence: "Ctrl+Shift+C"
            enabled: !breadcrumb.editing
            onActivated: File.copyPath("")
        }
        Shortcut {
            sequence: "Alt+Return"
            enabled: !breadcrumb.editing
            onActivated: File.invokeContextMenu("properties", File.firstSelectedPath())
        }
        Shortcut {
            sequence: "Ctrl+Shift+N"
            enabled: !breadcrumb.editing && !win.recycleView
            onActivated: File.invokeContextMenu("newFolder", "")
        }
    }
}
