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
        title: "截屏与录屏"

        SettingRow {
            objectName: "capturePrtsc"
            label: "接管 PrtSc 截屏（Alt+PrtSc 截取窗口）"
            checked: App.capturePrtscEnabled
            onToggled: (c) => App.setCapturePrtscEnabled(c)
        }

        PathRow {
            objectName: "captureDirScreenshot"
            label: "默认截图目录"
            value: App.captureScreenshotDir
            placeholder: "图片\\Screenshots"
            onBrowse: App.pickCaptureDir("screenshot")
        }

        PathRow {
            objectName: "captureDirRecord"
            label: "默认录屏目录"
            value: App.captureRecordDir
            placeholder: "视频\\Captures"
            onBrowse: App.pickCaptureDir("record")
        }

        Rectangle {
            objectName: "captureFps"
            width: parent.width
            height: 64
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerLowLight
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

            TenderText {
                role: "bodyMedium"
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: "录制帧率"
                color: Expressive.contentLight
            }

            Row {
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Button {
                    text: "30 fps"
                    buttonRole: App.captureRecordFps === 30 ? 1 : 2
                    onClicked: App.setCaptureRecordFps(30)
                }
                Button {
                    text: "60 fps"
                    buttonRole: App.captureRecordFps === 60 ? 1 : 2
                    onClicked: App.setCaptureRecordFps(60)
                }
            }
        }

        Rectangle {
            objectName: "captureOcrLanguage"
            width: parent.width
            height: 64
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerLowLight
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

            TenderText {
                role: "bodyMedium"
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: "OCR 语言"
                color: Expressive.contentLight
            }

            Row {
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Repeater {
                    model: [
                        { label: "自动", value: "auto" },
                        { label: "中文", value: "zh-Hans-CN" },
                        { label: "EN-US", value: "en-US" },
                        { label: "EN-GB", value: "en-GB" }
                    ]
                    delegate: Button {
                        text: modelData.label
                        buttonRole: App.captureOcrLanguage === modelData.value ? 1 : 2
                        onClicked: App.setCaptureOcrLanguage(modelData.value)
                    }
                }
            }
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "PrtSc 打开截屏/录屏/OCR/滚动截屏遮罩（Alt+PrtSc 截取窗口）；Win+PrtSc、Win+Shift+S 保持系统原生。录屏选区确认后先 3 秒倒计时再开始，倒计时不计入视频；录屏中仍可截屏或 OCR。滚动截屏自动滚动窗口并拼接长图（仅向下，最多 25 屏 / 16000 px，可随时停止）。OCR 仅本机处理，只支持印刷体，不保留表格结构；系统缺少语言包时无法识别对应语言。"
            color: Expressive.contentVariantLight
        }
    }

    SettingSection {
        title: "语音输入"

        SettingRow {
            objectName: "voiceWinHijack"
            label: "接管 Win+H 语音输入（本地离线识别，首次使用下载约 300 MB 模型）"
            checked: Voice.winHijackEnabled
            onToggled: (c) => Voice.setWinHijackEnabled(c)
        }

        SettingRow {
            objectName: "voicePunctuation"
            label: "自动添加逗号和句号"
            checked: Voice.autoPunctuationEnabled
            onToggled: (c) => Voice.setAutoPunctuationEnabled(c)
        }

        Rectangle {
            objectName: "voiceModel"
            width: parent.width
            height: 56
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerLowLight
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

            Text {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                text: Voice.modelStatusText
                color: Voice.modelReady
                    ? Expressive.contentVariantLight
                    : Expressive.error
                font.family: Expressive.fontFamily
                font.pixelSize: 12
                wrapMode: Text.Wrap
                verticalAlignment: Text.AlignVCenter
            }
        }

        Button {
            objectName: "voiceModelDownload"
            visible: !Voice.modelReady
            enabled: !Voice.modelDownloading
            text: Voice.modelDownloading
                ? ("正在下载语音模型 " + Voice.modelProgress + "%")
                : "下载语音模型（约 300 MB）"
            onClicked: Voice.downloadModels()
        }
    }
}
