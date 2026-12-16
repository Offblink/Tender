import QtQuick
import QtQuick.Window
import Wag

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

    property string query: ""
    property string selectedAppId: ""
    property bool powerMenuOpen: false
    property string powerActionName: ""
    property var appsModel: App.apps
    property var groups: groupApps(appsModel, App.startPinnedApps)
    property var flatApps: flattenApps(appsModel, App.startPinnedApps)
    property int cols: Math.max(1, Math.floor((flick.width + gap) / (tileSize + gap)))
    property string clockText: Qt.formatTime(new Date(), "HH:mm")
    property string dateText: Qt.formatDate(new Date(), "dddd yyyy-MM-dd")
    property date currentDate: new Date()
    property string screenInfo: win.screen
        ? (Math.round(win.screen.width) + " × " + Math.round(win.screen.height)
           + "  @" + Math.round(win.screen.devicePixelRatio * 100) + "%")
        : ""

    readonly property var monthScheduleStats: computeMonthScheduleStats(
        win.currentDate, App.scheduleEvents, App.scheduleStates)

    function schedulePad2(n) {
        return n < 10 ? "0" + n : "" + n
    }

    function scheduleEventMinutes(e) {
        var s = String(e.start || "").split(":")
        var en = String(e.end || "").split(":")
        if (s.length !== 2 || en.length !== 2)
            return 0
        var sm = parseInt(s[0], 10) * 60 + parseInt(s[1], 10)
        var em = parseInt(en[0], 10) * 60 + parseInt(en[1], 10)
        if (isNaN(sm) || isNaN(em) || em <= sm)
            return 0
        return em - sm
    }

    function computeMonthScheduleStats(nowDate, list, palette) {
        var prefix = nowDate.getFullYear() + "-" + schedulePad2(nowDate.getMonth() + 1)
        var mins = {}
        var counts = {}
        var hexByName = {}
        var labelByName = {}
        var days = {}
        var totalCount = 0
        var totalMin = 0
        var p = palette || []
        for (var i = 0; i < p.length; ++i) {
            mins[p[i].name] = 0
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
                if (mins[name] === undefined) {
                    mins[name] = 0
                    counts[name] = 0
                    hexByName[name] = e.colorHex || "#FFB900"
                    labelByName[name] = e.stateLabel || name
                }
                var d = scheduleEventMinutes(e)
                mins[name] += d
                counts[name] += 1
                totalMin += d
                totalCount += 1
                days[e.date] = true
            }
        }
        var segments = []
        for (var key in mins) {
            if (counts[key] > 0) {
                segments.push({
                    name: key,
                    label: labelByName[key] || key,
                    color: hexByName[key] || "#0050EF",
                    minutes: mins[key],
                    count: counts[key],
                    percent: totalMin > 0 ? mins[key] / totalMin : 0
                })
            }
        }
        segments.sort(function(a, b) { return b.minutes - a.minutes })
        var dayCount = 0
        for (var k in days)
            dayCount++
        return {
            count: totalCount,
            totalMin: totalMin,
            segments: segments,
            top: segments.slice(0, 3),
            activeStates: segments.length,
            activeDays: dayCount
        }
    }

    function formatScheduleMinutes(min) {
        if (min <= 0)
            return "0 分钟"
        if (min < 60)
            return Math.round(min) + " 分钟"
        return (Math.round(min / 60 * 10) / 10) + " 小时"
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

    function groupApps(list, pinnedList) {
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
        var out = []
        for (var j = 0; j < order.length; j++)
            out.push({ group: order[j], items: map[order[j]] })
        return out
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
        anchors.fill: parent
        color: win.startBg
        focus: true

        Keys.onPressed: (event) => {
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

            Rectangle {
                anchors.fill: parent
                radius: Expressive.shapeFull
                color: powerMouse.containsMouse || win.powerMenuOpen
                    ? Expressive.withAlpha(Expressive.content, 0.12)
                    : "transparent"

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
                            ? Expressive.withAlpha(Expressive.content, 0.12)
                            : "transparent"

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
                    width: flick.width
                    height: Expressive.grid.tileLarge

                    Tile {
                        x: 0
                        y: 0
                        tileSize: "large"
                        flipable: true
                        tileColor: App.accentColor
                        foreground: App.onAccentColor
                        title: "时钟"
                        centerText: win.clockText
                        backTitle: "日期"
                        backText: win.dateText
                    }

                    Tile {
                        x: Expressive.grid.tileWide + win.gap
                        y: 0
                        tileSize: "wide"
                        flipable: true
                        tileColor: Expressive.secondaryContainer
                        foreground: Expressive.contentSecondaryContainer
                        title: "显示器"
                        centerText: win.screenInfo
                        backTitle: "系统"
                        backText: "Windows 11 · Wag 0.1.0"
                    }

                    Tile {
                        visible: App.showAllApps
                        x: Expressive.grid.tileWide + win.gap
                        y: Expressive.grid.tile + win.gap
                        tileSize: "wide"
                        title: "全部应用"
                        glyph: "\uE71D"
                        glyphIsIcon: true
                        onClicked: App.openAppList()
                    }

                    // Weather card (whereami + 上知 data source).
                    Rectangle {
                        id: weatherCard
                        x: 2 * (Expressive.grid.tileWide + win.gap)
                        y: 0
                        width: Math.min(Expressive.grid.tileWide * 2 + win.gap,
                                         Math.max(Expressive.grid.tileWide, flick.width - x))
                        height: Expressive.grid.tileLarge
                        radius: Expressive.shapeXl
                        color: Expressive.tertiaryContainer
                        clip: true

                        MouseArea {
                            id: weatherCardMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: Weather.refresh()
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: parent.radius
                            color: Expressive.withAlpha(Expressive.content, 0.06)
                            visible: weatherCardMouse.containsMouse
                        }

                        Item {
                            anchors.fill: parent
                            anchors.margins: 20

                            Row {
                                id: weatherTop
                                width: parent.width
                                spacing: 12

                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: Weather.hasData ? Weather.glyph : "\uE753"
                                    color: Expressive.contentTertiaryContainer
                                    font.family: "Segoe MDL2 Assets"
                                    font.pixelSize: 30
                                }

                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 30 - 12 - 34 - 12
                                    spacing: 2

                                    Text {
                                        width: parent.width
                                        text: Weather.city.length > 0 ? Weather.city : "天气"
                                        elide: Text.ElideRight
                                        color: Expressive.contentTertiaryContainer
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.titleMedium.size
                                        font.weight: Expressive.type.titleMedium.weight
                                    }

                                    Text {
                                        width: parent.width
                                        text: Weather.hasData
                                            ? Weather.type + " · 更新于 " + Weather.updated
                                            : (Weather.loading ? "正在定位并获取天气…"
                                               : (Weather.message.length > 0 ? Weather.message : "暂无数据"))
                                        elide: Text.ElideRight
                                        color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.78)
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.labelMedium.size
                                    }
                                }

                                Item {
                                    width: 34
                                    height: 34
                                    anchors.verticalCenter: parent.verticalCenter

                                    Rectangle {
                                        anchors.fill: parent
                                        radius: Expressive.shapeFull
                                        color: weatherRefreshMouse.containsMouse
                                            ? Expressive.withAlpha(Expressive.content, 0.12)
                                            : "transparent"
                                    }

                                    Text {
                                        anchors.centerIn: parent
                                        text: "\uE72C"
                                        color: Expressive.contentTertiaryContainer
                                        opacity: Weather.loading ? 0.4 : 1.0
                                        font.family: "Segoe MDL2 Assets"
                                        font.pixelSize: 14
                                    }

                                    MouseArea {
                                        id: weatherRefreshMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        enabled: !Weather.loading
                                        onClicked: Weather.refresh()
                                    }
                                }
                            }

                            Row {
                                y: 48
                                spacing: 18

                                Text {
                                    text: Weather.hasData ? Weather.temp + "°" : "--°"
                                    color: Expressive.contentTertiaryContainer
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: 54
                                    font.weight: 500
                                }

                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 4

                                    Text {
                                        visible: Weather.hasData
                                        text: "最高 " + Weather.high + "°  ·  最低 " + Weather.low + "°"
                                        color: Expressive.contentTertiaryContainer
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.labelLarge.size
                                    }

                                    Text {
                                        visible: Weather.hasData && Weather.quality.length > 0
                                        text: "空气 " + Weather.quality
                                            + (Weather.pm25.length > 0 ? " · PM2.5 " + Weather.pm25 : "")
                                        color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.78)
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.labelMedium.size
                                    }
                                }
                            }

                            Row {
                                visible: Weather.hasData
                                y: 128
                                spacing: 44

                                Column {
                                    spacing: 2

                                    Text {
                                        text: "湿度"
                                        color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.72)
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                    }

                                    Text {
                                        text: Weather.humidity.length > 0 ? Weather.humidity : "—"
                                        color: Expressive.contentTertiaryContainer
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.bodyMedium.size
                                    }
                                }

                                Column {
                                    spacing: 2

                                    Text {
                                        text: "风力风向"
                                        color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.72)
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                    }

                                    Text {
                                        text: Weather.wind.length > 0 ? Weather.wind : "—"
                                        color: Expressive.contentTertiaryContainer
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.bodyMedium.size
                                    }
                                }

                                Column {
                                    spacing: 2

                                    Text {
                                        text: "定位来源"
                                        color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.72)
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                    }

                                    Text {
                                        text: Weather.source.length > 0 ? Weather.source : "—"
                                        color: Expressive.contentTertiaryContainer
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.bodyMedium.size
                                    }
                                }
                            }

                            Text {
                                visible: Weather.notice.length > 0 && Weather.hasData
                                y: 184
                                width: parent.width
                                text: Weather.notice
                                wrapMode: Text.Wrap
                                elide: Text.ElideRight
                                maximumLineCount: 2
                                color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.78)
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.labelMedium.size
                            }

                            Text {
                                visible: Weather.message.length > 0 && Weather.hasData
                                y: 222
                                width: parent.width
                                text: Weather.message
                                elide: Text.ElideRight
                                color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.7)
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                            }
                        }
                    }

                    // Schedule state statistics card (click opens the stats page).
                    Rectangle {
                        id: scheduleStatsCard
                        readonly property var stats: win.monthScheduleStats
                        x: weatherCard.x + weatherCard.width + win.gap
                        y: 0
                        width: Math.max(0, Math.min(Expressive.grid.tileWide * 2 + win.gap,
                                                     flick.width - x))
                        visible: width >= 200
                        height: Expressive.grid.tileLarge
                        radius: Expressive.shapeXl
                        color: Expressive.primaryContainer
                        clip: true

                        MouseArea {
                            id: scheduleCardMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton
                            onClicked: App.openSchedulePage()
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: parent.radius
                            color: Expressive.withAlpha(Expressive.content, 0.06)
                            visible: scheduleCardMouse.containsMouse
                        }

                        Item {
                            anchors.fill: parent
                            anchors.margins: 20

                            Text {
                                id: scheduleCardTitle
                                text: "日程状态"
                                color: Expressive.contentPrimaryContainer
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.titleMedium.size
                                font.weight: Expressive.type.titleMedium.weight
                            }

                            Text {
                                anchors.right: parent.right
                                anchors.top: parent.top
                                text: "\uE76C"
                                color: Expressive.contentPrimaryContainer
                                opacity: 0.7
                                font.family: "Segoe MDL2 Assets"
                                font.pixelSize: 13
                            }

                            Text {
                                anchors.top: scheduleCardTitle.bottom
                                anchors.topMargin: 2
                                text: win.currentDate.getFullYear() + "年"
                                    + (win.currentDate.getMonth() + 1) + "月 · "
                                    + scheduleStatsCard.stats.count + " 个日程"
                                color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.78)
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.labelMedium.size
                            }

                            Text {
                                anchors.top: scheduleCardTitle.bottom
                                anchors.topMargin: 26
                                text: win.formatScheduleMinutes(scheduleStatsCard.stats.totalMin)
                                color: Expressive.contentPrimaryContainer
                                font.family: Expressive.fontFamily
                                font.pixelSize: 34
                                font.weight: 500
                            }

                            Text {
                                visible: scheduleStatsCard.stats.count > 0
                                anchors.right: parent.right
                                anchors.top: scheduleCardTitle.bottom
                                anchors.topMargin: 42
                                text: scheduleStatsCard.stats.activeStates + " 种状态"
                                color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.78)
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.labelMedium.size
                            }

                            Rectangle {
                                visible: scheduleStatsCard.stats.totalMin > 0
                                y: 122
                                width: parent.width
                                height: 10
                                radius: Expressive.shapeFull
                                color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.14)
                                clip: true

                                Row {
                                    width: parent.width
                                    height: parent.height
                                    spacing: 0

                                    Repeater {
                                        model: scheduleStatsCard.stats.segments
                                        delegate: Rectangle {
                                            width: modelData.percent * parent.width
                                            height: parent.height
                                            color: modelData.color
                                        }
                                    }
                                }
                            }

                            Row {
                                visible: scheduleStatsCard.stats.top.length > 0
                                y: 146
                                spacing: 12

                                Repeater {
                                    model: scheduleStatsCard.stats.top
                                    delegate: Row {
                                        spacing: 5

                                        Rectangle {
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 8
                                            height: 8
                                            radius: Expressive.shapeFull
                                            color: modelData.color
                                        }

                                        Text {
                                            text: modelData.label + " "
                                                + Math.round(modelData.percent * 100) + "%"
                                            color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.85)
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: Expressive.type.caption.size
                                        }
                                    }
                                }
                            }

                            Text {
                                visible: scheduleStatsCard.stats.count === 0
                                y: 122
                                width: parent.width
                                text: "还没有日程\n点击查看统计"
                                color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.75)
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                            }

                            Text {
                                anchors.bottom: parent.bottom
                                text: "查看统计"
                                color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.72)
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                            }
                        }
                    }
                }

                Item {
                    visible: App.startPinnedApps.length > 0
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
                            width: flick.width
                            height: Math.max(1, Math.ceil(App.startPinnedApps.length / win.cols))
                                * (win.tileSize + win.gap) - win.gap

                            Repeater {
                                model: App.startPinnedApps
                                delegate: Tile {
                                    x: (index % win.cols) * (win.tileSize + win.gap)
                                    y: Math.floor(index / win.cols) * (win.tileSize + win.gap)
                                    tileSize: "small"
                                    title: modelData.name
                                    iconSource: modelData.iconKey.length > 0
                                        ? "image://icon/" + modelData.iconKey : ""
                                    selected: win.selectedAppId === modelData.appId
                                    onClicked: App.launchApp(modelData.appId)
                                    onRightClicked: (gx, gy) => App.showContextMenu("app", modelData.appId, Math.round(gx), Math.round(gy))
                                }
                            }
                        }
                    }
                }

                Repeater {
                    model: win.groups
                    delegate: Column {
                        width: flick.width
                        spacing: 8

                        Text {
                            text: modelData.group
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                            font.weight: Expressive.type.labelLarge.weight
                        }

                        Item {
                            width: flick.width
                            height: Math.max(1, Math.ceil(modelData.items.length / win.cols))
                                * (win.tileSize + win.gap) - win.gap

                            Repeater {
                                model: modelData.items
                                delegate: Tile {
                                    x: (index % win.cols) * (win.tileSize + win.gap)
                                    y: Math.floor(index / win.cols) * (win.tileSize + win.gap)
                                    tileSize: "small"
                                    title: modelData.name
                                    iconSource: modelData.iconKey.length > 0
                                        ? "image://icon/" + modelData.iconKey : ""
                                    selected: win.selectedAppId === modelData.appId
                                    onClicked: App.launchApp(modelData.appId)
                                    onRightClicked: (gx, gy) => App.showContextMenu("app", modelData.appId, Math.round(gx), Math.round(gy))
                                }
                            }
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
            glyph: "\uE774"
            title: "在互联网搜索「" + win.query + "」"
            subtitle: App.fileSearchStatus.length > 0
                ? "Ctrl+Enter · " + App.fileSearchStatus
                : "Ctrl+Enter 使用默认浏览器打开 Bing 搜索"
            onClicked: App.openWebSearch(win.query)
        }

        Dialog {
            id: powerDialog
            anchors.fill: parent
            hasCancel: true
            onAccepted: App.powerAction(win.powerActionName)
        }
    }

    Connections {
        target: App
        function onFocusSearchRequested() {
            searchBox.forceFocus()
        }
    }

    onVisibleChanged: {
        if (visible) {
            win.query = ""
            win.selectedResultIndex = -1
            searchBox.clear()
            win.selectedAppId = ""
            win.powerMenuOpen = false
            App.searchFiles("")
            if (!Weather.hasData && !Weather.loading)
                Weather.refresh()
            root.forceActiveFocus()
        } else {
            App.searchFiles("")
        }
    }

    onActiveChanged: {
        if (active)
            root.forceActiveFocus()
    }
}
