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
    readonly property string topError: Away.error.length > 0
                                        ? Away.error
                                        : (Nearby.error.length > 0 ? Nearby.error : "")
    readonly property string composerError: Away.error.length > 0
                                             ? Away.error
                                             : (Nearby.error.length > 0 ? Nearby.error : "")
    property string forgetPeerId: ""
    property string deleteSessionId: ""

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

    function peerSubtitle(id, sessionCount) {
        var label = id && id.indexOf("phone:") === 0 ? "手机" : (id || "")
        return label + " · " + sessionCount + " 个会话"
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
            var fa = a.favorite ? 1 : 0
            var fb = b.favorite ? 1 : 0
            if (fa !== fb)
                return fb - fa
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
                trusted: true,
                online: page.nearbyDeviceOnline(trusted[i].deviceId)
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
                trusted: false,
                online: page.nearbyDeviceOnline(id)
            })
        }
        var devices = Nearby.devices || []
        for (var k = 0; k < devices.length; ++k) {
            var did = devices[k].deviceId
            if (!did || seen[did])
                continue
            seen[did] = true
            out.push({
                deviceId: did,
                name: devices[k].name && devices[k].name.length > 0 ? devices[k].name : did,
                trusted: false,
                discovered: true,
                online: true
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
        if (status === "sending")
            return "发送中…"
        if (status === "waiting")
            return "等待中…"
        if (status === "transferring")
            return "传输中…"
        if (status === "verifying")
            return "校验中…"
        return status || ""
    }

    function nearbyDeviceOnline(deviceId) {
        var list = Nearby.devices || []
        for (var i = 0; i < list.length; ++i) {
            if (list[i].deviceId === deviceId)
                return true
        }
        return false
    }

    // Live progress entry for an in-flight outgoing file transfer.
    function liveTransfer(name) {
        if (Nearby.role !== "send" || !Nearby.busy)
            return null
        var list = Nearby.transfers || []
        for (var i = 0; i < list.length; ++i) {
            if (list[i].name === name)
                return list[i]
        }
        return null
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

    function canSendFile() {
        return isTrustedPeer(selectedPeerId)
                && selectedPeerId.indexOf("phone:") !== 0
    }

    function pickAndSendFile() {
        if (!canSendFile())
            return
        if (Nearby.error.length > 0)
            Nearby.clearError()
        App.openPicker("openFile", "", "", "away.send")
    }

    function sendPickedFile(path) {
        if (!path || !canSendFile())
            return
        if (Nearby.error.length > 0)
            Nearby.clearError()
        var sid = Away.beginFileSend(page.selectedPeerId, page.selectedSessionId, [path])
        if (sid && sid.length > 0)
            page.selectedSessionId = sid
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

    function openRenameSession(sessionId, currentTitle) {
        awayRenameDialog.show(sessionId, currentTitle || "")
    }

    function confirmDeleteSession(sessionId) {
        page.deleteSessionId = sessionId
        awayDeleteSessionDialog.show("删除会话",
            "会话和其中的消息会从这台电脑上移除，无法恢复。", "删除", "取消")
    }

    function sessionExists(sessionId) {
        var list = Away.sessions || []
        for (var i = 0; i < list.length; ++i) {
            if (list[i].id === sessionId)
                return true
        }
        return false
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
        awayEnableDialog.show("开启离开一下？",
            "开启后，已信任设备发来的消息会由本机信使自动处理：可通过模型请求读取、写入、移动、复制和删除本机文件。默认删除进回收站、覆盖/追加/永久删除前先写前备份，所有操作记录到审计。关闭离开一下后仍可正常收发消息，但不会自动处理或回复。可随时关闭。",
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
            if (!page.visible || page.view !== "detail" || page.selectedSessionId.length === 0)
                return
            if (!page.sessionExists(page.selectedSessionId)) {
                // The open session was deleted (here or from the phone): leave the chat.
                page.selectedSessionId = ""
                page.navigateTo("sessions", -1)
                return
            }
            Away.markSessionRead(page.selectedSessionId)
        }
        function onOpenRequestChanged() {
            page.applyOpenRequest()
        }
    }

    Connections {
        target: App
        function onPickerResult(requester, accepted, path) {
            if (requester === "away.send" && accepted && path.length > 0)
                page.sendPickedFile(path)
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
                 && !awayForgetPeerDialog.open && !awayRenameDialog.open
                 && !awayDeleteSessionDialog.open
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
                        title: "附近"
                        showBack: true
                        onBackClicked: page.handleBack()
                    }

                    // ---------- Error banner ----------
                    Rectangle {
                        visible: page.topError.length > 0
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
                                text: page.topError
                                color: Expressive.error
                            }
                            Button {
                                id: peersErrorClear
                                text: "知道了"
                                buttonRole: 3
                                onClicked: {
                                    Away.clearError()
                                    Nearby.clearError()
                                }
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
                                    text: "附近"
                                    color: Expressive.contentLight
                                }
                                Row {
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 6
                                    TenderText {
                                        role: "caption"
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "离开一下"
                                        color: Expressive.contentVariantLight
                                    }
                                    Toggle {
                                        objectName: "awayEnabledToggle"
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
                                    if (Nearby.busy) {
                                        var roleText = Nearby.role === "send" ? "正在发送文件" : "正在接收文件"
                                        return roleText + " · " + (Nearby.statusText.length > 0 ? Nearby.statusText : "传输中")
                                    }
                                    if ((Away.trustedPeers || []).length === 0) {
                                        var nearbyEmpty = Nearby.presenceActive
                                                ? "附近传输始终开启 · 正在自动发现附近设备"
                                                : "附近传输始终开启 · 正在准备发现…"
                                        return nearbyEmpty + " · 让另一台电脑运行 Tender 并靠近，收发一次后自动信任"
                                    }
                                    if (Away.busy || Away.activePeer.length > 0)
                                        return "处理中 · " + (Away.activePeer.length > 0 ? Away.activePeer : "请求中")
                                    if (Away.enabled) {
                                        if (!Away.apiConfigured)
                                            return "离开一下已开启但未配置 API：请到设置填写 API 地址、模型和 API Key。消息收发不受影响。"
                                        if (Away.listening)
                                            return (Away.hotspotActive && Away.hotspotSsid.length > 0)
                                                    ? "离开一下已开启 · 热点 " + Away.hotspotSsid + " · 可接收消息"
                                                    : "离开一下已开启 · 等待已信任设备消息"
                                        return Away.statusText.length > 0 ? Away.statusText : "正在启动消息接收…"
                                    }
                                    if (Away.listening)
                                        return (Away.hotspotActive && Away.hotspotSsid.length > 0)
                                                ? "仅聊天（离开一下关闭）· 热点 " + Away.hotspotSsid + " · 可接收消息"
                                                : "仅聊天（离开一下关闭）· 可接收消息，信使不会自动回复"
                                    return Away.statusText.length > 0 ? Away.statusText : "正在启动消息接收…"
                                }
                                color: Expressive.contentLight
                            }

                            TenderText {
                                role: "caption"
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: "附近传输始终开启：靠近的设备会自动出现，点进会话即可聊天或点右侧「发送文件」收发大文件（对方无需确认）。消息接收仅限已信任设备；开启离开一下后，消息由信使自动处理并回复。"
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
                                        text: "离开一下可读写删除本机文件"
                                        color: Expressive.error
                                        font.weight: 500
                                    }
                                    TenderText {
                                        role: "caption"
                                        width: parent.width
                                        wrapMode: Text.Wrap
                                        text: "默认删除进回收站、覆盖/追加/永久删除前先写前备份，全部操作记录到审计。关闭离开一下后仍可正常收发消息。"
                                        color: Expressive.contentVariantLight
                                    }
                                }
                            }

                            Row {
                                spacing: 8
                                Button {
                                    text: "配置离开一下 API…"
                                    buttonRole: 1
                                    visible: !Away.apiConfigured
                                    onClicked: {
                                        App.settingsSection = "away"
                                        App.openPage("settings")
                                    }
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
                                text: "还没有已信任设备。让另一台电脑运行 Tender 并靠近，收发一次文件或消息会自动信任并出现在这里。"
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
                                        enabled: modelData.trusted || sessions.length > 0
                                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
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
                                                      && modelData.name !== modelData.deviceId
                                                      ? modelData.name
                                                      : (modelData.deviceId.indexOf("phone:") === 0
                                                         ? "手机" : modelData.deviceId)
                                                color: Expressive.contentLight
                                                font.weight: 500
                                            }
                                            TenderText {
                                                visible: modelData.online === true
                                                role: "caption"
                                                text: "在线"
                                                color: Expressive.primaryLight
                                                anchors.verticalCenter: parent.verticalCenter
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
                                            text: modelData.deviceId.indexOf("phone:") === 0
                                                  ? "手机"
                                                  : modelData.deviceId
                                                    + (modelData.trusted ? ""
                                                        : (modelData.discovered === true
                                                            ? " · 附近的设备（收发一次后自动信任）"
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
                                                  : (modelData.discovered === true
                                                     ? "靠近的设备 · 收发一次文件或消息后自动信任"
                                                     : "还没有会话，点击查看并新建会话")
                                            color: Expressive.contentVariantLight
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: Expressive.type.caption.size
                                            font.weight: Expressive.type.caption.weight
                                        }
                                    }

                                    Button {
                                        visible: modelData.trusted === true
                                                 && modelData.deviceId.indexOf("phone:") !== 0
                                        anchors.right: parent.right
                                        anchors.rightMargin: 30
                                        anchors.verticalCenter: parent.verticalCenter
                                        height: 28
                                        text: "忘记"
                                        buttonRole: 3
                                        onClicked: {
                                            page.forgetPeerId = modelData.deviceId
                                            awayForgetPeerDialog.show("忘记设备",
                                                "将忘记「" + (modelData.name && modelData.name.length > 0 ? modelData.name : modelData.deviceId)
                                                + "」。之后它不能再向你发消息或文件，直到再次收发一次自动重新信任。是否继续？",
                                                "忘记", "取消")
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

                    // ---------- 附近传输（模式：自动发现 / 接收 / 进度） ----------
                    Rectangle {
                        visible: true
                        width: peersCol.width
                        height: nearbyCol.implicitHeight + 40
                        radius: Expressive.shapeXl
                        color: Expressive.surfaceContainerLowLight
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                        Column {
                            id: nearbyCol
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
                                    text: "附近传输"
                                    color: Expressive.contentLight
                                }
                                Row {
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 8
                                    TenderText {
                                        role: "caption"
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: Nearby.presenceActive ? "正在自动发现附近设备…"
                                              : (Nearby.busy ? "传输中 · 发现已暂停" : "自动发现已暂停")
                                        color: Expressive.contentVariantLight
                                    }
                                    Button {
                                        visible: Nearby.busy
                                        text: "取消"
                                        buttonRole: 3
                                        onClicked: Nearby.cancelCurrent()
                                    }
                                }
                            }

                            TenderText {
                                role: "bodyMedium"
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: {
                                    if (Nearby.busy) {
                                        if (Nearby.state === "discovering")
                                            return Nearby.sendTargetId.length > 0
                                                   ? (Nearby.statusText.length > 0 ? Nearby.statusText : "正在通知目标设备自动开启接收…")
                                                   : "正在扫描附近接收端…"
                                        if (Nearby.state === "joining")
                                            return "正在加入接收端热点（会暂时断开当前 Wi-Fi）…"
                                        if (Nearby.state === "connecting")
                                            return "正在连接接收端 " + Nearby.hostIp + " …"
                                        if (Nearby.listening)
                                            return Nearby.peerName.length > 0
                                                   ? "与 " + Nearby.peerName + " 连接中 · " + Nearby.statusText
                                                   : "等待发送端连接…"
                                        return Nearby.statusText
                                    }
                                    if (Nearby.state === "done" && Nearby.summaryText.length > 0)
                                        return Nearby.summaryText + (Nearby.role === "send" && !Nearby.wifiRestored ? " · 原 Wi-Fi 未恢复，请手动连接" : "")
                                    return "始终开启：附近设备选中这台电脑发送时，会自动开启热点并接收，无需任何操作；在会话里点「发送文件」即可发文件给对方。"
                                }
                                color: Expressive.contentVariantLight
                            }

                            Row {
                                width: parent.width
                                spacing: 12
                                TenderText {
                                    role: "bodyMedium"
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "接收目录"
                                    color: Expressive.contentVariantLight
                                }
                                TenderText {
                                    role: "caption"
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - nearbyDirBtn.width - 110
                                    elide: Text.ElideMiddle
                                    text: Nearby.receiveDir
                                    color: Expressive.contentLight
                                }
                                Button {
                                    id: nearbyDirBtn
                                    text: "更改…"
                                    buttonRole: 2
                                    enabled: !Nearby.busy
                                    onClicked: App.openPicker("pickFolder", "", Nearby.receiveDir, "nearby.dir")
                                }
                            }

                            Repeater {
                                model: Nearby.transfers
                                delegate: Rectangle {
                                    width: nearbyCol.width
                                    height: nearbyTrCol.implicitHeight + 20
                                    radius: Expressive.shapeLg
                                    color: Expressive.surfaceContainerHighLight

                                    Column {
                                        id: nearbyTrCol
                                        x: 14
                                        y: 10
                                        width: parent.width - 28
                                        spacing: 6

                                        Row {
                                            width: parent.width
                                            spacing: 8
                                            TenderText {
                                                role: "bodyMedium"
                                                width: parent.width - nearbyTrState.width - 12
                                                elide: Text.ElideMiddle
                                                text: modelData.name
                                                color: Expressive.contentLight
                                                font.weight: 500
                                            }
                                            TenderText {
                                                id: nearbyTrState
                                                role: "caption"
                                                text: page.transferStatusLabel(modelData.status)
                                                color: modelData.status === "error"
                                                       ? Expressive.error
                                                       : (modelData.status === "done"
                                                          ? Expressive.primaryLight
                                                          : Expressive.contentVariantLight)
                                            }
                                        }
                                        ProgressBar {
                                            width: parent.width
                                            value: modelData.size > 0
                                                   ? Math.min(1, Number(modelData.done || 0) / modelData.size)
                                                   : (modelData.status === "done" ? 1 : 0)
                                        }
                                        TenderText {
                                            role: "caption"
                                            text: page.formatBytes(modelData.done || 0) + " / "
                                                  + page.formatBytes(modelData.size || 0)
                                            color: Expressive.contentVariantLight
                                        }
                                        TenderText {
                                            role: "caption"
                                            visible: modelData.status === "error"
                                                     && modelData.error && modelData.error.length > 0
                                            width: parent.width
                                            wrapMode: Text.Wrap
                                            text: modelData.error || ""
                                            color: Expressive.error
                                        }
                                    }
                                }
                            }
                        }
                    }

                    TenderText {
                        role: "caption"
                        width: peersCol.width
                        wrapMode: Text.Wrap
                        text: "提示：设备链路只走局域网 / 热点直连，不经过互联网。聊天与文件传输不需要 API；开启离开一下后，信使会把收到的消息交给设置里配置的模型端点处理（可填本地端点完全离线），每次文件操作都会写入审计日志。"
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
                        subtitle: page.peerSubtitle(page.selectedPeerId, page.selectedSessions.length)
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
                            id: sesDelegate
                            readonly property int unreadCount: Number(modelData.unreadCount || 0)
                            readonly property bool isFavorite: modelData.favorite === true
                            readonly property string displayTitle:
                                modelData.title && modelData.title.length > 0
                                ? modelData.title
                                : (modelData.peerName && modelData.peerName.length > 0
                                   ? modelData.peerName : modelData.peerDeviceId)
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
                                width: parent.width - sesRowActions.width - 44
                                spacing: 3

                                Row {
                                    spacing: 6
                                    width: parent.width
                                    TenderText {
                                        role: "bodyMedium"
                                        width: Math.min(implicitWidth, parent.width)
                                        elide: Text.ElideRight
                                        wrapMode: Text.NoWrap
                                        maximumLineCount: 1
                                        text: sesDelegate.displayTitle
                                        color: Expressive.contentLight
                                        font.weight: 600
                                    }
                                    Icon {
                                        visible: sesDelegate.isFavorite
                                        anchors.verticalCenter: parent.verticalCenter
                                        name: "favoriteFilled"
                                        size: 13
                                        color: Expressive.primaryLight
                                    }
                                }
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

                            // Always-visible actions on the right. Declared after
                            // sesRowMouse (higher z) and each MouseArea consumes
                            // the click so the card's open handler never fires.
                            Row {
                                id: sesRowActions
                                anchors.right: parent.right
                                anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2
                                z: 2

                                Rectangle {
                                    width: 30
                                    height: 30
                                    radius: Expressive.shapeFull
                                    color: favMouse.containsMouse
                                           ? Expressive.withAlpha(Expressive.primaryLight, 0.14)
                                           : "transparent"
                                    Behavior on color {
                                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                    }
                                    Icon {
                                        anchors.centerIn: parent
                                        name: sesDelegate.isFavorite ? "favoriteFilled" : "favorite"
                                        size: 16
                                        color: sesDelegate.isFavorite
                                               ? Expressive.primaryLight
                                               : (favMouse.containsMouse || sesRowMouse.containsMouse
                                                  ? Expressive.contentLight
                                                  : Expressive.contentVariantLight)
                                    }
                                    MouseArea {
                                        id: favMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: function(mouse) {
                                            mouse.accepted = true
                                            Away.setSessionFavorite(modelData.id, !sesDelegate.isFavorite)
                                        }
                                    }
                                }
                                Rectangle {
                                    width: 30
                                    height: 30
                                    radius: Expressive.shapeFull
                                    color: renameMouse.containsMouse
                                           ? Expressive.withAlpha(Expressive.contentLight, 0.10)
                                           : "transparent"
                                    Behavior on color {
                                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                    }
                                    Icon {
                                        anchors.centerIn: parent
                                        name: "rename"
                                        size: 16
                                        color: renameMouse.containsMouse || sesRowMouse.containsMouse
                                               ? Expressive.contentLight
                                               : Expressive.contentVariantLight
                                    }
                                    MouseArea {
                                        id: renameMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: function(mouse) {
                                            mouse.accepted = true
                                            page.openRenameSession(modelData.id, modelData.title || "")
                                        }
                                    }
                                }
                                Rectangle {
                                    width: 30
                                    height: 30
                                    radius: Expressive.shapeFull
                                    color: deleteMouse.containsMouse
                                           ? Expressive.withAlpha(Expressive.error, 0.14)
                                           : "transparent"
                                    Behavior on color {
                                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                    }
                                    Icon {
                                        anchors.centerIn: parent
                                        name: "delete"
                                        size: 16
                                        color: deleteMouse.containsMouse
                                               ? Expressive.error
                                               : (sesRowMouse.containsMouse
                                                  ? Expressive.contentLight
                                                  : Expressive.contentVariantLight)
                                    }
                                    MouseArea {
                                        id: deleteMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: function(mouse) {
                                            mouse.accepted = true
                                            page.confirmDeleteSession(modelData.id)
                                        }
                                    }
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
                                            onClicked: {
                                                if (bubbleItem.transferCount > 0
                                                        && (!modelData.text || modelData.text.length === 0))
                                                    Away.retryFileSend(page.selectedSessionId, modelData.id)
                                                else
                                                    Away.retryMessage(page.selectedSessionId, modelData.id)
                                            }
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
                                        visible: modelData.text && modelData.text.length > 0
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
                                        delegate: Rectangle {
                                            id: fileCard
                                            readonly property bool outbound: modelData.direction === "out"
                                            readonly property bool active: modelData.status === "sending"
                                            readonly property var live: active ? page.liveTransfer(modelData.name) : null
                                            readonly property real totalBytes: Number(modelData.size || 0)
                                            readonly property real doneBytes: live
                                                ? Math.min(totalBytes || Number(live.size || 0),
                                                           Number(live.done || 0))
                                                : (modelData.status === "done" ? totalBytes : 0)
                                            readonly property string statusLabel: active
                                                ? (live && live.status ? page.transferStatusLabel(live.status)
                                                                       : "准备中…")
                                                : page.transferStatusLabel(modelData.status)
                                            readonly property bool failed: modelData.status === "error"
                                            readonly property bool done: modelData.status === "done"
                                            readonly property string errorText: modelData.error && modelData.error.length > 0
                                                ? modelData.error : (failed ? "传输失败" : "")
                                            width: bubbleCol.width
                                            height: fileCol.implicitHeight + 20
                                            radius: Expressive.shapeMd
                                            color: Expressive.withAlpha(Expressive.content, 0.06)
                                            border.width: 1
                                            border.color: failed
                                                ? Expressive.withAlpha(Expressive.error, 0.45)
                                                : Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                                            Column {
                                                id: fileCol
                                                x: 12
                                                y: 10
                                                width: parent.width - 24
                                                spacing: 6

                                                Row {
                                                    width: parent.width
                                                    spacing: 10

                                                    Rectangle {
                                                        width: 36
                                                        height: 36
                                                        radius: Expressive.shapeMd
                                                        color: fileCard.failed
                                                            ? Expressive.withAlpha(Expressive.error, 0.14)
                                                            : Expressive.withAlpha(App.accentColor, 0.16)
                                                        anchors.verticalCenter: parent.verticalCenter
                                                        Text {
                                                            anchors.centerIn: parent
                                                            text: "\uE8A5"
                                                            color: fileCard.failed ? Expressive.error
                                                                                   : Expressive.primaryLight
                                                            font.family: "Segoe Fluent Icons"
                                                            font.pixelSize: 18
                                                        }
                                                    }

                                                    Column {
                                                        width: parent.width - 46
                                                        spacing: 2
                                                        TenderText {
                                                            role: "bodyMedium"
                                                            width: parent.width
                                                            elide: Text.ElideMiddle
                                                            text: modelData.name
                                                            color: Expressive.contentLight
                                                            font.weight: 500
                                                        }
                                                        TenderText {
                                                            role: "caption"
                                                            width: parent.width
                                                            elide: Text.ElideMiddle
                                                            text: (fileCard.outbound ? "↑ 发送 " : "↓ 接收 ")
                                                                  + page.formatBytes(fileCard.totalBytes)
                                                                  + " · " + fileCard.statusLabel
                                                            color: fileCard.failed
                                                                ? Expressive.error
                                                                : (fileCard.done ? Expressive.primaryLight
                                                                                 : Expressive.contentVariantLight)
                                                        }
                                                    }
                                                }

                                                ProgressBar {
                                                    visible: fileCard.active || fileCard.done
                                                    width: parent.width
                                                    value: fileCard.totalBytes > 0
                                                        ? Math.min(1, fileCard.doneBytes / fileCard.totalBytes)
                                                        : (fileCard.done ? 1 : 0)
                                                }

                                                TenderText {
                                                    role: "caption"
                                                    visible: fileCard.active || fileCard.done
                                                    width: parent.width
                                                    elide: Text.ElideRight
                                                    text: page.formatBytes(fileCard.doneBytes) + " / "
                                                          + page.formatBytes(fileCard.totalBytes)
                                                          + (fileCard.active && fileCard.live
                                                             && Number(fileCard.live.speed || 0) > 0
                                                             ? " · " + page.formatBytes(fileCard.live.speed) + "/s"
                                                             : "")
                                                    color: Expressive.contentVariantLight
                                                }

                                                TenderText {
                                                    role: "caption"
                                                    visible: fileCard.failed && fileCard.errorText.length > 0
                                                    width: parent.width
                                                    wrapMode: Text.Wrap
                                                    text: fileCard.errorText
                                                    color: Expressive.error
                                                }

                                                Row {
                                                    visible: modelData.path && modelData.path.length > 0
                                                             && (fileCard.done || fileCard.outbound)
                                                    width: parent.width
                                                    height: 28
                                                    spacing: 8

                                                    Item {
                                                        width: parent.width - (openFolderBtn.visible ? openFolderBtn.width + 8 : 0)
                                                        height: parent.height

                                                        TenderText {
                                                            anchors.verticalCenter: parent.verticalCenter
                                                            width: parent.width
                                                            role: "caption"
                                                            elide: Text.ElideMiddle
                                                            text: modelData.path
                                                            color: Expressive.contentVariantLight
                                                        }
                                                    }

                                                    Button {
                                                        id: openFolderBtn
                                                        visible: !fileCard.outbound && fileCard.done
                                                        height: 28
                                                        text: "打开文件夹"
                                                        buttonRole: 2
                                                        onClicked: App.openFileLocation(modelData.path)
                                                    }
                                                }

                                                Text {
                                                    visible: fileCard.done && modelData.sha256
                                                             && modelData.sha256.length > 0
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
                        visible: page.composerError.length > 0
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
                                text: page.composerError
                                color: Expressive.error
                            }
                            Button {
                                id: sesErrorClear
                                text: "知道了"
                                buttonRole: 3
                                onClicked: {
                                    Away.clearError()
                                    Nearby.clearError()
                                }
                            }
                        }
                    }

                    TenderText {
                        visible: (Away.busy && Away.statusText.length > 0)
                                 || (Nearby.busy && Nearby.role === "send" && Nearby.statusText.length > 0)
                        role: "caption"
                        width: parent.width
                        elide: Text.ElideRight
                        text: Nearby.busy && Nearby.role === "send" && Nearby.statusText.length > 0
                              ? "附近传输 · " + Nearby.statusText
                              : Away.statusText
                        color: Expressive.primaryLight
                    }

                    Row {
                        width: parent.width
                        spacing: 8

                        Rectangle {
                            width: parent.width - sendFileBtn.width - 8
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
                                text: "发消息给 " + page.peerLabel(page.selectedPeerId)
                                      + "…（Ctrl+Enter 发送）"
                                color: Expressive.contentVariantLight
                            }
                        }

                        Item {
                            width: sendFileBtn.width
                            height: 92

                            Button {
                                id: sendFileBtn
                                objectName: "awaySendFileBtn"
                                anchors.centerIn: parent
                                text: "发送文件"
                                buttonRole: 1
                                enabled: page.canSendFile()
                                onClicked: page.pickAndSendFile()
                            }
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

    ConfirmDialog {
        id: awayForgetPeerDialog
        anchors.fill: parent
        hasCancel: true
        onAccepted: {
            if (page.forgetPeerId.length > 0)
                Nearby.forgetPeer(page.forgetPeerId)
            page.forgetPeerId = ""
            Away.refresh()
        }
    }

    ConfirmDialog {
        id: awayDeleteSessionDialog
        anchors.fill: parent
        hasCancel: true
        destructive: true
        onAccepted: {
            if (page.deleteSessionId.length > 0)
                Away.deleteSession(page.deleteSessionId)
            page.deleteSessionId = ""
        }
    }

    Item {
        id: awayRenameDialog
        property bool open: false
        property string sessionId: ""
        anchors.fill: parent
        visible: open
        z: 1000
        focus: open

        function show(sid, currentTitle) {
            sessionId = sid
            renameSessionInput.text = currentTitle || ""
            open = true
            forceActiveFocus()
            renameSessionInput.forceFocus()
        }
        function close() {
            open = false
            sessionId = ""
        }
        function accept() {
            if (sessionId.length === 0) {
                close()
                return
            }
            var sid = sessionId
            var value = renameSessionInput.text
            close()
            Away.renameSession(sid, value)
        }

        Keys.onPressed: (event) => {
            if (!awayRenameDialog.open)
                return
            if (event.key === Qt.Key_Escape) {
                awayRenameDialog.close()
                event.accepted = true
            }
        }

        Rectangle {
            anchors.fill: parent
            color: Expressive.withAlpha(Expressive.contentLight, 0.45)
            MouseArea {
                anchors.fill: parent
                onClicked: awayRenameDialog.close()
            }
        }

        Rectangle {
            width: 460
            height: 214
            anchors.centerIn: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainerHighLight

            Column {
                x: 24
                y: 24
                width: parent.width - 48
                spacing: 10

                TenderText {
                    role: "subtitle"
                    width: parent.width
                    text: "重命名会话"
                    color: Expressive.contentLight
                }
                TenderText {
                    role: "bodyMedium"
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: "留空则恢复默认名称。"
                    color: Expressive.contentVariantLight
                }
                InputField {
                    id: renameSessionInput
                    width: parent.width
                    maxLength: 64
                    placeholderText: "默认名称"
                    onAccepted: awayRenameDialog.accept()
                }
            }

            Row {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.rightMargin: 24
                anchors.bottomMargin: 20
                spacing: 8

                Button {
                    text: "取消"
                    buttonRole: 2
                    onClicked: awayRenameDialog.close()
                }
                Button {
                    text: "保存"
                    buttonRole: 1
                    onClicked: awayRenameDialog.accept()
                }
            }
        }
    }
}
