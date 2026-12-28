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
        title: "文件管理器"

        SettingRow {
            objectName: "fileManagerShowHidden"
            label: "显示隐藏文件"
            checked: App.fileManagerShowHidden
            onToggled: (c) => App.setFileManagerShowHidden(c)
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "文件窗口会列出隐藏文件。"
            color: Expressive.contentVariantLight
        }

        SettingRow {
            objectName: "folderHandler"
            label: "接管文件夹打开"
            checked: App.folderHandlerEnabled
            onToggled: (c) => App.setFolderHandlerEnabled(c)
        }

        SettingRow {
            objectName: "redirectWindows"
            label: "重定向资源管理器窗口到 Tender"
            checked: App.redirectWindowsEnabled
            onToggled: (c) => App.setRedirectWindowsEnabled(c)
        }

        SettingRow {
            objectName: "takeoverFileDialogs"
            label: "接管其他应用的文件选择器"
            checked: App.takeoverFileDialogsEnabled
            onToggled: (c) => App.setTakeoverFileDialogsEnabled(c)
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "默认关闭。开启后，其他应用打开文件或选择文件夹时用 Tender 选择器覆盖原对话框；关闭后立即恢复系统原生选择器。"
            color: Expressive.contentVariantLight
        }

        SettingRow {
            objectName: "selfHeal"
            label: "自动修复入口关联"
            checked: App.selfHealEnabled
            onToggled: (c) => App.setSelfHealEnabled(c)
        }

        Rectangle {
            objectName: "folderAssocStatus"
            width: parent.width
            height: 80
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerLowLight
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

            Column {
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.right: parent.right
                anchors.rightMargin: 228
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                TenderText {
                    role: "bodyMedium"
                    text: "入口关联状态：" + (App.assocStatus === "ok" ? "已生效"
                        : App.assocStatus === "repaired" ? "已自动修复"
                        : App.assocStatus === "failed" ? "未生效 / 应用失败"
                        : App.assocStatus === "fallback" ? "已回落（仅窗口重定向）"
                        : "未启用")
                    color: App.assocStatus === "failed" ? Expressive.error : Expressive.contentLight
                }
                TenderText {
                    role: "caption"
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: "仅影响当前用户；关闭开关或「恢复原生」即还原。"
                    color: Expressive.contentVariantLight
                }
            }

            Row {
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Button {
                    text: "重新应用"
                    buttonRole: 2
                    onClicked: App.reapplyFolderAssociation()
                }
                Button {
                    text: "恢复原生"
                    buttonRole: 2
                    onClicked: App.restoreFolderAssociation()
                }
            }
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "由 Tender 接管文件夹打开；窗口重定向会拦截新开的资源管理器窗口。「用资源管理器打开」不会被拦截。"
            color: Expressive.contentVariantLight
        }
    }

    SettingSection {
        title: "媒体查看器 · Feel"

        SettingsLinkRow {
            objectName: "feelEntry"
            title: "媒体查看器 · Feel"
            subtitle: "内置图片 / 视频 / 音频查看与播放"
            iconName: "\uE768"
            onClicked: root.subpageRequested("feel")
        }

        SettingRow {
            objectName: "feelTakeover"
            label: "接管媒体文件打开（用 Feel 打开图片 / 视频 / 音频）"
            checked: App.feelTakeoverEnabled
            onToggled: (c) => App.setFeelTakeoverEnabled(c)
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "默认关闭。开启后双击常见图片 / 视频 / 音频文件由 Feel 打开：写入当前用户 ProgID 与扩展名关联并备份原默认，关闭开关或退出 Tender 时恢复。"
            color: Expressive.contentVariantLight
        }

        Row {
            spacing: 10
            Button {
                objectName: "feelRestore"
                text: "恢复原关联"
                buttonRole: 2
                enabled: App.feelTakeoverEnabled
                onClicked: App.restoreFeelTakeover()
            }
            TenderText {
                role: "caption"
                anchors.verticalCenter: parent.verticalCenter
                text: "状态：" + (App.feelTakeoverStatus === "ok" ? "已接管"
                       : (App.feelTakeoverStatus === "repaired" ? "已接管（已修复）"
                       : (App.feelTakeoverStatus === "failed" ? "未生效" : "未启用")))
                color: Expressive.contentVariantLight
            }
        }
    }
}
