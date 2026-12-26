import QtQuick
import QtQuick.Window
import Tender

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
    readonly property var startPinnedIds: appIdList(App.startPinnedApps)
    readonly property var taskbarPinnedIds: appIdList(App.pinnedApps)
    readonly property var items: buildItems(kind, payload, startPinnedIds, taskbarPinnedIds)
    readonly property var bellEase: [0.65, 0.0, 0.35, 1.0]
    property real reveal: 0
    property real contentOpacity: 0
    property real contentLift: 10

    function playOpen(reset) {
        if (App.reducedMotion) {
            openGroup.stop()
            closeGroup.stop()
            menuRevealAnim.stop()
            reveal = 1
            contentOpacity = 1
            contentLift = 0
            return
        }
        if (reset) {
            reveal = 0
            contentOpacity = 0
            contentLift = 10
        }
        closeGroup.stop()
        menuRevealAnim.stop()
        openReveal.to = 1
        openContentOpacity.to = 1
        openContentLift.to = 0
        openGroup.restart()
    }

    function playClose() {
        if (App.reducedMotion) {
            openGroup.stop()
            closeGroup.stop()
            menuRevealAnim.stop()
            reveal = 0
            contentOpacity = 0
            contentLift = 10
            App.finishHideContextMenu()
            return
        }
        openGroup.stop()
        menuRevealAnim.stop()
        closeReveal.to = 0
        closeContentOpacity.to = 0
        closeGroup.restart()
    }

    function playContentReveal() {
        if (App.reducedMotion) {
            contentOpacity = 1
            contentLift = 0
            return
        }
        menuRevealAnim.stop()
        contentOpacity = 0
        contentLift = 10
        menuOpacity.to = 1
        menuLift.to = 0
        menuRevealAnim.restart()
    }

    ParallelAnimation {
        id: openGroup
        NumberAnimation {
            id: openReveal
            target: win
            property: "reveal"
            to: 1
            duration: 150
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: openContentOpacity
            target: win
            property: "contentOpacity"
            to: 1
            duration: 120
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: openContentLift
            target: win
            property: "contentLift"
            to: 0
            duration: 150
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
    }

    ParallelAnimation {
        id: closeGroup
        NumberAnimation {
            id: closeReveal
            target: win
            property: "reveal"
            to: 0
            duration: 120
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: closeContentOpacity
            target: win
            property: "contentOpacity"
            to: 0
            duration: 90
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        onFinished: if (App.trayMenuClosing)
            App.finishHideContextMenu()
    }

    ParallelAnimation {
        id: menuRevealAnim
        NumberAnimation {
            id: menuOpacity
            target: win
            property: "contentOpacity"
            to: 1
            duration: 120
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: menuLift
            target: win
            property: "contentLift"
            to: 0
            duration: 140
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
    }

    Connections {
        target: App
        function onTrayMenuChanged() {
            if (win.visible && !App.trayMenuClosing && win.reveal >= 1 && !openGroup.running)
                win.playContentReveal()
        }
        function onTrayMenuClosingChanged() {
            if (App.trayMenuClosing)
                win.playClose()
            else if (win.visible)
                win.playOpen(false)
        }
    }

    function appIdList(list) {
        var out = []
        if (list) {
            for (var i = 0; i < list.length; i++)
                out.push(list[i].appId)
        }
        return out
    }

    onActiveChanged: {
        if (!active && visible)
            App.hideContextMenu()
    }

    Timer {
        id: statusRefreshTimer
        interval: 120
        repeat: false
        onTriggered: {
            Status.refreshBluetooth()
            Status.refreshHotspot()
        }
    }

    onVisibleChanged: {
        if (visible) {
            root.forceActiveFocus()
            playOpen(true)
            if (kind === "connectivity")
                statusRefreshTimer.restart()
        } else {
            openGroup.stop()
            closeGroup.stop()
            menuRevealAnim.stop()
            reveal = 0
            contentOpacity = 0
            contentLift = 10
        }
    }

    function buildItems(menuId, payloadId, startPinned, taskbarPinned) {
        var k = menuId
        if (k === "connectivity") {
            return [
                { label: "Wi-Fi",
                  value: Status.wifiEnabled
                      ? (Status.wifiSsid.length > 0 ? Status.wifiSsid : "已开启")
                      : "已关闭",
                  action: "page", arg: "wifi" },
                { label: "蓝牙",
                  value: Status.bluetoothEnabled ? "已开启" : "已关闭",
                  action: "page", arg: "bluetooth" },
                { label: "移动热点",
                  value: !Status.hotspotAvailable ? "不可用"
                      : (Status.hotspotEnabled
                         ? (Status.hotspotClients > 0 ? "已开启 · " + Status.hotspotClients + " 台" : "已开启")
                         : "已关闭"),
                  action: "page", arg: "hotspot" }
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
        if (k === "app") {
            var isStartPinned = startPinned.indexOf(payloadId) >= 0
            var isTaskbarPinned = taskbarPinned.indexOf(payloadId) >= 0
            var appItems = [
                { label: "打开文件位置", action: "openAppLocation", arg: payloadId,
                  disabled: !App.canOpenAppLocation(payloadId) },
                { label: isStartPinned ? "取消置顶" : "置顶到启动页",
                  action: "toggleStartPin", arg: payloadId },
                { label: isTaskbarPinned ? "从任务栏取消固定" : "固定到任务栏",
                  action: "toggleTaskbarPin", arg: payloadId }
            ]
            if (App.canLockApp(payloadId))
                appItems.push({ label: "设置应用锁", action: "lockApp", arg: payloadId })
            return appItems
        }
        if (k === "window") {
            return [
                { label: "切换窗口（最小化/还原）", action: "winToggle", arg: payload },
                { label: "关闭窗口", action: "winClose", arg: payload }
            ]
        }
        if (k === "start") {
            return [
                { label: "设置", action: "settings", arg: "" }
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
            App.openSystemSettings("wifi")
        else if (action === "btToggle")
            Status.setBluetoothEnabled(!Status.bluetoothEnabled)
        else if (action === "btSettings")
            App.openSystemSettings("bluetooth")
        else if (action === "hotspotToggle")
            Status.toggleHotspot()
        else if (action === "hotspotSettings")
            App.openSystemSettings("hotspot")
        else if (action === "batteryRefresh")
            Status.refreshBattery()
        else if (action === "powerSettings")
            App.openSystemSettings("batterysaver")
        else if (action === "muteToggle")
            Status.toggleMute()
        else if (action === "soundSettings")
            App.openSystemSettings("sound")
        else if (action === "brightnessRefresh")
            Status.refreshBrightness()
        else if (action === "displaySettings")
            App.openSystemSettings("display")
        else if (action === "openApp")
            App.launchApp(arg)
        else if (action === "unpin")
            App.togglePinnedApp(arg)
        else if (action === "openAppLocation")
            App.openAppLocation(arg)
        else if (action === "toggleStartPin")
            App.toggleStartPinnedApp(arg)
        else if (action === "toggleTaskbarPin")
            App.togglePinnedApp(arg)
        else if (action === "lockApp")
            App.lockApp(arg)
        else if (action === "winToggle")
            App.taskbarWindowClicked(arg)
        else if (action === "winClose")
            App.closeTaskbarWindow(arg)
        else if (action === "settings")
            App.openSettings()
    }

    Item {
        id: root
        x: 0
        y: 0
        width: win.width
        height: win.height
        focus: true

        Keys.onEscapePressed: App.hideContextMenu()

        Rectangle {
            id: panel
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: win.height * win.reveal
            color: "transparent"
            clip: true

            Item {
                id: contentLayer
                width: panel.width
                height: win.height
                y: win.contentLift
                opacity: win.contentOpacity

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

                    Repeater {
                        model: win.items
                        delegate: Rectangle {
                            width: menuColumn.width
                            height: 40
                            radius: Expressive.shapeFull
                            opacity: modelData.disabled ? 0.45 : 1
                            color: rowMouse.containsMouse && !modelData.disabled
                                ? Expressive.withAlpha(Expressive.content, rowMouse.pressed ? 0.18 : 0.12)
                                : "transparent"
                            transform: Translate {
                                x: rowMouse.containsMouse && !modelData.disabled ? 2 : 0
                                Behavior on x {
                                    enabled: !App.reducedMotion
                                    NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
                                }
                            }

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

                            }

                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: !modelData.disabled
                                onClicked: win.run(modelData.action, modelData.arg)
                            }
                        }
                    }
                }
            }
        }
    }
}
