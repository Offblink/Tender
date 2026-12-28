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
            title: "离开一下（Away）"
            iconName: "\uE724"
            subtitle: "模型 API、接收目录与写前备份"
            onClicked: root.sectionRequested("away")
        }
    }

    SettingSection {
        title: "附近传输"

        SettingRow {
            objectName: "nearbyEnabled"
            label: "启用附近传输"
            checked: Nearby.enabled
            onToggled: (c) => Nearby.enabled = c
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

        SettingsLinkRow {
            objectName: "nearbyTrusted"
            title: "已信任设备管理"
            iconName: "\uE774"
            subtitle: "已信任 " + (Nearby.trustedPeers || []).length
                + " 台 · 去「附近传输」页配对 / 忘记设备"
            onClicked: root.subpageRequested("nearby")
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "设置页只放开关；接收 / 发送 / 进度与信任设备管理在开始页顶部的「附近传输」卡片里。接收端会临时开启 Tender-XXXXXX 移动热点，结束后自动恢复原热点与 Wi-Fi。"
            color: Expressive.contentVariantLight
        }
    }
}
