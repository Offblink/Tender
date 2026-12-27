import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "startWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden

    readonly property int marginPx: 48
    readonly property int gap: Expressive.grid.gutter
    readonly property int tileSize: Expressive.grid.tile
    readonly property color startBg: Expressive.withAlpha(Expressive.surface, 0.84)
    readonly property color foregroundColor: Expressive.contrastColor(Expressive.surface)
    readonly property var bellEase: [0.65, 0.0, 0.35, 1.0]

    function formatAwayTime(iso) {
        if (!iso || String(iso).length === 0)
            return ""
        var d = new Date(iso)
        if (isNaN(d.getTime()))
            return String(iso)
        var now = new Date()
        var hh = d.getHours() < 10 ? "0" + d.getHours() : "" + d.getHours()
        var mm = d.getMinutes() < 10 ? "0" + d.getMinutes() : "" + d.getMinutes()
        if (d.getFullYear() === now.getFullYear() && d.getMonth() === now.getMonth()
                && d.getDate() === now.getDate())
            return hh + ":" + mm
        var mo = d.getMonth() + 1 < 10 ? "0" + (d.getMonth() + 1) : "" + (d.getMonth() + 1)
        var dd = d.getDate() < 10 ? "0" + d.getDate() : "" + d.getDate()
        return mo + "-" + dd + " " + hh + ":" + mm
    }

    function awayStatusText() {
        if (Away.error.length > 0 && !Away.busy)
            return Away.error
        if (!Away.apiConfigured)
            return "未配置 API · 去设置"
        if ((Away.trustedPeers || []).length === 0)
            return "需要先配对信任设备"
        if (Away.busy || Away.activePeer.length > 0)
            return "处理中 · " + (Away.activePeer.length > 0 ? Away.activePeer : "请求中")
        if (!Away.enabled)
            return "已关闭 · 点击查看对话"
        if (Away.listening)
            return (Away.hotspotActive && Away.hotspotSsid.length > 0)
                    ? "已开启 · 热点 " + Away.hotspotSsid
                    : "已开启 · 等待已信任设备"
        return Away.statusText.length > 0 ? Away.statusText : "已开启"
    }

    function requestAwayToggle(enable) {
        if (!enable) {
            Away.enabled = false
            return
        }
        if (!Away.apiConfigured) {
            App.openPage("settings")
            return
        }
        if ((Away.trustedPeers || []).length === 0) {
            App.openPage("nearby")
            return
        }
        awayEnableDialog.show("开启离开一下？",
            "开启后，已信任设备可以通过模型请求读取、写入、移动、复制和删除本机文件。默认删除进回收站、覆盖/追加/永久删除前先写前备份，所有操作记录到审计。可随时在卡片或「离开一下」页面中关闭。",
            "开启", "取消")
    }

    // Entrance choreography: the sheet springs up from the taskbar start
    // button (bottom-left), then cards / app grid / chrome fade+lift in a
    // short cascade. The window itself stays opaque from the first frame so
    // the native desktop never flashes through; only the sheet scales/fades.
    // Reduced motion snaps every property to its final value.
    property real shellOpacity: 1
    property real shellScale: 0.9
    property real cardsReveal: 0
    property real gridReveal: 0
    property real chromeReveal: 0

    function stopOpenAnimations() {
        openScale.stop()
        openCards.stop()
        openGrid.stop()
        openChrome.stop()
        closeGroup.stop()
    }

    function resetOpenState() {
        win.shellOpacity = 1
        win.shellScale = 0.9
        win.cardsReveal = 0
        win.gridReveal = 0
        win.chromeReveal = 0
    }

    function playOpen(reset) {
        stopOpenAnimations()
        if (App.reducedMotion) {
            win.shellOpacity = 1
            win.shellScale = 1
            win.cardsReveal = 1
            win.gridReveal = 1
            win.chromeReveal = 1
            return
        }
        if (reset !== false)
            resetOpenState()
        openScale.restart()
        openCards.restart()
        openGrid.restart()
        openChrome.restart()
    }

    function playClose() {
        stopOpenAnimations()
        if (App.reducedMotion) {
            win.shellOpacity = 0
            win.shellScale = 0.94
            App.finishHideStart()
            return
        }
        closeGroup.restart()
    }

    NumberAnimation {
        id: openScale
        target: win
        property: "shellScale"
        to: 1
        duration: 260
        easing.type: Easing.OutCubic
    }

    SequentialAnimation {
        id: openCards
        PauseAnimation { duration: 20 }
        NumberAnimation {
            target: win
            property: "cardsReveal"
            to: 1
            duration: 200
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
    }

    SequentialAnimation {
        id: openGrid
        PauseAnimation { duration: 70 }
        NumberAnimation {
            target: win
            property: "gridReveal"
            to: 1
            duration: 220
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
    }

    SequentialAnimation {
        id: openChrome
        PauseAnimation { duration: 90 }
        NumberAnimation {
            target: win
            property: "chromeReveal"
            to: 1
            duration: 180
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
    }

    ParallelAnimation {
        id: closeGroup
        NumberAnimation {
            target: win
            property: "shellOpacity"
            to: 0
            duration: 140
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            target: win
            property: "shellScale"
            to: 0.94
            duration: 150
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        onFinished: if (App.startClosing)
            App.finishHideStart()
    }

    property string query: ""
    property int webQueryTick: 0
    onQueryChanged: webQueryTick++
    property string selectedAppId: ""
    property bool powerMenuOpen: false
    property string powerActionName: ""
    property var appsModel: App.apps
    property var groups: groupApps(appsModel, App.startPinnedApps, App.startAppOrder)
    property var flatApps: flattenApps(appsModel, App.startPinnedApps)
    property int cols: Math.max(1, Math.floor((flick.width + gap) / (tileSize + gap)))
    property string clockText: Qt.formatTime(new Date(), "HH:mm")
    property string dateText: Qt.formatDate(new Date(), "dddd yyyy-MM-dd")
    property date currentDate: new Date()
    property bool routineEditorOpen: false
    property bool routineEditorClosing: false
    property bool routineConfirmDelete: false
    property string routineEditId: ""
    property string routineFormTitle: ""
    property int routineFormHour: 9
    property int routineFormMinute: 0
    property string routineFormRepeat: "once"
    property string routineFormType: "timed"
    property string routineFormDate: ""
    property var routineFormDays: [1, 2, 3, 4, 5]
    property bool routineFormSkipNext: false
    property string routineFormError: ""
    property bool routineDatePickerOpen: false
    property int routineCalYear: new Date().getFullYear()
    property int routineCalMonth: new Date().getMonth()

    readonly property var monthStateStats: computeMonthStateStats(
        win.currentDate, App.stateEntries, App.statePresets)

    function statePad2(n) {
        return n < 10 ? "0" + n : "" + n
    }

    function stateDateKey(d) {
        return d.getFullYear() + "-" + statePad2(d.getMonth() + 1) + "-" + statePad2(d.getDate())
    }

    function computeMonthStateStats(nowDate, list, presets) {
        var prefix = nowDate.getFullYear() + "-" + statePad2(nowDate.getMonth() + 1)
        var counts = {}
        var hexByName = {}
        var labelByName = {}
        var days = {}
        var totalCount = 0
        var p = presets || []
        for (var i = 0; i < p.length; ++i) {
            counts[p[i].name] = 0
            hexByName[p[i].name] = p[i].color
            labelByName[p[i].name] = p[i].label || p[i].name
        }
        if (list) {
            for (var j = 0; j < list.length; ++j) {
                var e = list[j]
                if (!e || !e.date || String(e.date).indexOf(prefix) !== 0)
                    continue
                var name = e.state || "happy"
                if (counts[name] === undefined) {
                    counts[name] = 0
                    hexByName[name] = e.colorHex || "#FFB900"
                    labelByName[name] = e.stateLabel || name
                }
                counts[name] += 1
                totalCount += 1
                days[e.date] = true
            }
        }
        var segments = []
        for (var key in counts) {
            if (counts[key] > 0) {
                segments.push({
                    name: key,
                    label: labelByName[key] || key,
                    color: hexByName[key] || "#0050EF",
                    count: counts[key],
                    percent: totalCount > 0 ? counts[key] / totalCount : 0
                })
            }
        }
        segments.sort(function(a, b) {
            if (a.count !== b.count)
                return b.count - a.count
            return a.name < b.name ? -1 : 1
        })
        var dayCount = 0
        for (var k in days)
            dayCount++
        return {
            count: totalCount,
            segments: segments,
            top: segments.slice(0, 3),
            activeStates: segments.length,
            activeDays: dayCount
        }
    }

    function routineDone(r) {
        if (!r)
            return false
        if (r.repeat === "once" || r.repeat === "memo")
            return !!r.completed
        return r.lastDoneDate === stateDateKey(win.currentDate)
    }

    function routineBadge(r) {
        if (!r)
            return ""
        if (r.repeat === "memo")
            return "随手备忘"
        var base = r.repeat === "once" && r.date && r.date.length >= 10
            ? "单次 · " + r.date.substring(5)
            : (r.repeatLabel || "")
        return r.skipNext ? base + " · 下次跳过" : base
    }

    function routineMemoCount() {
        var list = App.routines || []
        var n = 0
        for (var i = 0; i < list.length; ++i) {
            if (list[i].repeat === "memo")
                n++
        }
        return n
    }

    readonly property var hourValues: {
        var out = []
        for (var i = 0; i < 24; ++i)
            out.push(statePad2(i))
        return out
    }

    readonly property var minuteValues: {
        var out = []
        for (var i = 0; i < 60; ++i)
            out.push(statePad2(i))
        return out
    }

    component TimeWheel: Item {
        id: wheel
        property var values: []
        property int selectedIndex: 0
        signal selected(int index)

        readonly property int rowH: 32
        readonly property var paddedValues: ["", ""].concat(values, ["", ""])

        width: 92
        height: 160

        Rectangle {
            anchors.centerIn: parent
            width: parent.width - 10
            height: wheel.rowH
            radius: Expressive.shapeMd
            color: Expressive.withAlpha(App.accentColor, 0.16)
            border.width: 1
            border.color: Expressive.withAlpha(App.accentColor, 0.55)
        }

        ListView {
            id: listView
            anchors.fill: parent
            clip: true
            interactive: false
            model: wheel.paddedValues
            snapMode: ListView.SnapOneItem
            highlightRangeMode: ListView.StrictlyEnforceRange
            highlightFollowsCurrentItem: true
            highlightMoveDuration: 0
            preferredHighlightBegin: (wheel.height - wheel.rowH) / 2
            preferredHighlightEnd: (wheel.height + wheel.rowH) / 2
            boundsBehavior: Flickable.StopAtBounds

            delegate: Item {
                id: wheelRow
                readonly property real distance: Math.abs((index - 2) * wheel.rowH - listView.contentY) / wheel.rowH
                width: listView.width
                height: wheel.rowH

                Text {
                    anchors.centerIn: parent
                    text: wheel.values[index - 2] !== undefined ? wheel.values[index - 2] : ""
                    color: wheelRow.distance < 0.5 ? App.accentColor : Expressive.contentLight
                    opacity: Math.max(0.25, 1 - wheelRow.distance * 0.3)
                    font.family: Expressive.fontFamily
                    font.pixelSize: wheelRow.distance < 0.5 ? 22 : 18
                    font.weight: wheelRow.distance < 0.5 ? 600 : 400
                }
            }

            Component.onCompleted: Qt.callLater(function() {
                var idx = Math.max(0, Math.min(wheel.values.length - 1, wheel.selectedIndex))
                listView.currentIndex = idx + 2
                listView.contentY = idx * wheel.rowH
            })
        }

        onSelectedIndexChanged: {
            var idx = Math.max(0, Math.min(values.length - 1, selectedIndex))
            listView.currentIndex = idx + 2
            listView.contentY = idx * rowH
        }

        MouseArea {
            id: wheelMouse
            anchors.fill: parent
            preventStealing: true
            property real pressY: 0
            property real startContentY: 0
            property bool dragging: false

            onPressed: (mouse) => {
                pressY = mouse.y
                startContentY = listView.contentY
                dragging = false
            }
            onPositionChanged: (mouse) => {
                if (!pressed)
                    return
                var dy = mouse.y - pressY
                if (Math.abs(dy) > 3)
                    dragging = true
                if (dragging) {
                    var maxY = Math.max(0, listView.contentHeight - listView.height)
                    listView.contentY = Math.max(0, Math.min(maxY, startContentY - dy))
                }
            }
            onReleased: (mouse) => {
                if (dragging) {
                    var idx = Math.round(listView.contentY / wheel.rowH)
                    idx = Math.max(0, Math.min(wheel.values.length - 1, idx))
                    listView.currentIndex = idx + 2
                    listView.contentY = idx * wheel.rowH
                    if (idx !== wheel.selectedIndex)
                        wheel.selected(idx)
                }
                dragging = false
            }
            onWheel: (wheelEvent) => {
                var step = wheelEvent.angleDelta.y > 0 ? -1 : 1
                var idx = Math.max(0, Math.min(wheel.values.length - 1, wheel.selectedIndex + step))
                if (idx !== wheel.selectedIndex)
                    wheel.selected(idx)
                listView.currentIndex = idx + 2
                listView.contentY = idx * wheel.rowH
                wheelEvent.accepted = true
            }
        }
    }

    function parseDateKey(text) {
        var m = /^(\d{4})-(\d{2})-(\d{2})$/.exec(String(text || ""))
        if (!m)
            return null
        var d = new Date(parseInt(m[1], 10), parseInt(m[2], 10) - 1, parseInt(m[3], 10))
        return isNaN(d.getTime()) ? null : d
    }

    function openRoutineDatePicker() {
        var base = win.parseDateKey(win.routineFormDate)
        var d = base ? base : new Date()
        win.routineCalYear = d.getFullYear()
        win.routineCalMonth = d.getMonth()
        win.routineDatePickerOpen = true
    }

    function autoOnceDate() {
        var now = win.currentDate
        var target = win.routineFormHour * 60 + win.routineFormMinute
        var nowMin = now.getHours() * 60 + now.getMinutes()
        var offset = target > nowMin ? 0 : 1
        return new Date(now.getFullYear(), now.getMonth(), now.getDate() + offset)
    }

    function autoOnceDateText() {
        var now = win.currentDate
        var d = win.autoOnceDate()
        var isToday = d.getFullYear() === now.getFullYear()
            && d.getMonth() === now.getMonth() && d.getDate() === now.getDate()
        return (isToday ? "今天" : "明天") + " · " + win.stateDateKey(d)
    }

    function pickRoutineDate(d) {
        win.routineFormDate = win.stateDateKey(d)
        win.routineDatePickerOpen = false
    }

    function clearRoutineDate() {
        win.routineFormDate = ""
        win.routineDatePickerOpen = false
    }

    function shiftRoutineCalMonth(delta) {
        var d = new Date(win.routineCalYear, win.routineCalMonth + delta, 1)
        win.routineCalYear = d.getFullYear()
        win.routineCalMonth = d.getMonth()
    }

    function openRoutineAdd() {
        var nowD = new Date()
        var h = nowD.getHours() + 1
        if (h > 23)
            h = 23
        win.routineEditId = ""
        win.routineFormTitle = ""
        win.routineFormHour = h
        win.routineFormMinute = 0
        win.routineFormRepeat = "once"
        win.routineFormType = "timed"
        win.routineFormDate = ""
        win.routineFormDays = [1, 2, 3, 4, 5]
        win.routineFormSkipNext = false
        win.routineFormError = ""
        win.routineConfirmDelete = false
        win.routineDatePickerOpen = false
        var today = new Date()
        win.routineCalYear = today.getFullYear()
        win.routineCalMonth = today.getMonth()
        win.playRoutineEditorIn()
        Qt.callLater(function() {
            if (win.routineEditorOpen)
                routineTitleInput.forceActiveFocus()
        })
    }

    function openRoutineEdit(r) {
        win.routineEditId = r.id || ""
        win.routineFormTitle = r.title || ""
        var parts = String(r.time || "09:00").split(":")
        var h = parseInt(parts[0], 10)
        var m = parseInt(parts[1], 10)
        win.routineFormHour = (isNaN(h) || h < 0 || h > 23) ? 9 : h
        win.routineFormMinute = (isNaN(m) || m < 0 || m > 59) ? 0 : m
        win.routineFormType = r.repeat === "memo" ? "memo" : "timed"
        win.routineFormRepeat = r.repeat === "memo" ? "once" : (r.repeat || "once")
        win.routineFormDate = r.date || ""
        win.routineFormDays = r.days ? r.days.slice() : [1, 2, 3, 4, 5]
        win.routineFormSkipNext = !!r.skipNext
        win.routineFormError = ""
        win.routineConfirmDelete = false
        win.routineDatePickerOpen = false
        var baseDate = win.parseDateKey(win.routineFormDate)
        var calBase = baseDate ? baseDate : new Date()
        win.routineCalYear = calBase.getFullYear()
        win.routineCalMonth = calBase.getMonth()
        win.playRoutineEditorIn()
        Qt.callLater(function() {
            if (win.routineEditorOpen)
                routineTitleInput.forceActiveFocus()
        })
    }

    function playRoutineEditorIn() {
        win.routineEditorClosing = false
        win.routineEditorOpen = true
        if (App.reducedMotion) {
            routineEditor.opacity = 1
            routineEditorCard.scale = 1
            routineEditorCardTranslate.y = 0
            return
        }
        routineEditorExitAnim.stop()
        routineEditor.opacity = 0
        routineEditorCard.scale = 0.94
        routineEditorCardTranslate.y = 10
        routineEditorEnterAnim.restart()
    }

    function closeRoutineEditor() {
        if (!win.routineEditorOpen || win.routineEditorClosing)
            return
        win.routineConfirmDelete = false
        win.routineDatePickerOpen = false
        win.routineFormError = ""
        root.forceActiveFocus()
        if (App.reducedMotion) {
            win.routineEditorOpen = false
            routineEditor.opacity = 0
            return
        }
        win.routineEditorClosing = true
        routineEditorEnterAnim.stop()
        routineEditorExitAnim.restart()
    }

    function saveRoutine() {
        if (win.routineFormTitle.trim().length === 0) {
            win.routineFormError = "请填写标题"
            return
        }
        var isMemo = win.routineFormType === "memo"
        var t = isMemo
            ? ""
            : statePad2(win.routineFormHour) + ":" + statePad2(win.routineFormMinute)
        var repeat = isMemo ? "memo" : win.routineFormRepeat
        var date = (!isMemo && repeat === "once") ? win.routineFormDate.trim() : ""
        var days = (!isMemo && repeat === "custom") ? win.routineFormDays : []
        var skip = (!isMemo && repeat !== "once") ? win.routineFormSkipNext : false
        var ok = win.routineEditId.length > 0
            ? App.updateRoutine(win.routineEditId, win.routineFormTitle, t, repeat, date, days,
                                skip)
            : App.addRoutine(win.routineFormTitle, t, repeat, date, days, skip)
        if (!ok) {
            win.routineFormError = App.routineError.length > 0 ? App.routineError : "保存失败"
            return
        }
        win.closeRoutineEditor()
    }

    function deleteRoutine() {
        if (win.routineEditId.length > 0 && !App.removeRoutine(win.routineEditId)) {
            win.routineFormError = App.routineError.length > 0 ? App.routineError : "删除失败"
            return
        }
        win.closeRoutineEditor()
    }

    function toggleRoutineDay(day) {
        var current = win.routineFormDays ? win.routineFormDays.slice() : []
        var idx = current.indexOf(day)
        if (idx >= 0)
            current.splice(idx, 1)
        else
            current.push(day)
        current.sort(function(a, b) { return a - b })
        win.routineFormDays = current
    }

    function toggleRoutineDone(r) {
        App.setRoutineDone(r.id, !win.routineDone(r))
    }


    Timer {
        interval: 1000
        repeat: true
        running: win.visible
        onTriggered: {
            var d = new Date()
            win.clockText = Qt.formatTime(d, "HH:mm")
            win.dateText = Qt.formatDate(d, "dddd yyyy-MM-dd")
            win.currentDate = d
        }
    }

    function pinnedIdMap(list) {
        var map = {}
        if (list) {
            for (var i = 0; i < list.length; i++)
                map[list[i].appId] = true
        }
        return map
    }

    function groupApps(list, pinnedList, appOrder) {
        var pinned = pinnedIdMap(pinnedList)
        var order = []
        var map = {}
        if (list) {
            for (var i = 0; i < list.length; i++) {
                var a = list[i]
                if (pinned[a.appId])
                    continue
                var g = a.group && a.group.length > 0 ? a.group : "应用"
                if (!map[g]) {
                    map[g] = []
                    order.push(g)
                }
                map[g].push(a)
            }
        }
        order.sort()
        var rank = {}
        if (appOrder) {
            for (var r = 0; r < appOrder.length; r++) {
                if (!rank.hasOwnProperty(appOrder[r]))
                    rank[appOrder[r]] = r
            }
        }
        var out = []
        for (var j = 0; j < order.length; j++) {
            var items = map[order[j]]
            if (appOrder && appOrder.length > 0) {
                var indexed = []
                for (var q = 0; q < items.length; q++) {
                    var id = items[q].appId
                    indexed.push({
                        item: items[q],
                        rank: rank.hasOwnProperty(id) ? rank[id] : 1000000 + q
                    })
                }
                indexed.sort(function(x, y) { return x.rank - y.rank })
                var sorted = []
                for (var s = 0; s < indexed.length; s++)
                    sorted.push(indexed[s].item)
                items = sorted
            }
            out.push({ group: order[j], items: items })
        }
        return out
    }

    function commitGroupOrder(groupName, orderedIds) {
        var out = []
        var groups = win.groups || []
        for (var i = 0; i < groups.length; i++) {
            var g = groups[i]
            if (g.group === groupName) {
                for (var j = 0; j < orderedIds.length; j++)
                    out.push(orderedIds[j])
            } else {
                for (var k = 0; k < g.items.length; k++)
                    out.push(g.items[k].appId)
            }
        }
        App.startAppOrder = out
    }

    function flattenApps(list, pinnedList) {
        var pinned = pinnedIdMap(pinnedList)
        var out = []
        if (pinnedList) {
            for (var p = 0; p < pinnedList.length; p++)
                out.push(pinnedList[p])
        }
        if (list) {
            for (var i = 0; i < list.length; i++) {
                if (!pinned[list[i].appId])
                    out.push(list[i])
            }
        }
        return out
    }

    function buildResults(q, allApps, files) {
        var out = []
        if (!q || q.trim().length === 0)
            return out
        var apps = App.searchApps(q)
        if (apps.length > 0)
            out.push({ kind: "header", title: "应用", subtitle: "", appId: "", iconKey: "", glyph: "" })
        for (var i = 0; i < apps.length; i++) {
            out.push({
                kind: "app",
                title: apps[i].name,
                subtitle: apps[i].group,
                appId: apps[i].appId,
                iconKey: apps[i].iconKey,
                glyph: ""
            })
        }
        if (files && files.length > 0)
            out.push({ kind: "header", title: "文件与文件夹", subtitle: "", appId: "", iconKey: "", glyph: "" })
        if (files) {
            for (var j = 0; j < files.length; j++) {
                out.push({
                    kind: "file",
                    title: files[j].name,
                    subtitle: files[j].parent,
                    fullPath: files[j].fullPath,
                    isDir: files[j].isDir,
                    appId: "",
                    iconKey: "",
                    glyph: files[j].isDir ? "\uE8B7" : "\uE7C3"
                })
            }
        }
        return out
    }

    property var searchResults: buildResults(win.query, App.apps, App.fileResults)

    function firstCandidate(results) {
        if (!results)
            return null
        for (var i = 0; i < results.length; i++) {
            var r = results[i]
            if (r.kind === "app" || r.kind === "file")
                return r
        }
        return null
    }

    property var topCandidate: firstCandidate(win.searchResults)
    property int selectedResultIndex: -1
    property var actionableRows: {
        var out = []
        for (var i = 0; i < win.searchResults.length; i++) {
            var r = win.searchResults[i]
            if (r.kind === "app" || r.kind === "file")
                out.push(i)
        }
        return out
    }
    property var activeCandidate: {
        var idx = win.selectedResultIndex
        var list = win.searchResults
        if (idx >= 0 && idx < list.length) {
            var r = list[idx]
            if (r && (r.kind === "app" || r.kind === "file"))
                return r
        }
        return win.topCandidate
    }
    property string candidateHintMode: {
        var c = win.activeCandidate
        var q = win.query.trim()
        if (!c || q.length === 0)
            return ""
        var t = c.title || ""
        var lowerT = t.toLowerCase()
        var lowerQ = q.toLowerCase()
        if (lowerT === lowerQ)
            return ""
        if (lowerT.indexOf(lowerQ) === 0)
            return "suffix"
        return "arrow"
    }
    property string candidateHintText: {
        var c = win.activeCandidate
        var q = win.query.trim()
        if (!c || q.length === 0 || win.candidateHintMode.length === 0)
            return ""
        if (win.candidateHintMode === "suffix")
            return (c.title || "").substring(q.length)
        return c.title || ""
    }

    function moveSelection(delta) {
        var rows = win.actionableRows
        if (!rows || rows.length === 0) {
            win.selectedResultIndex = -1
            return
        }
        var pos = rows.indexOf(win.selectedResultIndex)
        if (pos < 0)
            pos = delta > 0 ? 0 : rows.length - 1
        else
            pos = Math.max(0, Math.min(rows.length - 1, pos + delta))
        win.selectedResultIndex = rows[pos]
        results.positionViewAtIndex(win.selectedResultIndex, ListView.Contain)
    }

    function indexOfApp(appId) {
        for (var i = 0; i < flatApps.length; i++)
            if (flatApps[i].appId === appId)
                return i
        return -1
    }

    function launchCandidate() {
        var c = win.activeCandidate
        if (!c)
            return
        if (c.kind === "app")
            App.launchApp(c.appId)
        else if (c.kind === "file")
            App.openFileResult(c.fullPath)
    }

    function completeCandidate() {
        var c = win.activeCandidate
        if (!c)
            return
        var text = c.title || ""
        if (text.length === 0)
            return
        win.query = text
        win.selectedResultIndex = -1
        searchBox.setText(text)
        searchBox.forceFocus()
    }

    Rectangle {
        id: root
        objectName: "startRoot"
        anchors.fill: parent
        color: win.startBg
        focus: true
        radius: Expressive.shapeXlInc
        opacity: win.shellOpacity
        scale: win.shellScale
        transformOrigin: Item.BottomLeft

        Keys.onPressed: (event) => {
            if (win.routineEditorOpen) {
                if (event.key === Qt.Key_Escape) {
                    win.closeRoutineEditor()
                    event.accepted = true
                }
                return
            }
            if (event.key === Qt.Key_Escape) {
                if (win.powerMenuOpen) {
                    win.powerMenuOpen = false
                    event.accepted = true
                    return
                }
                if (win.query.length > 0) {
                    win.query = ""
                    win.selectedResultIndex = -1
                    searchBox.clear()
                } else {
                    App.hideStart()
                }
                event.accepted = true
                return
            }
            if (searchBox.inputActiveFocus) {
                if (win.query.length === 0 && event.key === Qt.Key_Down && win.flatApps.length > 0) {
                    root.forceActiveFocus()
                    win.selectedAppId = win.flatApps[0].appId
                    event.accepted = true
                }
                return
            }
            var t = event.text || ""
            if (t.length === 1 && t.charCodeAt(0) >= 32
                    && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
                win.query = t
                win.selectedResultIndex = -1
                searchBox.setText(t)
                searchBox.forceFocus()
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_Tab) {
                if (win.query.length > 0)
                    win.completeCandidate()
                else
                    searchBox.forceFocus()
                event.accepted = true
                return
            }
            if (win.query.length > 0) {
                if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                    win.moveSelection(event.key === Qt.Key_Down ? 1 : -1)
                    event.accepted = true
                } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    if ((event.modifiers & Qt.ControlModifier) !== 0)
                        App.openWebSearch(win.query)
                    else
                        win.launchCandidate()
                    event.accepted = true
                }
                return
            }
            var apps = win.flatApps
            if (apps.length === 0)
                return
            var idx = indexOfApp(win.selectedAppId)
            var c = win.cols
            var handled = true
            if (event.key === Qt.Key_Left || event.key === Qt.Key_A) {
                idx = idx < 0 ? 0 : Math.max(0, idx - 1)
            } else if (event.key === Qt.Key_Right || event.key === Qt.Key_D) {
                idx = idx < 0 ? 0 : Math.min(apps.length - 1, idx + 1)
            } else if (event.key === Qt.Key_Up || event.key === Qt.Key_W) {
                idx = idx < 0 ? 0 : Math.max(0, idx - c)
            } else if (event.key === Qt.Key_Down || event.key === Qt.Key_S) {
                idx = idx < 0 ? 0 : Math.min(apps.length - 1, idx + c)
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (idx >= 0)
                    App.launchApp(apps[idx].appId)
            } else {
                handled = false
            }
            if (handled) {
                if (idx >= 0 && idx < apps.length)
                    win.selectedAppId = apps[idx].appId
                event.accepted = true
            }
        }

        Item {
            id: header
            x: win.marginPx
            y: 32
            width: parent.width - 2 * win.marginPx
            height: 60
            opacity: win.chromeReveal
            transform: Translate { y: -(1 - win.chromeReveal) * 10 }

            PageHeader {
                id: headerTitle
                title: "开始"
                width: parent.width
                textColor: win.foregroundColor
                arrowColor: win.foregroundColor
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        SearchBox {
            id: searchBox
            z: 20
            width: 360
            height: 48
            x: win.width - win.marginPx - width
            y: win.height - win.marginPx - height
            placeholderText: "搜索应用、文件和文件夹"
            onAccent: true
            opacity: win.chromeReveal
            transform: Translate { y: (1 - win.chromeReveal) * 14 }
            hintMode: win.candidateHintMode
            hintText: win.candidateHintText
            onEdited: (value) => {
                win.query = value
                win.selectedResultIndex = -1
                App.searchFiles(value)
            }
            onAccepted: (value) => { win.launchCandidate() }
            onWebSearchRequested: (value) => { App.openWebSearch(value) }
            onNavigateRequested: (delta) => { win.moveSelection(delta) }
            onCompleteRequested: { win.completeCandidate() }
        }

        // Power menu (shutdown / restart with confirmation).
        Item {
            id: powerButton
            z: 20
            width: 48
            height: 48
            x: searchBox.x - width - 8
            y: searchBox.y
            opacity: win.chromeReveal
            scale: powerMouse.pressed ? 0.94
                : ((powerMouse.containsMouse || win.powerMenuOpen) ? 1.07 : 1.0)
            transform: Translate { y: (1 - win.chromeReveal) * 14 }

            Behavior on scale {
                enabled: !App.reducedMotion
                NumberAnimation {
                    duration: powerMouse.pressed ? 90 : 180
                    easing.type: Easing.OutBack
                    easing.overshoot: 1.12
                }
            }

            Rectangle {
                anchors.fill: parent
                radius: Expressive.shapeFull
                color: powerMouse.containsMouse || win.powerMenuOpen
                    ? Expressive.withAlpha(Expressive.content, 0.14)
                    : "transparent"
                border.width: powerMouse.containsMouse || win.powerMenuOpen ? 1 : 0
                border.color: Expressive.withAlpha(win.foregroundColor, 0.32)

                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
            }

            Text {
                anchors.centerIn: parent
                text: "\uE7E8"
                color: win.foregroundColor
                font.family: "Segoe MDL2 Assets"
                font.pixelSize: 18
            }

            MouseArea {
                id: powerMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: win.powerMenuOpen = !win.powerMenuOpen
            }
        }

        MouseArea {
            id: powerMenuDismiss
            anchors.fill: parent
            z: 40
            visible: win.powerMenuOpen
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
            onClicked: win.powerMenuOpen = false
        }

        Rectangle {
            id: powerMenu
            visible: win.powerMenuOpen
            z: 50
            width: 160
            height: 104
            radius: Expressive.shapeLgInc
            color: Expressive.glassRegularBg
            border.width: 1
            border.color: Expressive.glassBorder
            x: powerButton.x + powerButton.width - width
            y: powerButton.y - height - 8

            Column {
                anchors.fill: parent
                anchors.margins: 8
                spacing: 2

                Repeater {
                    model: [
                        { label: "关机", action: "shutdown" },
                        { label: "重启", action: "restart" }
                    ]
                    delegate: Rectangle {
                        width: parent.width
                        height: 42
                        radius: Expressive.shapeFull
                        color: pm.containsMouse
                            ? Expressive.withAlpha(Expressive.content, pm.pressed ? 0.18 : 0.12)
                            : "transparent"
                        transform: Translate {
                            x: pm.containsMouse ? 2 : 0
                            Behavior on x {
                                enabled: !App.reducedMotion
                                NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
                            }
                        }

                        Behavior on color {
                            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                        }

                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: 16
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.label
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                            font.weight: Expressive.type.labelLarge.weight
                        }

                        MouseArea {
                            id: pm
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                win.powerMenuOpen = false
                                win.powerActionName = modelData.action
                                powerDialog.show(modelData.label + "电脑",
                                    modelData.label === "关机"
                                        ? "将关闭所有应用并关闭电脑，是否继续？"
                                        : "将关闭所有应用并重新启动电脑，是否继续？",
                                    modelData.label, "取消")
                            }
                        }
                    }
                }
            }
        }

        Flickable {
            id: flick
            visible: win.query.length === 0
            x: win.marginPx
            y: header.y + header.height + 16
            width: win.width - 2 * win.marginPx
            height: win.height - y - win.marginPx - 48 - 16
            contentHeight: col.height
            clip: true

            Column {
                id: col
                width: flick.width
                spacing: 24

                Item {
                    id: startCards
                    x: 8
                    width: flick.width - 16
                    height: canvasHeight
                    opacity: win.cardsReveal
                    transform: Translate { y: (1 - win.cardsReveal) * 16 + 5 }

                    property string dragId: ""
                    property string settleId: ""
                    property int targetRow: -1
                    property int targetCol: -1
                    property bool shiftAnim: false
                    property real pointerX: 0
                    property real pointerY: 0
                    property real pressX: 0
                    property real pressY: 0
                    property real dragOffsetX: 0
                    property real dragOffsetY: 0
                    property bool didDrag: false

                    readonly property var order: {
                        var raw = App.startCardOrder || []
                        var defaults = ["clock", "reminder", "nearby", "away", "weather", "state", "lock", "usage", "help"]
                        var out = []
                        for (var i = 0; i < raw.length; ++i) {
                            if (defaults.indexOf(raw[i]) >= 0 && out.indexOf(raw[i]) < 0)
                                out.push(raw[i])
                        }
                        for (var j = 0; j < defaults.length; ++j) {
                            if (out.indexOf(defaults[j]) < 0)
                                out.push(defaults[j])
                        }
                        return out
                    }

                    readonly property var committedRows: {
                        var dep = App.startCardLayout
                        var widthDep = width
                        return computeCommittedRows()
                    }
                    readonly property var rows: computePreviewRows()
                    readonly property var positions: computePositions()
                    readonly property real canvasHeight: {
                        var m = rows.length > 0
                            ? rows.length * rowStep() - win.gap
                            : Expressive.grid.tileLarge
                        if (dragId.length > 0)
                            m = Math.max(m, dragY(dragId) + Expressive.grid.tileLarge)
                        return Math.max(Expressive.grid.tileLarge, m)
                    }

                    function cardWidth(id) {
                        if (id === "clock")
                            return Expressive.grid.tileLarge
                        if (id === "reminder")
                            return Expressive.grid.tileWide
                        if (id === "nearby")
                            return nearbyCard.naturalWidth
                        if (id === "away")
                            return awayCard.naturalWidth
                        if (id === "weather")
                            return weatherCard.naturalWidth
                        if (id === "state")
                            return stateStatsCard.naturalWidth
                        if (id === "lock")
                            return lockCard.naturalWidth
                        if (id === "usage")
                            return usageCard.naturalWidth
                        if (id === "help")
                            return helpCard.naturalWidth
                        return 0
                    }

                    function fittedWidth(id) {
                        return Math.min(cardWidth(id), Math.max(1, width))
                    }

                    function parseLayout(list) {
                        var out = {}
                        if (!list)
                            return out
                        for (var i = 0; i < list.length; ++i) {
                            var parts = String(list[i]).split(":")
                            if (parts.length !== 3)
                                continue
                            var x = parseInt(parts[1], 10)
                            var y = parseInt(parts[2], 10)
                            if (isNaN(x) || isNaN(y))
                                continue
                            if (order.indexOf(parts[0]) >= 0)
                                out[parts[0]] = { x: x, y: y }
                        }
                        return out
                    }

                    function rowStep() {
                        return Expressive.grid.tileLarge + win.gap
                    }

                    function normalizeRows(list) {
                        var widthLimit = Math.max(1, width)
                        var out = []
                        for (var r = 0; r < list.length; ++r) {
                            var src = list[r]
                            var cur = []
                            var x = 0
                            for (var i = 0; i < src.length; ++i) {
                                var cid = src[i]
                                var w = fittedWidth(cid)
                                if (cur.length > 0 && x + w > widthLimit) {
                                    out.push(cur)
                                    cur = []
                                    x = 0
                                }
                                cur.push(cid)
                                x += w + win.gap
                            }
                            if (cur.length > 0)
                                out.push(cur)
                        }
                        return out
                    }

                    function defaultRows() {
                        var rows = []
                        var cur = []
                        var x = 0
                        var widthLimit = Math.max(1, width)
                        for (var i = 0; i < order.length; ++i) {
                            var cid = order[i]
                            var w = fittedWidth(cid)
                            if (cur.length > 0 && x + w > widthLimit) {
                                rows.push(cur)
                                cur = []
                                x = 0
                            }
                            cur.push(cid)
                            x += w + win.gap
                        }
                        if (cur.length > 0)
                            rows.push(cur)
                        return rows
                    }

                    function parseSavedRows() {
                        var saved = parseLayout(App.startCardLayout || [])
                        var any = false
                        for (var key in saved) {
                            any = true
                            break
                        }
                        if (!any)
                            return []
                        var step = rowStep()
                        var buckets = {}
                        var rowKeys = []
                        for (var id in saved) {
                            var rid = Math.max(0, Math.round(saved[id].y / step))
                            if (!buckets[rid]) {
                                buckets[rid] = []
                                rowKeys.push(rid)
                            }
                            buckets[rid].push({ id: id, x: saved[id].x })
                        }
                        rowKeys.sort(function(a, b) { return a - b })
                        var rows = []
                        var present = {}
                        for (var k = 0; k < rowKeys.length; ++k) {
                            var items = buckets[rowKeys[k]]
                            items.sort(function(a, b) { return a.x - b.x })
                            var row = []
                            for (var j = 0; j < items.length; ++j) {
                                row.push(items[j].id)
                                present[items[j].id] = true
                            }
                            rows.push(row)
                        }
                        for (var m = 0; m < order.length; ++m) {
                            var mid = order[m]
                            if (present[mid])
                                continue
                            rows.push([mid])
                        }
                        return normalizeRows(rows)
                    }

                    function computeCommittedRows() {
                        var rows = parseSavedRows()
                        if (rows.length === 0)
                            rows = defaultRows()
                        return normalizeRows(rows)
                    }

                    function rowsWithout(rows, id) {
                        var out = []
                        for (var r = 0; r < rows.length; ++r) {
                            var row = []
                            for (var c = 0; c < rows[r].length; ++c) {
                                if (rows[r][c] !== id)
                                    row.push(rows[r][c])
                            }
                            if (row.length > 0)
                                out.push(row)
                        }
                        return out
                    }

                    function insertionIndex(rowIds, dragLeft) {
                        if (!rowIds || rowIds.length === 0)
                            return 0
                        var x = 0
                        var best = 0
                        var bestDist = Math.abs(x - dragLeft)
                        for (var i = 0; i < rowIds.length; ++i) {
                            x += fittedWidth(rowIds[i]) + win.gap
                            var d = Math.abs(x - dragLeft)
                            if (d < bestDist) {
                                bestDist = d
                                best = i + 1
                            }
                        }
                        return best
                    }

                    function computeTargetFor(id) {
                        var topX = Math.max(0, pointerX - dragOffsetX)
                        var topY = Math.max(0, Math.min(pointerY - dragOffsetY, maxY()))
                        var others = rowsWithout(committedRows, id)
                        var n = others.length
                        var tr = n === 0 ? 0 : Math.round(topY / rowStep())
                        tr = Math.max(0, Math.min(tr, n))
                        var tc = tr < n ? insertionIndex(others[tr], topX) : 0
                        return { row: tr, col: tc }
                    }

                    function computePreviewRows() {
                        var base = committedRows
                        var id = dragId
                        if (id.length === 0)
                            return base
                        var tr = targetRow < 0 ? 0 : targetRow
                        var tc = targetCol < 0 ? 0 : targetCol
                        var others = rowsWithout(base, id)
                        tr = Math.max(0, Math.min(tr, others.length))
                        if (tr < others.length)
                            tc = Math.max(0, Math.min(tc, others[tr].length))
                        else
                            tc = 0
                        var out = []
                        for (var r = 0; r <= others.length; ++r) {
                            if (r === tr) {
                                var row = tr < others.length ? others[tr].slice() : []
                                row.splice(tc, 0, id)
                                out.push(row)
                            } else if (r < others.length) {
                                out.push(others[r].slice())
                            }
                        }
                        return normalizeRows(out)
                    }

                    function computePositions() {
                        var out = {}
                        var step = rowStep()
                        for (var r = 0; r < rows.length; ++r) {
                            var x = 0
                            for (var c = 0; c < rows[r].length; ++c) {
                                var id = rows[r][c]
                                out[id] = { x: x, y: r * step }
                                x += fittedWidth(id) + win.gap
                            }
                        }
                        return out
                    }

                    function serializeRows(list) {
                        var out = []
                        var step = rowStep()
                        for (var r = 0; r < list.length; ++r) {
                            var x = 0
                            for (var c = 0; c < list[r].length; ++c) {
                                var id = list[r][c]
                                out.push(id + ":" + Math.round(x) + ":" + Math.round(r * step))
                                x += fittedWidth(id) + win.gap
                            }
                        }
                        return out
                    }

                    function maxY() {
                        var limit = flick.height > Expressive.grid.tileLarge
                            ? flick.height - Expressive.grid.tileLarge
                            : Expressive.grid.tileLarge
                        return Math.max(0, limit)
                    }

                    function visualSlotX(id) {
                        var p = positions[id]
                        return p ? p.x : 0
                    }

                    function visualSlotY(id) {
                        var p = positions[id]
                        return p ? p.y : 0
                    }

                    function dragX(id) {
                        var w = fittedWidth(id)
                        var maxX = Math.max(0, width - w)
                        return Math.max(0, Math.min(pointerX - dragOffsetX, maxX))
                    }

                    function dragY(id) {
                        return Math.max(0, Math.min(pointerY - dragOffsetY, maxY()))
                    }

                    function beginDrag(id, p) {
                        var pos = positions[id] || { x: 0, y: 0 }
                        pointerX = p.x
                        pointerY = p.y
                        pressX = p.x
                        pressY = p.y
                        dragOffsetX = p.x - pos.x
                        dragOffsetY = p.y - pos.y
                        didDrag = false
                        settleId = ""
                        var t = computeTargetFor(id)
                        targetRow = t.row
                        targetCol = t.col
                        shiftAnim = true
                        dragId = id
                    }

                    function updateDrag(id, p) {
                        if (dragId !== id)
                            return
                        pointerX = p.x
                        pointerY = p.y
                        if (Math.abs(p.x - pressX) > 5 || Math.abs(p.y - pressY) > 5)
                            didDrag = true
                        var t = computeTargetFor(id)
                        if (t.row !== targetRow || t.col !== targetCol) {
                            targetRow = t.row
                            targetCol = t.col
                        }
                    }

                    function endDrag(id) {
                        if (dragId !== id)
                            return
                        var dragged = didDrag
                        if (!dragged) {
                            shiftAnim = false
                            dragId = ""
                            targetRow = -1
                            targetCol = -1
                            didDrag = false
                            return
                        }
                        var finalRows = computePreviewRows()
                        var list = serializeRows(finalRows)
                        shiftAnim = false
                        App.startCardLayout = list
                        dragId = ""
                        targetRow = -1
                        targetCol = -1
                        didDrag = false
                        settleId = id
                        settleTimer.restart()
                    }

                    Timer {
                        id: settleTimer
                        interval: 260
                        repeat: false
                        onTriggered: startCards.settleId = ""
                    }

                    StartClockCard {
                        id: clockCard
                        dragRoot: startCards
                        host: win
                    }
                    StartRoutineCard {
                        id: routineCard
                        dragRoot: startCards
                        host: win
                    }
                    StartWeatherCard {
                        id: weatherCard
                        dragRoot: startCards
                        host: win
                    }
                    StartStateCard {
                        id: stateStatsCard
                        dragRoot: startCards
                        host: win
                    }
                    StartLockCard {
                        id: lockCard
                        dragRoot: startCards
                        host: win
                    }
                    StartUsageCard {
                        id: usageCard
                        dragRoot: startCards
                        host: win
                    }
                    StartNearbyCard {
                        id: nearbyCard
                        dragRoot: startCards
                        host: win
                    }
                    StartAwayCard {
                        id: awayCard
                        dragRoot: startCards
                        host: win
                    }
                    StartHelpCard {
                        id: helpCard
                        dragRoot: startCards
                        host: win
                    }
                }

                Item {
                    visible: App.startPinnedApps.length > 0
                    opacity: win.gridReveal
                    transform: Translate { y: (1 - win.gridReveal) * 18 }
                    width: flick.width
                    height: visible ? pinnedColumn.height : 0

                    Column {
                        id: pinnedColumn
                        width: parent.width
                        spacing: 8

                        Text {
                            text: "已置顶"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                            font.weight: Expressive.type.labelLarge.weight
                        }

                        Item {
                            id: pinnedGrid
                            width: flick.width
                            height: Math.max(1, Math.ceil(App.startPinnedApps.length / win.cols))
                                * (win.tileSize + win.gap) - win.gap

                            property string dragAppId: ""
                            property string settleAppId: ""
                            property int dragIndex: -1
                            property int targetIndex: -1
                            property real pointerX: 0
                            property real pointerY: 0
                            property real pressX: 0
                            property real pressY: 0
                            property real dragOffsetX: 0
                            property real dragOffsetY: 0
                            property bool didDrag: false
                            property string dragCardId: ""

                            function currentIds() {
                                var out = []
                                var apps = App.startPinnedApps || []
                                for (var i = 0; i < apps.length; ++i)
                                    out.push(apps[i].appId)
                                return out
                            }

                            function previewOrder() {
                                var ids = currentIds()
                                if (dragAppId.length === 0 || dragIndex < 0 || targetIndex < 0)
                                    return ids
                                var moved = ids.splice(dragIndex, 1)
                                if (moved.length === 0)
                                    return ids
                                var at = Math.max(0, Math.min(targetIndex, ids.length))
                                ids.splice(at, 0, moved[0])
                                return ids
                            }

                            function slotIndexFor(appId) {
                                var idx = previewOrder().indexOf(appId)
                                return idx < 0 ? 0 : idx
                            }

                            function tileXAt(idx) {
                                return (idx % win.cols) * (win.tileSize + win.gap)
                            }

                            function tileYAt(idx) {
                                return Math.floor(idx / win.cols) * (win.tileSize + win.gap)
                            }

                            function slotXFor(appId) {
                                return tileXAt(slotIndexFor(appId))
                            }

                            function slotYFor(appId) {
                                return tileYAt(slotIndexFor(appId))
                            }

                            function dragX(appId) {
                                var maxX = Math.max(0, width - win.tileSize)
                                return Math.max(0, Math.min(pointerX - dragOffsetX, maxX))
                            }

                            function dragY(appId) {
                                var maxY = Math.max(0, height - win.tileSize)
                                return Math.max(0, Math.min(pointerY - dragOffsetY, maxY))
                            }

                            function beginDrag(appId, p) {
                                var ids = currentIds()
                                var idx = ids.indexOf(appId)
                                if (idx < 0)
                                    return
                                var sx = tileXAt(idx)
                                var sy = tileYAt(idx)
                                dragAppId = appId
                                dragCardId = appId
                                dragIndex = idx
                                targetIndex = idx
                                pointerX = p.x
                                pointerY = p.y
                                pressX = p.x
                                pressY = p.y
                                dragOffsetX = p.x - sx
                                dragOffsetY = p.y - sy
                                didDrag = false
                                settleAppId = ""
                            }

                            function updateDrag(appId, p) {
                                if (dragAppId !== appId)
                                    return
                                pointerX = p.x
                                pointerY = p.y
                                if (Math.abs(p.x - pressX) > 5 || Math.abs(p.y - pressY) > 5)
                                    didDrag = true
                                if (!didDrag)
                                    return
                                var maxX = Math.max(0, width - win.tileSize)
                                var maxY = Math.max(0, height - win.tileSize)
                                var cx = Math.max(0, Math.min(pointerX - dragOffsetX, maxX))
                                    + win.tileSize / 2
                                var cy = Math.max(0, Math.min(pointerY - dragOffsetY, maxY))
                                    + win.tileSize / 2
                                var step = win.tileSize + win.gap
                                var col = Math.max(0, Math.min(win.cols - 1,
                                    Math.floor(cx / step)))
                                var row = Math.max(0, Math.floor(cy / step))
                                var idx = row * win.cols + col
                                var count = currentIds().length
                                targetIndex = Math.max(0, Math.min(count - 1, idx))
                            }

                            function endDrag(appId) {
                                if (dragAppId !== appId)
                                    return
                                var from = dragIndex
                                var to = targetIndex
                                var dragged = didDrag
                                dragAppId = ""
                                dragCardId = ""
                                dragIndex = -1
                                targetIndex = -1
                                didDrag = false
                                if (!dragged || from < 0 || to < 0 || from === to)
                                    return
                                settleAppId = appId
                                pinnedSettleTimer.restart()
                                App.moveStartPinnedApp(appId, to)
                            }

                            Timer {
                                id: pinnedSettleTimer
                                interval: 260
                                repeat: false
                                onTriggered: pinnedGrid.settleAppId = ""
                            }

                            Repeater {
                                model: App.startPinnedApps
                                delegate: Tile {
                                    id: pinnedTile
                                    property string appId: modelData.appId
                                    x: pinnedGrid.dragAppId === appId
                                        ? pinnedGrid.dragX(appId)
                                        : pinnedGrid.slotXFor(appId)
                                    y: pinnedGrid.dragAppId === appId
                                        ? pinnedGrid.dragY(appId)
                                        : pinnedGrid.slotYFor(appId)
                                    z: pinnedGrid.dragAppId === appId ? 20 : 0
                                    tileSize: "small"
                                    title: modelData.name
                                    iconSource: modelData.iconKey.length > 0
                                        ? "image://icon/" + modelData.iconKey : ""
                                    selected: win.selectedAppId === modelData.appId
                                    dragRoot: pinnedGrid
                                    dragCardId: appId
                                    onClicked: App.launchApp(modelData.appId)
                                    onRightClicked: (gx, gy) => App.showContextMenu("app", modelData.appId, Math.round(gx), Math.round(gy))

                                    Behavior on x {
                                        enabled: pinnedGrid.dragAppId !== appId
                                            && (pinnedGrid.dragAppId.length > 0
                                                || pinnedGrid.settleAppId === appId)
                                        NumberAnimation {
                                            duration: App.reducedMotion ? 1 : 180
                                            easing.type: Easing.OutBack
                                            easing.overshoot: 1.04
                                        }
                                    }

                                    Behavior on y {
                                        enabled: pinnedGrid.dragAppId !== appId
                                            && (pinnedGrid.dragAppId.length > 0
                                                || pinnedGrid.settleAppId === appId)
                                        NumberAnimation {
                                            duration: App.reducedMotion ? 1 : 180
                                            easing.type: Easing.OutBack
                                            easing.overshoot: 1.04
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                Repeater {
                    model: win.groups
                    delegate: Column {
                        id: groupColumn
                        property string groupName: modelData.group
                        opacity: win.gridReveal
                        transform: Translate { y: (1 - win.gridReveal) * 18 }
                        width: flick.width
                        spacing: 8

                        Text {
                            text: modelData.group
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                            font.weight: Expressive.type.labelLarge.weight
                        }

                        ReorderTileGrid {
                            width: parent.width
                            items: modelData.items
                            viewport: flick
                            columns: win.cols
                            cellSize: win.tileSize
                            gap: win.gap
                            selectedAppId: win.selectedAppId
                            onOrderCommitted: (appId, toIndex, ids) =>
                                win.commitGroupOrder(groupColumn.groupName, ids)
                        }
                    }
                }
            }
        }

        ScrollBar {
            target: flick
            active: flick.visible
            anchors.top: flick.top
            anchors.bottom: flick.bottom
            anchors.right: parent.right
            anchors.rightMargin: 24
        }

        ListView {
            id: results
            visible: win.query.length > 0
            x: win.marginPx
            y: header.y + header.height + 16
            width: win.width - 2 * win.marginPx
            height: win.height - y - win.marginPx - 48 - 16 - 64
            clip: true
            model: win.query.length > 0 ? win.searchResults : []

            delegate: Item {
                width: ListView.view ? ListView.view.width : 0
                height: modelData.kind === "header" ? 30 : 56

                Text {
                    visible: modelData.kind === "header"
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 4
                    text: modelData.kind === "header" ? modelData.title : ""
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.labelLarge.size
                    font.weight: Expressive.type.labelLarge.weight
                }

                ListRow {
                    visible: modelData.kind !== "header"
                    width: parent.width
                    height: 56
                    onAccent: true
                    selected: modelData.kind !== "header" && win.selectedResultIndex === index
                    title: modelData.title
                    subtitle: modelData.subtitle
                    glyph: modelData.glyph
                    iconSource: modelData.iconKey.length > 0
                        ? "image://icon/" + modelData.iconKey : ""
                    onClicked: {
                        if (modelData.kind === "app")
                            App.launchApp(modelData.appId)
                        else
                            App.openFileResult(modelData.fullPath)
                    }
                    onRightClicked: (gx, gy) => {
                        if (modelData.kind === "app")
                            App.showContextMenu("app", modelData.appId, Math.round(gx), Math.round(gy))
                        else
                            App.openFileLocation(modelData.fullPath)
                    }
                }
            }

            Text {
                visible: results.count === 0
                anchors.top: parent.top
                anchors.topMargin: 24
                text: App.fileSearchBusy ? "正在搜索文件…" : "没有找到应用或文件"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.subtitle.size
                font.weight: Expressive.type.subtitle.weight
            }
        }

        ScrollBar {
            target: results
            active: win.query.length > 0
            anchors.top: results.top
            anchors.bottom: results.bottom
            anchors.right: parent.right
            anchors.rightMargin: 24
        }

        ListRow {
            id: webSearchRow
            visible: win.query.length > 0
            x: win.marginPx
            y: results.y + results.height + 8
            width: win.width - 2 * win.marginPx
            onAccent: true
            glyphKind: "websearch"
            queryTick: win.webQueryTick
            title: "在互联网搜索「" + win.query + "」"
            subtitle: App.fileSearchStatus.length > 0
                ? "Ctrl+Enter · " + App.fileSearchStatus
                : "Ctrl+Enter 使用默认浏览器打开 Bing 搜索"
            onClicked: App.openWebSearch(win.query)
        }

        Rectangle {
            id: routineEditor
            visible: win.routineEditorOpen || win.routineEditorClosing
            opacity: 0
            anchors.fill: parent
            z: 120
            color: Expressive.withAlpha(Expressive.content, 0.45)

            ParallelAnimation {
                id: routineEditorEnterAnim
                NumberAnimation {
                    target: routineEditor
                    property: "opacity"
                    from: 0
                    to: 1
                    duration: 200
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Expressive.curveMain
                }
                NumberAnimation {
                    target: routineEditorCard
                    property: "scale"
                    from: 0.94
                    to: 1
                    duration: 220
                    easing.type: Easing.OutBack
                    easing.overshoot: 1.02
                }
                NumberAnimation {
                    target: routineEditorCardTranslate
                    property: "y"
                    from: 10
                    to: 0
                    duration: 220
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Expressive.curveMain
                }
            }

            ParallelAnimation {
                id: routineEditorExitAnim
                NumberAnimation {
                    target: routineEditor
                    property: "opacity"
                    to: 0
                    duration: 150
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Expressive.curveMain
                }
                NumberAnimation {
                    target: routineEditorCard
                    property: "scale"
                    to: 0.94
                    duration: 150
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Expressive.curveMain
                }
                NumberAnimation {
                    target: routineEditorCardTranslate
                    property: "y"
                    to: 6
                    duration: 150
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Expressive.curveMain
                }
                onFinished: {
                    if (win.routineEditorClosing) {
                        win.routineEditorClosing = false
                        win.routineEditorOpen = false
                        routineEditor.opacity = 0
                    }
                }
            }

            MouseArea {
                anchors.fill: parent
                onClicked: win.closeRoutineEditor()
                onWheel: (wheel) => wheel.accepted = true
            }

            Rectangle {
                id: routineEditorCard
                width: 420
                height: routineEditorColumn.implicitHeight + 48
                anchors.centerIn: parent
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerHighLight
                scale: 1
                transformOrigin: Item.Center
                transform: Translate {
                    id: routineEditorCardTranslate
                    y: 0
                }

                MouseArea {
                    anchors.fill: parent
                    onWheel: (wheel) => wheel.accepted = true
                }

                Column {
                    id: routineEditorColumn
                    x: 24
                    y: 24
                    width: parent.width - 48
                    spacing: 10

                    Text {
                        text: win.routineEditId.length > 0 ? "编辑提醒" : "添加提醒"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }

                    Text {
                        text: "标题"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }

                    Rectangle {
                        width: parent.width
                        height: 40
                        radius: Expressive.shapeMd
                        color: routineTitleHover.hovered
                            ? Expressive.surfaceContainerHighLight
                            : Expressive.surfaceContainerLowLight
                        border.width: routineTitleInput.activeFocus || routineTitleHover.hovered ? 1.5 : 1
                        border.color: routineTitleInput.activeFocus
                            ? App.accentColor
                            : (routineTitleHover.hovered
                               ? Expressive.withAlpha(App.accentColor, 0.55)
                               : Expressive.outlineVariantLight)

                        Behavior on color {
                            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                        }
                        Behavior on border.color {
                            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                        }

                        HoverHandler {
                            id: routineTitleHover
                            cursorShape: Qt.IBeamCursor
                        }

                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton
                            cursorShape: Qt.IBeamCursor
                            onClicked: routineTitleInput.forceActiveFocus()
                        }

                        TextInput {
                            id: routineTitleInput
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            verticalAlignment: TextInput.AlignVCenter
                            text: win.routineFormTitle
                            clip: true
                            color: Expressive.contentLight
                            selectionColor: Expressive.withAlpha(App.accentColor, 0.35)
                            selectedTextColor: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            selectByMouse: true
                            onTextEdited: win.routineFormTitle = text
                            Keys.onReturnPressed: win.saveRoutine()
                            Keys.onEnterPressed: win.saveRoutine()
                        }
                    }

                    Text {
                        text: "类型"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }

                    Row {
                        spacing: 6

                        Repeater {
                            model: [
                                { name: "timed", label: "定时提醒" },
                                { name: "memo", label: "随手备忘" }
                            ]
                            delegate: Rectangle {
                                id: typeChip
                                readonly property bool selected: win.routineFormType === modelData.name
                                width: typeChipLabel.implicitWidth + 24
                                height: 32
                                radius: Expressive.shapeFull
                                color: typeChip.selected
                                    ? Expressive.withAlpha(App.accentColor, 0.18)
                                    : Expressive.surfaceContainerLowLight
                                border.width: typeChip.selected ? 1.5 : 1
                                border.color: typeChip.selected
                                    ? App.accentColor
                                    : Expressive.outlineVariantLight

                                Text {
                                    id: typeChipLabel
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelMedium.size
                                    font.weight: typeChip.selected ? 600 : 400
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: win.routineFormType = modelData.name
                                }
                            }
                        }
                    }

                    Text {
                        visible: win.routineFormType === "memo"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "没有具体时间要求，不会弹出通知，只在开始屏幕的提醒卡片里作为备忘显示。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Text {
                        visible: win.routineFormType === "timed"
                        text: "时间"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }

                    Item {
                        visible: win.routineFormType === "timed"
                        width: parent.width
                        height: 160

                        Row {
                            anchors.centerIn: parent
                            spacing: 8

                            TimeWheel {
                                id: hourWheel
                                values: win.hourValues
                                selectedIndex: win.routineFormHour
                                onSelected: (index) => win.routineFormHour = index
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: ":"
                                color: Expressive.contentLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: 24
                                font.weight: 600
                            }

                            TimeWheel {
                                id: minuteWheel
                                values: win.minuteValues
                                selectedIndex: win.routineFormMinute
                                onSelected: (index) => win.routineFormMinute = index
                            }
                        }
                    }

                    Text {
                        visible: win.routineFormType === "timed"
                        text: "重复"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }

                    Flow {
                        visible: win.routineFormType === "timed"
                        width: parent.width
                        spacing: 6

                        Repeater {
                            model: [
                                { name: "once", label: "单次" },
                                { name: "daily", label: "每天" },
                                { name: "weekdays", label: "工作日" },
                                { name: "weekends", label: "周末" },
                                { name: "custom", label: "自定义" }
                            ]
                            delegate: Rectangle {
                                id: repeatChip
                                readonly property bool selected: win.routineFormRepeat === modelData.name
                                readonly property bool hovered: repeatChipMouse.containsMouse
                                width: repeatChipLabel.implicitWidth + 24
                                height: 32
                                radius: Expressive.shapeFull
                                color: repeatChip.selected
                                    ? Expressive.withAlpha(App.accentColor, repeatChip.hovered ? 0.26 : 0.18)
                                    : (repeatChip.hovered
                                       ? Expressive.surfaceContainerHighLight
                                       : Expressive.surfaceContainerLowLight)
                                border.width: repeatChip.selected || repeatChip.hovered ? 1.5 : 1
                                border.color: repeatChip.selected
                                    ? App.accentColor
                                    : (repeatChip.hovered
                                       ? Expressive.withAlpha(App.accentColor, 0.6)
                                       : Expressive.outlineVariantLight)
                                scale: repeatChipMouse.pressed ? 0.96 : (repeatChip.hovered ? 1.05 : 1.0)

                                Behavior on color {
                                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                }
                                Behavior on border.color {
                                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                }
                                Behavior on scale {
                                    enabled: !App.reducedMotion
                                    NumberAnimation {
                                        duration: repeatChipMouse.pressed ? 90 : 170
                                        easing.type: Easing.OutBack
                                        easing.overshoot: 1.1
                                    }
                                }

                                Text {
                                    id: repeatChipLabel
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelMedium.size
                                    font.weight: repeatChip.selected ? 600 : 400
                                }

                                MouseArea {
                                    id: repeatChipMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.routineFormRepeat = modelData.name
                                }
                            }
                        }
                    }

                    Column {
                        visible: win.routineFormType === "timed" && win.routineFormRepeat === "once"
                        width: parent.width
                        spacing: 4

                        Text {
                            text: "日期"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                        }

                        Item {
                            width: parent.width
                            height: 40

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.rightMargin: clearDateBtn.visible ? 78 : 0
                                height: 40
                                radius: Expressive.shapeMd
                                color: routineDateFieldMouse.containsMouse
                                    ? Expressive.surfaceContainerHighLight
                                    : Expressive.surfaceContainerLowLight
                                border.width: 1
                                border.color: win.routineDatePickerOpen
                                    ? App.accentColor
                                    : (routineDateFieldMouse.containsMouse
                                       ? Expressive.withAlpha(App.accentColor, 0.6)
                                       : Expressive.outlineVariantLight)

                                Behavior on color {
                                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                }
                                Behavior on border.color {
                                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                }

                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 12
                                    anchors.right: dateIcon.left
                                    anchors.rightMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: win.routineFormDate.length > 0
                                        ? win.routineFormDate
                                        : "最近一次 · " + win.autoOnceDateText()
                                    elide: Text.ElideRight
                                    color: win.routineFormDate.length > 0
                                        ? Expressive.contentLight
                                        : Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.bodyMedium.size
                                }

                                Text {
                                    id: dateIcon
                                    anchors.right: parent.right
                                    anchors.rightMargin: 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "\uE787"
                                    color: Expressive.contentVariantLight
                                    font.family: "Segoe MDL2 Assets"
                                    font.pixelSize: 14
                                }

                                MouseArea {
                                    id: routineDateFieldMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.openRoutineDatePicker()
                                }
                            }

                            Rectangle {
                                id: clearDateBtn
                                visible: win.routineFormDate.length > 0
                                anchors.right: parent.right
                                width: 70
                                height: 40
                                radius: Expressive.shapeFull
                                color: clearDateMouse.containsMouse
                                    ? Expressive.withAlpha(Expressive.contentLight, clearDateMouse.pressed ? 0.14 : 0.09)
                                    : "transparent"
                                scale: clearDateMouse.pressed ? 0.95 : (clearDateMouse.containsMouse ? 1.05 : 1.0)

                                Behavior on color {
                                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                }
                                Behavior on scale {
                                    enabled: !App.reducedMotion
                                    NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                                }

                                Text {
                                    anchors.centerIn: parent
                                    text: "自动"
                                    color: Expressive.primaryLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelMedium.size
                                    font.weight: Expressive.type.labelMedium.weight
                                }

                                MouseArea {
                                    id: clearDateMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.clearRoutineDate()
                                }
                            }
                        }

                        Text {
                            text: "不选日期时，自动确定为最近一次"
                            width: parent.width
                            wrapMode: Text.Wrap
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }

                    Column {
                        visible: win.routineFormType === "timed" && win.routineFormRepeat === "custom"
                        width: parent.width
                        spacing: 4

                        Text {
                            text: "星期"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                        }

                        Row {
                            spacing: 6

                            Repeater {
                                model: [
                                    { day: 1, label: "一" }, { day: 2, label: "二" },
                                    { day: 3, label: "三" }, { day: 4, label: "四" },
                                    { day: 5, label: "五" }, { day: 6, label: "六" },
                                    { day: 7, label: "日" }
                                ]
                                delegate: Rectangle {
                                    id: dayChip
                                    readonly property bool selected:
                                        (win.routineFormDays || []).indexOf(modelData.day) >= 0
                                    readonly property bool hovered: dayChipMouse.containsMouse
                                    width: 36
                                    height: 32
                                    radius: Expressive.shapeFull
                                    color: dayChip.selected
                                        ? Expressive.withAlpha(App.accentColor, dayChip.hovered ? 0.26 : 0.18)
                                        : (dayChip.hovered
                                           ? Expressive.surfaceContainerHighLight
                                           : Expressive.surfaceContainerLowLight)
                                    border.width: dayChip.selected || dayChip.hovered ? 1.5 : 1
                                    border.color: dayChip.selected
                                        ? App.accentColor
                                        : (dayChip.hovered
                                           ? Expressive.withAlpha(App.accentColor, 0.6)
                                           : Expressive.outlineVariantLight)
                                    scale: dayChipMouse.pressed ? 0.94 : (dayChip.hovered ? 1.08 : 1.0)

                                    Behavior on color {
                                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                    }
                                    Behavior on border.color {
                                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                    }
                                    Behavior on scale {
                                        enabled: !App.reducedMotion
                                        NumberAnimation {
                                            duration: dayChipMouse.pressed ? 90 : 170
                                            easing.type: Easing.OutBack
                                            easing.overshoot: 1.1
                                        }
                                    }

                                    Text {
                                        anchors.centerIn: parent
                                        text: modelData.label
                                        color: Expressive.contentLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.labelMedium.size
                                        font.weight: dayChip.selected ? 600 : 400
                                    }

                                    MouseArea {
                                        id: dayChipMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: win.toggleRoutineDay(modelData.day)
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        visible: win.routineFormType === "timed" && win.routineFormRepeat !== "once"
                        width: parent.width
                        height: 50
                        radius: Expressive.shapeMd
                        color: skipNextMouse.containsMouse
                            ? Expressive.surfaceContainerHighLight
                            : Expressive.surfaceContainerLowLight
                        border.width: 1
                        border.color: win.routineFormSkipNext
                            ? App.accentColor
                            : (skipNextMouse.containsMouse
                               ? Expressive.withAlpha(App.accentColor, 0.6)
                               : Expressive.outlineVariantLight)

                        Behavior on color {
                            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                        }
                        Behavior on border.color {
                            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                        }

                        MouseArea {
                            id: skipNextMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: win.routineFormSkipNext = !win.routineFormSkipNext
                        }

                        Rectangle {
                            x: 14
                            anchors.verticalCenter: parent.verticalCenter
                            width: 20
                            height: 20
                            radius: Expressive.shapeFull
                            color: win.routineFormSkipNext ? App.accentColor : "transparent"
                            border.width: 1.5
                            border.color: win.routineFormSkipNext
                                ? App.accentColor
                                : Expressive.outlineVariantLight

                            Text {
                                anchors.centerIn: parent
                                visible: win.routineFormSkipNext
                                text: "\uE73E"
                                color: App.onAccentColor
                                font.family: "Segoe MDL2 Assets"
                                font.pixelSize: 10
                            }
                        }

                        Column {
                            x: 44
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 44 - 12
                            spacing: 1

                            Text {
                                text: "下次别叫我"
                                color: Expressive.contentLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                            }

                            Text {
                                width: parent.width
                                text: "仅跳过最近一次，之后自动恢复"
                                elide: Text.ElideRight
                                color: Expressive.contentVariantLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                            }
                        }
                    }

                    Text {
                        visible: win.routineFormError.length > 0
                        width: parent.width
                        text: win.routineFormError
                        wrapMode: Text.Wrap
                        color: Expressive.error
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Item {
                        width: parent.width
                        height: 36

                        Rectangle {
                            visible: win.routineEditId.length > 0
                            width: win.routineConfirmDelete ? 104 : 72
                            height: 36
                            anchors.left: parent.left
                            radius: Expressive.shapeFull
                            color: win.routineConfirmDelete
                                ? (routineDeleteMouse.pressed
                                   ? Qt.darker(Expressive.error, 1.12)
                                   : Qt.lighter(Expressive.error, 1.06))
                                : (routineDeleteMouse.containsMouse
                                   ? Expressive.withAlpha(Expressive.error, routineDeleteMouse.pressed ? 0.2 : 0.12)
                                   : "transparent")
                            scale: routineDeleteMouse.pressed ? 0.96
                                : (routineDeleteMouse.containsMouse ? 1.04 : 1.0)

                            Behavior on color {
                                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                            }
                            Behavior on scale {
                                enabled: !App.reducedMotion
                                NumberAnimation { duration: routineDeleteMouse.pressed ? 90 : 160; easing.type: Easing.OutCubic }
                            }

                            Text {
                                anchors.centerIn: parent
                                text: win.routineConfirmDelete ? "确认删除" : "删除"
                                color: win.routineConfirmDelete
                                    ? Expressive.contentError
                                    : Expressive.error
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.labelLarge.size
                                font.weight: Expressive.type.labelLarge.weight
                            }

                            MouseArea {
                                id: routineDeleteMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (win.routineConfirmDelete)
                                        win.deleteRoutine()
                                    else
                                        win.routineConfirmDelete = true
                                }
                            }
                        }

                        Row {
                            anchors.right: parent.right
                            spacing: 8

                            Rectangle {
                                width: 72
                                height: 36
                                radius: Expressive.shapeFull
                                color: routineCancelMouse.containsMouse
                                    ? Expressive.withAlpha(Expressive.contentLight, routineCancelMouse.pressed ? 0.14 : 0.09)
                                    : "transparent"
                                scale: routineCancelMouse.pressed ? 0.96
                                    : (routineCancelMouse.containsMouse ? 1.04 : 1.0)

                                Behavior on color {
                                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                }
                                Behavior on scale {
                                    enabled: !App.reducedMotion
                                    NumberAnimation { duration: routineCancelMouse.pressed ? 90 : 160; easing.type: Easing.OutCubic }
                                }

                                Text {
                                    anchors.centerIn: parent
                                    text: "取消"
                                    color: Expressive.primaryLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelLarge.size
                                    font.weight: Expressive.type.labelLarge.weight
                                }

                                MouseArea {
                                    id: routineCancelMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.closeRoutineEditor()
                                }
                            }

                            Rectangle {
                                width: 80
                                height: 36
                                radius: Expressive.shapeFull
                                color: routineSaveMouse.pressed
                                    ? Qt.darker(App.accentColor, 1.12)
                                    : (routineSaveMouse.containsMouse
                                       ? Qt.lighter(App.accentColor, 1.08)
                                       : App.accentColor)
                                scale: routineSaveMouse.pressed ? 0.96
                                    : (routineSaveMouse.containsMouse ? 1.04 : 1.0)

                                Behavior on color {
                                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                }
                                Behavior on scale {
                                    enabled: !App.reducedMotion
                                    NumberAnimation { duration: routineSaveMouse.pressed ? 90 : 160; easing.type: Easing.OutCubic }
                                }

                                Text {
                                    anchors.centerIn: parent
                                    text: "保存"
                                    color: App.onAccentColor
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelLarge.size
                                    font.weight: Expressive.type.labelLarge.weight
                                }

                                MouseArea {
                                    id: routineSaveMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.saveRoutine()
                                }
                            }
                        }
                    }
                }
            }

            MouseArea {
                anchors.fill: parent
                visible: win.routineDatePickerOpen
                z: 5
                onClicked: win.routineDatePickerOpen = false
                onWheel: (wheel) => wheel.accepted = true
            }

            Rectangle {
                id: routineDatePopup
                visible: win.routineDatePickerOpen
                z: 6
                width: 340
                height: routineDatePopupColumn.implicitHeight + 36
                anchors.centerIn: parent
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowest
                border.width: 1
                border.color: Expressive.outlineVariantLight

                MouseArea {
                    anchors.fill: parent
                    onWheel: (wheel) => wheel.accepted = true
                }

                Column {
                    id: routineDatePopupColumn
                    x: 20
                    y: 18
                    width: parent.width - 40
                    spacing: 8

                    Item {
                        width: parent.width
                        height: 30

                        Text {
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            text: win.routineCalYear + "年" + (win.routineCalMonth + 1) + "月"
                            color: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.titleMedium.size
                            font.weight: Expressive.type.titleMedium.weight
                        }

                        Row {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 4

                            Rectangle {
                                width: 28
                                height: 28
                                radius: Expressive.shapeFull
                                color: calPrevMouse.containsMouse
                                    ? Expressive.withAlpha(Expressive.contentLight, calPrevMouse.pressed ? 0.16 : 0.10)
                                    : "transparent"
                                scale: calPrevMouse.pressed ? 0.92 : (calPrevMouse.containsMouse ? 1.1 : 1.0)

                                Behavior on color {
                                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                }
                                Behavior on scale {
                                    enabled: !App.reducedMotion
                                    NumberAnimation { duration: 160; easing.type: Easing.OutBack; easing.overshoot: 1.1 }
                                }

                                Text {
                                    anchors.centerIn: parent
                                    text: "\uE76B"
                                    color: Expressive.contentLight
                                    font.family: "Segoe MDL2 Assets"
                                    font.pixelSize: 11
                                }

                                MouseArea {
                                    id: calPrevMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.shiftRoutineCalMonth(-1)
                                }
                            }

                            Rectangle {
                                width: 28
                                height: 28
                                radius: Expressive.shapeFull
                                color: calNextMouse.containsMouse
                                    ? Expressive.withAlpha(Expressive.contentLight, calNextMouse.pressed ? 0.16 : 0.10)
                                    : "transparent"
                                scale: calNextMouse.pressed ? 0.92 : (calNextMouse.containsMouse ? 1.1 : 1.0)

                                Behavior on color {
                                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                }
                                Behavior on scale {
                                    enabled: !App.reducedMotion
                                    NumberAnimation { duration: 160; easing.type: Easing.OutBack; easing.overshoot: 1.1 }
                                }

                                Text {
                                    anchors.centerIn: parent
                                    text: "\uE76C"
                                    color: Expressive.contentLight
                                    font.family: "Segoe MDL2 Assets"
                                    font.pixelSize: 11
                                }

                                MouseArea {
                                    id: calNextMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.shiftRoutineCalMonth(1)
                                }
                            }
                        }
                    }

                    CalendarMonth {
                        width: parent.width
                        today: new Date()
                        selectedDate: win.parseDateKey(win.routineFormDate)
                            ? win.parseDateKey(win.routineFormDate) : new Date()
                        viewYear: win.routineCalYear
                        viewMonth: win.routineCalMonth
                        marks: ({})
                        minDate: new Date(new Date().getFullYear(),
                                          new Date().getMonth(), new Date().getDate())
                        cellHeight: 32
                        dayCircleSize: 26
                        showMarks: false
                        onDateSelected: (d) => win.pickRoutineDate(d)
                        onWheelFlipped: (delta) => win.shiftRoutineCalMonth(delta)
                    }

                    Item {
                        width: parent.width
                        height: 32

                        Rectangle {
                            anchors.left: parent.left
                            width: 92
                            height: 32
                            radius: Expressive.shapeFull
                            color: calClearMouse.containsMouse
                                ? Expressive.withAlpha(Expressive.contentLight, calClearMouse.pressed ? 0.14 : 0.09)
                                : "transparent"
                            scale: calClearMouse.pressed ? 0.96 : (calClearMouse.containsMouse ? 1.05 : 1.0)

                            Behavior on color {
                                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                            }
                            Behavior on scale {
                                enabled: !App.reducedMotion
                                NumberAnimation { duration: 160; easing.type: Easing.OutBack; easing.overshoot: 1.08 }
                            }

                            Text {
                                anchors.centerIn: parent
                                text: "自动"
                                color: Expressive.primaryLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.labelMedium.size
                                font.weight: Expressive.type.labelMedium.weight
                            }

                            MouseArea {
                                id: calClearMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: win.clearRoutineDate()
                            }
                        }

                        Rectangle {
                            anchors.right: parent.right
                            width: 64
                            height: 32
                            radius: Expressive.shapeFull
                            color: calCloseMouse.containsMouse
                                ? Expressive.withAlpha(Expressive.contentLight, calCloseMouse.pressed ? 0.14 : 0.09)
                                : "transparent"
                            scale: calCloseMouse.pressed ? 0.96 : (calCloseMouse.containsMouse ? 1.05 : 1.0)

                            Behavior on color {
                                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                            }
                            Behavior on scale {
                                enabled: !App.reducedMotion
                                NumberAnimation { duration: 160; easing.type: Easing.OutBack; easing.overshoot: 1.08 }
                            }

                            Text {
                                anchors.centerIn: parent
                                text: "关闭"
                                color: Expressive.primaryLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.labelMedium.size
                                font.weight: Expressive.type.labelMedium.weight
                            }

                            MouseArea {
                                id: calCloseMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: win.routineDatePickerOpen = false
                            }
                        }
                    }
                }
            }
        }

        Dialog {
            id: powerDialog
            anchors.fill: parent
            hasCancel: true
            onAccepted: App.powerAction(win.powerActionName)
        }

        Dialog {
            id: awayEnableDialog
            anchors.fill: parent
            hasCancel: true
            onAccepted: Away.enabled = true
        }
    }

    Connections {
        target: App
        function onFocusSearchRequested() {
            searchBox.forceFocus()
        }
        function onStartClosingChanged() {
            if (App.startClosing)
                win.playClose()
            else if (win.visible)
                win.playOpen(false)
        }
    }

    onVisibleChanged: {
        if (visible) {
            flick.contentY = 0
            win.query = ""
            win.selectedResultIndex = -1
            searchBox.clear()
            win.selectedAppId = ""
            win.powerMenuOpen = false
            root.forceActiveFocus()
            win.playOpen(true)
            App.searchFiles("")
            if (!Weather.hasData && !Weather.loading)
                Weather.refresh()
        } else {
            win.stopOpenAnimations()
            win.resetOpenState()
            App.searchFiles("")
        }
    }

    onActiveChanged: {
        if (active)
            root.forceActiveFocus()
    }
}
