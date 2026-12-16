import QtQuick
import QtQuick.Window
import Wag

Window {
    id: win
    objectName: "flyoutWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden
    width: 392
    height: 520

    readonly property string page: App.flyoutPage

    onVisibleChanged: {
        if (visible) {
            if (page === "wifi") {
                Status.refreshWifi()
                Status.scanWifi()
            } else if (page === "bluetooth") {
                Status.refreshBluetooth()
            } else if (page === "battery") {
                Status.refreshBattery()
            } else if (page === "volume") {
                Status.refreshVolume()
            } else if (page === "brightness") {
                Status.refreshBrightness()
            } else if (page === "hotspot") {
                Status.refreshHotspot()
            } else if (page === "weather") {
                Weather.refresh()
            }
            root.forceActiveFocus()
        }
    }

    onActiveChanged: {
        if (active) {
            root.forceActiveFocus()
        } else if (visible) {
            App.closeFlyout()
        }
    }

    Item {
        id: root
        anchors.fill: parent
        focus: true

        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Escape) {
                App.closeFlyout()
                event.accepted = true
            }
        }

        component PillButton: Rectangle {
            id: btn
            property string label: ""
            property bool primary: false
            signal clicked()

            width: btnLabel.implicitWidth + 32
            height: 36
            radius: Expressive.shapeFull
            color: primary
                ? (btnMouse.containsMouse ? Qt.darker(App.accentColor, 1.12) : App.accentColor)
                : (btnMouse.containsMouse
                   ? Expressive.withAlpha(Expressive.content, 0.14)
                   : Expressive.withAlpha(Expressive.content, 0.08))

            Behavior on color {
                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
            }

            Text {
                id: btnLabel
                anchors.centerIn: parent
                text: btn.label
                color: btn.primary ? App.onAccentColor : Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.labelLarge.size
                font.weight: Expressive.type.labelLarge.weight
            }

            MouseArea {
                id: btnMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: btn.clicked()
            }
        }

        component LevelSlider: Item {
            id: levelSlider
            property real value: 0
            property bool available: true
            signal valueRequested(real ratio)
            signal stepRequested(int direction)
            height: 28

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                height: 8
                radius: Expressive.shapeFull
                color: Expressive.withAlpha(Expressive.content, 0.16)

                Rectangle {
                    width: parent.width * Math.max(0, Math.min(1, levelSlider.value))
                    height: parent.height
                    radius: parent.radius
                    color: levelSlider.available
                        ? App.accentColor
                        : Expressive.withAlpha(Expressive.content, 0.3)
                }
            }

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 20
                height: 20
                radius: Expressive.shapeFull
                x: Math.max(0, Math.min(levelSlider.width - width,
                    levelSlider.value * levelSlider.width - width / 2))
                color: levelSlider.available
                    ? App.accentColor
                    : Expressive.withAlpha(Expressive.content, 0.35)
                border.width: 2
                border.color: Expressive.surface
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                enabled: levelSlider.available
                preventStealing: true
                onPressed: (ev) => levelSlider.valueRequested(Math.max(0, Math.min(1, ev.x / levelSlider.width)))
                onPositionChanged: (ev) => {
                    if (pressed)
                        levelSlider.valueRequested(Math.max(0, Math.min(1, ev.x / levelSlider.width)))
                }
                onWheel: (wheel) => {
                    levelSlider.stepRequested(wheel.angleDelta.y > 0 ? 1 : -1)
                    wheel.accepted = true
                }
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeXl
            color: Expressive.glassRegularBg
            border.width: 1
            border.color: Expressive.glassBorder

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                anchors.topMargin: 1
                height: 1
                color: Expressive.glassHairline
                opacity: 0.6
            }
        }

        // ================= Wi-Fi =================
        Item {
            visible: win.page === "wifi"
            anchors.fill: parent

            Item {
                id: wifiHeader
                x: 20
                y: 18
                width: parent.width - 40
                height: 48

                Text {
                    id: wifiGlyph
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\uE701"
                    color: Expressive.content
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 18
                }

                Column {
                    anchors.left: wifiGlyph.right
                    anchors.leftMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Text {
                        text: "Wi-Fi"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }

                    Text {
                        text: Status.wifiEnabled
                            ? (Status.wifiSsid.length > 0 ? "已连接 " + Status.wifiSsid : "已开启")
                            : "已关闭"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }
                }

                Toggle {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    dark: true
                    checked: Status.wifiEnabled
                    onToggled: (c) => Status.setWifiEnabled(c)
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: wifiHeader.bottom
                anchors.topMargin: 8
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                height: 1
                color: Expressive.withAlpha(Expressive.content, 0.12)
            }

            ListView {
                id: wifiList
                visible: Status.wifiEnabled
                x: 12
                y: wifiHeader.y + wifiHeader.height + 12
                width: parent.width - 24
                height: parent.height - y - 72
                clip: true
                spacing: 2
                model: Status.wifiNetworks

                delegate: Rectangle {
                    id: wifiRow
                    property var net: modelData
                    width: wifiList.width
                    height: 54
                    radius: Expressive.shapeMd
                    color: wifiMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.08)
                        : "transparent"

                    Behavior on color {
                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                    }

                    // Signal bars.
                    Item {
                        id: bars
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        width: 18
                        height: 16

                        Repeater {
                            model: 4
                            delegate: Rectangle {
                                x: index * 4
                                anchors.bottom: parent.bottom
                                width: 3
                                height: 4 + index * 3
                                radius: 1.5
                                color: wifiRow.net.signal >= (index + 1) * 20
                                    ? (wifiRow.net.connected ? App.accentColor : Expressive.content)
                                    : Expressive.withAlpha(Expressive.content, 0.25)
                            }
                        }
                    }

                    Text {
                        anchors.left: bars.right
                        anchors.leftMargin: 12
                        anchors.right: wifiRight.left
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: wifiRow.net.ssid
                        elide: Text.ElideRight
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                        font.weight: Expressive.type.bodyMedium.weight
                    }

                    Row {
                        id: wifiRight
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8

                        Text {
                            visible: wifiRow.net.connected
                            anchors.verticalCenter: parent.verticalCenter
                            text: "已连接"
                            color: App.accentColor
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                        }

                        Text {
                            visible: wifiRow.net.secure
                            anchors.verticalCenter: parent.verticalCenter
                            text: "\uE72E"
                            color: Expressive.contentVariant
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 12
                        }
                    }

                    MouseArea {
                        id: wifiMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: Status.connectWifi(wifiRow.net.ssid)
                    }
                }
            }

            Text {
                visible: Status.wifiEnabled && !Status.wifiBusy && Status.wifiNetworks.length === 0
                anchors.centerIn: wifiList
                text: "未找到可用网络"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Text {
                visible: Status.wifiBusy
                anchors.centerIn: wifiList
                text: "正在扫描…"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Text {
                id: wifiMessage
                visible: text.length > 0
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: wifiButtons.top
                anchors.bottomMargin: 8
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                text: Status.wifiMessage
                wrapMode: Text.Wrap
                elide: Text.ElideRight
                maximumLineCount: 2
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Row {
                id: wifiButtons
                anchors.left: parent.left
                anchors.leftMargin: 20
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 18
                spacing: 8

                PillButton {
                    label: "扫描网络"
                    onClicked: Status.scanWifi()
                }
                PillButton {
                    label: "系统设置"
                    onClicked: Status.openWifiSettings()
                }
            }
        }

        // ================= Bluetooth =================
        Item {
            visible: win.page === "bluetooth"
            anchors.fill: parent

            Item {
                id: btHeader
                x: 20
                y: 18
                width: parent.width - 40
                height: 48

                Text {
                    id: btGlyph
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\uE702"
                    color: Expressive.content
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 18
                }

                Column {
                    anchors.left: btGlyph.right
                    anchors.leftMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Text {
                        text: "蓝牙"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }

                    Text {
                        text: Status.bluetoothEnabled ? "已开启" : "已关闭"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }
                }

                Toggle {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    dark: true
                    checked: Status.bluetoothEnabled
                    onToggled: (c) => Status.setBluetoothEnabled(c)
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: btHeader.bottom
                anchors.topMargin: 8
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                height: 1
                color: Expressive.withAlpha(Expressive.content, 0.12)
            }

            ListView {
                id: btList
                visible: Status.bluetoothEnabled
                x: 12
                y: btHeader.y + btHeader.height + 12
                width: parent.width - 24
                height: parent.height - y - 72
                clip: true
                spacing: 2
                model: Status.bluetoothDevices

                delegate: Rectangle {
                    id: btRow
                    property var dev: modelData
                    width: btList.width
                    height: 56
                    radius: Expressive.shapeMd
                    color: btMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.08)
                        : "transparent"

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: "\uE702"
                        color: Expressive.content
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 16
                    }

                    Column {
                        anchors.left: parent.left
                        anchors.leftMargin: 42
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        Text {
                            width: parent.width
                            text: btRow.dev.name
                            elide: Text.ElideRight
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            font.weight: Expressive.type.bodyMedium.weight
                        }

                        Text {
                            width: parent.width
                            text: (btRow.dev.connected ? "已连接 · " : "已配对 · ") + btRow.dev.address
                            elide: Text.ElideRight
                            color: btRow.dev.connected ? App.accentColor : Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }

                    MouseArea {
                        id: btMouse
                        anchors.fill: parent
                        hoverEnabled: true
                    }
                }
            }

            Text {
                visible: Status.bluetoothEnabled && Status.bluetoothDevices.length === 0
                anchors.centerIn: btList
                text: "没有已配对设备"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Text {
                visible: Status.bluetoothMessage.length > 0
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: btButtons.top
                anchors.bottomMargin: 8
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                text: Status.bluetoothMessage
                wrapMode: Text.Wrap
                elide: Text.ElideRight
                maximumLineCount: 2
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Row {
                id: btButtons
                anchors.left: parent.left
                anchors.leftMargin: 20
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 18
                spacing: 8

                PillButton {
                    label: "刷新设备"
                    onClicked: Status.refreshBluetooth()
                }
                PillButton {
                    label: "系统设置"
                    onClicked: Status.openBluetoothSettings()
                }
            }
        }

        // ================= Battery =================
        Item {
            visible: win.page === "battery"
            anchors.fill: parent

            Item {
                id: batHeader
                x: 20
                y: 18
                width: parent.width - 40
                height: 48

                Text {
                    id: batTitle
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: "电池"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: Expressive.type.titleMedium.weight
                }
            }

            Column {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: batHeader.bottom
                anchors.topMargin: 24
                anchors.leftMargin: 24
                anchors.rightMargin: 24
                spacing: 12

                Row {
                    spacing: 10

                    Text {
                        visible: Status.batteryCharging
                        anchors.verticalCenter: parent.verticalCenter
                        text: "\uE945"
                        color: App.accentColor
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 36
                    }

                    Text {
                        text: Status.batteryPercent >= 0 ? Status.batteryPercent + "%" : "—"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 48
                        font.weight: 500
                    }
                }

                Rectangle {
                    width: parent.width
                    height: 10
                    radius: Expressive.shapeFull
                    color: Expressive.withAlpha(Expressive.content, 0.16)

                    Rectangle {
                        width: Status.batteryPercent >= 0
                            ? parent.width * Math.min(1, Status.batteryPercent / 100)
                            : 0
                        height: parent.height
                        radius: Expressive.shapeFull
                        color: Status.batteryCharging ? App.accentColor : Expressive.content
                    }
                }

                Text {
                    text: Status.batteryStatus
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }
            }

            Row {
                anchors.left: parent.left
                anchors.leftMargin: 20
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 18
                spacing: 8

                PillButton {
                    label: "刷新"
                    onClicked: Status.refreshBattery()
                }
                PillButton {
                    label: "电源设置"
                    onClicked: Status.openPowerSettings()
                }
            }
        }

        // ================= Volume =================
        Item {
            visible: win.page === "volume"
            anchors.fill: parent

            Item {
                id: volHeader
                x: 20
                y: 16
                width: parent.width - 40
                height: 40

                Text {
                    id: volGlyph
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: Status.volumeMuted ? "\uE74F" : "\uE767"
                    color: Expressive.content
                    opacity: Status.volumeAvailable ? 1.0 : 0.38
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 18
                }

                Text {
                    anchors.left: volGlyph.right
                    anchors.leftMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: "音量"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: Expressive.type.titleMedium.weight
                }

                Text {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: !Status.volumeAvailable ? "不可用"
                        : (Status.volumeMuted ? "已静音" : Status.volume + "%")
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.labelLarge.size
                    font.weight: Expressive.type.labelLarge.weight
                }
            }

            LevelSlider {
                x: 20
                y: 64
                width: parent.width - 40
                available: Status.volumeAvailable
                value: Status.volume / 100
                onValueRequested: (ratio) => Status.setVolume(Math.round(ratio * 100))
                onStepRequested: (direction) => Status.stepVolume(direction * 2)
            }

            Row {
                x: 20
                y: 112
                spacing: 8

                PillButton {
                    label: Status.volumeMuted ? "取消静音" : "静音"
                    onClicked: Status.toggleMute()
                }
                PillButton {
                    label: "声音设置"
                    onClicked: Status.openSoundSettings()
                }
            }
        }

        // ================= Brightness =================
        Item {
            visible: win.page === "brightness"
            anchors.fill: parent

            Item {
                id: brightHeader
                x: 20
                y: 16
                width: parent.width - 40
                height: 40

                Text {
                    id: brightGlyph
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\uE706"
                    color: Expressive.content
                    opacity: Status.brightnessSupported ? 1.0 : 0.38
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 18
                }

                Text {
                    anchors.left: brightGlyph.right
                    anchors.leftMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: "亮度"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: Expressive.type.titleMedium.weight
                }

                Text {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: Status.brightnessSupported ? Status.brightness + "%" : "不可用"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.labelLarge.size
                    font.weight: Expressive.type.labelLarge.weight
                }
            }

            LevelSlider {
                x: 20
                y: 64
                width: parent.width - 40
                available: Status.brightnessSupported
                value: Status.brightnessSupported ? Status.brightness / 100 : 0
                onValueRequested: (ratio) => Status.setBrightness(Math.round(ratio * 100))
                onStepRequested: (direction) => Status.stepBrightness(direction * 5)
            }

            Row {
                x: 20
                y: 112
                spacing: 8

                PillButton {
                    label: "显示器设置"
                    onClicked: Status.openDisplaySettings()
                }
            }
        }

        // ================= Weather =================
        Item {
            visible: win.page === "weather"
            anchors.fill: parent

            Item {
                id: weatherHeader
                x: 20
                y: 18
                width: parent.width - 40
                height: 48

                Text {
                    id: weatherGlyph
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: Weather.hasData ? Weather.glyph : "\uE753"
                    color: Expressive.content
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 22
                }

                Column {
                    anchors.left: weatherGlyph.right
                    anchors.leftMargin: 12
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Text {
                        width: parent.width
                        text: Weather.city.length > 0 ? Weather.city : "天气"
                        elide: Text.ElideRight
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }

                    Text {
                        width: parent.width
                        text: Weather.hasData
                            ? Weather.type + " · 更新于 " + Weather.updated
                            : (Weather.loading ? "正在定位并获取天气…" : (Weather.message.length > 0 ? Weather.message : "暂无数据"))
                        elide: Text.ElideRight
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: weatherHeader.bottom
                anchors.topMargin: 8
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                height: 1
                color: Expressive.withAlpha(Expressive.content, 0.12)
            }

            Column {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: weatherHeader.bottom
                anchors.topMargin: 24
                anchors.leftMargin: 24
                anchors.rightMargin: 24
                spacing: 12

                Row {
                    spacing: 16

                    Text {
                        text: Weather.hasData ? Weather.temp + "°" : "--°"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 52
                        font.weight: 500
                    }

                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4

                        Text {
                            visible: Weather.hasData
                            text: "最高 " + Weather.high + "°  ·  最低 " + Weather.low + "°"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                        }

                        Text {
                            visible: Weather.hasData
                            text: Weather.quality.length > 0
                                ? "空气质量 " + Weather.quality + (Weather.pm25.length > 0 ? " · PM2.5 " + Weather.pm25 : "")
                                : ""
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                        }
                    }
                }

                Row {
                    visible: Weather.hasData
                    spacing: 24

                    Column {
                        spacing: 4
                        Text {
                            text: "湿度"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                        Text {
                            text: Weather.humidity.length > 0 ? Weather.humidity : "—"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                    }

                    Column {
                        spacing: 4
                        Text {
                            text: "风力风向"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                        Text {
                            text: Weather.wind.length > 0 ? Weather.wind : "—"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                    }

                    Column {
                        spacing: 4
                        Text {
                            text: "定位来源"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                        Text {
                            text: Weather.source.length > 0 ? Weather.source : "—"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                    }
                }

                Text {
                    visible: Weather.notice.length > 0
                    width: parent.width
                    text: Weather.notice
                    wrapMode: Text.Wrap
                    elide: Text.ElideRight
                    maximumLineCount: 2
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.labelMedium.size
                }

                Text {
                    visible: Weather.message.length > 0 && Weather.hasData
                    width: parent.width
                    text: Weather.message
                    wrapMode: Text.Wrap
                    elide: Text.ElideRight
                    maximumLineCount: 2
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
            }

            Row {
                anchors.left: parent.left
                anchors.leftMargin: 20
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 18
                spacing: 8

                PillButton {
                    label: Weather.loading ? "刷新中…" : "刷新天气"
                    onClicked: Weather.refresh()
                }
            }
        }

        // ================= Calendar =================
        Item {
            id: calendarPage
            visible: win.page === "calendar"
            anchors.fill: parent

            property date now: new Date()
            property date selectedDate: new Date()
            property int viewYear: now.getFullYear()
            property int viewMonth: now.getMonth()
            readonly property var weekNames: ["日", "一", "二", "三", "四", "五", "六"]
            readonly property real cellW: (width - 32) / 7
            property var cells: buildCells(viewYear, viewMonth, now, selectedDate)

            onVisibleChanged: {
                if (visible)
                    resetToToday()
            }

            Connections {
                target: win
                function onPageChanged() {
                    if (win.page === "calendar" && calendarPage.visible)
                        calendarPage.resetToToday()
                }
            }

            Timer {
                interval: 1000
                repeat: true
                running: calendarPage.visible
                onTriggered: calendarPage.now = new Date()
            }

            function sameDay(a, b) {
                return a.getFullYear() === b.getFullYear()
                    && a.getMonth() === b.getMonth()
                    && a.getDate() === b.getDate()
            }

            function buildCells(y, m, currentDate, pickedDate) {
                var first = new Date(y, m, 1).getDay()
                var list = []
                for (var i = 0; i < 42; ++i) {
                    var d = new Date(y, m, 1 - first + i)
                    list.push({
                        day: d.getDate(),
                        y: d.getFullYear(),
                        m: d.getMonth(),
                        current: d.getFullYear() === y && d.getMonth() === m,
                        today: sameDay(d, currentDate),
                        selected: sameDay(d, pickedDate)
                    })
                }
                return list
            }

            function resetToToday() {
                var t = new Date()
                now = t
                viewYear = t.getFullYear()
                viewMonth = t.getMonth()
                selectedDate = new Date(t.getFullYear(), t.getMonth(), t.getDate())
            }

            function shiftMonth(delta) {
                var d = new Date(viewYear, viewMonth + delta, 1)
                viewYear = d.getFullYear()
                viewMonth = d.getMonth()
            }

            function selectCell(cell) {
                selectedDate = new Date(cell.y, cell.m, cell.day)
                if (!cell.current) {
                    viewYear = cell.y
                    viewMonth = cell.m
                }
            }

            component CalNavButton: Item {
                id: nav
                property string glyph: ""
                signal clicked()

                width: 32
                height: 32

                Rectangle {
                    anchors.fill: parent
                    radius: Expressive.shapeFull
                    color: navMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.12)
                        : "transparent"
                }

                Text {
                    anchors.centerIn: parent
                    text: nav.glyph
                    color: Expressive.content
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 12
                }

                MouseArea {
                    id: navMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: nav.clicked()
                }
            }

            Item {
                id: calendarHeader
                x: 20
                y: 18
                width: parent.width - 40
                height: 48

                Column {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Text {
                        text: calendarPage.viewYear + "年" + (calendarPage.viewMonth + 1) + "月"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }

                    Text {
                        text: calendarPage.selectedDate.getFullYear() + "年"
                            + (calendarPage.selectedDate.getMonth() + 1) + "月"
                            + calendarPage.selectedDate.getDate() + "日 周"
                            + calendarPage.weekNames[calendarPage.selectedDate.getDay()]
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }
                }

                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4

                    PillButton {
                        label: "今天"
                        onClicked: calendarPage.resetToToday()
                    }

                    CalNavButton {
                        glyph: "\uE76B"
                        onClicked: calendarPage.shiftMonth(-1)
                    }

                    CalNavButton {
                        glyph: "\uE76C"
                        onClicked: calendarPage.shiftMonth(1)
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: calendarHeader.bottom
                anchors.topMargin: 8
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                height: 1
                color: Expressive.withAlpha(Expressive.content, 0.12)
            }

            Row {
                id: weekHeader
                x: 16
                anchors.top: calendarHeader.bottom
                anchors.topMargin: 18
                width: parent.width - 32

                Repeater {
                    model: calendarPage.weekNames
                    delegate: Text {
                        width: calendarPage.cellW
                        height: 22
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: modelData
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }
                }
            }

            Grid {
                id: dayGrid
                x: 16
                anchors.top: weekHeader.bottom
                anchors.topMargin: 4
                columns: 7

                Repeater {
                    model: calendarPage.cells

                    delegate: Item {
                        id: dayCell
                        property var cellData: modelData
                        width: calendarPage.cellW
                        height: 44

                        Rectangle {
                            anchors.centerIn: parent
                            width: 36
                            height: 36
                            radius: Expressive.shapeFull
                            color: dayCell.cellData.today
                                ? App.accentColor
                                : (dayCell.cellData.selected
                                   ? Expressive.withAlpha(App.accentColor, 0.18)
                                   : (cellMouse.containsMouse
                                      ? Expressive.withAlpha(Expressive.content, 0.08)
                                      : "transparent"))
                            border.width: dayCell.cellData.selected && !dayCell.cellData.today ? 1 : 0
                            border.color: App.accentColor

                            Behavior on color {
                                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                            }
                        }

                        Text {
                            anchors.centerIn: parent
                            text: dayCell.cellData.day
                            color: dayCell.cellData.today
                                ? App.onAccentColor
                                : (dayCell.cellData.selected ? App.accentColor : Expressive.content)
                            opacity: dayCell.cellData.current ? 1.0 : 0.35
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            font.weight: (dayCell.cellData.today || dayCell.cellData.selected) ? 600 : 400
                        }

                        MouseArea {
                            id: cellMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: calendarPage.selectCell(dayCell.cellData)
                        }
                    }
                }
            }
        }

        // ================= Mobile Hotspot =================
        Item {
            visible: win.page === "hotspot"
            anchors.fill: parent

            Item {
                id: hotspotHeader
                x: 20
                y: 18
                width: parent.width - 40
                height: 48

                Text {
                    id: hotspotGlyph
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\uE701"
                    color: Expressive.content
                    opacity: Status.hotspotAvailable ? 1.0 : 0.38
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 18
                }

                Column {
                    anchors.left: hotspotGlyph.right
                    anchors.leftMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Text {
                        text: "移动热点"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }

                    Text {
                        text: !Status.hotspotAvailable ? (Status.hotspotMessage.length > 0 ? Status.hotspotMessage : "不可用")
                            : (Status.hotspotEnabled ? "已开启" : "已关闭")
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }
                }

                Toggle {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    dark: true
                    enabled: Status.hotspotAvailable && !Status.hotspotBusy
                    opacity: enabled ? 1.0 : 0.45
                    checked: Status.hotspotEnabled
                    onToggled: (c) => Status.setHotspotEnabled(c)
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: hotspotHeader.bottom
                anchors.topMargin: 8
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                height: 1
                color: Expressive.withAlpha(Expressive.content, 0.12)
            }

            Column {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: hotspotHeader.bottom
                anchors.topMargin: 24
                anchors.leftMargin: 24
                anchors.rightMargin: 24
                spacing: 10

                Row {
                    spacing: 12
                    Text {
                        width: 84
                        text: "网络名称"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }
                    Text {
                        text: Status.hotspotSsid.length > 0 ? Status.hotspotSsid : "—"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                }

                Row {
                    spacing: 12
                    Text {
                        width: 84
                        text: "密码"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }
                    Text {
                        text: Status.hotspotPassphrase.length > 0 ? Status.hotspotPassphrase : "—"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                }

                Row {
                    spacing: 12
                    Text {
                        width: 84
                        text: "已连接"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }
                    Text {
                        text: Status.hotspotEnabled ? Status.hotspotClients + " 台设备" : "—"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                }

                Text {
                    visible: Status.hotspotMessage.length > 0 && Status.hotspotEnabled
                    width: parent.width
                    text: Status.hotspotMessage
                    wrapMode: Text.Wrap
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
            }

            Row {
                anchors.left: parent.left
                anchors.leftMargin: 20
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 18
                spacing: 8

                PillButton {
                    label: "刷新"
                    onClicked: Status.refreshHotspot()
                }
                PillButton {
                    label: "系统设置"
                    onClicked: Status.openHotspotSettings()
                }
            }
        }
    }
}
