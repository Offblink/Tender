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
        title: "扩展工具"
        spacing: 10

        SettingsLinkRow {
            objectName: "wallpaper"
            title: "壁纸"
            iconName: "\uE91B"
            subtitle: Wallpaper.active
                ? "正在桌面显示 · " + Wallpaper.statusText
                : "允许动态壁纸（GIF 动图）与静态图片，图标照常显示"
            onClicked: root.subpageRequested("dyn")
        }

        SettingsLinkRow {
            objectName: "fenglazi"
            title: "凤辣子 · 使用时长统计"
            iconName: "\uE823"
            subtitle: Usage.enabled
                ? "今日 " + Usage.todayText + " · " + Usage.statusText
                : "已关闭 · 点击开启"
            onClicked: root.subpageRequested("usage")
        }

        SettingsLinkRow {
            objectName: "lock"
            title: "铜雀 · 应用锁"
            iconName: "\uE72E"
            subtitle: Lock.configured
                ? Lock.statusText + (Lock.ruleCount > 0 ? " · " + Lock.ruleCount + " 条规则" : "")
                : "为程序设置 PIN，切到该程序时自动遮挡"
            onClicked: root.subpageRequested("lock")
        }

        SettingsLinkRow {
            objectName: "awayConfig"
            title: "附近 · 聊天与文件传输"
            iconName: "\uE724"
            subtitle: "聊天、文件传输与离开一下 · 已信任 " + (Nearby.trustedPeers || []).length + " 台"
            onClicked: root.sectionRequested("away")
        }
    }
}
