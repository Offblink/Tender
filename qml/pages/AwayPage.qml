import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    // Sub-page stack: "peers" (trusted devices) → "sessions" → "detail".
    property string view: "peers"
    property bool animating: false
    property bool frontIsA: true
    property string selectedPeerId: ""
    property string selectedExchangeId: ""
    property string requestDraft: ""

    readonly property var bellEase: [0.65, 0.0, 0.35, 1.0]
    readonly property int slideDuration: 160

    readonly property var peers: Away.trustedPeers || []
    readonly property var exchangeList: Away.exchanges || []
    readonly property var deviceRows: buildDeviceRows()
    readonly property var selectedSessions: sessionsFor(selectedPeerId)
    readonly property var currentExchange: {
        var list = Away.exchanges || []
        for (var i = 0; i < list.length; ++i) {
            if (list[i].id === page.selectedExchangeId)
                return list[i]
        }
        return null
    }

    function formatTime(iso) {
        if (!iso || String(iso).length === 0)
            return ""
        var d = new Date(iso)
        if (isNaN(d.getTime()))
            return String(iso)
        var hh = d.getHours() < 10 ? "0" + d.getHours() : "" + d.getHours()
        var mm = d.getMinutes() < 10 ? "0" + d.getMinutes() : "" + d.getMinutes()
        return hh + ":" + mm
    }

    function pad2(n) {
        return n < 10 ? "0" + n : "" + n
    }

    function formatDateTime(iso) {
        if (!iso || String(iso).length === 0)
            return ""
        var d = new Date(iso)
        if (isNaN(d.getTime()))
            return String(iso)
        var now = new Date()
        var date = d.getFullYear() === now.getFullYear()
                ? (d.getMonth() + 1) + "-" + pad2(d.getDate())
                : d.getFullYear() + "-" + pad2(d.getMonth() + 1) + "-" + pad2(d.getDate())
        return date + " " + formatTime(iso)
    }

    function formatBytes(n) {
        n = Number(n || 0)
        if (n < 1024)
            return Math.round(n) + " B"
        var kb = n / 1024
        if (kb < 1024)
            return kb.toFixed(1) + " KB"
        var mb = kb / 1024
        if (mb < 1024)
            return mb.toFixed(1) + " MB"
        return (mb / 1024).toFixed(2) + " GB"
    }

    function peerLabel(id) {
        if (!id || id.length === 0)
            return "未选择"
        var list = Away.trustedPeers || []
        for (var i = 0; i < list.length; ++i) {
            if (list[i].deviceId === id)
                return list[i].name && list[i].name.length > 0 ? list[i].name : id
        }
        var exchanges = Away.exchanges || []
        for (var j = 0; j < exchanges.length; ++j) {
            if (exchanges[j].peerDeviceId === id
                    && exchanges[j].peerName && exchanges[j].peerName.length > 0)
                return exchanges[j].peerName
        }
        return id
    }

    function isTrustedPeer(id) {
        var list = Away.trustedPeers || []
        for (var i = 0; i < list.length; ++i) {
            if (list[i].deviceId === id)
                return true
        }
        return false
    }

    function sessionsFor(peerId) {
        var out = []
        if (!peerId)
            return out
        var list = Away.exchanges || []
        for (var i = 0; i < list.length; ++i) {
            if (list[i].peerDeviceId === peerId)
                out.push(list[i])
        }
        out.sort(function(a, b) {
            var ta = String(a.closedAt || a.createdAt || "")
            var tb = String(b.closedAt || b.createdAt || "")
            if (ta < tb)
                return 1
            if (ta > tb)
                return -1
            return 0
        })
        return out
    }

    function unreadCountFor(peerId) {
        var count = 0
        var list = sessionsFor(peerId)
        for (var i = 0; i < list.length; ++i) {
            if (list[i].unread === true)
                ++count
        }
        return count
    }

    function buildDeviceRows() {
        var out = []
        var trusted = Away.trustedPeers || []
        var seen = {}
        for (var i = 0; i < trusted.length; ++i) {
            out.push({
                deviceId: trusted[i].deviceId,
                name: trusted[i].name,
                trusted: true
            })
            seen[trusted[i].deviceId] = true
        }
        var exchanges = Away.exchanges || []
        for (var j = 0; j < exchanges.length; ++j) {
            var id = exchanges[j].peerDeviceId
            if (!id || seen[id])
                continue
            seen[id] = true
            out.push({
                deviceId: id,
                name: exchanges[j].peerName && exchanges[j].peerName.length > 0
                      ? exchanges[j].peerName : id,
                trusted: false
            })
        }
        return out
    }

    function statusLabel(s) {
        if (s === "closed" || s === "done")
            return "已完成"
        if (s === "failed" || s === "error")
            return "失败"
        if (s === "interrupted")
            return "已中断"
        if (s === "aborted")
            return "已取消"
        if (s === "open")
            return "进行中"
        return s || ""
    }

    function statusColor(s) {
        if (s === "closed")
            return Expressive.primaryLight
        if (s === "open")
            return Expressive.primaryLight
        return Expressive.error
    }

    function messageLabel(t) {
        if (t === "request")
            return "请求"
        if (t === "progress")
            return "进度"
        if (t === "result")
            return "结果"
        if (t === "error")
            return "错误"
        return t || ""
    }

    function exchangeSubtitle(ex) {
        if (!ex)
            return ""
        var dir = ex.role === "requester" ? "我请求" : "请求我"
        return dir + " · " + formatDateTime(ex.closedAt || ex.createdAt)
                + " · " + statusLabel(ex.status)
    }

    function canSend() {
        return Away.apiConfigured
                && isTrustedPeer(selectedPeerId)
                && requestDraft.trim().length > 0
                && !Away.busy
    }

    function sendRequestFrom(edit) {
        if (!canSend())
            return
        var peerId = page.selectedPeerId
        Away.lastPeerId = peerId
        Away.sendRequest(peerId, page.requestDraft.trim())
        page.requestDraft = ""
        if (edit)
            edit.text = ""
    }

    // ---- In-page navigation (mirrors PageWindow's slide + fade) ----
    function componentFor(v) {
        if (v === "sessions")
            return sessionsView
        if (v === "detail")
            return detailView
        return peersView
    }

    function frontLoader() {
        return frontIsA ? loaderA : loaderB
    }

    function backLoader() {
        return frontIsA ? loaderB : loaderA
    }

    function resetLoaders(v) {
        page.animating = false
        slideAnim.stop()
        var front = frontLoader()
        var back = backLoader()
        back.sourceComponent = null
        back.visible = false
        back.enabled = false
        back.x = 0
        back.opacity = 0
        back.z = 0
        front.sourceComponent = componentFor(v)
        front.visible = true
        front.enabled = true
        front.x = 0
        front.opacity = 1
        front.z = 1
        page.view = v
    }

    function snapToActive() {
        page.animating = false
        slideAnim.stop()
        var front = frontLoader()
        var back = backLoader()
        front.x = 0
        front.opacity = 1
        front.visible = true
        front.enabled = true
        front.z = 1
        back.sourceComponent = null
        back.visible = false
        back.enabled = false
        back.x = 0
        back.opacity = 0
        back.z = 0
    }

    function navigateTo(v, direction) {
        if (v === page.view)
            return
        if (page.animating)
            snapToActive()
        if (!page.visible || App.reducedMotion) {
            resetLoaders(v)
            return
        }
        var dir = direction >= 0 ? 1 : -1
        var out = frontLoader()
        var inn = backLoader()
        var offset = dir * page.width * 0.18
        page.frontIsA = !page.frontIsA
        inn.sourceComponent = componentFor(v)
        inn.visible = true
        inn.enabled = false
        inn.z = 1
        inn.x = offset
        inn.opacity = 0
        out.z = 0
        out.enabled = false
        out.x = 0
        out.opacity = 1
        page.view = v
        page.animating = true
        slideOutX.target = out
        slideOutX.from = 0
        slideOutX.to = -offset * 0.6
        slideOutOpacity.target = out
        slideOutOpacity.from = 1
        slideOutOpacity.to = 0
        slideInX.target = inn
        slideInX.from = offset
        slideInX.to = 0
        slideInOpacity.target = inn
        slideInOpacity.from = 0
        slideInOpacity.to = 1
        slideAnim.restart()
    }

    function openPeer(peerId) {
        if (page.animating)
            return
        page.selectedPeerId = peerId
        page.selectedExchangeId = ""
        page.navigateTo("sessions", 1)
    }

    function openSession(exchangeId) {
        if (page.animating)
            return
        page.selectedExchangeId = exchangeId
        Away.markExchangeRead(exchangeId)
        page.navigateTo("detail", 1)
    }

    function handleBack() {
        if (page.animating)
            return
        if (page.view === "detail") {
            page.navigateTo("sessions", -1)
        } else if (page.view === "sessions") {
            page.navigateTo("peers", -1)
        } else {
            App.pageBack()
        }
    }

    function handleToggle(enable) {
        if (!enable) {
            Away.enabled = false
            return
        }
        if (!Away.apiConfigured) {
            App.settingsSection = "away"
            App.openPage("settings")
            return
        }
        if ((Away.trustedPeers || []).length === 0) {
            App.openPage("nearby")
            return
        }
        awayEnableDialog.show("开启离开一下？",
            "开启后，已信任设备可以通过模型请求读取、写入、移动、复制和删除本机文件。默认删除进回收站、覆盖/追加/永久删除前先写前备份，所有操作记录到审计。可随时关闭。",
            "开启", "取消")
    }

    Component.onCompleted: {
        Away.refresh()
        page.resetLoaders("peers")
    }

    ParallelAnimation {
        id: slideAnim
        NumberAnimation {
            id: slideOutX
            property: "x"
            duration: page.slideDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: page.bellEase
        }
        NumberAnimation {
            id: slideOutOpacity
            property: "opacity"
            duration: page.slideDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: page.bellEase
        }
        NumberAnimation {
            id: slideInX
            property: "x"
            duration: page.slideDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: page.bellEase
        }
        NumberAnimation {
            id: slideInOpacity
            property: "opacity"
            duration: page.slideDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: page.bellEase
        }
        onFinished: if (page.animating) page.snapToActive()
    }

    Item {
        id: stackHost
        anchors.fill: parent
        clip: true

        Loader {
            id: loaderA
            width: stackHost.width
            height: stackHost.height
            x: 0
            y: 0
            visible: false
            enabled: false
        }

        Loader {
            id: loaderB
            width: stackHost.width
            height: stackHost.height
            x: 0
            y: 0
            visible: false
            enabled: false
        }
    }

    MouseArea {
        anchors.fill: parent
        z: 10
        visible: page.animating
        enabled: page.animating
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        preventStealing: true
        onWheel: function(wheel) {
            wheel.accepted = true
        }
    }

    Shortcut {
        sequence: "Esc"
        context: Qt.ApplicationShortcut
        enabled: page.visible && !page.animating
                 && !awayEnableDialog.open && !awayClearPeerDialog.open
        onActivated: page.handleBack()
    }

    // ======================= View 0: trusted devices =======================
    Component {
        id: peersView

        Rectangle {
            width: stackHost.width
            height: stackHost.height
            color: Expressive.paper

            Flickable {
                id: peersFlick
                anchors.fill: parent
                contentHeight: Math.max(peersFlick.height, peersCol.height + 80)
                clip: true

                Column {
                    id: peersCol
                    x: 48
                    y: 32
                    width: peersFlick.width - 96
                    spacing: 16

                    PageHeader {
                        width: parent.width
                        title: "离开一下"
                        subtitle: "本地局域网 / 热点直连 · 不跨互联网 · 已信任设备可请求本机文件操作"
                        showBack: true
                        onBackClicked: page.handleBack()
                    }

                    // ---------- Error banner ----------
                    Rectangle {
                        visible: Away.error.length > 0
                        width: peersCol.width
                        height: peersErrorRow.implicitHeight + 24
                        radius: Expressive.shapeLg
                        color: Expressive.withAlpha(Expressive.error, 0.12)
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.error, 0.45)

                        Row {
                            id: peersErrorRow
                            x: 16
                            y: 12
                            width: parent.width - 32
                            spacing: 12
                            TenderText {
                                role: "bodyMedium"
                                width: parent.width - peersErrorClear.width - 12
                                wrapMode: Text.Wrap
                                text: Away.error
                                color: Expressive.error
                            }
                            Button {
                                id: peersErrorClear
                                text: "知道了"
                                buttonRole: 3
                                onClicked: Away.clearError()
                            }
                        }
                    }

                    // ---------- Local notice (requester replied without contacting peer) ----------
                    Rectangle {
                        visible: Away.notice.length > 0
                        width: peersCol.width
                        height: peersNoticeRow.implicitHeight + 24
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerHighLight
                        border.width: 1
                        border.color: Expressive.withAlpha(App.accentColor, 0.45)

                        Row {
                            id: peersNoticeRow
                            x: 16
                            y: 12
                            width: parent.width - 32
                            spacing: 12

                            Column {
                                width: parent.width - peersNoticeClose.width - 12
                                spacing: 4
                                TenderText {
                                    role: "caption"
                                    text: "本地回复（未发送到对端）"
                                    color: Expressive.contentVariantLight
                                    font.weight: 600
                                }
                                TenderText {
                                    role: "bodyMedium"
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    text: Away.notice
                                    color: Expressive.contentLight
                                }
                            }

                            Button {
                                id: peersNoticeClose
                                text: "知道了"
                                buttonRole: 3
                                onClicked: Away.clearNotice()
                            }
                        }
                    }

                    // ---------- Status ----------
                    Rectangle {
                        width: peersCol.width
                        height: statusCol.implicitHeight + 40
                        radius: Expressive.shapeXl
                        color: Expressive.surfaceContainerLowLight
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                        Column {
                            id: statusCol
                            x: 20
                            y: 20
                            width: parent.width - 40
                            spacing: 10

                            Item {
                                width: parent.width
                                height: 40
                                TenderText {
                                    role: "titleMedium"
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "离开一下"
                                    color: Expressive.contentLight
                                }
                                Toggle {
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    checked: Away.enabled
                                    onToggled: (c) => page.handleToggle(c)
                                }
                            }

                            TenderText {
                                role: "bodyMedium"
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: {
                                    if (Away.busy || Away.activePeer.length > 0)
                                        return "处理中 · " + (Away.activePeer.length > 0 ? Away.activePeer : "请求中")
                                    if (!Away.apiConfigured)
                                        return "未配置 API：执行端和请求方助手都不可用。请先在设置中填写 API 地址、模型和 API Key。"
                                    if ((Away.trustedPeers || []).length === 0)
                                        return "需要先配对已信任设备：请到「附近传输」与另一台电脑完成配对。"
                                    if (Away.enabled)
                                        return Away.listening
                                                ? (Away.hotspotActive && Away.hotspotSsid.length > 0
                                                   ? "已开启 · 热点 " + Away.hotspotSsid + " · 等待已信任设备"
                                                   : "已开启 · 等待已信任设备")
                                                : (Away.statusText.length > 0 ? Away.statusText : "正在开启…")
                                    return "已关闭 · 点击右侧开关开启（开启前会确认）"
                                }
                                color: Expressive.contentLight
                            }

                            TenderText {
                                role: "caption"
                                visible: Away.statusText.length > 0 && Away.enabled
                                         && (Away.busy || Away.activePeer.length > 0)
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: Away.statusText
                                color: Expressive.contentVariantLight
                            }

                            Rectangle {
                                visible: Away.enabled
                                width: parent.width
                                height: warnCol.implicitHeight + 20
                                radius: Expressive.shapeLg
                                color: Expressive.withAlpha(Expressive.error, 0.10)
                                border.width: 1
                                border.color: Expressive.withAlpha(Expressive.error, 0.4)

                                Column {
                                    id: warnCol
                                    x: 14
                                    y: 10
                                    width: parent.width - 28
                                    spacing: 2
                                    TenderText {
                                        role: "bodyMedium"
                                        width: parent.width
                                        wrapMode: Text.Wrap
                                        text: "已信任设备可读写删除本机文件"
                                        color: Expressive.error
                                        font.weight: 500
                                    }
                                    TenderText {
                                        role: "caption"
                                        width: parent.width
                                        wrapMode: Text.Wrap
                                        text: "默认删除进回收站、覆盖/追加/永久删除前先写前备份，全部操作记录到审计。"
                                        color: Expressive.contentVariantLight
                                    }
                                }
                            }

                            Row {
                                spacing: 8
                                Button {
                                    text: "配置 API…"
                                    buttonRole: 1
                                    visible: !Away.apiConfigured
                                    onClicked: {
                                        App.settingsSection = "away"
                                        App.openPage("settings")
                                    }
                                }
                                Button {
                                    text: "前往附近传输配对…"
                                    buttonRole: 2
                                    visible: (Away.trustedPeers || []).length === 0
                                    onClicked: App.openPage("nearby")
                                }
                            }
                        }
                    }

                    // ---------- Trusted device list ----------
                    Rectangle {
                        width: peersCol.width
                        height: devicesCol.implicitHeight + 40
                        radius: Expressive.shapeXl
                        color: Expressive.surfaceContainerLowLight
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                        Column {
                            id: devicesCol
                            x: 20
                            y: 20
                            width: parent.width - 40
                            spacing: 10

                            Item {
                                width: parent.width
                                height: 40

                                Row {
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 8
                                    TenderText {
                                        role: "titleMedium"
                                        text: "信任设备"
                                        color: Expressive.contentLight
                                    }
                                    TenderText {
                                        role: "caption"
                                        text: page.peers.length + " 台"
                                        color: Expressive.contentVariantLight
                                    }
                                }
                                Button {
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "刷新"
                                    buttonRole: 3
                                    onClicked: Away.refresh()
                                }
                            }

                            TenderText {
                                visible: page.deviceRows.length === 0
                                role: "bodyMedium"
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: "还没有已信任设备。请先到「附近传输」与对端配对并信任；离开一下只会接受已信任设备的请求。"
                                color: Expressive.contentVariantLight
                            }

                            Repeater {
                                model: page.deviceRows
                                delegate: Rectangle {
                                    readonly property var sessions: page.sessionsFor(modelData.deviceId)
                                    readonly property var latest: sessions.length > 0 ? sessions[0] : null
                                    readonly property int unreadCount: page.unreadCountFor(modelData.deviceId)

                                    width: devicesCol.width
                                    height: peerBody.implicitHeight + 24
                                    radius: Expressive.shapeLg
                                    color: peerMouse.containsMouse
                                           ? Expressive.surfaceContainerHighLight
                                           : "transparent"
                                    border.width: 1
                                    border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.35)

                                    Behavior on color {
                                        ColorAnimation {
                                            duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                                        }
                                    }

                                    MouseArea {
                                        id: peerMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: page.openPeer(modelData.deviceId)
                                    }

                                    Column {
                                        id: peerBody
                                        x: 14
                                        y: 12
                                        width: parent.width - 52
                                        spacing: 3

                                        Row {
                                            spacing: 8
                                            TenderText {
                                                role: "bodyMedium"
                                                text: modelData.name && modelData.name.length > 0
                                                      ? modelData.name : modelData.deviceId
                                                color: Expressive.contentLight
                                                font.weight: 500
                                            }
                                            Rectangle {
                                                visible: unreadCount > 0
                                                width: 8
                                                height: 8
                                                radius: 4
                                                color: Expressive.error
                                                anchors.verticalCenter: parent.verticalCenter
                                            }
                                            TenderText {
                                                visible: unreadCount > 0
                                                role: "caption"
                                                text: unreadCount + " 条新回复"
                                                color: Expressive.error
                                                anchors.verticalCenter: parent.verticalCenter
                                            }
                                            TenderText {
                                                role: "caption"
                                                text: sessions.length + " 条会话"
                                                color: Expressive.contentVariantLight
                                                anchors.verticalCenter: parent.verticalCenter
                                            }
                                            TenderText {
                                                role: "caption"
                                                text: latest ? page.formatDateTime(latest.closedAt || latest.createdAt) : ""
                                                color: Expressive.contentVariantLight
                                                anchors.verticalCenter: parent.verticalCenter
                                            }
                                        }
                                        TenderText {
                                            role: "caption"
                                            text: modelData.deviceId
                                                   + (modelData.trusted ? "" : " · 仅历史（已不在信任设备）")
                                            color: Expressive.contentVariantLight
                                        }
                                        TenderText {
                                            role: "caption"
                                            width: parent.width
                                            elide: Text.ElideRight
                                            text: latest
                                                  ? (latest.summary.length > 0
                                                     ? latest.summary
                                                     : (latest.requestText.length > 0
                                                        ? latest.requestText : "（无总结）"))
                                                  : "还没有会话，点击进入发送请求"
                                            color: Expressive.contentVariantLight
                                        }
                                    }

                                    TenderText {
                                        anchors.right: parent.right
                                        anchors.rightMargin: 14
                                        anchors.verticalCenter: parent.verticalCenter
                                        role: "titleMedium"
                                        text: "›"
                                        color: Expressive.contentVariantLight
                                    }
                                }
                            }
                        }
                    }

                    TenderText {
                        role: "caption"
                        width: peersCol.width
                        wrapMode: Text.Wrap
                        text: "提示：设备链路只走局域网 / 热点直连，不经过互联网；模型请求会发往设置中填写的 API 端点（可填本地端点完全离线）。离开一下只会接受已信任设备的请求，每次操作都会写入审计日志。"
                        color: Expressive.muted
                    }
                }
            }

            ScrollBar {
                target: peersFlick
                anchors.top: peersFlick.top
                anchors.bottom: peersFlick.bottom
                anchors.topMargin: 32
                anchors.bottomMargin: 32
                anchors.right: parent.right
                anchors.rightMargin: 24
            }
        }
    }

    // ======================= View 1: sessions of a device =======================
    Component {
        id: sessionsView

        Rectangle {
            width: stackHost.width
            height: stackHost.height
            color: Expressive.paper

            Flickable {
                id: sessionsFlick
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: composerPanel.top
                contentHeight: Math.max(sessionsFlick.height, sessionsCol.height + 48)
                clip: true

                Column {
                    id: sessionsCol
                    x: 48
                    y: 32
                    width: sessionsFlick.width - 96
                    spacing: 12

                    PageHeader {
                        width: parent.width
                        title: page.peerLabel(page.selectedPeerId)
                        subtitle: page.selectedPeerId + " · " + page.selectedSessions.length + " 条历史会话"
                        showBack: true
                        onBackClicked: page.handleBack()
                    }

                    Item {
                        width: parent.width
                        height: 40

                        TenderText {
                            role: "titleMedium"
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            text: "历史会话"
                            color: Expressive.contentLight
                        }
                        Button {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: "清空该设备会话"
                            buttonRole: 2
                            enabled: page.selectedSessions.length > 0
                            onClicked: awayClearPeerDialog.show("清空该设备会话",
                                "将清空与「" + page.peerLabel(page.selectedPeerId)
                                + "」的全部会话记录（不影响审计日志、写前备份和已接收文件）。是否继续？",
                                "清空", "取消")
                        }
                    }

                    TenderText {
                        visible: page.selectedSessions.length === 0
                        role: "bodyMedium"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "还没有和该设备的会话。在下方输入一条请求开始；每轮结束后会在这里留下总结与时间线。"
                        color: Expressive.contentVariantLight
                    }

                    Repeater {
                        model: page.selectedSessions
                        delegate: Rectangle {
                            readonly property bool selected: modelData.id === page.selectedExchangeId
                            width: sessionsCol.width
                            height: sesRowBody.implicitHeight + 20
                            radius: Expressive.shapeLg
                            color: sesRowMouse.containsMouse
                                   ? Expressive.surfaceContainerHighLight
                                   : Expressive.surfaceContainerLowLight
                            border.width: 1
                            border.color: modelData.unread === true
                                          ? Expressive.withAlpha(Expressive.error, 0.55)
                                          : Expressive.withAlpha(Expressive.outlineVariantLight, 0.35)

                            Behavior on color {
                                ColorAnimation {
                                    duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                                }
                            }

                            MouseArea {
                                id: sesRowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: page.openSession(modelData.id)
                            }

                            Column {
                                id: sesRowBody
                                x: 14
                                y: 10
                                width: parent.width - 28
                                spacing: 3

                                Row {
                                    spacing: 8
                                    TenderText {
                                        role: "caption"
                                        text: modelData.role === "requester" ? "→" : "←"
                                        color: page.statusColor(modelData.status)
                                    }
                                    TenderText {
                                        role: "bodyMedium"
                                        text: modelData.role === "requester" ? "我请求" : "请求我"
                                        color: Expressive.contentLight
                                        font.weight: 500
                                    }
                                    Rectangle {
                                        visible: modelData.unread === true
                                        width: 8
                                        height: 8
                                        radius: 4
                                        color: Expressive.error
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    TenderText {
                                        visible: modelData.unread === true
                                        role: "caption"
                                        text: "新回复"
                                        color: Expressive.error
                                        font.weight: 600
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    TenderText {
                                        role: "caption"
                                        id: statusTag
                                        text: page.statusLabel(modelData.status)
                                        color: page.statusColor(modelData.status)
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    TenderText {
                                        role: "caption"
                                        id: timeTag
                                        text: page.formatDateTime(modelData.closedAt || modelData.createdAt)
                                        color: Expressive.contentVariantLight
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                TenderText {
                                    role: "caption"
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: modelData.summary.length > 0
                                          ? modelData.summary
                                          : (modelData.requestText.length > 0
                                             ? modelData.requestText : "（无总结）")
                                    color: Expressive.contentVariantLight
                                }
                            }
                        }
                    }
                }
            }

            ScrollBar {
                target: sessionsFlick
                anchors.top: sessionsFlick.top
                anchors.bottom: sessionsFlick.bottom
                anchors.topMargin: 32
                anchors.bottomMargin: 16
                anchors.right: parent.right
                anchors.rightMargin: 24
            }

            // ---------- Bottom composer (fixed) ----------
            Rectangle {
                id: composerPanel
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: composerCol.implicitHeight + 32
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: composerCol
                    x: 48
                    y: 16
                    width: parent.width - 96
                    spacing: 8

                    Rectangle {
                        visible: Away.error.length > 0
                        width: parent.width
                        height: sesErrorRow.implicitHeight + 20
                        radius: Expressive.shapeLg
                        color: Expressive.withAlpha(Expressive.error, 0.12)
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.error, 0.45)

                        Row {
                            id: sesErrorRow
                            x: 12
                            y: 10
                            width: parent.width - 24
                            spacing: 10
                            TenderText {
                                role: "bodyMedium"
                                width: parent.width - sesErrorClear.width - 10
                                wrapMode: Text.Wrap
                                text: Away.error
                                color: Expressive.error
                            }
                            Button {
                                id: sesErrorClear
                                text: "知道了"
                                buttonRole: 3
                                onClicked: Away.clearError()
                            }
                        }
                    }

                    Rectangle {
                        visible: Away.notice.length > 0
                        width: parent.width
                        height: sesNoticeRow.implicitHeight + 20
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerHighLight
                        border.width: 1
                        border.color: Expressive.withAlpha(App.accentColor, 0.45)

                        Row {
                            id: sesNoticeRow
                            x: 12
                            y: 10
                            width: parent.width - 24
                            spacing: 10
                            Column {
                                width: parent.width - sesNoticeClose.width - 10
                                spacing: 2
                                TenderText {
                                    role: "caption"
                                    text: "本地回复（未发送到对端）"
                                    color: Expressive.contentVariantLight
                                    font.weight: 600
                                }
                                TenderText {
                                    role: "bodyMedium"
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    text: Away.notice
                                    color: Expressive.contentLight
                                }
                            }
                            Button {
                                id: sesNoticeClose
                                text: "知道了"
                                buttonRole: 3
                                onClicked: Away.clearNotice()
                            }
                        }
                    }

                    TenderText {
                        visible: Away.busy && Away.statusText.length > 0
                        role: "caption"
                        width: parent.width
                        elide: Text.ElideRight
                        text: Away.statusText
                        color: Expressive.primaryLight
                    }

                    Rectangle {
                        width: parent.width
                        height: 92
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerHighLight
                        border.width: sessionEdit.activeFocus ? 1.5 : 0
                        border.color: App.accentColor

                        TextEdit {
                            id: sessionEdit
                            objectName: "awayRequestEdit"
                            anchors.fill: parent
                            anchors.margins: 12
                            color: Expressive.contentLight
                            selectionColor: App.accentColor
                            selectedTextColor: App.onAccentColor
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.body.size
                            wrapMode: TextEdit.Wrap
                            textFormat: TextEdit.PlainText
                            selectByMouse: true
                            clip: true
                            text: page.requestDraft
                            onTextChanged: page.requestDraft = text
                            Keys.onPressed: (event) => {
                                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                        && (event.modifiers & Qt.ControlModifier)) {
                                    page.sendRequestFrom(sessionEdit)
                                    event.accepted = true
                                }
                            }
                        }

                        TenderText {
                            role: "bodyMedium"
                            visible: sessionEdit.text.length === 0
                            anchors.left: parent.left
                            anchors.leftMargin: 16
                            anchors.top: parent.top
                            anchors.topMargin: 12
                            text: "描述想让 " + page.peerLabel(page.selectedPeerId)
                                  + " 执行的文件操作…（Ctrl+Enter 发送）"
                            color: Expressive.contentVariantLight
                        }
                    }

                    Row {
                        width: parent.width
                        spacing: 8

                        Button {
                            text: Away.busy ? "请求中…" : "发送"
                            buttonRole: 1
                            enabled: page.canSend()
                            onClicked: page.sendRequestFrom(sessionEdit)
                        }
                        Button {
                            text: "清空输入"
                            buttonRole: 3
                            enabled: sessionEdit.text.length > 0 && !Away.busy
                            onClicked: {
                                sessionEdit.text = ""
                                page.requestDraft = ""
                            }
                        }
                        TenderText {
                            role: "caption"
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 260
                            elide: Text.ElideRight
                            text: !page.isTrustedPeer(page.selectedPeerId)
                                  ? "该设备已不在信任列表，只能查看历史"
                                  : (!Away.apiConfigured
                                     ? "未配置 API：请先到设置填写 API 地址、模型和 Key"
                                     : (Away.busy ? Away.statusText
                                                   : "以 " + page.peerLabel(page.selectedPeerId) + " 为目标"))
                            color: Expressive.contentVariantLight
                        }
                    }
                }
            }
        }
    }

    // ======================= View 2: one session's history =======================
    Component {
        id: detailView

        Rectangle {
            width: stackHost.width
            height: stackHost.height
            color: Expressive.paper

            Flickable {
                id: detailFlick
                anchors.fill: parent
                contentHeight: Math.max(detailFlick.height, detailCol.height + 80)
                clip: true

                Column {
                    id: detailCol
                    x: 48
                    y: 32
                    width: detailFlick.width - 96
                    spacing: 16

                    PageHeader {
                        width: parent.width
                        title: page.peerLabel(page.selectedPeerId)
                        subtitle: page.exchangeSubtitle(page.currentExchange)
                        showBack: true
                        onBackClicked: page.handleBack()
                    }

                    Rectangle {
                        visible: page.currentExchange !== null
                        width: detailCol.width
                        height: detailInner.implicitHeight + 40
                        radius: Expressive.shapeXl
                        color: Expressive.surfaceContainerLowLight
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                        Column {
                            id: detailInner
                            x: 20
                            y: 20
                            width: parent.width - 40
                            spacing: 10

                            Rectangle {
                                width: parent.width
                                height: sumCol.implicitHeight + 24
                                radius: Expressive.shapeLg
                                color: Expressive.primaryContainer
                                border.width: 1
                                border.color: Expressive.withAlpha(App.accentColor, 0.35)

                                Column {
                                    id: sumCol
                                    x: 14
                                    y: 12
                                    width: parent.width - 28
                                    spacing: 4
                                    TenderText {
                                        role: "caption"
                                        text: "本轮已关闭 · 总结"
                                        color: Expressive.primaryLight
                                        font.weight: 600
                                    }
                                    TenderText {
                                        role: "bodyMedium"
                                        width: parent.width
                                        wrapMode: Text.Wrap
                                        text: page.currentExchange
                                              ? (page.currentExchange.summary.length > 0
                                                 ? page.currentExchange.summary : "（无总结）")
                                              : ""
                                        color: Expressive.contentLight
                                    }
                                }
                            }

                            TenderText {
                                role: "caption"
                                text: "请求"
                                color: Expressive.contentVariantLight
                                font.weight: 600
                            }
                            TenderText {
                                role: "bodyMedium"
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: page.currentExchange
                                      ? (page.currentExchange.requestText.length > 0
                                         ? page.currentExchange.requestText : "（空）")
                                      : ""
                                color: Expressive.contentLight
                            }

                            TenderText {
                                role: "caption"
                                visible: page.currentExchange !== null
                                         && page.currentExchange.messages
                                         && page.currentExchange.messages.length > 0
                                text: "时间线"
                                color: Expressive.contentVariantLight
                                font.weight: 600
                            }

                            Repeater {
                                model: page.currentExchange && page.currentExchange.messages
                                       ? page.currentExchange.messages : []
                                delegate: Rectangle {
                                    width: detailInner.width
                                    height: msgCol.implicitHeight + 16
                                    radius: Expressive.shapeMd
                                    color: Expressive.surfaceContainerHighLight

                                    Column {
                                        id: msgCol
                                        x: 12
                                        y: 8
                                        width: parent.width - 24
                                        spacing: 2

                                        Row {
                                            spacing: 8
                                            TenderText {
                                                role: "caption"
                                                text: page.messageLabel(modelData.type)
                                                color: modelData.type === "error" ? Expressive.error
                                                                                  : Expressive.contentVariantLight
                                                font.weight: 600
                                            }
                                            TenderText {
                                                role: "caption"
                                                text: page.formatTime(modelData.at)
                                                color: Expressive.contentVariantLight
                                            }
                                        }
                                        TenderText {
                                            role: "bodyMedium"
                                            width: parent.width
                                            wrapMode: Text.Wrap
                                            text: modelData.text
                                            color: modelData.type === "error" ? Expressive.error
                                                                              : Expressive.contentLight
                                        }
                                    }
                                }
                            }

                            TenderText {
                                role: "caption"
                                visible: page.currentExchange !== null
                                         && page.currentExchange.actions
                                         && page.currentExchange.actions.length > 0
                                text: "工具操作"
                                color: Expressive.contentVariantLight
                                font.weight: 600
                            }

                            Repeater {
                                model: page.currentExchange && page.currentExchange.actions
                                       ? page.currentExchange.actions : []
                                delegate: Rectangle {
                                    width: detailInner.width
                                    height: actionCol.implicitHeight + 16
                                    radius: Expressive.shapeMd
                                    color: Expressive.surfaceContainerHighLight

                                    Column {
                                        id: actionCol
                                        x: 12
                                        y: 8
                                        width: parent.width - 24
                                        spacing: 3

                                        Row {
                                            spacing: 8
                                            TenderText {
                                                role: "caption"
                                                text: modelData.ok ? "✓" : "✗"
                                                color: modelData.ok ? Expressive.primaryLight : Expressive.error
                                            }
                                            TenderText {
                                                role: "caption"
                                                text: modelData.op
                                                color: Expressive.contentLight
                                                font.weight: 600
                                            }
                                            TenderText {
                                                role: "caption"
                                                text: modelData.ok ? "成功" : "失败"
                                                color: modelData.ok ? Expressive.primaryLight : Expressive.error
                                            }
                                        }
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WrapAnywhere
                                            text: modelData.path
                                            color: Expressive.contentVariantLight
                                            font.family: "Cascadia Mono"
                                            font.pixelSize: Expressive.type.caption.size
                                        }
                                        TenderText {
                                            role: "caption"
                                            visible: modelData.error && modelData.error.length > 0
                                            width: parent.width
                                            wrapMode: Text.Wrap
                                            text: modelData.error
                                            color: Expressive.error
                                        }
                                        Text {
                                            visible: modelData.backupPath && modelData.backupPath.length > 0
                                            width: parent.width
                                            wrapMode: Text.WrapAnywhere
                                            text: "写前备份：" + modelData.backupPath
                                            color: Expressive.contentVariantLight
                                            font.family: "Cascadia Mono"
                                            font.pixelSize: Expressive.type.caption.size
                                        }
                                    }
                                }
                            }

                            TenderText {
                                role: "caption"
                                visible: page.currentExchange !== null
                                         && page.currentExchange.transfers
                                         && page.currentExchange.transfers.length > 0
                                text: "文件传输"
                                color: Expressive.contentVariantLight
                                font.weight: 600
                            }

                            Repeater {
                                model: page.currentExchange && page.currentExchange.transfers
                                       ? page.currentExchange.transfers : []
                                delegate: Rectangle {
                                    width: detailInner.width
                                    height: transferCol.implicitHeight + 16
                                    radius: Expressive.shapeMd
                                    color: Expressive.surfaceContainerHighLight

                                    Column {
                                        id: transferCol
                                        x: 12
                                        y: 8
                                        width: parent.width - 24
                                        spacing: 3

                                        Row {
                                            width: parent.width
                                            spacing: 8
                                            TenderText {
                                                role: "bodyMedium"
                                                width: parent.width - transferStatus.width - 12
                                                elide: Text.ElideMiddle
                                                text: (modelData.direction === "in" ? "↓ 接收 " : "↑ 发送 ")
                                                      + modelData.name
                                                color: Expressive.contentLight
                                            }
                                            TenderText {
                                                role: "caption"
                                                id: transferStatus
                                                text: page.statusLabel(modelData.status)
                                                color: page.statusColor(modelData.status === "done" ? "closed"
                                                                          : (modelData.status === "error" ? "failed" : modelData.status))
                                            }
                                        }
                                        TenderText {
                                            role: "caption"
                                            width: parent.width
                                            elide: Text.ElideMiddle
                                            text: page.formatBytes(modelData.size)
                                                  + (modelData.path && modelData.path.length > 0
                                                     ? " · " + modelData.path : "")
                                            color: Expressive.contentVariantLight
                                        }
                                        Text {
                                            visible: modelData.sha256 && modelData.sha256.length > 0
                                            width: parent.width
                                            elide: Text.ElideMiddle
                                            text: "SHA-256 " + modelData.sha256
                                            color: Expressive.contentVariantLight
                                            font.family: "Cascadia Mono"
                                            font.pixelSize: Expressive.type.caption.size
                                        }
                                    }
                                }
                            }

                            TenderText {
                                role: "caption"
                                visible: page.currentExchange !== null
                                         && page.currentExchange.replyText
                                         && page.currentExchange.replyText.length > 0
                                text: "最终答复"
                                color: Expressive.contentVariantLight
                                font.weight: 600
                            }

                            TenderText {
                                role: "bodyMedium"
                                visible: page.currentExchange !== null
                                         && page.currentExchange.replyText
                                         && page.currentExchange.replyText.length > 0
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: page.currentExchange ? page.currentExchange.replyText : ""
                                color: Expressive.contentLight
                            }
                        }
                    }

                    TenderText {
                        visible: page.currentExchange === null
                        role: "bodyMedium"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "该会话记录已不存在。"
                        color: Expressive.contentVariantLight
                    }
                }
            }

            ScrollBar {
                target: detailFlick
                anchors.top: detailFlick.top
                anchors.bottom: detailFlick.bottom
                anchors.topMargin: 32
                anchors.bottomMargin: 32
                anchors.right: parent.right
                anchors.rightMargin: 24
            }
        }
    }

    ConfirmDialog {
        id: awayEnableDialog
        anchors.fill: parent
        hasCancel: true
        onAccepted: Away.enabled = true
    }

    ConfirmDialog {
        id: awayClearPeerDialog
        anchors.fill: parent
        hasCancel: true
        onAccepted: Away.clearHistoryForPeer(page.selectedPeerId)
    }
}
