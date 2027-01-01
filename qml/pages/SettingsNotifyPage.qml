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

    SettingSection {
        title: "系统通知"

        SettingRow {
            objectName: "notifyTakeover"
            label: "接管系统通知"
            checked: App.notifyTakeover
            onToggled: (c) => App.setNotifyTakeover(c)
        }

        TenderText {
            role: "caption"
            width: parent.width
            visible: App.notifyBusy || App.notifyError.length > 0
            wrapMode: Text.Wrap
            text: App.notifyBusy ? "正在请求通知访问权限…" : App.notifyError
            color: App.notifyError.length > 0 ? Expressive.error : Expressive.contentVariantLight
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "由 Tender 显示通知卡片，Win+N 可打开通知历史。"
            color: Expressive.contentVariantLight
        }

        Button {
            objectName: "notifyTest"
            text: "测试通知"
            onClicked: App.showTestNotification()
        }

        SettingRow {
            objectName: "soundEnabled"
            label: "通知铃声"
            checked: App.soundEnabled
            onToggled: (c) => App.setSoundEnabled(c)
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "提醒、离开一下来信、文件传输完成、截屏/录屏保存与低电量使用各自专属铃声（截屏失败为低沉提示音）。"
            color: Expressive.contentVariantLight
        }

        Row {
            objectName: "soundPreview"
            spacing: 8
            Button {
                text: "试听提醒"
                onClicked: App.previewSound("reminder")
            }
            Button {
                text: "试听传输"
                onClicked: App.previewSound("transfer")
            }
            Button {
                text: "试听截屏"
                onClicked: App.previewSound("capture")
            }
            Button {
                text: "试听低电量"
                onClicked: App.previewSound("battery-low")
            }
            Button {
                text: "试听来信"
                onClicked: App.previewSound("away-message")
            }
        }
    }

    SettingSection {
        title: "低电量提醒"

        SettingRow {
            objectName: "batteryTakeover"
            label: "接管低电量提示"
            checked: App.batteryTakeover
            onToggled: (c) => App.setBatteryTakeover(c)
        }

        Rectangle {
            objectName: "batteryThreshold"
            width: parent.width
            height: 60
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerLowLight
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

            TenderText {
                role: "bodyMedium"
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: "低电量提示下限"
                color: Expressive.contentLight
            }

            Row {
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Button {
                    text: "−"
                    enabled: App.batteryLowThreshold > App.batteryLowThresholdMin
                    onClicked: App.setBatteryLowThreshold(App.batteryLowThreshold - 1)
                }
                TenderText {
                    role: "bodyMedium"
                    width: 56
                    height: 40
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: Text.AlignHCenter
                    text: App.batteryLowThreshold + "%"
                    color: Expressive.contentLight
                    font.weight: 600
                }
                Button {
                    text: "+"
                    enabled: App.batteryLowThreshold < 50
                    onClicked: App.setBatteryLowThreshold(App.batteryLowThreshold + 1)
                }
            }
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "当前状态：" + (Status.batteryPresent ? Status.batteryStatus
                                                        : "未检测到电池（接入电池后生效）")
            color: Expressive.contentVariantLight
        }

        TenderText {
            role: "caption"
            width: parent.width
            visible: App.batteryAlertError.length > 0
            wrapMode: Text.Wrap
            text: App.batteryAlertError
            color: Expressive.error
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "电量降到下限时由 Tender 弹出提醒卡片并播放提示音。接管期间会关闭 Windows 的低电量通知（关键电量提醒与自动休眠保持不变），退出 Tender 或关闭此开关后恢复。"
            color: Expressive.contentVariantLight
        }

        Button {
            objectName: "batteryTest"
            text: "测试低电量提醒"
            onClicked: App.testBatteryNotification()
        }
    }
}
