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
        objectName: "profileAvatar"
        title: "个人信息"
        spacing: 14

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "头像与名称显示在 Tender 锁屏：封面页与解锁卡片。"
            color: Expressive.contentVariantLight
        }

        Row {
            width: parent.width
            spacing: 16

            Rectangle {
                width: 72
                height: 72
                radius: 36
                color: Expressive.withAlpha(Expressive.primaryLight, 0.22)
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.contentLight, 0.25)

                Image {
                    id: avatarPreview
                    anchors.fill: parent
                    source: Lock.profileAvatarUrl
                    sourceSize: Qt.size(144, 144)
                    fillMode: Image.PreserveAspectCrop
                    cache: false
                    smooth: true
                    visible: status === Image.Ready
                }
                TenderText {
                    anchors.centerIn: parent
                    visible: avatarPreview.status !== Image.Ready
                    role: "title"
                    text: Lock.lockScreenUserInitial
                    color: Expressive.contentLight
                }
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Row {
                    spacing: 8

                    Button {
                        text: "选择头像…"
                        buttonRole: 2
                        onClicked: App.openPicker("pickImage",
                            "图片 (*.png *.jpg *.jpeg *.bmp *.webp);;所有文件 (*.*)",
                            "", "profile.avatar")
                    }
                    Button {
                        text: "移除头像"
                        buttonRole: 3
                        enabled: Lock.profileAvatar.length > 0
                        onClicked: Lock.clearProfileAvatar()
                    }
                }
                TenderText {
                    role: "caption"
                    text: Lock.profileAvatar.length > 0
                        ? "已设置头像"
                        : "未设置头像（显示名称首字母）"
                    color: Expressive.contentVariantLight
                }
            }
        }
    }

    SettingSection {
        objectName: "profileName"
        title: "显示名称"
        spacing: 8

        InputField {
            id: nameField
            width: parent.width
            maxLength: 32
            text: Lock.profileName
            placeholderText: "Blinvo"
            onEdited: (value) => Lock.profileName = value
            onAccepted: Lock.profileName = text
        }
        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "留空时显示默认名称 Blinvo。"
            color: Expressive.contentVariantLight
        }
    }
}
