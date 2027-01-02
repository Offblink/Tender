import QtQuick
import Tender

Column {
    id: root
    spacing: 20
    width: parent ? parent.width : 0

    signal intendResetRequested()

    property int copiedIndex: -1
    property bool primaryCopied: false
    property bool showAllUrls: false

    function copyText(value, rowIndex) {
        clipHelper.text = value
        clipHelper.selectAll()
        clipHelper.copy()
        clipHelper.text = ""
        if (rowIndex >= 0) {
            copiedIndex = rowIndex
        } else {
            primaryCopied = true
            primaryCopiedTimer.restart()
        }
    }

    Component.onCompleted: Intend.refresh()

    // Invisible helper: TextEdit.copy() writes the selection to the system clipboard.
    TextEdit {
        id: clipHelper
        visible: false
        readOnly: true
        text: ""
    }

    Timer {
        id: copiedTimer
        interval: 1500
        onTriggered: root.copiedIndex = -1
    }

    Timer {
        id: primaryCopiedTimer
        interval: 1500
        onTriggered: root.primaryCopied = false
    }

    SettingSection {
        title: "InTend 手机接入"
        spacing: 12

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "手机（InTend）通过同一局域网的 HTTP 服务连接本机：扫码配对后可以聊天（由「离开一下」的信使代答）、互传文件、让本机联系另一台已信任的 PC。服务固定监听 TCP " + Intend.port + "，仅限同一局域网。"
            color: Expressive.contentVariantLight
        }

        SettingRow {
            objectName: "intendEnabled"
            label: "启用 InTend 手机接入"
            subtitle: Intend.enabled
                ? (Intend.listening ? "正在监听 0.0.0.0:" + Intend.port : "已开启（未在监听）")
                : "关闭时不监听端口"
            checked: Intend.enabled
            onToggled: (c) => Intend.enabled = c
        }

        TenderText {
            objectName: "intendNotice"
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: Intend.permissionNotice
            color: Expressive.contentVariantLight
        }

        TenderText {
            role: "caption"
            visible: Intend.error.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            text: "错误：" + Intend.error
            color: Expressive.error
        }
    }

    SettingSection {
        visible: Intend.enabled
        title: "扫码配对"

        Row {
            width: parent.width
            spacing: 20

            Rectangle {
                width: 208
                height: 208
                radius: Expressive.shapeLg
                color: "white"
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.6)

                Image {
                    objectName: "intendQr"
                    anchors.centerIn: parent
                    width: 192
                    height: 192
                    source: Intend.qrSource
                    sourceSize.width: 192
                    sourceSize.height: 192
                    cache: false
                    smooth: false
                    fillMode: Image.PreserveAspectFit
                }
            }

            Column {
                width: parent.width - 228
                spacing: 8

                TenderText {
                    role: "bodyMedium"
                    text: "用 InTend 手机端扫码，或在手机浏览器打开下面的地址"
                }

                Row {
                    width: parent.width
                    spacing: 8

                    TextEdit {
                        objectName: "intendUrl"
                        width: parent.width - intendUrlCopyBtn.width - 8
                        text: Intend.primaryUrl
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.WrapAnywhere
                        color: Expressive.content
                        font.pixelSize: 13
                        font.family: "Consolas"
                        activeFocusOnPress: false
                        cursorPosition: 0
                        height: contentHeight + 4
                        onTextChanged: cursorPosition = 0
                    }
                    Button {
                        id: intendUrlCopyBtn
                        objectName: "intendUrlCopy"
                        width: 72
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.primaryCopied ? "已复制" : "复制"
                        buttonRole: 2
                        onClicked: root.copyText(Intend.primaryUrl, -1)
                    }
                }

                Row {
                    spacing: 10

                    Button {
                        objectName: "intendResetToken"
                        text: "重置令牌"
                        buttonRole: 2
                        onClicked: root.intendResetRequested()
                    }
                    TenderText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "caption"
                        text: "旧令牌立即失效，已配对手机需要重新扫码"
                        color: Expressive.contentVariantLight
                    }
                }

                TenderText {
                    role: "caption"
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: "最近访问：" + (Intend.lastPhoneSeen.length > 0
                        ? (Intend.lastPhoneName.length > 0 ? Intend.lastPhoneName + " · " : "") + Intend.lastPhoneSeen
                        : "尚未有手机访问")
                    color: Expressive.contentVariantLight
                }
            }
        }

        Column {
            objectName: "intendAllUrls"
            width: parent.width
            spacing: 6

            Row {
                spacing: 8

                TenderText {
                    anchors.verticalCenter: parent.verticalCenter
                    role: "caption"
                    text: "全部地址：" + (Intend.urls || []).length + " 个（虚拟网卡/回环等备用地址）"
                    color: Expressive.contentVariantLight
                }
                Button {
                    objectName: "intendUrlsToggle"
                    text: root.showAllUrls ? "收起" : "展开全部地址"
                    buttonRole: 3
                    onClicked: root.showAllUrls = !root.showAllUrls
                }
            }

            Repeater {
                model: Intend.urls || []
                delegate: Row {
                    objectName: "intendUrlRow"
                    visible: root.showAllUrls
                    width: parent.width
                    spacing: 8

                    TextEdit {
                        width: parent.width - urlCopyBtn.width - 8
                        text: modelData
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.WrapAnywhere
                        color: Expressive.content
                        font.pixelSize: 13
                        font.family: "Consolas"
                        activeFocusOnPress: false
                        cursorPosition: 0
                        height: contentHeight + 4
                        onTextChanged: cursorPosition = 0
                    }
                    Button {
                        id: urlCopyBtn
                        width: 72
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.copiedIndex === index ? "已复制" : "复制"
                        buttonRole: 2
                        onClicked: {
                            root.copyText(modelData, index)
                            copiedTimer.restart()
                        }
                    }
                }
            }
        }
    }

    SettingSection {
        visible: Intend.enabled
        title: "网络与防火墙"

        Column {
            width: parent.width
            spacing: 6

            TenderText {
                role: "caption"
                text: "本机局域网地址（首选地址用于二维码）"
                color: Expressive.contentVariantLight
            }
            Repeater {
                model: Intend.addresses || []
                delegate: TenderText {
                    role: "caption"
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: modelData.ip + "  ·  " + modelData.label
                        + (modelData.virtual ? "（虚拟网卡）" : (index === 0 ? "（首选）" : ""))
                    color: modelData.virtual ? Expressive.contentVariantLight : Expressive.content
                }
            }
        }

        Row {
            width: parent.width
            spacing: 10

            Button {
                objectName: "intendFirewall"
                text: Intend.firewallBusy
                    ? "处理中…"
                    : (Intend.firewallState === "granted"
                        ? "防火墙已放行"
                        : "放行防火墙（TCP " + Intend.port + "）")
                buttonRole: Intend.firewallState === "granted" ? 2 : 1
                enabled: !Intend.firewallBusy && Intend.firewallState !== "granted"
                onClicked: Intend.applyFirewall()
            }
            TenderText {
                anchors.verticalCenter: parent.verticalCenter
                role: "caption"
                width: parent.width - 220
                wrapMode: Text.Wrap
                text: Intend.firewallState === "granted"
                    ? "入站规则「Tender InTend」已存在（局域网可访问）"
                    : Intend.firewallState === "missing"
                        ? "未检测到入站规则。未放行时手机可能连接超时（公共网络配置下会被系统防火墙拦截）。"
                        : ""
                color: Expressive.contentVariantLight
            }
        }
    }
}
