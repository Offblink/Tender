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
        title: "任务栏"

        TenderText {
            role: "caption"
            width: parent.width
            text: "提示：在开始屏幕或搜索结果中右键应用可固定/取消固定到任务栏。"
            wrapMode: Text.Wrap
            color: Expressive.contentVariantLight
        }

        SettingRow {
            objectName: "taskbarMode"
            label: "使用替代任务栏"
            checked: App.taskbarMode === "metro"
            onToggled: (c) => {
                if (c)
                    root.taskbarConfirmRequested()
                else
                    App.setTaskbarMode("native")
            }
        }
    }

    SettingSection {
        title: "桌面图标"

        SettingRow {
            objectName: "desktopIcons"
            label: "接管桌面图标（Tender 桌面图标层）"
            checked: App.desktopIconsEnabled
            onToggled: (c) => App.setDesktopIconsEnabled(c)
        }

        SettingRow {
            objectName: "desktopAutoArrange"
            label: "自动排列图标"
            checked: App.desktopIconsAutoArrange
            onToggled: (c) => App.setDesktopIconsAutoArrange(c)
        }

        SettingRow {
            objectName: "desktopPaging"
            label: "桌面翻页"
            checked: App.desktopIconsPagingEnabled
            onToggled: (c) => App.setDesktopIconsPagingEnabled(c)
        }

        Rectangle {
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
                anchors.right: parent.right
                anchors.rightMargin: 176
                anchors.verticalCenter: parent.verticalCenter
                text: "桌面图标状态：" + (App.desktopIconsStatus === "ok" ? "正在接管"
                    : App.desktopIconsStatus === "unsupported" ? "当前系统不支持（已保留原生桌面）"
                    : App.desktopIconsStatus === "fallback" ? "已回落"
                    : "未启用")
                elide: Text.ElideRight
                color: App.desktopIconsStatus === "unsupported" ? Expressive.error : Expressive.contentLight
            }

            Button {
                objectName: "desktopRestore"
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                enabled: App.desktopIconsEnabled
                text: "恢复为 Windows 桌面"
                buttonRole: 2
                onClicked: root.desktopRestoreRequested()
            }
        }
    }

    SettingSection {
        title: "鼠标"

        SettingRow {
            objectName: "cursorCustom"
            label: "使用 Tender 鼠标图标（替换当前会话系统光标）"
            checked: App.cursorCustomEnabled
            onToggled: (c) => App.setCursorCustomEnabled(c)
        }

        SettingRow {
            objectName: "cursorMagnifier"
            label: "按住 Ctrl 显示放大镜（松开收回）"
            checked: App.cursorMagnifierEnabled
            onToggled: (c) => App.setCursorMagnifierEnabled(c)
        }

        Rectangle {
            objectName: "cursorZoom"
            visible: App.cursorMagnifierEnabled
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
                text: "放大镜倍率"
                color: Expressive.contentLight
            }

            Row {
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Repeater {
                    model: [2, 2.5, 3, 4]
                    delegate: Button {
                        readonly property bool selected:
                            Math.abs(App.cursorMagnifierZoom - modelData) < 0.01
                        text: modelData + "×"
                        buttonRole: selected ? 1 : 0
                        implicitHeight: 34
                        implicitWidth: 56
                        onClicked: App.setCursorMagnifierZoom(modelData)
                    }
                }
            }
        }

        Rectangle {
            width: parent.width
            height: 64
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerLowLight
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

            TenderText {
                role: "caption"
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.right: restoreCursorButton.left
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: "关闭图标替换时恢复 Windows 原光标；退出 Tender 自动恢复"
                color: Expressive.contentVariantLight
            }

            Button {
                id: restoreCursorButton
                objectName: "cursorRestore"
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: "恢复 Windows 光标"
                buttonRole: 2
                onClicked: App.restoreSystemCursors()
            }
        }

        TenderText {
            role: "caption"
            width: parent.width
            wrapMode: Text.Wrap
            text: "自定义光标为 Tender 自绘图标，覆盖箭头 / 文本 / 手型 / 十字 / 缩放 / 移动 / 忙碌等系统状态；应用自带的自定义光标保持不变。图标随系统光标大小缩放，不修改 Windows 光标方案。按住 Ctrl 约 0.2 秒后在光标旁弹出圆形放大镜并跟随光标（按其它键即取消），松开 Ctrl 收回；不接管鼠标按键。"
            color: Expressive.contentVariantLight
        }
    }
}
