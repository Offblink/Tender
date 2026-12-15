import QtQuick
import QtQuick.Window
import Wag

Window {
    id: win
    objectName: "trayMenuWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden
    width: 224
    height: 148

    readonly property string kind: App.trayMenuKind
    readonly property string payload: App.trayMenuPayload
    property var stack: []
    readonly property string currentMenu: stack.length > 0 ? stack[stack.length - 1] : kind
    readonly property var items: buildItems(currentMenu)
    readonly property int rowCount: items.length + (stack.length > 0 ? 1 : 0)

    onCurrentMenuChanged: App.resizeTrayMenu(rowCount)
    onRowCountChanged: App.resizeTrayMenu(rowCount)
    onKindChanged: stack = []

    onActiveChanged: {
        if (!active && visible)
            App.hideContextMenu()
    }

    onVisibleChanged: {
        if (visible) {
            stack = []
            App.resizeTrayMenu(rowCount)
            root.forceActiveFocus()
        } else {
            stack = []
        }
    }

    function pushMenu(id) {
        stack = stack.concat([id])
        root.forceActiveFocus()
    }

    function popMenu() {
        if (stack.length === 0)
            return
        stack = stack.slice(0, stack.length - 1)
        root.forceActiveFocus()
    }

    function buildItems(menuId) {
        var k = menuId
        if (k === "tray") {
            return [
                { label: "音量", value: Status.volumeAvailable
                    ? (Status.volumeMuted ? "已静音" : Status.volume + "%") : "不可用",
                  action: "page", arg: "volume" },
                { label: "亮度", value: Status.brightnessSupported
                    ? Status.brightness + "%" : "不可用",
                  action: "page", arg: "brightness" },
                { label: "显示隐藏的图标", action: "trayOverflow", arg: "" }
            ]
        }
        if (k === "connectivity") {
            return [
                { label: "Wi-Fi",
                  value: Status.wifiEnabled
                      ? (Status.wifiSsid.length > 0 ? Status.wifiSsid : "已开启")
                      : "已关闭",
                  submenu: "wifi" },
                { label: "蓝牙",
                  value: Status.bluetoothEnabled ? "已开启" : "已关闭",
                  submenu: "bluetooth" },
                { label: "移动热点",
                  value: !Status.hotspotAvailable ? "不可用"
                      : (Status.hotspotEnabled
                         ? (Status.hotspotClients > 0 ? "已开启 · " + Status.hotspotClients + " 台" : "已开启")
                         : "已关闭"),
                  submenu: "hotspot" }
            ]
        }
        if (k === "wifi") {
            return [
                { label: "打开 Wi-Fi 面板", action: "page", arg: "wifi" },
                { label: Status.wifiEnabled ? "关闭 Wi-Fi" : "开启 Wi-Fi", action: "wifiToggle", arg: "" },
                { label: "网络和 Internet 设置", action: "wifiSettings", arg: "" }
            ]
        }
        if (k === "bluetooth") {
            return [
                { label: "打开蓝牙面板", action: "page", arg: "bluetooth" },
                { label: Status.bluetoothEnabled ? "关闭蓝牙" : "开启蓝牙", action: "btToggle", arg: "" },
                { label: "蓝牙设置", action: "btSettings", arg: "" }
            ]
        }
        if (k === "hotspot") {
            return [
                { label: !Status.hotspotAvailable ? "移动热点不可用"
                    : (Status.hotspotEnabled ? "关闭移动热点" : "开启移动热点"),
                  action: "hotspotToggle", arg: "",
                  disabled: !Status.hotspotAvailable || Status.hotspotBusy },
                { label: "打开移动热点面板", action: "page", arg: "hotspot" },
                { label: "移动热点设置", action: "hotspotSettings", arg: "" }
            ]
        }
        if (k === "weather") {
            return [
                { label: "查看天气详情", action: "page", arg: "weather" },
                { label: "刷新天气", action: "weatherRefresh", arg: "" }
            ]
        }
        if (k === "battery") {
            return [
                { label: "打开电池面板", action: "page", arg: "battery" },
                { label: "刷新电池状态", action: "batteryRefresh", arg: "" },
                { label: "电源和电池设置", action: "powerSettings", arg: "" }
            ]
        }
        if (k === "volume") {
            return [
                { label: "打开音量面板", action: "page", arg: "volume" },
                { label: Status.volumeMuted ? "取消静音" : "静音", action: "muteToggle", arg: "" },
                { label: "声音设置", action: "soundSettings", arg: "" }
            ]
        }
        if (k === "brightness") {
            return [
                { label: "打开亮度面板", action: "page", arg: "brightness" },
                { label: "刷新亮度", action: "brightnessRefresh", arg: "" },
                { label: "显示器设置", action: "displaySettings", arg: "" }
            ]
        }
        if (k === "pinned") {
            return [
                { label: "打开", action: "openApp", arg: payload },
                { label: "从任务栏取消固定", action: "unpin", arg: payload }
            ]
        }
        if (k === "window") {
            return [
                { label: "切换窗口（最小化/还原）", action: "winToggle", arg: payload },
                { label: "关闭窗口", action: "winClose", arg: payload }
            ]
        }
        if (k === "start") {
            return [
                { label: "设置", action: "settings", arg: "" },
                { label: "全部应用", action: "applist", arg: "" }
            ]
        }
        return []
    }

    function run(action, arg) {
        App.hideContextMenu()
        if (action === "page")
            App.showFlyout(arg)
        else if (action === "wifiToggle")
            Status.setWifiEnabled(!Status.wifiEnabled)
        else if (action === "wifiSettings")
            Status.openWifiSettings()
        else if (action === "btToggle")
            Status.setBluetoothEnabled(!Status.bluetoothEnabled)
        else if (action === "btSettings")
            Status.openBluetoothSettings()
        else if (action === "hotspotToggle")
            Status.toggleHotspot()
        else if (action === "hotspotSettings")
            Status.openHotspotSettings()
        else if (action === "batteryRefresh")
            Status.refreshBattery()
        else if (action === "powerSettings")
            Status.openPowerSettings()
        else if (action === "muteToggle")
            Status.toggleMute()
        else if (action === "soundSettings")
            Status.openSoundSettings()
        else if (action === "brightnessRefresh")
            Status.refreshBrightness()
        else if (action === "displaySettings")
            Status.openDisplaySettings()
        else if (action === "trayOverflow")
            App.toggleTrayOverflow()
        else if (action === "weatherRefresh")
            Weather.refresh()
        else if (action === "openApp")
            App.launchApp(arg)
        else if (action === "unpin")
            App.togglePinnedApp(arg)
        else if (action === "winToggle")
            App.taskbarWindowClicked(arg)
        else if (action === "winClose")
            App.closeTaskbarWindow(arg)
        else if (action === "settings")
            App.openSettings()
        else if (action === "applist")
            App.openAppList()
    }

    Item {
        id: root
        anchors.fill: parent
        focus: true

        Keys.onEscapePressed: {
            if (win.stack.length > 0)
                win.popMenu()
            else
                App.hideContextMenu()
        }

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeLgInc
            color: Expressive.glassRegularBg
            border.width: 1
            border.color: Expressive.glassBorder

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                anchors.topMargin: 1
                height: 1
                color: Expressive.glassHairline
                opacity: 0.6
            }
        }

        Column {
            id: menuColumn
            anchors.fill: parent
            anchors.margins: 8
            spacing: 2

            // Back row shown above a child menu.
            Rectangle {
                visible: win.stack.length > 0
                width: menuColumn.width
                height: 40
                radius: Expressive.shapeFull
                color: backMouse.containsMouse
                    ? Expressive.withAlpha(Expressive.content, 0.12)
                    : "transparent"

                Behavior on color {
                    ColorAnimation {
                        duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                    }
                }

                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "\uE72B"
                        color: Expressive.content
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 13
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "返回"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelLarge.size
                        font.weight: Expressive.type.labelLarge.weight
                    }
                }

                MouseArea {
                    id: backMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: win.popMenu()
                }
            }

            Repeater {
                model: win.items
                delegate: Rectangle {
                    width: menuColumn.width
                    height: 40
                    radius: Expressive.shapeFull
                    opacity: modelData.disabled ? 0.45 : 1
                    color: rowMouse.containsMouse && !modelData.disabled
                        ? Expressive.withAlpha(Expressive.content, 0.12)
                        : "transparent"

                    Behavior on color {
                        ColorAnimation {
                            duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                        }
                    }

                    Text {
                        id: rowLabel
                        anchors.left: parent.left
                        anchors.leftMargin: 16
                        anchors.right: rowRight.left
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.label
                        elide: Text.ElideRight
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelLarge.size
                        font.weight: Expressive.type.labelLarge.weight
                    }

                    Row {
                        id: rowRight
                        anchors.right: parent.right
                        anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6

                        Text {
                            visible: modelData.value !== undefined && String(modelData.value).length > 0
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.value !== undefined ? modelData.value : ""
                            elide: Text.ElideRight
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                        }

                        Text {
                            visible: !!modelData.submenu
                            anchors.verticalCenter: parent.verticalCenter
                            text: "\uE76C"
                            color: Expressive.contentVariant
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 10
                        }
                    }

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: !modelData.disabled
                        onClicked: {
                            if (modelData.submenu)
                                win.pushMenu(modelData.submenu)
                            else
                                win.run(modelData.action, modelData.arg)
                        }
                    }
                }
            }
        }
    }
}
