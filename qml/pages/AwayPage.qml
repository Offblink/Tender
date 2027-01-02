import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    // Sub-page stack: "peers" (trusted devices) → "sessions" → "detail".
    // detail with empty selectedSessionId is a brand-new session draft.
    property string view: "peers"
    property bool animating: false
    property bool frontIsA: true
    property string selectedPeerId: ""
    property string selectedSessionId: ""
    property string requestDraft: ""
    readonly property var liveReply: Away.liveReply || ({})
    readonly property var remoteLive: Away.remoteLiveReply || ({})

    readonly property var bellEase: [0.65, 0.0, 0.35, 1.0]
    readonly property int slideDuration: 160

    // Streaming "generating…" bubble shared by the local courier (right, mine)
    // and the peer's courier streaming chatDelta frames (left, not mine).
    component LiveBubble: Rectangle {
        id: liveRoot
        property var live: ({})
        property bool mine: true
        property var host: null
        readonly property string entryText: live && live.text ? live.text : ""
        readonly property string reasoningText: live && live.reasoning ? live.reasoning : ""
        readonly property var actionItems: live && live.actions && live.actions.length > 0
                                           ? live.actions : []
        width: Math.min(parent.width * 0.78, 760)
        height: liveCol.implicitHeight + 20
        radius: Expressive.shapeLg
        color: mine ? Expressive.primaryContainer : Expressive.surfaceContainerHighLight
        border.width: 1
        border.color: mine ? Expressive.withAlpha(App.accentColor, 0.35)
                           : Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

        Column {
            id: liveCol
            x: 12
            y: 10
            width: parent.width - 24
            spacing: 4

            Row {
                spacing: 6
                TenderText {
                    role: "caption"
                    text: liveRoot.host
                          ? liveRoot.host.senderLabelFrom(liveRoot.mine ? "me" : "peer", "courier")
                          : ""
                    color: liveRoot.mine ? Expressive.primaryLight : Expressive.contentLight
                    font.weight: 600
                }
                TenderText {
                    role: "caption"
                    text: liveRoot.host
                          ? liveRoot.host.formatDateTime(liveRoot.live ? liveRoot.live.at : "")
                          : ""
                    color: Expressive.contentVariantLight
                }
                TenderText {
                    role: "caption"
                    text: "生成中…"
                    color: liveRoot.mine ? Expressive.primaryLight : Expressive.contentVariantLight
                }
            }

            Text {
                visible: liveRoot.reasoningText.length > 0
                width: parent.width
                wrapMode: Text.Wrap
                maximumLineCount: 8
                elide: Text.ElideRight
                textFormat: Text.RichText
                text: liveRoot.host ? liveRoot.host.renderedMarkdown(liveRoot.reasoningText) : ""
                color: Expressive.contentVariantLight
                font.pixelSize: Expressive.type.caption.size
                onLinkActivated: (link) => {
                    if (liveRoot.host)
                        liveRoot.host.openMarkdownLink(link)
                }
            }

            Repeater {
                model: liveRoot.actionItems
                delegate: Rectangle {
                    id: liveCard
                    readonly property string argsText: modelData.argsText
                        ? modelData.argsText : (modelData.path || "")
                    readonly property string resultText: modelData.resultText
                        ? modelData.resultText
                        : (modelData.ok ? "" : (modelData.error || "操作失败"))
                    width: liveCol.width
                    height: liveActionCol.implicitHeight + 12
                    radius: Expressive.shapeMd
                    color: Expressive.withAlpha(Expressive.content, 0.05)

                    Column {
                        id: liveActionCol
                        x: 8
                        y: 6
                        width: parent.width - 16
                        spacing: 2

                        Row {
                            spacing: 6
                            TenderText {
                                role: "caption"
                                text: modelData.ok ? "✓" : "✗"
                                color: modelData.ok ? Expressive.primaryLight
                                                    : Expressive.error
                            }
                            TenderText {
                                role: "caption"
                                text: liveRoot.host ? liveRoot.host.toolLabel(modelData.op)
                                                    : modelData.op
                                color: Expressive.contentLight
                                font.weight: 600
                            }
                            TenderText {
                                role: "caption"
                                visible: modelData.op && modelData.op.length > 0
                                text: modelData.op
                                color: Expressive.withAlpha(Expressive.content, 0.45)
                            }
                        }
                        Text {
                            visible: liveCard.argsText.length > 0
                            width: parent.width
                            wrapMode: Text.WrapAnywhere
                            maximumLineCount: 1
                            elide: Text.ElideMiddle
                            text: liveCard.argsText
                            color: Expressive.contentVariantLight
                            font.pixelSize: Expressive.type.caption.size
                        }
                        Text {
                            visible: liveCard.resultText.length > 0
                            width: parent.width
                            wrapMode: Text.Wrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                            text: liveCard.resultText
                            color: modelData.ok ? Expressive.contentLight
                                                : Expressive.error
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }
                }
            }

            Text {
                visible: liveRoot.entryText.length === 0
                text: "正在生成…"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Text {
                visible: liveRoot.entryText.length > 0
                width: parent.width
                wrapMode: Text.Wrap
                textFormat: Text.RichText
                text: liveRoot.host ? liveRoot.host.renderedMarkdown(liveRoot.entryText) : ""
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
                onLinkActivated: (link) => {
                    if (liveRoot.host)
                        liveRoot.host.openMarkdownLink(link)
                }
            }
        }
    }

    onVisibleChanged: syncViewingSession()
    onViewChanged: syncViewingSession()
    onSelectedSessionIdChanged: syncViewingSession()

    readonly property var peers: Away.trustedPeers || []
    readonly property var sessionList: Away.sessions || []
    readonly property var deviceRows: buildDeviceRows()
    readonly property var selectedSessions: sessionsForPeer(selectedPeerId)
    readonly property var currentSession: {
        var list = Away.sessions || []
        for (var i = 0; i < list.length; ++i) {
            if (list[i].id === page.selectedSessionId)
                return list[i]
        }
        return null
    }

    function pad2(n) {
        return n < 10 ? "0" + n : "" + n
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
        var sessions = Away.sessions || []
        for (var j = 0; j < sessions.length; ++j) {
            if (sessions[j].peerDeviceId === id
                    && sessions[j].peerName && sessions[j].peerName.length > 0)
                return sessions[j].peerName
        }
        var exchanges = Away.exchanges || []
        for (var k = 0; k < exchanges.length; ++k) {
            if (exchanges[k].peerDeviceId === id
                    && exchanges[k].peerName && exchanges[k].peerName.length > 0)
                return exchanges[k].peerName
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

    function sessionsForPeer(peerId) {
        var out = []
        if (!peerId)
            return out
        var list = Away.sessions || []
        for (var i = 0; i < list.length; ++i) {
            if (list[i].peerDeviceId === peerId)
                out.push(list[i])
        }
        out.sort(function(a, b) {
            var ta = String(a.updatedAt || a.createdAt || "")
            var tb = String(b.updatedAt || b.createdAt || "")
            if (ta < tb)
                return 1
            if (ta > tb)
                return -1
            return 0
        })
        return out
    }

    function unreadCountForPeer(peerId) {
        var count = 0
        var list = sessionsForPeer(peerId)
        for (var i = 0; i < list.length; ++i)
            count += Number(list[i].unreadCount || 0)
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
        var sessions = Away.sessions || []
        for (var j = 0; j < sessions.length; ++j) {
            var id = sessions[j].peerDeviceId
            if (!id || seen[id])
                continue
            seen[id] = true
            out.push({
                deviceId: id,
                name: sessions[j].peerName && sessions[j].peerName.length > 0
                      ? sessions[j].peerName : id,
                trusted: false
            })
        }
        return out
    }

    function senderLabel(msg) {
        if (msg.sender === "me")
            return msg.via === "courier" ? "我的信使" : "我"
        return msg.via === "courier" ? "对方信使" : "对方"
    }

    function senderLabelFrom(sender, via) {
        if (sender === "me")
            return via === "courier" ? "我的信使" : "我"
        return via === "courier" ? "对方信使" : "对方"
    }

    function messageStatusLabel(status) {
        if (status === "sending")
            return "发送中…"
        if (status === "failed")
            return "未送达"
        if (status === "delivered")
            return "已送达"
        return ""
    }

    function transferStatusLabel(status) {
        if (status === "done")
            return "已完成"
        if (status === "error" || status === "failed")
            return "失败"
        return status || ""
    }

    function toolLabel(op) {
        var labels = {
            search_files: "搜索文件",
            list_directory: "查看目录",
            stat_path: "查看文件信息",
            read_file: "读取文件",
            write_file: "写入文件",
            create_directory: "创建目录",
            move_path: "移动",
            copy_path: "复制",
            rename_path: "重命名",
            delete_path: "删除",
            send_files: "发送文件",
            ask_peer: "询问对端"
        }
        return labels[op] || (op && op.length > 0 ? op : "工具")
    }

    function colorHex(c) {
        function h(v) {
            var s = Math.round(Math.max(0, Math.min(1, v)) * 255).toString(16)
            return s.length < 2 ? "0" + s : s
        }
        return "#" + h(c.r) + h(c.g) + h(c.b)
    }

    function renderedMarkdown(md) {
        if (!md || md.length === 0)
            return ""
        return Away.renderMarkdown(String(md),
                                   colorHex(Expressive.primaryLight),
                                   colorHex(Expressive.surfaceContainerLowest),
                                   colorHex(Expressive.contentVariantLight),
                                   colorHex(Expressive.primaryLight))
    }

    function renderedPreview(md) {
        if (!md || md.length === 0)
            return ""
        return Away.renderMarkdownPreview(String(md))
    }

    function openMarkdownLink(link) {
        if (!link)
            return
        var s = String(link).trim()
        if (s.indexOf("http://") === 0 || s.indexOf("https://") === 0
                || s.indexOf("mailto:") === 0)
            Qt.openUrlExternally(s)
    }

    function canSend() {
        return isTrustedPeer(selectedPeerId)
                && requestDraft.trim().length > 0
    }

    function sendFrom(edit) {
        if (!canSend())
            return
        var sid = Away.sendMessage(page.selectedPeerId, page.selectedSessionId,
                                   page.requestDraft.trim())
        if (sid && sid.length > 0) {
            page.selectedSessionId = sid
            page.requestDraft = ""
            if (edit)
                edit.text = ""
        }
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
        page.selectedSessionId = ""
        page.navigateTo("sessions", 1)
    }

    function openSession(sessionId) {
        if (page.animating)
            return
        page.selectedSessionId = sessionId
        Away.markSessionRead(sessionId)
        page.navigateTo("detail", 1)
    }

    function openNewSession() {
        if (page.animating)
            return
        page.selectedSessionId = ""
        page.requestDraft = ""
        page.navigateTo("detail", 1)
    }

    // Jump straight to the chat detail of a specific session (used by the
    // incoming-message notification). Works from any sub-page and even while
    // a slide animation is in flight.
    function openSessionExternal(sessionId, peerDeviceId) {
        var sid = String(sessionId || "")
        if (sid.length === 0)
            return
        var peer = String(peerDeviceId || "")
        if (peer.length === 0) {
            var list = Away.sessions || []
            for (var i = 0; i < list.length; ++i) {
                if (list[i].id === sid) {
                    peer = String(list[i].peerDeviceId || "")
                    break
                }
            }
        }
        page.selectedPeerId = peer
        page.selectedSessionId = sid
        page.requestDraft = ""
        Away.markSessionRead(sid)
        page.resetLoaders("detail")
    }

    function applyOpenRequest() {
        var req = Away.openRequest || ({})
        var sid = req.sessionId ? String(req.sessionId) : ""
        if (sid.length === 0)
            return
        var peer = req.peerDeviceId ? String(req.peerDeviceId) : ""
        Away.clearOpenRequest()
        page.openSessionExternal(sid, peer)
    }

    function viewingSessionId() {
        if (!page.visible || page.view !== "detail" || page.selectedSessionId.length === 0)
            return ""
        return page.selectedSessionId
    }

    function syncViewingSession() {
        App.setAwayViewingSession(page.viewingSessionId())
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
        awayEnableDialog.show("开启信使？",
            "开启后，已信任设备发来的消息会由本机信使自动处理：可通过模型请求读取、写入、移动、复制和删除本机文件。默认删除进回收站、覆盖/追加/永久删除前先写前备份，所有操作记录到审计。关闭信使后仍可正常收发消息，但不会自动处理或回复。可随时关闭。",
            "开启", "取消")
    }

    Component.onCompleted: {
        Away.refresh()
        page.resetLoaders("peers")
        page.applyOpenRequest()
        page.syncViewingSession()
    }

    Component.onDestruction: App.setAwayViewingSession("")

    Connections {
        target: Away
        function onSessionsChanged() {
            if (page.visible && page.view === "detail" && page.selectedSessionId.length > 0)
                Away.markSessionRead(page.selectedSessionId)
        }
        function onOpenRequestChanged() {
            page.applyOpenRequest()
        }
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

                    // ---------- Status / courier switch ----------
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
                                Row {
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 8
                                    TenderText {
                                        role: "caption"
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: Away.enabled ? "信使已开" : "信使关闭"
                                        color: Expressive.contentVariantLight
                                    }
                                    Toggle {
                                        checked: Away.enabled
                                        onToggled: (c) => page.handleToggle(c)
                                    }
                                }
                            }

                            TenderText {
                                role: "bodyMedium"
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: {
                                    if (Away.busy || Away.activePeer.length > 0)
                                        return "处理中 · " + (Away.activePeer.length > 0 ? Away.activePeer : "请求中")
                                    if ((Away.trustedPeers || []).length === 0)
                                        return "需要先配对已信任设备：请到「附近传输」与另一台电脑完成配对。"
                                    if (Away.enabled) {
                                        if (!Away.apiConfigured)
                                            return "信使已开启但未配置 API：请到设置填写 API 地址、模型和 API Key。消息收发不受影响。"
                                        if (Away.listening)
                                            return (Away.hotspotActive && Away.hotspotSsid.length > 0)
                                                    ? "信使已开启 · 热点 " + Away.hotspotSsid + " · 可接收消息"
                                                    : "信使已开启 · 等待已信任设备消息"
                                        return Away.statusText.length > 0 ? Away.statusText : "正在启动消息接收…"
                                    }
                                    if (Away.listening)
                                        return (Away.hotspotActive && Away.hotspotSsid.length > 0)
                                                ? "仅聊天（信使关闭）· 热点 " + Away.hotspotSsid + " · 可接收消息"
                                                : "仅聊天（信使关闭）· 可接收消息，信使不会自动回复"
                                    return Away.statusText.length > 0 ? Away.statusText : "正在启动消息接收…"
                                }
                                color: Expressive.contentLight
                            }

                            TenderText {
                                role: "caption"
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: "消息接收在 Tender 运行期间始终开启，仅接受已信任设备，不需要配置 API。开启信使后，收到的消息会由本机信使自动处理并回复。"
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
                                        text: "信使可读写删除本机文件"
                                        color: Expressive.error
                                        font.weight: 500
                                    }
                                    TenderText {
                                        role: "caption"
                                        width: parent.width
                                        wrapMode: Text.Wrap
                                        text: "默认删除进回收站、覆盖/追加/永久删除前先写前备份，全部操作记录到审计。关闭信使后仍可正常收发消息。"
                                        color: Expressive.contentVariantLight
                                    }
                                }
                            }

                            Row {
                                spacing: 8
                                Button {
                                    text: "配置信使 API…"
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
                                text: "还没有已信任设备。请先到「附近传输」与对端配对并信任；离开一下只会接收已信任设备的消息。"
                                color: Expressive.contentVariantLight
                            }

                            Repeater {
                                model: page.deviceRows
                                delegate: Rectangle {
                                    readonly property var sessions: page.sessionsForPeer(modelData.deviceId)
                                    readonly property var latest: sessions.length > 0 ? sessions[0] : null
                                    readonly property int unreadCount: page.unreadCountForPeer(modelData.deviceId)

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
                                                text: unreadCount + " 条新消息"
                                                color: Expressive.error
                                                anchors.verticalCenter: parent.verticalCenter
                                            }
                                            TenderText {
                                                role: "caption"
                                                text: sessions.length + " 个会话"
                                                color: Expressive.contentVariantLight
                                                anchors.verticalCenter: parent.verticalCenter
                                            }
                                            TenderText {
                                                role: "caption"
                                                text: latest ? page.formatDateTime(latest.updatedAt || latest.createdAt) : ""
                                                color: Expressive.contentVariantLight
                                                anchors.verticalCenter: parent.verticalCenter
                                            }
                                        }
                                        TenderText {
                                            role: "caption"
                                            text: (modelData.deviceId.indexOf("phone:") === 0 ? "手机 · " : "")
                                                   + modelData.deviceId
                                                   + (modelData.trusted ? ""
                                                       : (modelData.deviceId.indexOf("phone:") === 0
                                                           ? " · InTend 手机接入（HTTP）"
                                                           : " · 仅历史（已不在信任设备）"))
                                            color: Expressive.contentVariantLight
                                        }
                                        Text {
                                            width: parent.width
                                            elide: Text.ElideRight
                                            wrapMode: Text.NoWrap
                                            maximumLineCount: 1
                                            text: latest && latest.lastText && latest.lastText.length > 0
                                                  ? page.senderLabelFrom(latest.lastSender, latest.lastVia)
                                                    + "：" + page.renderedPreview(latest.lastText)
                                                  : "还没有会话，点击查看并新建会话"
                                            color: Expressive.contentVariantLight
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: Expressive.type.caption.size
                                            font.weight: Expressive.type.caption.weight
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
                        text: "提示：设备链路只走局域网 / 热点直连，不经过互联网。聊天不需要 API；打开信使后，收到的消息会由设置中配置的模型端点处理（可填本地端点完全离线），每次文件操作都会写入审计日志。"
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
                anchors.fill: parent
                contentHeight: Math.max(sessionsFlick.height, sessionsCol.height + 80)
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
                        subtitle: page.selectedPeerId + " · " + page.selectedSessions.length + " 个会话"
                        showBack: true
                        onBackClicked: page.handleBack()
                    }

                    Item {
                        width: parent.width
                        height: 44

                        TenderText {
                            role: "titleMedium"
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            text: "会话"
                            color: Expressive.contentLight
                        }
                        Row {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8

                            Button {
                                objectName: "awayNewSession"
                                text: "新建会话"
                                buttonRole: 1
                                enabled: page.isTrustedPeer(page.selectedPeerId)
                                onClicked: page.openNewSession()
                            }
                            Button {
                                text: "清空该设备会话"
                                buttonRole: 2
                                enabled: page.selectedSessions.length > 0
                                onClicked: awayClearPeerDialog.show("清空该设备会话",
                                    "将清空与「" + page.peerLabel(page.selectedPeerId)
                                    + "」的全部会话记录（不影响审计日志、写前备份和已接收文件）。是否继续？",
                                    "清空", "取消")
                            }
                        }
                    }

                    TenderText {
                        visible: page.selectedSessions.length === 0
                        role: "bodyMedium"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "还没有会话。点击右上角「新建会话」开始；新建的会话对对方信使没有任何历史上下文。"
                        color: Expressive.contentVariantLight
                    }

                    Repeater {
                        model: page.selectedSessions
                        delegate: Rectangle {
                            readonly property int unreadCount: Number(modelData.unreadCount || 0)
                            width: sessionsCol.width
                            height: sesRowBody.implicitHeight + 20
                            radius: Expressive.shapeLg
                            color: sesRowMouse.containsMouse
                                   ? Expressive.surfaceContainerHighLight
                                   : Expressive.surfaceContainerLowLight
                            border.width: 1
                            border.color: unreadCount > 0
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
                                        text: unreadCount + " 条未读"
                                        color: Expressive.error
                                        font.weight: 600
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    TenderText {
                                        role: "caption"
                                        text: Number(modelData.messageCount || 0) + " 条消息"
                                        color: Expressive.contentVariantLight
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    TenderText {
                                        role: "caption"
                                        text: page.formatDateTime(modelData.updatedAt || modelData.createdAt)
                                        color: Expressive.contentVariantLight
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                Text {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    wrapMode: Text.NoWrap
                                    maximumLineCount: 1
                                    text: page.senderLabelFrom(modelData.lastSender, modelData.lastVia)
                                          + "：" + (modelData.lastText && modelData.lastText.length > 0
                                             ? page.renderedPreview(modelData.lastText) : "（空）")
                                    color: Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.bodyMedium.size
                                    font.weight: Expressive.type.bodyMedium.weight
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
                anchors.bottomMargin: 32
                anchors.right: parent.right
                anchors.rightMargin: 24
            }
        }
    }

    // ======================= View 2: chat session =======================
    Component {
        id: detailView

        Rectangle {
            width: stackHost.width
            height: stackHost.height
            color: Expressive.paper

            Flickable {
                id: detailFlick
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: composerPanel.top
                contentHeight: Math.max(detailFlick.height, detailCol.height + 48)
                clip: true
                // Follow new / streaming content while pinned to the bottom;
                // leave the viewport alone once the user scrolls away.
                property bool followBottom: true
                function scrollToBottom() {
                    contentY = Math.max(0, contentHeight - height)
                }
                function isAtBottom() {
                    return contentY >= Math.max(0, contentHeight - height) - 24
                }
                onContentHeightChanged: {
                    if (followBottom)
                        scrollToBottom()
                }
                onContentYChanged: {
                    followBottom = isAtBottom()
                }

                Column {
                    id: detailCol
                    x: 48
                    y: 32
                    width: detailFlick.width - 96
                    spacing: 14

                    PageHeader {
                        width: parent.width
                        title: page.peerLabel(page.selectedPeerId)
                        subtitle: page.currentSession
                                  ? (Number(page.currentSession.messageCount || 0) + " 条消息 · "
                                     + page.formatDateTime(page.currentSession.updatedAt
                                                           || page.currentSession.createdAt))
                                  : "新会话 · 对方信使没有历史上下文"
                        showBack: true
                        onBackClicked: page.handleBack()
                    }

                    TenderText {
                        visible: page.currentSession === null
                              || !page.currentSession.messages
                              || page.currentSession.messages.length === 0
                        role: "bodyMedium"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: page.currentSession === null
                              ? "发送第一条消息开始新会话。新会话对对方信使没有任何历史上下文；在已有会话里继续发送时，对方信使会带上本会话之前的消息。"
                              : "该会话还没有消息。"
                        color: Expressive.contentVariantLight
                    }

                    Repeater {
                        model: page.currentSession && page.currentSession.messages
                               ? page.currentSession.messages : []
                        delegate: Item {
                            id: bubbleItem
                            readonly property bool mine: modelData.sender === "me"
                            readonly property int actionCount: modelData.actions ? modelData.actions.length : 0
                            readonly property int transferCount: modelData.transfers ? modelData.transfers.length : 0
                            property bool reasoningOpen: false
                            width: detailCol.width
                            height: bubble.height

                            Rectangle {
                                id: bubble
                                x: mine ? parent.width - width : 0
                                width: Math.min(parent.width * 0.78, 760)
                                height: bubbleCol.implicitHeight + 20
                                radius: Expressive.shapeLg
                                color: mine ? Expressive.primaryContainer
                                            : Expressive.surfaceContainerHighLight
                                border.width: 1
                                border.color: mine
                                              ? Expressive.withAlpha(App.accentColor, 0.35)
                                              : Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                                Column {
                                    id: bubbleCol
                                    x: 12
                                    y: 10
                                    width: parent.width - 24
                                    spacing: 4

                                    Row {
                                        spacing: 6
                                        Rectangle {
                                            visible: !mine && modelData.unread === true
                                            width: 7
                                            height: 7
                                            radius: 3.5
                                            color: Expressive.error
                                            anchors.verticalCenter: parent.verticalCenter
                                        }
                                        TenderText {
                                            role: "caption"
                                            text: page.senderLabel(modelData)
                                            color: mine ? Expressive.primaryLight : Expressive.contentLight
                                            font.weight: 600
                                        }
                                        TenderText {
                                            role: "caption"
                                            text: page.formatDateTime(modelData.at)
                                            color: Expressive.contentVariantLight
                                        }
                                        TenderText {
                                            visible: mine && modelData.status && modelData.status.length > 0
                                            role: "caption"
                                            text: page.messageStatusLabel(modelData.status)
                                            color: modelData.status === "failed"
                                                   ? Expressive.error : Expressive.contentVariantLight
                                        }
                                        Button {
                                            visible: mine && modelData.status === "failed"
                                            text: "重试"
                                            buttonRole: 2
                                            height: 28
                                            anchors.verticalCenter: parent.verticalCenter
                                            onClicked: Away.retryMessage(page.selectedSessionId, modelData.id)
                                        }
                                    }

                                    // 思维链（模型返回 reasoning_content / reasoning 时展示，默认折叠）
                                    Column {
                                        visible: modelData.reasoning && modelData.reasoning.length > 0
                                        width: parent.width
                                        spacing: 4

                                        Rectangle {
                                            width: parent.width
                                            height: 28
                                            radius: Expressive.shapeMd
                                            color: Expressive.withAlpha(Expressive.content, 0.06)

                                            Row {
                                                x: 10
                                                anchors.verticalCenter: parent.verticalCenter
                                                spacing: 6
                                                TenderText {
                                                    role: "caption"
                                                    text: "思维链"
                                                    color: Expressive.contentVariantLight
                                                    font.weight: 600
                                                }
                                                TenderText {
                                                    role: "caption"
                                                    text: bubbleItem.reasoningOpen ? "收起" : "展开"
                                                    color: Expressive.contentVariantLight
                                                }
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: bubbleItem.reasoningOpen = !bubbleItem.reasoningOpen
                                            }
                                        }

                                        Text {
                                            visible: bubbleItem.reasoningOpen
                                            width: parent.width
                                            wrapMode: Text.Wrap
                                            textFormat: Text.RichText
                                            text: page.renderedMarkdown(modelData.reasoning)
                                            color: Expressive.contentVariantLight
                                            font.pixelSize: Expressive.type.caption.size
                                            onLinkActivated: (link) => page.openMarkdownLink(link)
                                        }
                                    }

                                    // 工具调用卡片（每个调用一张卡：中文动作名 / 状态 / 耗时 / 人类可读参数与结果）
                                    Repeater {
                                        model: modelData.actions && modelData.actions.length > 0
                                               ? modelData.actions : []
                                        delegate: Rectangle {
                                            id: toolCard
                                            readonly property string displayArgs: modelData.argsText
                                                ? modelData.argsText
                                                : (modelData.path && modelData.path.length > 0
                                                   ? modelData.path : "")
                                            readonly property string displayResult: modelData.resultText
                                                ? modelData.resultText
                                                : (modelData.ok ? "" : (modelData.error || "操作失败"))
                                            readonly property bool expandable: displayResult.length > 120
                                            property bool toolOpen: false
                                            width: bubbleCol.width
                                            height: toolCardCol.implicitHeight + 16
                                            radius: Expressive.shapeMd
                                            color: Expressive.withAlpha(Expressive.content, 0.05)
                                            border.width: 1
                                            border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                                            MouseArea {
                                                anchors.fill: parent
                                                enabled: toolCard.expandable
                                                cursorShape: toolCard.expandable ? Qt.PointingHandCursor : Qt.ArrowCursor
                                                onClicked: toolCard.toolOpen = !toolCard.toolOpen
                                            }

                                            Column {
                                                id: toolCardCol
                                                x: 10
                                                y: 8
                                                width: parent.width - 20
                                                spacing: 3

                                                Row {
                                                    spacing: 6
                                                    TenderText {
                                                        role: "caption"
                                                        text: modelData.ok ? "✓" : "✗"
                                                        color: modelData.ok ? Expressive.primaryLight : Expressive.error
                                                    }
                                                    TenderText {
                                                        role: "caption"
                                                        text: page.toolLabel(modelData.op)
                                                        color: Expressive.contentLight
                                                        font.weight: 600
                                                    }
                                                    TenderText {
                                                        visible: modelData.op && modelData.op.length > 0
                                                        role: "caption"
                                                        text: modelData.op
                                                        color: Expressive.withAlpha(Expressive.content, 0.45)
                                                    }
                                                    TenderText {
                                                        visible: Number(modelData.elapsedMs || 0) > 0
                                                        role: "caption"
                                                        text: Number(modelData.elapsedMs || 0) + " ms"
                                                        color: Expressive.contentVariantLight
                                                    }
                                                }

                                                Text {
                                                    visible: toolCard.displayArgs.length > 0
                                                    width: parent.width
                                                    wrapMode: Text.WrapAnywhere
                                                    maximumLineCount: 2
                                                    elide: Text.ElideMiddle
                                                    text: toolCard.displayArgs
                                                    color: Expressive.contentVariantLight
                                                    font.pixelSize: Expressive.type.caption.size
                                                }

                                                Text {
                                                    visible: toolCard.displayResult.length > 0
                                                    width: parent.width
                                                    wrapMode: Text.Wrap
                                                    maximumLineCount: toolCard.expandable && !toolCard.toolOpen ? 4 : 1000
                                                    elide: Text.ElideRight
                                                    text: toolCard.displayResult
                                                    color: modelData.ok ? Expressive.contentLight : Expressive.error
                                                    font.pixelSize: Expressive.type.caption.size
                                                }

                                                TenderText {
                                                    visible: toolCard.expandable
                                                    role: "caption"
                                                    text: toolCard.toolOpen ? "收起" : "展开"
                                                    color: Expressive.withAlpha(Expressive.content, 0.55)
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

                                    Text {
                                        width: parent.width
                                        wrapMode: Text.Wrap
                                        textFormat: Text.RichText
                                        text: page.renderedMarkdown(modelData.text)
                                        color: Expressive.contentLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.bodyMedium.size
                                        onLinkActivated: (link) => page.openMarkdownLink(link)
                                    }

                                    Repeater {
                                        model: modelData.transfers && modelData.transfers.length > 0
                                               ? modelData.transfers : []
                                        delegate: Column {
                                            width: bubbleCol.width
                                            spacing: 1
                                            TenderText {
                                                role: "caption"
                                                width: parent.width
                                                elide: Text.ElideMiddle
                                                text: (modelData.direction === "in" ? "↓ 接收 " : "↑ 发送 ")
                                                      + modelData.name + " · " + page.formatBytes(modelData.size)
                                                      + " · " + page.transferStatusLabel(modelData.status)
                                                color: Expressive.contentLight
                                            }
                                            TenderText {
                                                visible: modelData.path && modelData.path.length > 0
                                                role: "caption"
                                                width: parent.width
                                                elide: Text.ElideMiddle
                                                text: modelData.path
                                                color: Expressive.contentVariantLight
                                            }
                                            Button {
                                                visible: modelData.direction === "in"
                                                         && modelData.status === "done"
                                                         && modelData.path && modelData.path.length > 0
                                                height: 28
                                                text: "打开文件夹"
                                                buttonRole: 2
                                                onClicked: App.openFileLocation(modelData.path)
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
                            }
                        }
                    }

                    // Remote courier streaming reply (peer's chatDelta frames;
                    // replaced by the stored peer message when the final chat lands)
                    Item {
                        id: remoteLiveItem
                        readonly property bool active: !!page.remoteLive.sessionId
                                                       && page.remoteLive.sessionId === page.selectedSessionId
                        visible: active
                        width: detailCol.width
                        height: active ? remoteLiveBox.height : 0

                        LiveBubble {
                            id: remoteLiveBox
                            x: 0
                            live: page.remoteLive
                            mine: false
                            host: page
                        }
                    }

                    // Local courier streaming reply (replaced by the stored bubble when done)
                    Item {
                        id: liveBubbleItem
                        readonly property bool active: !!page.liveReply.sessionId
                                                       && page.liveReply.sessionId === page.selectedSessionId
                        visible: active
                        width: detailCol.width
                        height: active ? liveBubble.height : 0

                        LiveBubble {
                            id: liveBubble
                            x: parent.width - width
                            live: page.liveReply
                            mine: true
                            host: page
                        }
                    }
                }
            }

            ScrollBar {
                target: detailFlick
                anchors.top: detailFlick.top
                anchors.bottom: detailFlick.bottom
                anchors.topMargin: 32
                anchors.bottomMargin: 16
                anchors.right: parent.right
                anchors.rightMargin: 24
            }

            // ---------- Bottom composer (fixed, only on the chat page) ----------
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
                                    page.sendFrom(sessionEdit)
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
                            text: page.currentSession !== null
                                  ? "在本次会话中继续…（Ctrl+Enter 发送）"
                                  : "描述想让 " + page.peerLabel(page.selectedPeerId)
                                    + " 执行的文件操作…（Ctrl+Enter 发送）"
                            color: Expressive.contentVariantLight
                        }
                    }

                    Row {
                        width: parent.width
                        spacing: 8

                        Button {
                            text: "发送"
                            buttonRole: 1
                            enabled: page.canSend()
                            onClicked: page.sendFrom(sessionEdit)
                        }
                        Button {
                            text: "清空输入"
                            buttonRole: 3
                            enabled: sessionEdit.text.length > 0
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
                                  : (page.currentSession !== null
                                     ? "当前会话 · 对方信使可看到本会话上文"
                                     : "新会话 · 对方信使看不到之前任何上下文")
                            color: Expressive.contentVariantLight
                        }
                    }
                }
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
        onAccepted: Away.clearSessionsForPeer(page.selectedPeerId)
    }
}
