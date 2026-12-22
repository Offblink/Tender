import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    property string selectedPeerId: ""
    property string selectedExchangeId: ""
    property string requestDraft: ""

    readonly property var peers: Away.trustedPeers || []
    readonly property var exchangeList: Away.exchanges || []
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
        var list = Away.trustedPeers || []
        for (var i = 0; i < list.length; ++i) {
            if (list[i].deviceId === id)
                return list[i].name && list[i].name.length > 0 ? list[i].name : id
        }
        return id && id.length > 0 ? id : "未选择"
    }

    function effectivePeerId() {
        var list = Away.trustedPeers || []
        if (page.selectedPeerId.length > 0) {
            for (var i = 0; i < list.length; ++i) {
                if (list[i].deviceId === page.selectedPeerId)
                    return page.selectedPeerId
            }
        }
        for (var j = 0; j < list.length; ++j) {
            if (list[j].deviceId === Away.lastPeerId)
                return Away.lastPeerId
        }
        return list.length > 0 ? list[0].deviceId : ""
    }

    function statusLabel(s) {
        if (s === "closed")
            return "已完成"
        if (s === "failed")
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

    function canSend() {
        return Away.apiConfigured
                && (Away.trustedPeers || []).length > 0
                && page.effectivePeerId().length > 0
                && page.requestDraft.trim().length > 0
                && !Away.busy
    }

    function sendRequest() {
        if (!page.canSend())
            return
        var peerId = page.effectivePeerId()
        Away.lastPeerId = peerId
        Away.sendRequest(peerId, page.requestDraft.trim())
        requestEdit.text = ""
        page.requestDraft = ""
    }

    function handleToggle(enable) {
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
        enableDialog.show("开启离开一下？",
            "开启后，已信任设备可以通过模型请求读取、写入、移动、复制和删除本机文件。默认删除进回收站、覆盖/追加/永久删除前先写前备份，所有操作记录到审计。可随时关闭。",
            "开启", "取消")
    }

    Component.onCompleted: {
        Away.refresh()
        Away.markRead()
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: Math.max(flick.height, col.height + 80)
        clip: true

        Column {
            id: col
            x: 48
            y: 32
            width: flick.width - 96
            spacing: 16

            PageHeader {
                width: parent.width
                title: "离开一下"
                subtitle: "本地局域网 / 热点直连 · 不跨互联网 · 已信任设备可请求本机文件操作"
                showBack: true
                onBackClicked: App.pageBack()
            }

            // ---------- Error banner ----------
            Rectangle {
                visible: Away.error.length > 0
                width: col.width
                height: errorRow.implicitHeight + 24
                radius: Expressive.shapeLg
                color: Expressive.withAlpha(Expressive.error, 0.12)
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.error, 0.45)

                Row {
                    id: errorRow
                    x: 16
                    y: 12
                    width: parent.width - 32
                    spacing: 12
                    Text {
                        width: parent.width - errorClearButton.width - 12
                        wrapMode: Text.Wrap
                        text: Away.error
                        color: Expressive.error
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                    Button {
                        id: errorClearButton
                        text: "知道了"
                        buttonRole: 3
                        onClicked: Away.clearError()
                    }
                }
            }

            // ---------- Status ----------
            Rectangle {
                width: col.width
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
                        Text {
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            text: "离开一下"
                            color: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.titleMedium.size
                            font.weight: Expressive.type.titleMedium.weight
                        }
                        Toggle {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            checked: Away.enabled
                            onToggled: (c) => page.handleToggle(c)
                        }
                    }

                    Text {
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
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }

                    Text {
                        visible: Away.statusText.length > 0 && Away.enabled
                                 && (Away.busy || Away.activePeer.length > 0)
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: Away.statusText
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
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
                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: "已信任设备可读写删除本机文件"
                                color: Expressive.error
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                                font.weight: 500
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: "默认删除进回收站、覆盖/追加/永久删除前先写前备份，全部操作记录到审计；不自动提权。请只信任你自己的设备。"
                                color: Expressive.contentVariantLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                            }
                        }
                    }

                    Row {
                        spacing: 8
                        Button {
                            text: "断开 / 急停"
                            buttonRole: 2
                            visible: Away.enabled || Away.busy || Away.listening
                            enabled: Away.enabled || Away.busy || Away.listening
                            onClicked: Away.stopAndCancel()
                        }
                        Button {
                            text: "配置 API…"
                            buttonRole: 1
                            visible: !Away.apiConfigured
                            onClicked: App.openPage("settings")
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

            // ---------- Request (requester view) ----------
            Rectangle {
                width: col.width
                height: reqCol.implicitHeight + 40
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: reqCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 10

                    Text {
                        text: "向已信任设备发送请求"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }

                    Text {
                        text: "目标设备"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Text {
                        visible: page.peers.length === 0
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "还没有已信任设备。请先到「附近传输」与对端配对并信任；离开一下只会接受已信任设备的请求。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Flow {
                        width: parent.width
                        spacing: 8
                        visible: page.peers.length > 0

                        Repeater {
                            model: page.peers
                            delegate: Rectangle {
                                readonly property bool selected: modelData.deviceId === page.effectivePeerId()
                                width: chipLabel.implicitWidth + 28
                                height: 36
                                radius: Expressive.shapeFull
                                color: selected
                                       ? Expressive.primaryContainer
                                       : Expressive.surfaceContainerHighLight
                                border.width: 1
                                border.color: selected
                                              ? Expressive.withAlpha(App.accentColor, 0.7)
                                              : Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                                Behavior on color {
                                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                                }

                                Text {
                                    id: chipLabel
                                    anchors.centerIn: parent
                                    text: (modelData.name && modelData.name.length > 0
                                           ? modelData.name : modelData.deviceId)
                                    color: Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelMedium.size
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        page.selectedPeerId = modelData.deviceId
                                        Away.lastPeerId = modelData.deviceId
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        width: parent.width
                        height: 112
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerHighLight
                        border.width: requestEdit.activeFocus ? 1.5 : 0
                        border.color: App.accentColor

                        TextEdit {
                            id: requestEdit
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
                            onTextChanged: page.requestDraft = text
                            Keys.onPressed: (event) => {
                                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                        && (event.modifiers & Qt.ControlModifier)) {
                                    page.sendRequest()
                                    event.accepted = true
                                }
                            }
                        }

                        Text {
                            visible: requestEdit.text.length === 0
                            anchors.left: parent.left
                            anchors.leftMargin: 16
                            anchors.top: parent.top
                            anchors.topMargin: 12
                            text: "描述想让对方电脑执行的文件操作…（Ctrl+Enter 发送）"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                    }

                    Row {
                        width: parent.width
                        spacing: 8

                        Button {
                            text: Away.busy ? "请求中…" : "发送"
                            buttonRole: 1
                            enabled: page.canSend()
                            onClicked: page.sendRequest()
                        }
                        Button {
                            text: "清空输入"
                            buttonRole: 3
                            enabled: requestEdit.text.length > 0 && !Away.busy
                            onClicked: {
                                requestEdit.text = ""
                                page.requestDraft = ""
                            }
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 220
                            elide: Text.ElideRight
                            text: !Away.apiConfigured
                                  ? "未配置 API：请先到设置填写 API 地址、模型和 Key"
                                  : (page.peers.length === 0
                                     ? "需要先配对已信任设备"
                                     : (Away.busy ? Away.statusText
                                                  : "以 " + page.peerLabel(page.effectivePeerId()) + " 为目标"))
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }

                    Text {
                        visible: Away.busy
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: Away.statusText
                        color: Expressive.primaryLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
            }

            // ---------- Conversation list ----------
            Rectangle {
                width: col.width
                height: histCol.implicitHeight + 40
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: histCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 10

                    Item {
                        width: parent.width
                        height: 40

                        Text {
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            text: "对话记录"
                            color: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.titleMedium.size
                            font.weight: Expressive.type.titleMedium.weight
                        }
                        Row {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8

                            Button {
                                text: "刷新"
                                buttonRole: 3
                                onClicked: Away.refresh()
                            }
                            Button {
                                text: "清空对话记录"
                                buttonRole: 2
                                enabled: page.exchangeList.length > 0
                                onClicked: awayClearDialog.show("清空对话记录",
                                    "将清空所有「离开一下」的对话记录（不影响审计日志、写前备份和已接收文件）。是否继续？",
                                    "清空", "取消")
                            }
                        }
                    }

                    Text {
                        visible: page.exchangeList.length === 0
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "还没有对话记录。向已信任设备发送一条请求，或等待对方发来请求；每轮结束后会在这里留下总结与时间线。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Repeater {
                        model: page.exchangeList
                        delegate: Rectangle {
                            readonly property bool selected: modelData.id === page.selectedExchangeId
                            width: histCol.width
                            height: rowCol.implicitHeight + 20
                            radius: Expressive.shapeLg
                            color: selected
                                   ? Expressive.surfaceContainerHighLight
                                   : Expressive.surfaceContainerLowLight
                            border.width: 1
                            border.color: selected
                                          ? Expressive.withAlpha(App.accentColor, 0.6)
                                          : Expressive.withAlpha(Expressive.outlineVariantLight, 0.35)

                            MouseArea {
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    page.selectedExchangeId = modelData.id
                                    Away.markRead()
                                }
                            }

                            Column {
                                id: rowCol
                                x: 14
                                y: 10
                                width: parent.width - 28
                                spacing: 3

                                Row {
                                    width: parent.width
                                    spacing: 8
                                    Text {
                                        text: modelData.role === "requester" ? "→" : "←"
                                        color: page.statusColor(modelData.status)
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                    }
                                    Text {
                                        width: parent.width - statusTag.width - timeTag.width - 60
                                        elide: Text.ElideRight
                                        text: (modelData.peerName && modelData.peerName.length > 0
                                               ? modelData.peerName : modelData.peerDeviceId)
                                              + (modelData.role === "requester" ? " · 我请求" : " · 请求我")
                                        color: Expressive.contentLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.bodyMedium.size
                                        font.weight: 500
                                    }
                                    Text {
                                        id: statusTag
                                        text: page.statusLabel(modelData.status)
                                        color: page.statusColor(modelData.status)
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                    }
                                    Text {
                                        id: timeTag
                                        text: page.formatTime(modelData.closedAt || modelData.createdAt)
                                        color: Expressive.contentVariantLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                    }
                                }
                                Text {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: modelData.summary.length > 0
                                          ? modelData.summary
                                          : (modelData.requestText.length > 0 ? modelData.requestText : "（无总结）")
                                    color: Expressive.contentVariantLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.caption.size
                                }
                            }
                        }
                    }
                }
            }

            // ---------- Selected exchange detail ----------
            Rectangle {
                visible: page.currentExchange !== null
                width: col.width
                height: detailCol.implicitHeight + 40
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: detailCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 10

                    Text {
                        text: "对话详情"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }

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
                            Text {
                                text: "本轮已关闭 · 总结"
                                color: Expressive.primaryLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                                font.weight: 600
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: page.currentExchange
                                      ? (page.currentExchange.summary.length > 0
                                         ? page.currentExchange.summary : "（无总结）")
                                      : ""
                                color: Expressive.contentLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                            }
                        }
                    }

                    Text {
                        text: "请求"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                        font.weight: 600
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: page.currentExchange
                              ? (page.currentExchange.requestText.length > 0
                                 ? page.currentExchange.requestText : "（空）")
                              : ""
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }

                    Text {
                        visible: page.currentExchange !== null
                                 && page.currentExchange.messages
                                 && page.currentExchange.messages.length > 0
                        text: "时间线"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                        font.weight: 600
                    }

                    Repeater {
                        model: page.currentExchange && page.currentExchange.messages
                               ? page.currentExchange.messages : []
                        delegate: Rectangle {
                            width: detailCol.width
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
                                    Text {
                                        text: page.messageLabel(modelData.type)
                                        color: modelData.type === "error" ? Expressive.error
                                                                          : Expressive.contentVariantLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                        font.weight: 600
                                    }
                                    Text {
                                        text: page.formatTime(modelData.at)
                                        color: Expressive.contentVariantLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                    }
                                }
                                Text {
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    text: modelData.text
                                    color: modelData.type === "error" ? Expressive.error
                                                                      : Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.bodyMedium.size
                                }
                            }
                        }
                    }

                    Text {
                        visible: page.currentExchange !== null
                                 && page.currentExchange.actions
                                 && page.currentExchange.actions.length > 0
                        text: "工具操作"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                        font.weight: 600
                    }

                    Repeater {
                        model: page.currentExchange && page.currentExchange.actions
                               ? page.currentExchange.actions : []
                        delegate: Rectangle {
                            width: detailCol.width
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
                                    Text {
                                        text: modelData.ok ? "✓" : "✗"
                                        color: modelData.ok ? Expressive.primaryLight : Expressive.error
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                    }
                                    Text {
                                        text: modelData.op
                                        color: Expressive.contentLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                        font.weight: 600
                                    }
                                    Text {
                                        text: modelData.ok ? "成功" : "失败"
                                        color: modelData.ok ? Expressive.primaryLight : Expressive.error
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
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
                                Text {
                                    visible: modelData.error && modelData.error.length > 0
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    text: modelData.error
                                    color: Expressive.error
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.caption.size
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
                        visible: page.currentExchange !== null
                                 && page.currentExchange.transfers
                                 && page.currentExchange.transfers.length > 0
                        text: "文件传输"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                        font.weight: 600
                    }

                    Repeater {
                        model: page.currentExchange && page.currentExchange.transfers
                               ? page.currentExchange.transfers : []
                        delegate: Rectangle {
                            width: detailCol.width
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
                                    Text {
                                        width: parent.width - transferStatus.width - 12
                                        elide: Text.ElideMiddle
                                        text: (modelData.direction === "in" ? "↓ 接收 " : "↑ 发送 ")
                                              + modelData.name
                                        color: Expressive.contentLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.bodyMedium.size
                                    }
                                    Text {
                                        id: transferStatus
                                        text: page.statusLabel(modelData.status)
                                        color: page.statusColor(modelData.status === "done" ? "closed"
                                                                  : (modelData.status === "error" ? "failed" : modelData.status))
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                    }
                                }
                                Text {
                                    width: parent.width
                                    elide: Text.ElideMiddle
                                    text: page.formatBytes(modelData.size)
                                          + (modelData.path && modelData.path.length > 0
                                             ? " · " + modelData.path : "")
                                    color: Expressive.contentVariantLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.caption.size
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

                    Text {
                        visible: page.currentExchange !== null
                                 && page.currentExchange.replyText
                                 && page.currentExchange.replyText.length > 0
                        text: "最终答复"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                        font.weight: 600
                    }

                    Text {
                        visible: page.currentExchange !== null
                                 && page.currentExchange.replyText
                                 && page.currentExchange.replyText.length > 0
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: page.currentExchange ? page.currentExchange.replyText : ""
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                }
            }

            Text {
                width: col.width
                wrapMode: Text.Wrap
                text: "提示：设备链路只走局域网 / 热点直连，不经过互联网；模型请求会发往设置中填写的 API 端点（可填本地端点完全离线）。离开一下只会接受已信任设备的请求，每次操作都会写入审计日志。"
                color: Expressive.muted
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }
        }
    }

    ScrollBar {
        target: flick
        anchors.top: flick.top
        anchors.bottom: flick.bottom
        anchors.topMargin: 32
        anchors.bottomMargin: 32
        anchors.right: parent.right
        anchors.rightMargin: 24
    }

    Dialog {
        id: enableDialog
        anchors.fill: parent
        hasCancel: true
        onAccepted: Away.enabled = true
    }

    Dialog {
        id: awayClearDialog
        anchors.fill: parent
        hasCancel: true
        onAccepted: {
            page.selectedExchangeId = ""
            Away.clearHistory()
        }
    }
}
