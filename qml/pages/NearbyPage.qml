import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    property bool showDebug: false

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

    function formatSpeed(bps) {
        bps = Number(bps || 0)
        if (!(bps > 0))
            return ""
        if (bps < 1024 * 1024)
            return (bps / 1024).toFixed(0) + " KB/s"
        return (bps / 1024 / 1024).toFixed(1) + " MB/s"
    }

    function formatEta(sec) {
        sec = Number(sec || -1)
        if (!(sec > 0))
            return ""
        if (sec < 60)
            return Math.ceil(sec) + " 秒"
        var m = Math.floor(sec / 60)
        var s = Math.ceil(sec % 60)
        return m + " 分 " + s + " 秒"
    }

    function statusLabel(s) {
        if (s === "waiting")
            return "等待"
        if (s === "transferring")
            return "传输中"
        if (s === "verifying")
            return "校验中"
        if (s === "done")
            return "完成"
        if (s === "error")
            return "失败"
        return s || ""
    }

    function statusColor(s) {
        if (s === "done")
            return Expressive.primaryLight
        if (s === "error")
            return Expressive.error
        if (s === "transferring" || s === "verifying")
            return Expressive.primaryLight
        return Expressive.contentVariantLight
    }

    readonly property bool receiving: Nearby.role === "receive" && Nearby.busy
    readonly property bool sending: Nearby.role === "send" && Nearby.busy

    // 已信任但当前不在附近设备列表里的设备（避免同一设备在上面出现两次）
    readonly property var trustedOffline: {
        var nearbyIds = {}
        for (var i = 0; i < Nearby.devices.length; ++i)
            nearbyIds[Nearby.devices[i].deviceId] = true
        var out = []
        for (var j = 0; j < Nearby.trustedPeers.length; ++j) {
            var p = Nearby.trustedPeers[j]
            if (!nearbyIds[p.deviceId])
                out.push(p)
        }
        return out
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
                title: "附近传输"
                subtitle: "两台电脑靠近即可传输大文件 · 无需同一网络 · 无需扫码"
                showBack: true
                onBackClicked: App.pageBack()
            }

            // ---------- Enable + identity ----------
            Rectangle {
                width: col.width
                height: idCol.implicitHeight + 40
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: idCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 12

                    Rectangle {
                        visible: !Nearby.enabled
                        width: parent.width
                        height: disabledRow.implicitHeight + 20
                        radius: Expressive.shapeLg
                        color: Expressive.withAlpha(Expressive.primaryLight, 0.10)
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.primaryLight, 0.35)

                        Row {
                            id: disabledRow
                            x: 14
                            y: 10
                            width: parent.width - 28
                            spacing: 10
                            TenderText {
                                role: "bodyMedium"
                                width: parent.width - openSettingsButton.width - 10
                                wrapMode: Text.Wrap
                                text: "附近传输未启用。请到「设置 → 附近传输」打开开关（启用、蓝牙辅助发现、已信任设备自动接受都在设置页）。"
                                color: Expressive.contentLight
                            }
                            Button {
                                id: openSettingsButton
                                anchors.verticalCenter: parent.verticalCenter
                                text: "打开设置"
                                buttonRole: 2
                                onClicked: {
                                    App.settingsSection = "extensions"
                                    App.openPage("settings")
                                }
                            }
                        }
                    }

                    Row {
                        width: parent.width
                        spacing: 12

                        Column {
                            width: parent.width - 160
                            spacing: 4
                            TenderText {
                                role: "caption"
                                text: "本机设备名（显示给对端）"
                                color: Expressive.contentVariantLight
                            }
                            InputField {
                                id: deviceNameField
                                width: parent.width
                                maxLength: 64
                                text: Nearby.deviceName
                                placeholderText: "设备名"
                                onAccepted: Nearby.deviceName = text
                                onEdited: (value) => Nearby.deviceName = value
                            }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            TenderText {
                                role: "caption"
                                text: "设备 ID"
                                color: Expressive.contentVariantLight
                            }
                            Text {
                                text: Nearby.deviceId.length > 0 ? Nearby.deviceId : "—"
                                color: Expressive.contentLight
                                font.family: "Cascadia Mono"
                                font.pixelSize: Expressive.type.bodyMedium.size
                            }
                        }
                    }
                }
            }

            // ---------- Error banner ----------
            Rectangle {
                visible: Nearby.error.length > 0 && !Nearby.sasPending && !Nearby.offerPending
                width: col.width
                height: errorCol.implicitHeight + 24
                radius: Expressive.shapeLg
                color: Expressive.withAlpha(Expressive.error, 0.12)
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.error, 0.45)

                Column {
                    id: errorCol
                    x: 16
                    y: 12
                    width: parent.width - 210
                    spacing: 2
                    TenderText {
                        role: "bodyMedium"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: Nearby.error
                        color: Expressive.error
                    }
                }
                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Button {
                        visible: !Nearby.busy && (Nearby.role === "receive"
                                                  || (Nearby.role === "send" && (Nearby.sendFiles.length > 0 || Nearby.transfers.length > 0)))
                        text: "重试"
                        buttonRole: 2
                        onClicked: {
                            Nearby.clearError()
                            Nearby.retry()
                        }
                    }
                    Button {
                        text: "知道了"
                        buttonRole: 3
                        onClicked: Nearby.clearError()
                    }
                }
            }

            // ---------- Trusted devices ----------
            Rectangle {
                width: col.width
                height: trustCol.implicitHeight + 40
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: trustCol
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
                            text: "信任设备"
                            color: Expressive.contentLight
                        }
                        TenderText {
                            role: "caption"
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: Nearby.presenceActive ? "正在自动发现附近设备…"
                                  : (Nearby.enabled ? (Nearby.busy ? "传输中 · 发现已暂停" : "自动发现已暂停")
                                                    : "未启用")
                            color: Expressive.contentVariantLight
                        }
                    }

                    TenderText {
                        role: "caption"
                        text: "附近设备（自动发现，无需先点接收）"
                        color: Expressive.contentVariantLight
                    }
                    TenderText {
                        role: "bodyMedium"
                        visible: Nearby.devices.length === 0
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: Nearby.enabled
                              ? (Nearby.presenceActive ? "正在搜索附近设备…（对方需打开 Tender 并启用附近传输）"
                                                       : "附近设备列表会在空闲时自动刷新。")
                              : "启用附近传输后会自动发现附近的设备。"
                        color: Expressive.contentVariantLight
                    }
                    Repeater {
                        model: Nearby.devices
                        delegate: Rectangle {
                            width: trustCol.width
                            height: 56
                            radius: Expressive.shapeMd
                            color: modelData.deviceId === Nearby.sendTargetId
                                   ? Expressive.withAlpha(Expressive.primaryLight, 0.16)
                                   : Expressive.surfaceContainerHighLight
                            Row {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 10
                                spacing: 10
                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - pickDeviceBtn.width - 24
                                    spacing: 2
                                    TenderText {
                                        role: "bodyMedium"
                                        text: modelData.name && modelData.name.length > 0
                                              ? modelData.name : (modelData.deviceId || "附近设备")
                                        color: Expressive.contentLight
                                    }
                                    Text {
                                        width: parent.width
                                        elide: Text.ElideRight
                                        text: "ID " + (modelData.deviceId || "—")
                                              + (modelData.state === "listening" ? " · 正在接收" : " · 可发送")
                                        color: Expressive.contentVariantLight
                                        font.family: "Cascadia Mono"
                                        font.pixelSize: Expressive.type.caption.size
                                    }
                                }
                                Button {
                                    id: pickDeviceBtn
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.deviceId === Nearby.sendTargetId ? "已选为目标" : "设为发送目标"
                                    buttonRole: modelData.deviceId === Nearby.sendTargetId ? 2 : 1
                                    enabled: Nearby.enabled && !Nearby.busy
                                    onClicked: Nearby.setSendTarget(modelData.deviceId,
                                                                    modelData.name && modelData.name.length > 0
                                                                    ? modelData.name : modelData.deviceId,
                                                                    modelData.address || "")
                                }
                            }
                        }
                    }

                    Divider {
                        width: parent.width
                    }

                    TenderText {
                        role: "caption"
                        text: "已信任设备"
                        color: Expressive.contentVariantLight
                    }
                    TenderText {
                        role: "caption"
                        visible: page.trustedOffline.length === 0
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: Nearby.trustedPeers.length > 0
                              ? "已在附近列表中的设备不重复显示；离线后再来这里选。"
                              : "还没有记录。向附近设备发送过一次后会自动出现在这里。"
                        color: Expressive.contentVariantLight
                    }
                    Repeater {
                        model: page.trustedOffline
                        delegate: Rectangle {
                            width: trustCol.width
                            height: 56
                            radius: Expressive.shapeMd
                            color: modelData.deviceId === Nearby.sendTargetId
                                   ? Expressive.withAlpha(Expressive.primaryLight, 0.16)
                                   : Expressive.surfaceContainerHighLight
                            Row {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 10
                                spacing: 10
                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - sendTrustedBtn.width - forgetBtn.width - 34
                                    spacing: 2
                                    TenderText {
                                        role: "bodyMedium"
                                        text: modelData.name && modelData.name.length > 0 ? modelData.name : modelData.deviceId
                                        color: Expressive.contentLight
                                    }
                                    Text {
                                        width: parent.width
                                        elide: Text.ElideRight
                                        text: "ID " + modelData.deviceId
                                        color: Expressive.contentVariantLight
                                        font.family: "Cascadia Mono"
                                        font.pixelSize: Expressive.type.caption.size
                                    }
                                }
                                Button {
                                    id: sendTrustedBtn
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "设为发送目标"
                                    buttonRole: 1
                                    enabled: Nearby.enabled && !Nearby.busy
                                    onClicked: Nearby.setSendTarget(modelData.deviceId, modelData.name)
                                }
                                Button {
                                    id: forgetBtn
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "忘记"
                                    buttonRole: 3
                                    onClicked: Nearby.forgetPeer(modelData.deviceId)
                                }
                            }
                        }
                    }
                }
            }

            // ---------- Operations ----------
            Rectangle {
                width: col.width
                height: opsCol.implicitHeight + 40
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: opsCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 12

                    TenderText {
                        role: "titleMedium"
                        text: "操作"
                        color: Expressive.contentLight
                    }

                    // -- send target --
                    Row {
                        width: parent.width
                        spacing: 10
                        TenderText {
                            role: "bodyMedium"
                            anchors.verticalCenter: parent.verticalCenter
                            text: "发送目标："
                            color: Expressive.contentVariantLight
                        }
                        TenderText {
                            role: "bodyMedium"
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 110 - clearTargetBtn.width
                            elide: Text.ElideMiddle
                            text: Nearby.sendTargetId.length > 0
                                  ? (Nearby.sendTargetName.length > 0 ? Nearby.sendTargetName : Nearby.sendTargetId)
                                  : "未选择（自动寻找附近接收端）"
                            color: Nearby.sendTargetId.length > 0 ? Expressive.primaryLight : Expressive.contentVariantLight
                        }
                        Button {
                            id: clearTargetBtn
                            visible: Nearby.sendTargetId.length > 0
                            text: "清除"
                            buttonRole: 3
                            enabled: !Nearby.busy
                            onClicked: Nearby.clearSendTarget()
                        }
                    }

                    // -- receive --
                    Item {
                        width: parent.width
                        height: 40
                        TenderText {
                            role: "titleMedium"
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            text: "自动接收"
                            color: Expressive.contentLight
                        }
                    }

                    TenderText {
                        role: "bodyMedium"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: {
                            if (receiving) {
                                if (Nearby.state === "listening")
                                    return "等待发送端连接…"
                                if (Nearby.state === "starting")
                                    return "正在准备热点与监听端口…"
                                if (Nearby.state === "stopping")
                                    return "正在停止并恢复热点…"
                                if (Nearby.peerName.length > 0)
                                    return "与 " + Nearby.peerName + " 连接中 · " + Nearby.statusText
                                return Nearby.statusText
                            }
                            return "附近设备选中这台电脑发送时，会自动开启热点并接收，无需任何操作。"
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
                            width: parent.width - pickDirButton.width - 100
                            elide: Text.ElideMiddle
                            text: Nearby.receiveDir
                            color: Expressive.contentLight
                        }
                        Button {
                            id: pickDirButton
                            text: "更改…"
                            buttonRole: 2
                            enabled: !Nearby.busy
                            onClicked: App.openPicker("pickFolder", "", Nearby.receiveDir, "nearby.dir")
                        }
                    }

                    Row {
                        visible: receiving && (Nearby.hotspotSsid.length > 0 || Nearby.hostIp.length > 0)
                        spacing: 12
                        Text {
                            text: "热点：" + Nearby.hotspotSsid + " · IP " + Nearby.hostIp
                            color: Expressive.contentVariantLight
                            font.family: "Cascadia Mono"
                            font.pixelSize: Expressive.type.caption.size
                        }
                        TenderText {
                            role: "caption"
                            visible: Nearby.bleActive
                            text: "· BLE 广播中"
                            color: Expressive.contentVariantLight
                        }
                    }

                    Divider {
                        width: parent.width
                    }

                    // -- send --
                    Item {
                        width: parent.width
                        height: 40
                        TenderText {
                            role: "titleMedium"
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            text: "发送文件"
                            color: Expressive.contentLight
                        }
                        Row {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            Button {
                                text: "添加文件…"
                                buttonRole: 2
                                enabled: Nearby.enabled && !Nearby.busy
                                onClicked: App.openPicker("openFile", "", "", "nearby.send")
                            }
                            Button {
                                text: "清空"
                                buttonRole: 3
                                enabled: Nearby.sendFiles.length > 0 && !Nearby.busy
                                onClicked: Nearby.clearSendFiles()
                            }
                            Button {
                                text: sending ? "停止发送" : "发送"
                                buttonRole: sending ? 2 : 1
                                enabled: Nearby.enabled && (sending || (!Nearby.busy && Nearby.sendFiles.length > 0))
                                onClicked: sending ? Nearby.stopSend() : Nearby.startSendQueue()
                            }
                        }
                    }

                    TenderText {
                        role: "bodyMedium"
                        width: parent.width
                        text: Nearby.sendSummary
                        color: Expressive.contentVariantLight
                    }

                    Repeater {
                        model: Nearby.sendFiles
                        delegate: Rectangle {
                            width: opsCol.width
                            height: 40
                            radius: Expressive.shapeMd
                            color: Expressive.surfaceContainerHighLight
                            visible: !sending
                            Row {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 8
                                spacing: 8
                                TenderText {
                                    role: "bodyMedium"
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - removeBtn.width - sizeText.width - 24
                                    elide: Text.ElideMiddle
                                    text: modelData.name
                                    color: Expressive.contentLight
                                }
                                TenderText {
                                    role: "caption"
                                    id: sizeText
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: page.formatBytes(modelData.size)
                                    color: Expressive.contentVariantLight
                                }
                                Button {
                                    id: removeBtn
                                    height: 32
                                    implicitHeight: 32
                                    text: "移除"
                                    buttonRole: 3
                                    onClicked: Nearby.removeSendFile(modelData.path)
                                }
                            }
                        }
                    }

                    TenderText {
                        role: "caption"
                        visible: sending && Nearby.devices.length > 0
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: {
                            var list = Nearby.devices
                            var parts = []
                            for (var i = 0; i < list.length && i < 3; ++i) {
                                var d = list[i]
                                var label = d.name && d.name.length > 0 ? d.name : (d.ssid || "附近设备")
                                if (d.ssid && d.ssid.length > 0)
                                    label += "（" + d.ssid + "）"
                                parts.push(label)
                            }
                            return "发现接收端：" + parts.join("、")
                        }
                        color: Expressive.contentVariantLight
                    }

                    TenderText {
                        role: "bodyMedium"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: {
                            if (sending) {
                                if (Nearby.state === "discovering")
                                    return Nearby.sendTargetId.length > 0
                                           ? Nearby.statusText.length > 0 ? Nearby.statusText : "正在通知目标设备自动开启接收…"
                                           : "正在扫描附近接收端…"
                                if (Nearby.state === "joining")
                                    return "正在加入接收端热点（会暂时断开当前 Wi-Fi）…"
                                if (Nearby.state === "connecting")
                                    return "正在连接接收端 " + Nearby.hostIp + " …"
                                if (Nearby.peerName.length > 0)
                                    return "与 " + Nearby.peerName + " 传输中 · " + Nearby.statusText
                                return Nearby.statusText
                            }
                            return "先在上方选中附近或已信任设备，再选择文件直接发送。对方会自动开启接收，无需对方操作或确认码；完成后恢复原 Wi-Fi。"
                        }
                        color: Expressive.contentVariantLight
                    }

                    TenderText {
                        role: "bodyMedium"
                        visible: Nearby.state === "done" && Nearby.summaryText.length > 0
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: Nearby.summaryText + (Nearby.role === "send" && !Nearby.wifiRestored ? " · 原 Wi-Fi 未恢复，请手动连接" : "")
                        color: Nearby.wifiRestored ? Expressive.primaryLight : Expressive.error
                    }
                }
            }

            // ---------- Transfers ----------
            Rectangle {
                visible: Nearby.transfers.length > 0
                width: col.width
                height: transfersCol.implicitHeight + 40
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: transfersCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 12

                    Item {
                        width: parent.width
                        height: 40
                        TenderText {
                            role: "titleMedium"
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            text: Nearby.role === "send" ? "发送进度" : "接收进度"
                            color: Expressive.contentLight
                        }
                        Button {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            visible: Nearby.busy
                            text: "取消"
                            buttonRole: 3
                            onClicked: Nearby.cancelCurrent()
                        }
                    }

                    Repeater {
                        model: Nearby.transfers
                        delegate: Rectangle {
                            width: transfersCol.width
                            height: itemCol.implicitHeight + 24
                            radius: Expressive.shapeLg
                            color: Expressive.surfaceContainerHighLight

                            Column {
                                id: itemCol
                                x: 14
                                y: 12
                                width: parent.width - 28
                                spacing: 6

                                Row {
                                    width: parent.width
                                    spacing: 8
                                    TenderText {
                                        role: "bodyMedium"
                                        width: parent.width - stateText.width - 12
                                        elide: Text.ElideMiddle
                                        text: modelData.name
                                        color: Expressive.contentLight
                                        font.weight: 500
                                    }
                                    TenderText {
                                        role: "caption"
                                        id: stateText
                                        text: page.statusLabel(modelData.status)
                                        color: page.statusColor(modelData.status)
                                    }
                                }

                                ProgressBar {
                                    width: parent.width
                                    value: modelData.size > 0 ? Math.min(1, modelData.done / modelData.size) : (modelData.status === "done" ? 1 : 0)
                                }

                                Row {
                                    width: parent.width
                                    spacing: 10
                                    TenderText {
                                        role: "caption"
                                        text: page.formatBytes(modelData.done || 0) + " / " + page.formatBytes(modelData.size || 0)
                                        color: Expressive.contentVariantLight
                                    }
                                    TenderText {
                                        role: "caption"
                                        visible: modelData.status === "transferring" && Number(modelData.speed || 0) > 0
                                        text: page.formatSpeed(modelData.speed)
                                        color: Expressive.contentVariantLight
                                    }
                                    TenderText {
                                        role: "caption"
                                        visible: modelData.status === "transferring" && Number(modelData.eta || -1) > 0
                                        text: "剩余 " + page.formatEta(modelData.eta)
                                        color: Expressive.contentVariantLight
                                    }
                                }

                                Item {
                                    width: parent.width
                                    height: openFolderBtn.visible ? openFolderBtn.height : pathText.implicitHeight
                                    visible: modelData.status === "done" && modelData.path && modelData.path.length > 0

                                    TenderText {
                                        id: pathText
                                        anchors.left: parent.left
                                        anchors.right: openFolderBtn.visible ? openFolderBtn.left : parent.right
                                        anchors.rightMargin: openFolderBtn.visible ? 8 : 0
                                        anchors.verticalCenter: parent.verticalCenter
                                        role: "caption"
                                        elide: Text.ElideMiddle
                                        text: modelData.path
                                        color: Expressive.contentVariantLight
                                    }

                                    Button {
                                        id: openFolderBtn
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        visible: Nearby.role === "receive"
                                        height: 30
                                        text: "打开文件夹"
                                        buttonRole: 2
                                        onClicked: App.openFileLocation(modelData.path)
                                    }
                                }

                                Text {
                                    visible: modelData.status === "done" && modelData.sha256 && modelData.sha256.length > 0
                                    width: parent.width
                                    elide: Text.ElideMiddle
                                    text: "SHA-256 " + modelData.sha256
                                    color: Expressive.contentVariantLight
                                    font.family: "Cascadia Mono"
                                    font.pixelSize: Expressive.type.caption.size
                                }

                                TenderText {
                                    role: "caption"
                                    visible: modelData.status === "error" && modelData.error && modelData.error.length > 0
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    text: modelData.error
                                    color: Expressive.error
                                }
                            }
                        }
                    }

                    TenderText {
                        role: "bodyMedium"
                        visible: Nearby.summaryText.length > 0
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: Nearby.summaryText
                        color: Expressive.contentLight
                    }
                }
            }

            TenderText {
                role: "caption"
                width: col.width
                wrapMode: Text.Wrap
                text: "提示：在「附近设备」里选中目标后直接点发送，对方会自动开启热点并接收，无需对方手动接受，也无需配对码。首次作为接收端时 Tender 会请求管理员权限添加 Windows 防火墙入站规则（TCP 47654 · 仅本地子网）。传输使用热点直连与端到端加密。"
                color: Expressive.muted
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

}
