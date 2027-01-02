import QtQuick
import Tender

Column {
    id: root
    spacing: 20
    width: parent ? parent.width : 0

    signal subpageRequested(string target)
    signal sectionRequested(string sectionId)
    signal taskbarConfirmRequested()
    signal desktopRestoreRequested()
    signal awayClearRequested()

    function saveAwayApiKey() {
        var key = awayApiKeyField.text.trim()
        if (key.length === 0)
            return
        if (Away.saveApiKey(key))
            awayApiKeyField.clear()
    }

    SettingSection {
        title: "模型 API"
        spacing: 10

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "「附近」= 聊天 + 文件传输 + 可选离开一下。设备链路只走局域网 / 热点直连，不跨互联网。消息接收在 Tender 运行期间始终开启（仅限已信任设备），聊天和文件传输不需要 API。下面的 API 供「离开一下」使用：开启后，信使会自动处理并回复收到的消息，可读写、删除本机文件（默认写前备份、删除进回收站并记录审计）；模型请求会发往这里填写的 API 端点（可填本地端点完全离线）。开关、对话与文件卡片在开始页「附近」卡片和「附近」页面中。"
            color: Expressive.contentVariantLight
        }

        Column {
            objectName: "awayApiUrl"
            width: parent.width
            spacing: 6

            TenderText {
                role: "caption"
                text: "API 地址（OpenAI 兼容完整端点，直接 POST 到此地址）"
                color: Expressive.contentVariantLight
            }
            InputField {
                id: awayApiUrlField
                width: parent.width
                maxLength: 512
                text: Away.apiUrl
                placeholderText: "https://api.example.com/v1/chat/completions"
                onAccepted: Away.apiUrl = text
                onEdited: (value) => Away.apiUrl = value
            }
        }

        Column {
            objectName: "awayModel"
            width: parent.width
            spacing: 6

            TenderText {
                role: "caption"
                text: "模型"
                color: Expressive.contentVariantLight
            }
            InputField {
                id: awayModelField
                width: parent.width
                maxLength: 128
                text: Away.model
                placeholderText: "例如 deepseek-chat / local-model"
                onAccepted: Away.model = text
                onEdited: (value) => Away.model = value
            }
        }

        Column {
            objectName: "awayApiKey"
            width: parent.width
            spacing: 6

            TenderText {
                role: "caption"
                text: "API Key（使用 Windows DPAPI 加密保存，界面与日志不回显）"
                color: Expressive.contentVariantLight
            }
            Row {
                width: parent.width
                spacing: 8

                InputField {
                    id: awayApiKeyField
                    width: parent.width - awayKeySaveBtn.width - awayKeyClearBtn.width - 16
                    maxLength: 512
                    echoMode: TextInput.Password
                    placeholderText: Away.apiKeySaved ? "已保存（输入新 Key 覆盖）" : "输入 API Key"
                    onAccepted: root.saveAwayApiKey()
                }
                Button {
                    id: awayKeySaveBtn
                    text: "保存"
                    buttonRole: 1
                    enabled: awayApiKeyField.text.trim().length > 0
                    onClicked: root.saveAwayApiKey()
                }
                Button {
                    id: awayKeyClearBtn
                    text: "清除"
                    buttonRole: 2
                    enabled: Away.apiKeySaved
                    onClicked: {
                        Away.clearApiKey()
                        awayApiKeyField.clear()
                    }
                }
            }
            TenderText {
                role: "caption"
                text: Away.apiKeySaved ? "API Key 已保存" : "未保存 API Key"
                color: Away.apiKeySaved ? Expressive.primaryLight : Expressive.contentVariantLight
            }
        }

        Row {
            objectName: "awayTest"
            width: parent.width
            spacing: 10

            Button {
                id: awayTestBtn
                text: Away.testing ? "测试中…" : "测试连接"
                buttonRole: 2
                enabled: !Away.testing
                onClicked: Away.testConnection()
            }
            TenderText {
                role: "caption"
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - awayTestBtn.width - 10
                wrapMode: Text.Wrap
                text: Away.testStatus.length > 0
                      ? Away.testStatus
                      : "用当前配置发送一次最小请求（无工具、10 秒超时），不会输出 API Key。"
                color: Away.testStatus.indexOf("连接成功") === 0
                       ? Expressive.primaryLight : Expressive.contentVariantLight
            }
        }

        TenderText {
            role: "caption"
            visible: Away.error.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            text: Away.error
            color: Expressive.error
        }
    }

    SettingSection {
        title: "附近传输与设备"

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "附近文件传输始终开启（无需开关）：靠近的设备会自动发现，聊天框「发送文件」直接发给对方，对方自动接收。"
            color: Expressive.contentVariantLight
        }

        SettingRow {
            objectName: "nearbyBle"
            label: "蓝牙辅助发现（不可用时自动降级为 Wi-Fi 扫描）"
            checked: Nearby.bleRendezvous
            onToggled: (c) => Nearby.bleRendezvous = c
        }

        SettingRow {
            objectName: "nearbyAutoAccept"
            label: "已信任设备自动接受"
            checked: Nearby.autoAcceptTrusted
            onToggled: (c) => Nearby.autoAcceptTrusted = c
        }

        PathRow {
            objectName: "nearbyReceiveDir"
            label: "附近接收目录（附近设备发来的文件保存到此）"
            value: Nearby.receiveDir
            placeholder: "Downloads\\TenderNearby"
            onBrowse: App.openPicker("pickFolder", "", Nearby.receiveDir, "nearby.dir")
        }

        SettingsLinkRow {
            objectName: "awayPeers"
            title: "已信任设备管理"
            iconName: "\uE774"
            subtitle: "已信任 " + (Away.trustedPeers || []).length
                + " 台 · 去「附近」页配对 / 忘记设备"
            onClicked: root.subpageRequested("away")
        }
    }

    SettingSection {
        title: "离开一下与安全"

        SettingRow {
            objectName: "awayBackup"
            label: "写前备份（覆盖、追加、永久删除前先备份；备份失败则中止操作）"
            checked: Away.backupBeforeWrite
            onToggled: (c) => Away.backupBeforeWrite = c
        }

        SettingRow {
            objectName: "awayHotspot"
            label: "移动热点兜底（双方不在同一局域网时由本机提供 Tender-XXXXXX 热点；开启离开一下期间保持，关闭后恢复原热点）"
            checked: Away.hotspotFallback
            onToggled: (c) => Away.hotspotFallback = c
        }

        PathRow {
            objectName: "awayReceiveDir"
            label: "离开一下接收目录（信使自动收发与请求发来的文件保存到此）"
            value: Away.receiveDir
            placeholder: "Downloads\\TenderAway"
            onBrowse: App.openPicker("pickFolder", "", Away.receiveDir, "away.dir")
        }
    }

    SettingSection {
        title: "对话记录"

        Row {
            width: parent.width
            spacing: 12

            Button {
                objectName: "awayClear"
                text: "清空对话记录"
                buttonRole: 2
                enabled: (Away.sessions || []).length > 0
                onClicked: root.awayClearRequested()
            }
            TenderText {
                role: "caption"
                anchors.verticalCenter: parent.verticalCenter
                text: "共 " + (Away.sessions || []).length + " 个会话 · 不影响审计与备份"
                color: Expressive.contentVariantLight
            }
        }
    }
}
