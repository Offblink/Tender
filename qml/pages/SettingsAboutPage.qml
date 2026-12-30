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
        objectName: "about"
        title: "Tender"

        TenderText {
            role: "body"
            width: parent.width
            text: "Tender " + App.version
            color: Expressive.contentLight
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "设计规格：Expressive.css（MIT）· Windows 8 Microsoft Design Language\n运行时：Qt " + App.qtVersion + "（LGPLv3，动态链接）"
            color: Expressive.muted
        }
    }

    SettingSection {
        title: "更新"
        spacing: 10

        SettingRow {
            objectName: "updateAutoCheck"
            label: "自动检查更新"
            subtitle: "启动后每天自动检查一次 GitHub 发布"
            checked: Update.autoCheck
            onToggled: (c) => Update.autoCheck = c
        }

        Rectangle {
            objectName: "updateCheck"
            width: parent.width
            height: updateCol.implicitHeight + 28
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerLowLight
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

            Column {
                id: updateCol
                x: 16
                y: 14
                width: parent.width - 32
                spacing: 10

                TenderText {
                    role: "bodyMedium"
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: Update.statusText
                    color: Update.error.length > 0 ? Expressive.error : Expressive.contentLight
                }

                TenderText {
                    visible: Update.updateAvailable && Update.releaseNotes.length > 0
                    role: "caption"
                    width: parent.width
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    text: Update.releaseNotes
                    color: Expressive.contentVariantLight
                }

                TenderText {
                    visible: Update.error.length > 0
                    role: "caption"
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: Update.error
                    color: Expressive.error
                }

                ProgressBar {
                    visible: Update.downloading || Update.installing
                    width: parent.width
                    value: Update.installing ? -1 : Update.progress / 100
                }

                Row {
                    spacing: 8

                    Button {
                        text: Update.checking ? "检查中…" : "检查更新"
                        buttonRole: 1
                        enabled: !Update.checking && !Update.downloading && !Update.installing
                        onClicked: Update.checkNow()
                    }

                    Button {
                        visible: Update.downloading
                        text: "取消下载"
                        buttonRole: 2
                        onClicked: Update.cancelDownload()
                    }

                    Button {
                        visible: Update.updateAvailable && !Update.downloading && !Update.installing
                        text: "立即更新到 " + Update.latestTag
                        buttonRole: 1
                        enabled: !Update.checking
                        onClicked: Update.installUpdate()
                    }
                }
            }
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "更新会从 GitHub 发布页下载 Windows 版压缩包，校验并替换当前程序目录；配置与数据（%APPDATA%\\Tender）保留不变。"
            color: Expressive.contentVariantLight
        }
    }
}
