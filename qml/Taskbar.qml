import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "taskbarWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    visibility: Window.Hidden

    property string clockText: Qt.formatTime(new Date(), "HH:mm")
    property string dateText: Qt.formatDate(new Date(), "yyyy-MM-dd")

    readonly property var todayStates: {
        var list = App.stateEntries || []
        var out = []
        var key = win.dateText
        for (var i = 0; i < list.length; ++i) {
            var e = list[i]
            if (e && e.date === key)
                out.push(e)
        }
        out.sort(function(a, b) {
            if (a.order !== b.order)
                return a.order < b.order ? -1 : 1
            return String(a.id).localeCompare(String(b.id))
        })
        return out
    }

    readonly property int pinCount: App.pinnedApps.length
    readonly property int winCount: windowModel.count
    readonly property real pinSlotWidth: {
        if (pinCount <= 0)
            return 40
        var divider = winCount > 0 ? 5 : 0
        var minWin = winCount > 0 ? winCount * 40 + Math.max(0, winCount - 1) * 2 : 0
        var slots = [40, 32, 24]
        for (var i = 0; i < slots.length; ++i) {
            var s = slots[i]
            var pinned = pinCount * s + Math.max(0, pinCount - 1) * 2
            if (pinned + divider + minWin <= contentViewport.width)
                return s
        }
        return 24
    }
    readonly property real pinnedWidth: pinCount > 0
        ? pinCount * pinSlotWidth + Math.max(0, pinCount - 1) * 2 : 0
    readonly property real dividerWidth: (pinCount > 0 && winCount > 0) ? 5 : 0
    readonly property real windowAreaWidth: Math.max(0, contentViewport.width - pinnedWidth - dividerWidth)
    readonly property real minWindowTotal: winCount > 0
        ? winCount * 40 + Math.max(0, winCount - 1) * 2 : 0
    readonly property real windowShare: {
        if (winCount <= 0)
            return 0
        var usable = windowAreaWidth - Math.max(0, winCount - 1) * 2
        return Math.max(40, Math.floor(usable / winCount))
    }
    property real scrollX: 0
    readonly property real maxScroll: Math.max(0, contentRow.implicitWidth - contentViewport.width)
    readonly property bool canScroll: maxScroll > 0.5
    onMaxScrollChanged: {
        if (scrollX > maxScroll)
            scrollX = Math.max(0, maxScroll)
    }

    property string tipText: ""
    property real tipCenterX: 0
    property real tipTopY: 0
    property bool tipVisible: false
    property string tipMode: "title"      // "title" | "status"
    property string statusTipKind: ""
    property int tipSlotIndex: -1

    readonly property string statusTipText: {
        var k = win.statusTipKind
        if (k === "start")
            return "开始 · Win"
        if (k === "volume")
            return !Status.volumeAvailable ? "音频不可用"
                : (Status.volumeMuted ? "已静音" : "音量 " + Status.volume + "%")
        if (k === "brightness")
            return Status.brightnessSupported ? "亮度 " + Status.brightness + "%" : "亮度不可用"
        if (k === "connectivity")
            return win.connectivityTipText()
        if (k === "battery")
            return win.batteryTipText()
        return ""
    }
    readonly property string displayTipText: win.tipMode === "status"
        ? win.statusTipText : win.tipText

    function connectivityTipText() {
        if (Status.wifiBusy)
            return "正在连接…"
        if (Status.hotspotEnabled)
            return "移动热点 · " + Status.hotspotClients + " 台设备"
        if (Status.wifiSsid.length > 0)
            return "Wi-Fi · " + Status.wifiSsid + (Status.internetConnected ? "" : "（无 Internet）")
        if (Status.internetConnected)
            return "网络已连接"
        if (Status.wifiEnabled)
            return "Wi-Fi 已开启 · 未连接"
        if (Status.bluetoothEnabled)
            return "蓝牙已开启"
        return "网络已断开"
    }
    function batteryTipText() {
        if (Status.batteryPercent < 0 || !Status.batteryPresent)
            return "未检测到电池"
        var st = Status.batteryCharging ? "充电中"
            : (Status.batteryAcConnected ? "已接通电源" : "使用电池")
        return "电池 " + Status.batteryPercent + "% · " + st
    }

    ListModel { id: windowModel }

    Component.onCompleted: syncWindows()

    Timer {
        id: tipTimer
        interval: 320
        onTriggered: win.presentTip()
    }

    Timer {
        id: statusTipTimer
        interval: 120
        onTriggered: win.presentTip()
    }

    function validTipAnchor(p) {
        return !!p && p.x > -100000 && p.x < 100000
            && p.y >= win.y - 120 && p.y <= win.y + win.height + 120
    }

    function computeTipGeometry() {
        var text = win.displayTipText
        if (!text || text.length <= 0)
            return null
        var maxW = Math.max(48, win.width - 16)
        var w = Math.max(48, Math.min(Math.ceil(tipMetrics.width) + 32, maxW))
        var h = 32
        var x = Math.round(Math.max(win.x + 8,
            Math.min(win.x + win.width - w - 8, win.tipCenterX - w / 2)))
        var y = Math.round(win.tipTopY - h - 8)
        return { x: x, y: y, w: w, h: h }
    }

    function presentTip() {
        if (win.displayTipText.length <= 0) {
            win.hideTip()
            return
        }
        var g = win.computeTipGeometry()
        if (!g) {
            win.hideTip()
            return
        }
        // C++ sets geometry BEFORE show(), so the first frame is already in
        // place and can never flash at the top-left corner.
        App.showTooltipAt(tipWindow, g.x, g.y, g.w, g.h)
        win.tipVisible = true
    }

    function tipAnchorFor(item) {
        if (!item || !item.visible || item.width <= 0)
            return null
        var p = item.mapToGlobal(item.width / 2, 0)
        return win.validTipAnchor(p) ? p : null
    }

    function showTip(text, item) {
        if (!text || text.length <= 0 || windowButtons.dragIndex >= 0 || pinnedRow.dragIndex >= 0) {
            hideTip()
            return
        }
        var p = win.tipAnchorFor(item)
        if (!p) {
            hideTip()
            return
        }
        statusTipTimer.stop()
        win.tipMode = "title"
        win.statusTipKind = ""
        win.tipText = text
        win.tipCenterX = p.x
        win.tipTopY = p.y
        if (win.tipVisible) {
            win.presentTip()
            return
        }
        tipTimer.restart()
    }
    function showStatusTip(kind, item) {
        if (!kind || windowButtons.dragIndex >= 0 || pinnedRow.dragIndex >= 0
                || statusRow.dragIndex >= 0) {
            return
        }
        var p = win.tipAnchorFor(item)
        if (!p)
            return
        tipTimer.stop()
        win.tipMode = "status"
        win.statusTipKind = kind
        win.tipText = ""
        win.tipCenterX = p.x
        win.tipTopY = p.y
        win.tipSlotIndex = -1
        if (win.tipVisible) {
            if (win.displayTipText.length <= 0)
                win.hideTip()
            else
                win.presentTip()
            return
        }
        statusTipTimer.restart()
    }
    function updateTipAnchor(item) {
        var p = win.tipAnchorFor(item)
        if (!p)
            return false
        win.tipCenterX = p.x
        win.tipTopY = p.y
        if (win.tipVisible)
            win.presentTip()
        return true
    }
    function refreshTip() {
        if (win.tipSlotIndex >= 0) {
            var item = windowList.itemAtIndex(win.tipSlotIndex)
            if (!item || !item.visible || item.width <= 0) {
                win.hideTip()
                return
            }
            if (win.tipMode === "title" && win.tipSlotIndex < windowModel.count) {
                var t = windowModel.get(win.tipSlotIndex).title || ""
                if (t.length > 0)
                    win.tipText = t
            }
            win.updateTipAnchor(item)
        } else if (win.tipVisible && win.tipMode === "status") {
            win.presentTip()
        }
    }
    function hideTip() {
        tipTimer.stop()
        statusTipTimer.stop()
        win.tipVisible = false
        win.tipText = ""
        win.tipMode = "title"
        win.statusTipKind = ""
        win.tipSlotIndex = -1
        App.hideTooltipWindow(tipWindow)
    }
    function scrollBy(dx) {
        hideTip()
        scrollX = Math.max(0, Math.min(maxScroll, scrollX + dx))
    }
    function revealActiveWindow() {
        if (!canScroll || windowButtons.dragIndex >= 0 || pinnedRow.dragIndex >= 0)
            return
        var list = App.windows
        var idx = -1
        for (var i = 0; i < list.length; ++i) {
            if (list[i].active) {
                idx = i
                break
            }
        }
        if (idx < 0)
            return
        var item = windowList.itemAtIndex(idx)
        if (!item)
            return
        var left = item.mapToItem(contentRow, 0, 0).x
        var right = left + item.width
        if (left < scrollX)
            scrollX = Math.max(0, left)
        else if (right > scrollX + contentViewport.width)
            scrollX = Math.min(maxScroll, right - contentViewport.width)
    }

    function syncWindows() {
        var desired = App.windows || []
        var wanted = {}
        var i, j
        // Window added/removed/reordered: a delegate may be destroyed or
        // recreated; drop any visible/pending tip so it cannot flash using a
        // stale mapToGlobal().
        var structural = desired.length !== windowModel.count
        if (!structural) {
            for (i = 0; i < desired.length; ++i) {
                if (windowModel.get(i).hwnd !== desired[i].hwnd) {
                    structural = true
                    break
                }
            }
        }
        if (structural)
            win.hideTip()
        for (i = 0; i < desired.length; ++i)
            wanted[desired[i].hwnd] = true
        for (i = windowModel.count - 1; i >= 0; --i) {
            if (!wanted[windowModel.get(i).hwnd])
                windowModel.remove(i)
        }
        for (i = 0; i < desired.length; ++i) {
            var d = desired[i]
            var found = -1
            for (j = i; j < windowModel.count; ++j) {
                if (windowModel.get(j).hwnd === d.hwnd) {
                    found = j
                    break
                }
            }
            if (found < 0) {
                windowModel.insert(i, {
                    hwnd: d.hwnd,
                    title: d.title || "",
                    iconKey: d.iconKey || "",
                    active: !!d.active,
                    minimized: !!d.minimized,
                    attention: d.attention || ""
                })
            } else {
                if (found !== i)
                    windowModel.move(found, i, 1)
                var cur = windowModel.get(i)
                if (cur.title !== (d.title || ""))
                    windowModel.setProperty(i, "title", d.title || "")
                if (cur.iconKey !== (d.iconKey || ""))
                    windowModel.setProperty(i, "iconKey", d.iconKey || "")
                if (cur.active !== !!d.active)
                    windowModel.setProperty(i, "active", !!d.active)
                if (cur.minimized !== !!d.minimized)
                    windowModel.setProperty(i, "minimized", !!d.minimized)
                if ((cur.attention || "") !== (d.attention || ""))
                    windowModel.setProperty(i, "attention", d.attention || "")
            }
        }
        while (windowModel.count > desired.length)
            windowModel.remove(windowModel.count - 1)
        if (win.tipVisible || tipTimer.running || statusTipTimer.running)
            Qt.callLater(win.refreshTip)
    }

    Connections {
        target: App
        function onWindowsChanged() {
            win.syncWindows()
            Qt.callLater(win.revealActiveWindow)
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: win.visible
        onTriggered: {
            var now = new Date()
            win.clockText = Qt.formatTime(now, "HH:mm")
            win.dateText = Qt.formatDate(now, "yyyy-MM-dd")
        }
    }

    function dropIndex(row, localX, draggedSlot) {
        var count = 0
        for (var i = 0; i < row.children.length; ++i) {
            var c = row.children[i]
            if (c === draggedSlot || c.delegateIndex === undefined)
                continue
            if (c.x + c.width / 2 < localX)
                count++
        }
        return count
    }

    Rectangle {
        anchors.fill: parent
        topLeftRadius: Expressive.shapeLg
        topRightRadius: Expressive.shapeLg
        bottomLeftRadius: 0
        bottomRightRadius: 0
        color: Expressive.glassRegularBg

        // Click on empty taskbar space dismisses open popups.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
            onClicked: {
                App.closeFlyout()
                App.hideContextMenu()
            }
        }

        // Top hairline highlight (glass edge).
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            height: 1
            color: Expressive.glassHairline
            opacity: 0.6
        }

        // Start button: Tender "T" + bamboo-copter glyph, expressive hover pill.
        Item {
            id: startButton
            width: 44
            height: parent.height
            anchors.left: parent.left
            anchors.top: parent.top
            Accessible.role: Accessible.Button
            Accessible.name: "开始"
            Accessible.description: "打开开始屏幕 (Win)"

            Rectangle {
                anchors.centerIn: parent
                width: 36
                height: 36
                radius: Expressive.shapeFull
                color: startMouse.containsMouse
                    ? Expressive.withAlpha(Expressive.content, 0.10)
                    : "transparent"

                Behavior on color {
                    ColorAnimation {
                        duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                    }
                }
            }

            TenderGlyph {
                kind: "win"
                width: 24
                height: 24
                anchors.centerIn: parent
                color: Expressive.content
                hovered: startMouse.containsMouse
                pressed: startMouse.pressed
                active: App.startVisible
            }

            MouseArea {
                id: startMouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onEntered: win.showStatusTip("start", startButton)
                onExited: {
                    if (win.statusTipKind === "start")
                        win.hideTip()
                }
                onPressed: win.hideTip()
                onClicked: (event) => {
                    if (event.button === Qt.RightButton) {
                        var gp = mapToGlobal(event.x, event.y)
                        App.showContextMenu("start", "", Math.round(gp.x), Math.round(gp.y))
                    } else {
                        App.toggleStart()
                    }
                }
            }
        }

        Item {
            id: contentViewport
            anchors.left: startButton.right
            anchors.right: tray.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            clip: true

            // Dropping a file/folder anywhere on the taskbar (pinned area or
            // blank space) pins it; window-button DropAreas sit above this and
            // keep their activate-window behavior.
            DropArea {
                id: pinDrop
                anchors.fill: parent
                z: 0
                onDropped: (drop) => {
                    var paths = []
                    if (drop.source && drop.source.dragPaths
                            && drop.source.dragPaths.length > 0) {
                        for (var i = 0; i < drop.source.dragPaths.length; ++i)
                            paths.push(String(drop.source.dragPaths[i]))
                    } else if (drop.hasUrls) {
                        for (var j = 0; j < drop.urls.length; ++j) {
                            var u = drop.urls[j]
                            paths.push(String(u && u.toString ? u.toString() : u))
                        }
                    }
                    if (paths.length > 0) {
                        App.pinDroppedPathsToTaskbar(paths)
                        drop.accept(Qt.IgnoreAction)
                        win.hideTip()
                    }
                }
            }

            Rectangle {
                z: 1
                visible: pinDrop.containsDrag
                anchors.fill: parent
                color: Expressive.withAlpha(App.accentColor, 0.14)
                border.width: 1.5
                border.color: Expressive.withAlpha(App.accentColor, 0.75)
                radius: Expressive.shapeSm

                Rectangle {
                    anchors.centerIn: parent
                    width: pinDropHint.implicitWidth + 20
                    height: 26
                    radius: Expressive.shapeFull
                    color: Expressive.surfaceContainerHigh
                    border.width: 1
                    border.color: Expressive.withAlpha(Expressive.content, 0.14)
                    Text {
                        id: pinDropHint
                        anchors.centerIn: parent
                        text: "松开以固定到任务栏"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                        font.weight: Expressive.type.labelMedium.weight
                    }
                }
            }

            MouseArea {
                id: contentWheelArea
                anchors.fill: parent
                acceptedButtons: Qt.NoButton
                hoverEnabled: true
                onWheel: (wheel) => {
                    if (!win.canScroll) {
                        wheel.accepted = false
                        return
                    }
                    var delta = wheel.angleDelta.x !== 0 ? wheel.angleDelta.x : wheel.angleDelta.y
                    win.scrollBy(-delta * 0.6)
                    wheel.accepted = true
                }
            }

            Row {
                id: contentRow
                x: -win.scrollX
                height: parent.height
                spacing: 2

        // Pinned apps (drag to reorder; siblings slide aside magnet-style).
        Row {
            id: pinnedRow
            visible: win.pinCount > 0
            height: contentRow.height
            spacing: 2
            property int dragIndex: -1
            property int targetIndex: -1
            property bool shiftAnim: false
            property real pointerX: 0
            property real dragOffset: 0
            property real pressX: 0
            readonly property real pitch: win.pinSlotWidth + 2

            Repeater {
                model: App.pinnedApps
                delegate: Item {
                    id: pinSlot
                    property int delegateIndex: index
                    property bool isDragging: pinnedRow.dragIndex === index
                    readonly property real shift: {
                        var D = pinnedRow.dragIndex
                        var H = pinnedRow.targetIndex
                        if (D < 0 || H < 0 || index === D)
                            return 0
                        var w = pinnedRow.pitch
                        if (D < H && index > D && index <= H)
                            return -w
                        if (D > H && index >= H && index < D)
                            return w
                        return 0
                    }
                    width: win.pinSlotWidth
                    height: pinnedRow.height
                    z: isDragging ? 20 : 0

                    Item {
                        id: pinChip
                        width: pinSlot.width
                        height: pinSlot.height
                        x: pinSlot.isDragging
                            ? (pinnedRow.pointerX - pinnedRow.dragOffset - pinSlot.x)
                            : pinSlot.shift

                        Behavior on x {
                            enabled: !pinSlot.isDragging && pinnedRow.shiftAnim
                            NumberAnimation {
                                duration: App.reducedMotion ? 1 : 180
                                easing.type: Easing.OutBack
                                easing.overshoot: 1.04
                            }
                        }

                        Rectangle {
                            anchors.centerIn: parent
                            width: Math.min(34, win.pinSlotWidth - 2)
                            height: 34
                            radius: Expressive.shapeSm
                            color: pinMouse.containsMouse
                                ? Expressive.withAlpha(Expressive.content, 0.12)
                                : "transparent"

                            Behavior on color {
                                ColorAnimation {
                                    duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                                }
                            }
                        }

                        Image {
                            anchors.centerIn: parent
                            width: win.pinSlotWidth < 32 ? 18 : 22
                            height: width
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            source: modelData.iconKey.length > 0 ? "image://icon/" + modelData.iconKey : ""
                        }

                        Text {
                            visible: modelData.iconKey.length === 0
                            anchors.centerIn: parent
                            text: modelData.name.substring(0, 1)
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                        }
                    }

                    MouseArea {
                        id: pinMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        property bool didDrag: false

                        onPressed: (ev) => {
                            var p = mapToItem(pinnedRow, ev.x, ev.y)
                            pinnedRow.targetIndex = index
                            pinnedRow.pointerX = p.x
                            pinnedRow.pressX = p.x
                            pinnedRow.dragOffset = p.x - pinSlot.x
                            didDrag = false
                            pinnedRow.shiftAnim = true
                            pinnedRow.dragIndex = index
                        }
                        onPositionChanged: (ev) => {
                            if (pinnedRow.dragIndex !== index)
                                return
                            var p = mapToItem(pinnedRow, ev.x, ev.y)
                            pinnedRow.pointerX = p.x
                            var center = p.x - pinnedRow.dragOffset + pinSlot.width / 2
                            var maxIdx = Math.max(0, App.pinnedApps.length - 1)
                            pinnedRow.targetIndex = Math.max(0, Math.min(maxIdx,
                                Math.round((center - win.pinSlotWidth / 2) / pinnedRow.pitch)))
                            if (Math.abs(p.x - pinnedRow.pressX) > 4)
                                didDrag = true
                        }
                        onReleased: (ev) => {
                            if (pinnedRow.dragIndex === index) {
                                var from = index
                                var to = pinnedRow.targetIndex
                                var dragged = didDrag
                                pinnedRow.shiftAnim = false
                                pinnedRow.dragIndex = -1
                                pinnedRow.targetIndex = -1
                                didDrag = false
                                if (dragged) {
                                    if (from !== to)
                                        App.movePinnedApp(modelData.appId, to)
                                    return
                                }
                            }
                            if (ev.button === Qt.RightButton) {
                                var gp = mapToGlobal(ev.x, ev.y)
                                App.showContextMenu("pinned", modelData.appId, Math.round(gp.x), Math.round(gp.y))
                            } else {
                                App.launchApp(modelData.appId)
                            }
                        }
                        onCanceled: {
                            pinnedRow.shiftAnim = false
                            pinnedRow.dragIndex = -1
                            pinnedRow.targetIndex = -1
                            didDrag = false
                        }
                        onWheel: (wheel) => {
                            if (!win.canScroll)
                                return
                            var delta = wheel.angleDelta.x !== 0 ? wheel.angleDelta.x : wheel.angleDelta.y
                            win.scrollBy(-delta * 0.6)
                            wheel.accepted = true
                        }
                    }

                    // File drops over the pinned area are handled by the
                    // taskbar-wide pinDrop DropArea (drop = pin to taskbar).
                }
            }
        }

        Item {
            id: pinDivider
            visible: win.pinCount > 0 && win.winCount > 0
            width: 1
            height: contentRow.height
            Rectangle {
                width: 1
                height: 20
                y: (parent.height - height) / 2
                color: Expressive.withAlpha(Expressive.content, 0.15)
            }
        }

        // Window buttons + tray.
        Item {
            id: windowButtons
            visible: win.winCount > 0
            height: contentRow.height
            width: windowList.contentWidth
            property int dragIndex: -1
            property int targetIndex: -1
            property bool shiftAnim: false
            property real pointerX: 0
            property real dragOffset: 0
            property real pressX: 0
            property real dragWidth: 0

            ListView {
                id: windowList
                anchors.left: parent.left
                anchors.top: parent.top
                width: Math.max(win.width, contentWidth)
                height: parent.height
                orientation: ListView.Horizontal
                spacing: 2
                clip: false
                interactive: false
                boundsBehavior: Flickable.StopAtBounds
                contentX: 0
                model: windowModel
                move: Transition {}
                moveDisplaced: Transition {}
                displaced: Transition {
                    NumberAnimation {
                        property: "x"
                        duration: App.reducedMotion ? 1 : 220
                        easing.type: Easing.OutCubic
                    }
                }
                delegate: Item {
                    id: winSlot
                    property int delegateIndex: index
                    property bool isDragging: windowButtons.dragIndex === index
                    readonly property string attentionState: model.attention || ""
                    property bool flashLit: false
                    readonly property real preferredWidth: Math.min(200, Math.max(96, titleText.implicitWidth + 48))
                    readonly property bool iconOnly: width < 76
                    readonly property real shift: {
                        var D = windowButtons.dragIndex
                        var H = windowButtons.targetIndex
                        if (D < 0 || H < 0 || index === D)
                            return 0
                        var w = windowButtons.dragWidth + 2
                        if (D < H && index > D && index <= H)
                            return -w
                        if (D > H && index >= H && index < D)
                            return w
                        return 0
                    }
                    width: Math.max(40, Math.min(win.windowShare, preferredWidth))
                    height: windowButtons.height
                    z: isDragging ? 20 : 0

                    Timer {
                        interval: 530
                        repeat: true
                        running: winSlot.attentionState === "flashing" && !App.reducedMotion
                        onRunningChanged: winSlot.flashLit = running
                        onTriggered: winSlot.flashLit = !winSlot.flashLit
                    }

                    Item {
                        id: winChip
                        width: winSlot.width
                        height: winSlot.height
                        x: winSlot.isDragging
                            ? (windowButtons.pointerX - windowButtons.dragOffset - winSlot.x)
                            : winSlot.shift

                        Behavior on x {
                            enabled: !winSlot.isDragging && windowButtons.shiftAnim
                            NumberAnimation {
                                duration: App.reducedMotion ? 1 : 180
                                easing.type: Easing.OutBack
                                easing.overshoot: 1.04
                            }
                        }

                        Rectangle {
                            anchors.fill: parent
                            anchors.leftMargin: 1
                            anchors.rightMargin: 1
                            anchors.topMargin: 3
                            anchors.bottomMargin: 3
                            radius: Expressive.shapeSm
                            color: model.active
                                ? Expressive.withAlpha(Expressive.content, 0.12)
                                : (winMouse.containsMouse
                                   ? Expressive.withAlpha(Expressive.content, 0.07)
                                   : "transparent")

                            Behavior on color {
                                ColorAnimation {
                                    duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                                }
                            }
                        }

                        // Taskbar attention highlight (FlashWindowEx): alternates while
                        // flashing, then stays lit until the window is activated.
                        Rectangle {
                            visible: winSlot.attentionState.length > 0
                            anchors.fill: parent
                            anchors.leftMargin: 1
                            anchors.rightMargin: 1
                            anchors.topMargin: 3
                            anchors.bottomMargin: 3
                            radius: Expressive.shapeSm
                            color: App.accentColor
                            opacity: winSlot.attentionState === "highlighted"
                                ? 0.42
                                : (App.reducedMotion ? 0.42 : (winSlot.flashLit ? 0.55 : 0.05))
                        }

                        Rectangle {
                            visible: model.active
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 2
                            width: 24
                            height: 3
                            radius: Expressive.shapeFull
                            color: App.accentColor
                        }

                        FileGlyph {
                            id: iconGlyph
                            visible: model.iconKey.indexOf("glyph:") === 0
                            x: winSlot.iconOnly ? Math.round((parent.width - width) / 2) : 10
                            anchors.verticalCenter: parent.verticalCenter
                            width: 16
                            height: 16
                            kind: model.iconKey.indexOf("glyph:") === 0
                                ? model.iconKey.substring(6) : "tender"
                        }

                        Image {
                            id: iconImage
                            visible: model.iconKey.length > 0 && model.iconKey.indexOf("glyph:") !== 0
                            x: winSlot.iconOnly ? Math.round((parent.width - width) / 2) : 10
                            anchors.verticalCenter: parent.verticalCenter
                            width: 16
                            height: 16
                            fillMode: Image.PreserveAspectFit
                            source: visible ? "image://icon/" + model.iconKey : ""
                        }

                        Text {
                            visible: model.iconKey.length === 0
                            x: winSlot.iconOnly ? Math.round((parent.width - width) / 2) : 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: model.title.substring(0, 1)
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                        }

                        Text {
                            id: titleText
                            visible: !winSlot.iconOnly
                            anchors.left: iconImage.right
                            anchors.leftMargin: 8
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: model.title
                            elide: Text.ElideRight
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                            font.weight: Expressive.type.labelLarge.weight
                        }
                    }

                    MouseArea {
                        id: winMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        property bool didDrag: false

                        onEntered: {
                            if (windowButtons.dragIndex < 0 && pinnedRow.dragIndex < 0) {
                                win.tipSlotIndex = index
                                win.showTip(model.title, winSlot)
                            }
                        }
                        onExited: {
                            if (win.tipSlotIndex === index)
                                win.hideTip()
                        }
                        onPressed: (ev) => {
                            win.hideTip()
                            App.setTaskbarDrag(true)
                            var p = mapToItem(windowButtons, ev.x, ev.y)
                            windowButtons.targetIndex = index
                            windowButtons.pointerX = p.x
                            windowButtons.pressX = p.x
                            windowButtons.dragOffset = p.x - winSlot.x
                            windowButtons.dragWidth = winSlot.width
                            didDrag = false
                            windowButtons.shiftAnim = true
                            windowButtons.dragIndex = index
                        }
                        onPositionChanged: (ev) => {
                            if (windowButtons.dragIndex < 0
                                    && win.tipSlotIndex === index
                                    && (win.tipVisible || tipTimer.running)) {
                                win.updateTipAnchor(winSlot)
                            }
                            if (windowButtons.dragIndex !== index)
                                return
                            var p = mapToItem(windowButtons, ev.x, ev.y)
                            windowButtons.pointerX = p.x
                            var center = p.x - windowButtons.dragOffset + winSlot.width / 2
                            var count = 0
                            for (var i = 0; i < windowList.contentItem.children.length; ++i) {
                                var c = windowList.contentItem.children[i]
                                if (c === winSlot || c.delegateIndex === undefined)
                                    continue
                                if (c.x + c.width / 2 < center)
                                    count++
                            }
                            windowButtons.targetIndex = count
                            if (Math.abs(p.x - windowButtons.pressX) > 4)
                                didDrag = true
                        }
                        onReleased: (ev) => {
                            if (windowButtons.dragIndex === index) {
                                var from = index
                                var to = windowButtons.targetIndex
                                var dragged = didDrag
                                windowButtons.shiftAnim = false
                                windowButtons.dragIndex = -1
                                windowButtons.targetIndex = -1
                                didDrag = false
                                App.setTaskbarDrag(false)
                                if (dragged) {
                                    if (from !== to)
                                        App.moveTaskbarWindow(model.hwnd, to)
                                    return
                                }
                            } else {
                                App.setTaskbarDrag(false)
                            }
                            if (ev.button === Qt.RightButton) {
                                var gp = mapToGlobal(ev.x, ev.y)
                                App.showContextMenu("window", model.hwnd, Math.round(gp.x), Math.round(gp.y))
                            } else {
                                App.taskbarWindowClicked(model.hwnd)
                            }
                        }
                        onCanceled: {
                            App.setTaskbarDrag(false)
                            windowButtons.shiftAnim = false
                            windowButtons.dragIndex = -1
                            windowButtons.targetIndex = -1
                            didDrag = false
                        }
                        onWheel: (wheel) => {
                            var ctrl = (wheel.modifiers & Qt.ControlModifier) !== 0
                            if (win.canScroll && !ctrl) {
                                var delta = wheel.angleDelta.x !== 0 ? wheel.angleDelta.x : wheel.angleDelta.y
                                win.scrollBy(-delta * 0.6)
                            } else {
                                App.cycleTaskbarWindow(wheel.angleDelta.y < 0 ? 1 : -1)
                            }
                            wheel.accepted = true
                        }
                    }

                    // Dragging files over a taskbar window button brings that
                    // window to the front so the drag can be dropped into it.
                    DropArea {
                        anchors.fill: parent
                        onEntered: (drag) => {
                            if (drag.hasUrls)
                                App.activateTaskbarWindow(model.hwnd)
                        }
                        onDropped: (drop) => {
                            if (drop.hasUrls) {
                                App.activateTaskbarWindow(model.hwnd)
                                drop.accept(Qt.IgnoreAction)
                            }
                        }
                    }
                }
            }
        }
            }

            // Subtle edge scroll affordances, only while content overflows.
            Item {
                id: scrollLeftButton
                visible: win.canScroll && win.scrollX > 0.5
                x: 0
                width: 22
                height: parent.height
                z: 40

                Rectangle {
                    anchors.centerIn: parent
                    width: 20
                    height: 28
                    radius: 10
                    color: Expressive.withAlpha(Expressive.content,
                        leftScrollMouse.containsMouse ? 0.18 : 0.08)

                    Text {
                        anchors.centerIn: parent
                        text: "\uE76B"
                        color: Expressive.content
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 10
                    }
                }

                MouseArea {
                    id: leftScrollMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: win.scrollBy(-Math.max(120, contentViewport.width * 0.5))
                }
            }

            Item {
                id: scrollRightButton
                visible: win.canScroll && win.scrollX < win.maxScroll - 0.5
                x: parent.width - width
                width: 22
                height: parent.height
                z: 40

                Rectangle {
                    anchors.centerIn: parent
                    width: 20
                    height: 28
                    radius: 10
                    color: Expressive.withAlpha(Expressive.content,
                        rightScrollMouse.containsMouse ? 0.18 : 0.08)

                    Text {
                        anchors.centerIn: parent
                        text: "\uE76C"
                        color: Expressive.content
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 10
                    }
                }

                MouseArea {
                    id: rightScrollMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: win.scrollBy(Math.max(120, contentViewport.width * 0.5))
                }
            }
        }

        // System tray: Wi-Fi / Bluetooth / battery / clock.
        Row {
            id: tray
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Item {
                width: 30
                height: 40

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 4
                    radius: Expressive.shapeFull
                    color: chevronMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.12)
                        : "transparent"
                }

                Text {
                    anchors.centerIn: parent
                    text: "\uE70D"
                    color: Expressive.content
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 12
                }

                MouseArea {
                    id: chevronMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: App.toggleTrayOverflow()
                }
            }

            // Connectivity / volume / brightness / battery: drag to reorder,
            // siblings slide aside magnet-style (same feel as taskbar buttons).
            Row {
                id: statusRow
                height: 40
                spacing: 2
                property int dragIndex: -1
                property int targetIndex: -1
                property bool shiftAnim: false
                property real pointerX: 0
                property real dragOffset: 0
                property real pressX: 0
                property var slotWidths: []
                property int widthsRev: 0

                function setSlotWidth(i, w) {
                    if (slotWidths[i] === w)
                        return
                    slotWidths[i] = w
                    widthsRev++
                }
                function targetAt(dragLeft) {
                    var D = dragIndex
                    if (D < 0)
                        return 0
                    var n = slotWidths.length
                    var best = 0
                    var bestDist = 1e9
                    var x = 0
                    var t = 0
                    for (var i = 0; i < n; ++i) {
                        if (i === D)
                            continue
                        var d = Math.abs(x - dragLeft)
                        if (d < bestDist) {
                            bestDist = d
                            best = t
                        }
                        x += (slotWidths[i] || 0) + spacing
                        t++
                    }
                    if (Math.abs(x - dragLeft) < bestDist)
                        best = t
                    return best
                }
                function shiftFor(index) {
                    widthsRev
                    var D = dragIndex
                    var H = targetIndex
                    if (D < 0 || H < 0 || index === D)
                        return 0
                    var step = (slotWidths[D] || 0) + spacing
                    if (D < H && index > D && index <= H)
                        return -step
                    if (D > H && index >= H && index < D)
                        return step
                    return 0
                }
                function activate(kind, gx, gy) {
                    if (kind === "connectivity")
                        App.toggleConnectivity(Math.round(gx), Math.round(gy))
                    else if (kind === "volume")
                        App.toggleFlyout("volume")
                    else if (kind === "brightness")
                        App.toggleFlyout("brightness")
                    else if (kind === "battery")
                        App.toggleFlyout("battery")
                }
                onVisibleChanged: {
                    if (!visible) {
                        dragIndex = -1
                        targetIndex = -1
                        shiftAnim = false
                    }
                }

                Repeater {
                    model: App.trayOrder
                    delegate: Item {
                        id: chipSlot
                        property string kind: modelData
                        property bool isDragging: statusRow.dragIndex === index
                        readonly property real shift: {
                            statusRow.widthsRev
                            return statusRow.shiftFor(index)
                        }
                        width: kind === "battery" ? (batteryRow.implicitWidth + 10) : 34
                        height: statusRow.height
                        z: isDragging ? 20 : 0

                        Component.onCompleted: statusRow.setSlotWidth(index, width)
                        onWidthChanged: statusRow.setSlotWidth(index, width)

                        Item {
                            id: chip
                            width: chipSlot.width
                            height: chipSlot.height
                            x: chipSlot.isDragging
                                ? (statusRow.pointerX - statusRow.dragOffset - chipSlot.x)
                                : chipSlot.shift

                            Behavior on x {
                                enabled: !chipSlot.isDragging && statusRow.shiftAnim
                                NumberAnimation {
                                    duration: App.reducedMotion ? 1 : 180
                                    easing.type: Easing.OutBack
                                    easing.overshoot: 1.04
                                }
                            }

                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: 3
                                radius: Expressive.shapeFull
                                color: (chipMouse.containsMouse || chipSlot.isDragging)
                                    ? Expressive.withAlpha(Expressive.content, 0.12)
                                    : "transparent"

                                Behavior on color {
                                    ColorAnimation {
                                        duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                                    }
                                }
                            }

                            TenderGlyph {
                                visible: chipSlot.kind === "connectivity"
                                anchors.centerIn: parent
                                width: 24
                                height: 24
                                kind: "wifi"
                                hovered: chipMouse.containsMouse && !chipSlot.isDragging
                                dragging: chipSlot.isDragging
                                color: Expressive.content
                                accentColor: App.accentColor
                                wifiConnected: Status.wifiSsid.length > 0
                                wifiEnabled: Status.wifiEnabled
                                internetConnected: Status.internetConnected
                                networkConnected: Status.networkConnected
                                hotspot: Status.hotspotEnabled
                                bluetooth: Status.bluetoothEnabled
                                busy: Status.wifiBusy
                            }

                            TenderGlyph {
                                visible: chipSlot.kind === "volume"
                                anchors.centerIn: parent
                                width: 24
                                height: 24
                                kind: "volume"
                                hovered: chipMouse.containsMouse && !chipSlot.isDragging
                                dragging: chipSlot.isDragging
                                color: Expressive.content
                                available: Status.volumeAvailable
                                level: Status.volume
                                muted: Status.volumeMuted
                            }

                            TenderGlyph {
                                visible: chipSlot.kind === "brightness"
                                anchors.centerIn: parent
                                width: 24
                                height: 24
                                kind: "brightness"
                                hovered: chipMouse.containsMouse && !chipSlot.isDragging
                                dragging: chipSlot.isDragging
                                color: Expressive.content
                                available: Status.brightnessSupported
                                level: Status.brightnessSupported ? Status.brightness : 0
                            }

                            Row {
                                id: batteryRow
                                visible: chipSlot.kind === "battery"
                                anchors.centerIn: parent
                                spacing: 4

                                TenderGlyph {
                                    width: 24
                                    height: 24
                                    anchors.verticalCenter: parent.verticalCenter
                                    kind: "battery"
                                    hovered: chipMouse.containsMouse && !chipSlot.isDragging
                                    dragging: chipSlot.isDragging
                                    color: Expressive.content
                                    available: Status.batteryPercent >= 0 && Status.batteryPresent
                                    level: Status.batteryPercent
                                    charging: Status.batteryCharging || Status.batteryAcConnected
                                }

                                TenderGlyph {
                                    visible: Status.batteryCharging || Status.batteryAcConnected
                                    width: 16
                                    height: 22
                                    anchors.verticalCenter: parent.verticalCenter
                                    kind: "charging"
                                    hovered: chipMouse.containsMouse && !chipSlot.isDragging
                                    color: Expressive.content
                                    accentColor: App.accentColor
                                }

                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: Status.batteryPercent >= 0 ? Status.batteryPercent + "%" : "—"
                                    color: Expressive.content
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: 11
                                    font.weight: 500
                                }
                            }
                        }

                        MouseArea {
                            id: chipMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            property bool didDrag: false

                            onEntered: win.showStatusTip(chipSlot.kind, chipSlot)
                            onExited: {
                                if (win.statusTipKind === chipSlot.kind)
                                    win.hideTip()
                            }

                            onPressed: (ev) => {
                                win.hideTip()
                                if (ev.button !== Qt.LeftButton)
                                    return
                                var p = mapToItem(statusRow, ev.x, ev.y)
                                statusRow.targetIndex = index
                                statusRow.pointerX = p.x
                                statusRow.pressX = p.x
                                statusRow.dragOffset = p.x - chipSlot.x
                                didDrag = false
                                statusRow.shiftAnim = true
                                statusRow.dragIndex = index
                            }
                            onPositionChanged: (ev) => {
                                if (statusRow.dragIndex !== index)
                                    return
                                var p = mapToItem(statusRow, ev.x, ev.y)
                                statusRow.pointerX = p.x
                                var dragLeft = p.x - statusRow.dragOffset
                                statusRow.targetIndex = statusRow.targetAt(dragLeft)
                                if (Math.abs(p.x - statusRow.pressX) > 4)
                                    didDrag = true
                            }
                            onReleased: (ev) => {
                                if (statusRow.dragIndex === index) {
                                    var to = statusRow.targetIndex
                                    var dragged = didDrag
                                    statusRow.shiftAnim = false
                                    statusRow.dragIndex = -1
                                    statusRow.targetIndex = -1
                                    didDrag = false
                                    if (dragged) {
                                        if (to !== index)
                                            App.moveTrayItem(chipSlot.kind, to)
                                        return
                                    }
                                }
                                var gp = mapToGlobal(ev.x, ev.y)
                                if (ev.button === Qt.RightButton) {
                                    App.showContextMenu(chipSlot.kind, "", Math.round(gp.x), Math.round(gp.y))
                                } else {
                                    statusRow.activate(chipSlot.kind, gp.x, gp.y)
                                }
                            }
                            onCanceled: {
                                statusRow.shiftAnim = false
                                statusRow.dragIndex = -1
                                statusRow.targetIndex = -1
                                didDrag = false
                            }
                            onWheel: (wheel) => {
                                if (statusRow.dragIndex >= 0)
                                    return
                                if (chipSlot.kind === "volume") {
                                    Status.stepVolume(wheel.angleDelta.y > 0 ? 2 : -2)
                                    App.showQuickFlyout("volume")
                                } else if (chipSlot.kind === "brightness") {
                                    Status.stepBrightness(wheel.angleDelta.y > 0 ? 5 : -5)
                                    App.showQuickFlyout("brightness")
                                }
                            }
                        }
                    }
                }
            }

            Item {
                id: clockItem
                width: clockRow.implicitWidth + 16
                height: 40

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 3
                    radius: Expressive.shapeFull
                    color: clockMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.12)
                        : "transparent"
                }

                Row {
                    id: clockRow
                    anchors.centerIn: parent
                    spacing: 6

                    Rectangle {
                        visible: win.todayStates.length > 0
                        anchors.verticalCenter: parent.verticalCenter
                        width: 7
                        height: 7
                        radius: Expressive.shapeFull
                        color: win.todayStates.length > 0
                            ? (win.todayStates[0].colorHex || App.accentColor)
                            : "transparent"
                    }

                    Column {
                        id: clockColumn
                        width: Math.max(clockTimeLabel.implicitWidth, clockDateLabel.implicitWidth)
                        spacing: -1

                        Text {
                            id: clockTimeLabel
                            width: parent.width
                            horizontalAlignment: Text.AlignRight
                            text: win.clockText
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                            font.weight: Expressive.type.labelLarge.weight
                        }

                        Text {
                            id: clockDateLabel
                            width: parent.width
                            horizontalAlignment: Text.AlignRight
                            text: win.dateText
                            color: Expressive.content
                            opacity: 0.78
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                            font.weight: Expressive.type.labelMedium.weight
                        }
                    }
                }

                MouseArea {
                    id: clockMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: App.toggleFlyout("calendar")
                }
            }
        }
    }

    // Full window title shown above the taskbar on hover.
    Window {
        id: tipWindow
        objectName: "taskbarTipWindow"
        flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
               | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
        color: "transparent"
        visible: false
        x: -10000
        y: -10000
        width: 48
        height: 32

        TextMetrics {
            id: tipMetrics
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
            font.weight: Expressive.type.bodyMedium.weight
            text: win.displayTipText
        }

        Rectangle {
            id: tipBox
            anchors.fill: parent
            radius: win.tipMode === "status" ? Expressive.shapeFull : Expressive.shapeSm
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.content, 0.14)

            Text {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                verticalAlignment: Text.AlignVCenter
                text: win.displayTipText
                elide: Text.ElideRight
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
                font.weight: Expressive.type.bodyMedium.weight
            }
        }
    }
}
