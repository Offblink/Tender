import QtQuick
import QtQuick.Window
import Tender

Rectangle {
    id: page
    color: Expressive.paper
    focus: true

    property string section: "play"
    property bool fullscreenMode: false
    property bool drawerOpen: false
    signal fullscreenToggleRequested()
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
        page.section = name
    }

    function toggleFullscreen() {
        if (page.section !== "play")
            return
        page.fullscreenToggleRequested()
    }

    function handleEsc() {
        if (page.fullscreenMode) {
            page.fullscreenToggleRequested()
            return
        }
        if (page.drawerOpen) {
            page.drawerOpen = false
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

    // Shortcut host driven by FeelService's action registry.
    Instantiator {
        model: Feel.shortcuts
        delegate: QtObject {
            id: shortcutDelegate
            required property var modelData
            property var binding: Shortcut {
                sequence: shortcutDelegate.modelData.sequence
                enabled: shortcutDelegate.modelData.implemented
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
            else if (id === "play.drawer") {
                if (page.section === "play")
                    page.drawerOpen = !page.drawerOpen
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

        Text {
            id: titleText
            anchors.left: parent.left
            anchors.leftMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, Math.max(80, tabsRow.x - x - 16))
            elide: Text.ElideRight
            text: Feel.fileName.length > 0 ? Feel.fileName : "未打开文件"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.titleMedium.size
            font.weight: 500
        }

        Row {
            id: tabsRow
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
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

        Row {
            anchors.right: parent.right
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Button {
                text: "打开文件"
                buttonRole: 0
                onClicked: Feel.requestOpenFile()
            }
            Button {
                text: "打开文件夹"
                buttonRole: 0
                onClicked: Feel.requestOpenFolder()
            }
            Button {
                visible: page.section === "play"
                text: page.drawerOpen ? "收起列表" : "播放列表"
                buttonRole: 0
                onClicked: page.drawerOpen = !page.drawerOpen
            }
            Button {
                text: page.fullscreenMode ? "退出全屏" : "全屏"
                buttonRole: 0
                onClicked: page.toggleFullscreen()
            }
        }
    }

    // ---------------- Play section ----------------
    Item {
        id: playSection
        visible: page.section === "play"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: topBar.visible ? topBar.bottom : parent.top
        anchors.bottom: parent.bottom

        Rectangle {
            id: stage
            anchors.fill: parent
            color: Expressive.surfaceContainerLowest
        }

        Item {
            id: canvas
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: imageBar.visible ? imageBar.top : parent.bottom
            clip: true

            // Empty state
            Column {
                visible: Feel.filePath.length === 0 && !Feel.loading
                anchors.centerIn: parent
                spacing: 14

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: Feel.folderPath.length > 0 ? "此文件夹没有可播放的项目" : "未打开文件"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.subtitle.size
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: Feel.folderPath.length > 0
                    text: Feel.folderPath
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 10
                    Button {
                        text: "打开文件"
                        buttonRole: 1
                        onClicked: Feel.requestOpenFile()
                    }
                    Button {
                        text: "打开文件夹"
                        buttonRole: 0
                        onClicked: Feel.requestOpenFolder()
                    }
                }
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

            // Zoom / rotate toolbar
            Row {
                visible: Feel.mediaKind === "image" && !page.fullscreenMode
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.margins: 16
                spacing: 6

                Button {
                    text: "⟲"
                    buttonRole: 0
                    implicitWidth: 40
                    implicitHeight: 36
                    onClicked: Feel.rotateLeft()
                }
                Button {
                    text: "⟳"
                    buttonRole: 0
                    implicitWidth: 40
                    implicitHeight: 36
                    onClicked: Feel.rotateRight()
                }
                Button {
                    text: "−"
                    buttonRole: 0
                    implicitWidth: 40
                    implicitHeight: 36
                    onClicked: Feel.zoomOut()
                }
                Rectangle {
                    width: 62
                    height: 36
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
                Button {
                    text: "+"
                    buttonRole: 0
                    implicitWidth: 40
                    implicitHeight: 36
                    onClicked: Feel.zoomIn()
                }
                Button {
                    text: "100%"
                    buttonRole: 0
                    onClicked: Feel.resetZoom()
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

                Button {
                    text: "◀"
                    buttonRole: 3
                    implicitWidth: 40
                    implicitHeight: 34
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
                Button {
                    text: "▶"
                    buttonRole: 3
                    implicitWidth: 40
                    implicitHeight: 34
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
                    Button {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "收起"
                        buttonRole: 3
                        implicitWidth: 64
                        implicitHeight: 32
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

    // ---------------- Library section (M1: flat list; M2 replaces with grid) ----------------
    Item {
        id: librarySection
        visible: page.section === "library"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: topBar.visible ? topBar.bottom : parent.top
        anchors.bottom: parent.bottom

        Column {
            anchors.fill: parent
            anchors.margins: 32
            spacing: 12

            Row {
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
                Item { width: parent.width - 330; height: 1 }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Button {
                        text: "打开文件夹"
                        buttonRole: 0
                        onClicked: Feel.requestOpenFolder()
                    }
                    Button {
                        text: "刷新"
                        buttonRole: 0
                        onClicked: Feel.refresh()
                    }
                }
            }

            Text {
                width: parent.width
                elide: Text.ElideMiddle
                text: Feel.folderPath.length > 0 ? Feel.folderPath
                                                 : "未打开文件夹"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Text {
                visible: Feel.folderPath.length > 0
                text: Feel.playlist.length + " 个媒体文件"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Rectangle {
                visible: Feel.playlist.length === 0
                width: parent.width
                height: 180
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLow
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.4)
                Text {
                    anchors.centerIn: parent
                    text: Feel.folderPath.length > 0 ? "此文件夹没有媒体文件" : "点击「打开文件夹」开始浏览"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.body.size
                }
            }

            ListView {
                id: libraryList
                width: parent.width
                height: parent.height - 150
                clip: true
                spacing: 4
                model: Feel.playlist

                delegate: Rectangle {
                    id: libRow
                    width: libraryList.width
                    height: 56
                    radius: Expressive.shapeMd
                    color: index === Feel.currentIndex
                           ? Expressive.secondaryContainer
                           : (libMouse.containsMouse ? Expressive.hover : Expressive.surfaceContainerLow)

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        spacing: 10

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 44
                            text: modelData.kind === "image" ? "图片"
                                  : (modelData.kind === "video" ? "视频" : "音频")
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 60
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
                        id: libMouse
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

    // ---------------- Settings section ----------------
    Item {
        id: settingsSection
        visible: page.section === "settings"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: topBar.visible ? topBar.bottom : parent.top
        anchors.bottom: parent.bottom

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

                Rectangle {
                    width: parent.width
                    height: 76
                    radius: Expressive.shapeLg
                    color: Expressive.surfaceContainerLow
                    border.width: 1
                    border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.4)
                    Column {
                        anchors.left: parent.left
                        anchors.leftMargin: 18
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Text {
                            text: "外观主题"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.body.size
                            font.weight: 500
                        }
                        Text {
                            text: "跟随系统 · 当前" + (App.darkTheme ? "深色" : "浅色")
                                  + "（在 Tender 设置 → 外观中切换）"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }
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

                Column {
                    spacing: 8
                    Text {
                        text: "排序"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                    Row {
                        spacing: 8
                        Repeater {
                            model: [
                                { id: "name", label: "名称（自然序）" },
                                { id: "time_desc", label: "时间新→旧" },
                                { id: "time_asc", label: "时间旧→新" }
                            ]
                            delegate: ChipButton {
                                label: modelData.label
                                selected: Feel.sortMode === modelData.id
                                onClicked: Feel.sortMode = modelData.id
                            }
                        }
                    }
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
                        text: "直接删除（跳过回收站确认）"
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
        visible: page.section === "help"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: topBar.visible ? topBar.bottom : parent.top
        anchors.bottom: parent.bottom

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

}
