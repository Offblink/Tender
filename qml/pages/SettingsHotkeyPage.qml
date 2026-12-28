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
        title: "Win 键热键"

        SettingRow {
            objectName: "hotkeyStart"
            label: "Win 键打开开始屏幕"
            checked: App.hotkeyStartEnabled
            onToggled: (c) => App.setHotkeyStartEnabled(c)
        }
        SettingRow {
            objectName: "hotkeyCharms"
            label: "Win+C 打开 charms"
            checked: App.hotkeyCharmsEnabled
            onToggled: (c) => App.setHotkeyCharmsEnabled(c)
        }
        SettingRow {
            objectName: "hotkeyNotifications"
            label: "Win+N 打开通知历史"
            checked: App.hotkeyNotificationsEnabled
            onToggled: (c) => App.setHotkeyNotificationsEnabled(c)
        }
        SettingRow {
            objectName: "hotkeySettings"
            label: "Win+S 打开设置"
            checked: App.hotkeySettingsEnabled
            onToggled: (c) => App.setHotkeySettingsEnabled(c)
        }
        SettingRow {
            objectName: "hotkeyRun"
            label: "Win+R 打开 Tender 运行框"
            checked: App.hotkeyRunEnabled
            onToggled: (c) => App.setHotkeyRunEnabled(c)
        }
        SettingRow {
            objectName: "hotkeyTaskMgr"
            label: "Win+T 打开 Tender 任务管理器"
            checked: App.hotkeyTaskMgrEnabled
            onToggled: (c) => App.setHotkeyTaskMgrEnabled(c)
        }
        SettingRow {
            objectName: "hotkeyExplorer"
            label: "Win+E 打开 Tender 文件窗口"
            checked: App.hotkeyExplorerEnabled
            onToggled: (c) => App.setHotkeyExplorerEnabled(c)
        }
        SettingRow {
            objectName: "hotkeyClipboard"
            label: "Win+V 打开 Tender 剪贴板历史"
            checked: App.hotkeyClipboardEnabled
            onToggled: (c) => App.setHotkeyClipboardEnabled(c)
        }
    }

    SettingSection {
        title: "媒体键"

        SettingRow {
            objectName: "mediaKeys"
            label: "接管音量 / 静音键"
            checked: App.mediaKeysEnabled
            onToggled: (c) => App.setMediaKeysEnabled(c)
        }
    }

    SettingSection {
        title: "切换器"

        SettingRow {
            objectName: "switcherAltTab"
            label: "接管 Alt+Tab 切换器"
            checked: App.switcherAltTabEnabled
            onToggled: (c) => App.setSwitcherAltTab(c)
        }
        SettingRow {
            objectName: "switcherWinTab"
            label: "接管 Win+Tab 切换器"
            checked: App.switcherWinTabEnabled
            onToggled: (c) => App.setSwitcherWinTab(c)
        }
        SettingRow {
            objectName: "switcherThumbnails"
            label: "切换器显示实时缩略图"
            checked: App.switcherThumbnailsEnabled
            onToggled: (c) => App.setSwitcherThumbnails(c)
        }
    }
}
