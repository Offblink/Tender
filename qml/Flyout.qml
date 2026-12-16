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
                if (win.page === "calendar" && calendarPage.editorOpen) {
                    calendarPage.closeEditor()
                } else {
                    App.closeFlyout()
                }
                event.accepted = true
                return
            }
            if (win.page !== "calendar" || calendarPage.editorOpen)
                return
            if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
                return
            if (event.key === Qt.Key_Left) {
                calendarPage.moveSelected(-1)
                event.accepted = true
            } else if (event.key === Qt.Key_Right) {
                calendarPage.moveSelected(1)
                event.accepted = true
            } else if (event.key === Qt.Key_Up) {
                calendarPage.moveSelected(-7)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                calendarPage.moveSelected(7)
                event.accepted = true
            } else if (event.key === Qt.Key_PageUp) {
                calendarPage.shiftMonth(-1)
                event.accepted = true
            } else if (event.key === Qt.Key_PageDown) {
                calendarPage.shiftMonth(1)
                event.accepted = true
            } else if (event.key === Qt.Key_Home || event.key === Qt.Key_T) {
                calendarPage.resetToToday()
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
            readonly property var weekNames: ["一", "二", "三", "四", "五", "六", "日"]
            readonly property real cellW: (width - 32) / 7
            property real gridOpacity: 1
            property var eventMap: buildEventMap(App.scheduleEvents)
            property var cells: buildCells(viewYear, viewMonth, now, selectedDate, eventMap)
            readonly property string selectedKey: formatDate(selectedDate)
            readonly property var selectedEvents: eventMap[selectedKey] || []
            readonly property string selectedDateLabel: selectedDate.getFullYear() + "年"
                + (selectedDate.getMonth() + 1) + "月" + selectedDate.getDate() + "日 周"
                + weekNames[(selectedDate.getDay() + 6) % 7]
            property bool editorOpen: false
            property string editId: ""
            property string formDate: ""
            property string formTitle: ""
            property string formStart: "09:00"
            property string formEnd: "10:00"
            property string formState: "happy"
            property string formError: ""

            onVisibleChanged: {
                if (visible) {
                    resetToToday()
                } else {
                    editorOpen = false
                    formError = ""
                }
            }

            Connections {
                target: win
                function onPageChanged() {
                    if (win.page === "calendar" && calendarPage.visible)
                        calendarPage.resetToToday()
                }
            }

            Timer {
                interval: 30000
                repeat: true
                running: calendarPage.visible
                onTriggered: calendarPage.now = new Date()
            }

            Timer {
                id: gridFadeTimer
                interval: 16
                onTriggered: calendarPage.gridOpacity = 1
            }

            Behavior on gridOpacity {
                NumberAnimation {
                    duration: App.reducedMotion ? 1 : 140
                    easing.type: Easing.OutCubic
                }
            }

            function sameDay(a, b) {
                return a.getFullYear() === b.getFullYear()
                    && a.getMonth() === b.getMonth()
                    && a.getDate() === b.getDate()
            }

            function pad2(n) {
                return n < 10 ? "0" + n : "" + n
            }

            function formatDate(d) {
                return d.getFullYear() + "-" + pad2(d.getMonth() + 1) + "-" + pad2(d.getDate())
            }

            function parseMinutes(text) {
                var m = /^(\d{1,2}):(\d{2})$/.exec(String(text).trim())
                if (!m)
                    return -1
                var h = parseInt(m[1], 10)
                var mins = parseInt(m[2], 10)
                if (isNaN(h) || isNaN(mins) || h < 0 || h > 23 || mins < 0 || mins > 59)
                    return -1
                return h * 60 + mins
            }

            function normalizeTime(text) {
                var total = parseMinutes(text)
                if (total < 0)
                    return ""
                var h = Math.floor(total / 60)
                var mins = total % 60
                return (h < 10 ? "0" : "") + h + ":" + (mins < 10 ? "0" : "") + mins
            }

            function buildEventMap(list) {
                var map = {}
                if (!list)
                    return map
                for (var i = 0; i < list.length; ++i) {
                    var e = list[i]
                    if (!e || !e.date)
                        continue
                    if (!map[e.date])
                        map[e.date] = []
                    map[e.date].push(e)
                }
                for (var key in map) {
                    map[key].sort(function(a, b) {
                        if (a.start !== b.start)
                            return a.start < b.start ? -1 : 1
                        if (a.end !== b.end)
                            return a.end < b.end ? -1 : 1
                        return String(a.id).localeCompare(String(b.id))
                    })
                }
                return map
            }

            function buildCells(y, m, currentDate, pickedDate, map) {
                var first = new Date(y, m, 1).getDay()
                var offset = (first + 6) % 7
                var list = []
                for (var i = 0; i < 42; ++i) {
                    var d = new Date(y, m, 1 - offset + i)
                    var key = formatDate(d)
                    var evs = map[key] || []
                    var colors = []
                    for (var j = 0; j < evs.length && j < 3; ++j)
                        colors.push(evs[j].colorHex || "#0050EF")
                    list.push({
                        day: d.getDate(),
                        y: d.getFullYear(),
                        m: d.getMonth(),
                        key: key,
                        current: d.getFullYear() === y && d.getMonth() === m,
                        today: sameDay(d, currentDate),
                        selected: sameDay(d, pickedDate),
                        colors: colors,
                        count: evs.length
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
                editorOpen = false
                formError = ""
                gridOpacity = 1
            }

            function fadeMonth() {
                if (App.reducedMotion) {
                    gridOpacity = 1
                    return
                }
                gridOpacity = 0.35
                gridFadeTimer.restart()
            }

            function shiftMonth(delta) {
                var d = new Date(viewYear, viewMonth + delta, 1)
                var y = d.getFullYear()
                var m = d.getMonth()
                var dim = new Date(y, m + 1, 0).getDate()
                var day = Math.min(selectedDate.getDate(), dim)
                viewYear = y
                viewMonth = m
                selectedDate = new Date(y, m, day)
                fadeMonth()
            }

            function selectDate(d) {
                viewYear = d.getFullYear()
                viewMonth = d.getMonth()
                selectedDate = new Date(d.getFullYear(), d.getMonth(), d.getDate())
            }

            function selectCell(cell) {
                selectDate(new Date(cell.y, cell.m, cell.day))
            }

            function moveSelected(days) {
                var d = new Date(selectedDate.getFullYear(), selectedDate.getMonth(),
                                 selectedDate.getDate() + days)
                selectDate(d)
                fadeMonth()
            }

            function defaultTimes() {
                var nowD = new Date()
                var startH = 9
                if (sameDay(selectedDate, nowD)) {
                    startH = nowD.getHours() + 1
                    if (startH > 22)
                        startH = 22
                }
                return {
                    start: pad2(startH) + ":00",
                    end: pad2(startH + 1) + ":00"
                }
            }

            function pickDefaultState() {
                var palette = App.scheduleStates || []
                var used = {}
                for (var i = 0; i < selectedEvents.length; ++i)
                    used[selectedEvents[i].state] = true
                for (var j = 0; j < palette.length; ++j) {
                    if (!used[palette[j].name])
                        return palette[j].name
                }
                return palette.length > 0 ? palette[0].name : "happy"
            }

            function openAdd() {
                var times = defaultTimes()
                editId = ""
                formDate = selectedKey
                formTitle = ""
                formStart = times.start
                formEnd = times.end
                formState = pickDefaultState()
                formError = ""
                editorOpen = true
                Qt.callLater(function() {
                    if (calendarPage.editorOpen)
                        titleInput.forceActiveFocus()
                })
            }

            function openEdit(ev) {
                editId = ev.id || ""
                formDate = ev.date || selectedKey
                formTitle = ev.title || ""
                formStart = ev.start || "09:00"
                formEnd = ev.end || "10:00"
                formState = ev.state || "happy"
                formError = ""
                editorOpen = true
                Qt.callLater(function() {
                    if (calendarPage.editorOpen)
                        titleInput.forceActiveFocus()
                })
            }

            function closeEditor() {
                editorOpen = false
                formError = ""
                root.forceActiveFocus()
            }

            function saveEditor() {
                var s = normalizeTime(formStart)
                var e = normalizeTime(formEnd)
                if (s.length === 0 || e.length === 0) {
                    formError = "时间格式应为 HH:mm"
                    return
                }
                if (parseMinutes(e) <= parseMinutes(s)) {
                    formError = "结束时间必须晚于开始时间"
                    return
                }
                var date = formDate.length > 0 ? formDate : selectedKey
                var ok = editId.length > 0
                    ? App.updateSchedule(editId, date, s, e, formTitle, formState)
                    : App.addSchedule(date, s, e, formTitle, formState)
                if (!ok) {
                    formError = "保存失败"
                    return
                }
                closeEditor()
            }

            function deleteEditor() {
                if (editId.length > 0 && !App.removeSchedule(editId)) {
                    formError = "删除失败"
                    return
                }
                closeEditor()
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
                        text: calendarPage.selectedDateLabel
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

            Item {
                id: calendarGridArea
                x: 0
                anchors.top: calendarHeader.bottom
                anchors.topMargin: 14
                width: parent.width
                height: 314
                opacity: calendarPage.gridOpacity

                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.NoButton
                    onWheel: (wheel) => {
                        calendarPage.shiftMonth(wheel.angleDelta.y > 0 ? -1 : 1)
                        wheel.accepted = true
                    }
                }

                Row {
                    id: weekHeader
                    x: 16
                    width: parent.width - 32
                    height: 22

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
                    y: 26
                    columns: 7

                    Repeater {
                        model: calendarPage.cells

                        delegate: Item {
                            id: dayCell
                            property var cellData: modelData
                            width: calendarPage.cellW
                            height: 48

                            Rectangle {
                                id: dayCircle
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 2
                                width: 34
                                height: 34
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
                                anchors.centerIn: dayCircle
                                text: dayCell.cellData.day
                                color: dayCell.cellData.today
                                    ? App.onAccentColor
                                    : (dayCell.cellData.selected ? App.accentColor : Expressive.content)
                                opacity: dayCell.cellData.current ? 1.0 : 0.35
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                                font.weight: (dayCell.cellData.today || dayCell.cellData.selected) ? 600 : 400
                            }

                            Row {
                                visible: dayCell.cellData.colors.length > 0
                                anchors.top: dayCircle.bottom
                                anchors.topMargin: 2
                                anchors.horizontalCenter: parent.horizontalCenter
                                spacing: 2

                                Repeater {
                                    model: dayCell.cellData.colors
                                    delegate: Rectangle {
                                        width: 5
                                        height: 5
                                        radius: Expressive.shapeFull
                                        color: modelData
                                    }
                                }

                                Text {
                                    visible: dayCell.cellData.count > 3
                                    text: "+"
                                    color: Expressive.contentVariant
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: 9
                                    font.weight: 600
                                }
                            }

                            MouseArea {
                                id: cellMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: calendarPage.selectCell(dayCell.cellData)
                                onWheel: (wheel) => {
                                    calendarPage.shiftMonth(wheel.angleDelta.y > 0 ? -1 : 1)
                                    wheel.accepted = true
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: calendarGridArea.bottom
                anchors.topMargin: 8
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                height: 1
                color: Expressive.withAlpha(Expressive.content, 0.12)
            }

            Item {
                id: agendaHeader
                x: 20
                anchors.top: calendarGridArea.bottom
                anchors.topMargin: 18
                width: parent.width - 40
                height: 36

                Text {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 104
                    text: calendarPage.selectedDateLabel
                    elide: Text.ElideRight
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.labelLarge.size
                    font.weight: Expressive.type.labelLarge.weight
                }

                PillButton {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    label: "添加日程"
                    primary: true
                    onClicked: calendarPage.openAdd()
                }
            }

            ListView {
                id: dayList
                visible: calendarPage.selectedEvents.length > 0
                x: 20
                anchors.top: agendaHeader.bottom
                anchors.topMargin: 10
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 16
                width: parent.width - 40
                clip: true
                spacing: 4
                model: calendarPage.selectedEvents

                delegate: Rectangle {
                    id: eventRow
                    width: dayList.width
                    height: 48
                    radius: Expressive.shapeMd
                    color: eventMouse.containsMouse
                        ? Expressive.surfaceContainerHighLight
                        : Expressive.surfaceContainerLowLight

                    Behavior on color {
                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                    }

                    Rectangle {
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 4
                        height: 28
                        radius: 2
                        color: modelData.colorHex || App.accentColor
                    }

                    Text {
                        x: 24
                        anchors.verticalCenter: parent.verticalCenter
                        width: 86
                        text: modelData.start + "–" + modelData.end
                        elide: Text.ElideRight
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                    }

                    Column {
                        x: 116
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 116 - 12
                        spacing: 1

                        Text {
                            width: parent.width
                            text: modelData.title.length > 0 ? modelData.title : "未命名日程"
                            elide: Text.ElideRight
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }

                        Text {
                            width: parent.width
                            text: modelData.stateLabel || ""
                            elide: Text.ElideRight
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }

                    MouseArea {
                        id: eventMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: calendarPage.openEdit(modelData)
                    }
                }
            }

            Text {
                visible: calendarPage.selectedEvents.length === 0
                x: 20
                anchors.top: agendaHeader.bottom
                anchors.topMargin: 10
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 16
                width: parent.width - 40
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: "这一天还没有日程"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            ScrollBar {
                target: dayList
                active: dayList.visible
                anchors.top: dayList.top
                anchors.bottom: dayList.bottom
                anchors.topMargin: 4
                anchors.bottomMargin: 4
                anchors.right: parent.right
                anchors.rightMargin: 8
            }

            Rectangle {
                id: eventEditor
                visible: calendarPage.editorOpen
                anchors.fill: parent
                z: 100
                radius: Expressive.shapeXl
                color: Expressive.withAlpha(Expressive.contentLight, 0.45)

                MouseArea {
                    anchors.fill: parent
                    onClicked: calendarPage.closeEditor()
                }

                Rectangle {
                    id: editorCard
                    width: 344
                    height: editorColumn.implicitHeight + 40
                    anchors.centerIn: parent
                    radius: Expressive.shapeXl
                    color: Expressive.surfaceContainerHighLight

                    MouseArea { anchors.fill: parent }

                    Column {
                        id: editorColumn
                        x: 20
                        y: 20
                        width: parent.width - 40
                        spacing: 10

                        Text {
                            text: calendarPage.editId.length > 0 ? "编辑日程" : "添加日程"
                            color: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.titleMedium.size
                            font.weight: Expressive.type.titleMedium.weight
                        }

                        Text {
                            text: calendarPage.selectedDateLabel
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                        }

                        Text {
                            text: "标题（可选）"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                        }

                        Rectangle {
                            width: parent.width
                            height: 40
                            radius: Expressive.shapeMd
                            color: Expressive.surfaceContainerLowLight
                            border.width: 1
                            border.color: titleInput.activeFocus
                                ? App.accentColor : Expressive.outlineVariantLight

                            TextInput {
                                id: titleInput
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                verticalAlignment: TextInput.AlignVCenter
                                text: calendarPage.formTitle
                                color: Expressive.contentLight
                                selectionColor: Expressive.withAlpha(App.accentColor, 0.35)
                                selectedTextColor: Expressive.contentLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                                selectByMouse: true
                                onTextEdited: calendarPage.formTitle = text
                                Keys.onReturnPressed: calendarPage.saveEditor()
                                Keys.onEnterPressed: calendarPage.saveEditor()
                            }
                        }

                        Row {
                            width: parent.width
                            spacing: 12

                            Column {
                                width: (parent.width - 12) / 2
                                spacing: 4

                                Text {
                                    text: "开始"
                                    color: Expressive.contentVariantLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelMedium.size
                                }

                                Rectangle {
                                    width: parent.width
                                    height: 36
                                    radius: Expressive.shapeMd
                                    color: Expressive.surfaceContainerLowLight
                                    border.width: 1
                                    border.color: startInput.activeFocus
                                        ? App.accentColor : Expressive.outlineVariantLight

                                    TextInput {
                                        id: startInput
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 10
                                        verticalAlignment: TextInput.AlignVCenter
                                        text: calendarPage.formStart
                                        color: Expressive.contentLight
                                        selectionColor: Expressive.withAlpha(App.accentColor, 0.35)
                                        selectedTextColor: Expressive.contentLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.bodyMedium.size
                                        selectByMouse: true
                                        onTextEdited: calendarPage.formStart = text
                                        Keys.onReturnPressed: calendarPage.saveEditor()
                                        Keys.onEnterPressed: calendarPage.saveEditor()
                                    }
                                }
                            }

                            Column {
                                width: (parent.width - 12) / 2
                                spacing: 4

                                Text {
                                    text: "结束"
                                    color: Expressive.contentVariantLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelMedium.size
                                }

                                Rectangle {
                                    width: parent.width
                                    height: 36
                                    radius: Expressive.shapeMd
                                    color: Expressive.surfaceContainerLowLight
                                    border.width: 1
                                    border.color: endInput.activeFocus
                                        ? App.accentColor : Expressive.outlineVariantLight

                                    TextInput {
                                        id: endInput
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 10
                                        verticalAlignment: TextInput.AlignVCenter
                                        text: calendarPage.formEnd
                                        color: Expressive.contentLight
                                        selectionColor: Expressive.withAlpha(App.accentColor, 0.35)
                                        selectedTextColor: Expressive.contentLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.bodyMedium.size
                                        selectByMouse: true
                                        onTextEdited: calendarPage.formEnd = text
                                        Keys.onReturnPressed: calendarPage.saveEditor()
                                        Keys.onEnterPressed: calendarPage.saveEditor()
                                    }
                                }
                            }
                        }

                        Text {
                            visible: calendarPage.formError.length > 0
                            width: parent.width
                            text: calendarPage.formError
                            wrapMode: Text.Wrap
                            color: Expressive.error
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }

                        Text {
                            text: "状态"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                        }

                        Flow {
                            width: parent.width
                            spacing: 6

                            Repeater {
                                model: App.scheduleStates
                                delegate: Rectangle {
                                    id: stateChip
                                    readonly property bool selected: modelData.name === calendarPage.formState
                                    width: 96
                                    height: 32
                                    radius: Expressive.shapeFull
                                    color: selected
                                        ? Expressive.withAlpha(modelData.color, 0.18)
                                        : Expressive.surfaceContainerLowLight
                                    border.width: selected ? 1.5 : 1
                                    border.color: selected
                                        ? modelData.color
                                        : Expressive.outlineVariantLight

                                    Row {
                                        anchors.centerIn: parent
                                        spacing: 6

                                        Rectangle {
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 12
                                            height: 12
                                            radius: Expressive.shapeFull
                                            color: modelData.color
                                        }

                                        Text {
                                            text: modelData.label
                                            color: Expressive.contentLight
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: Expressive.type.labelMedium.size
                                            font.weight: stateChip.selected ? 600 : 400
                                        }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: calendarPage.formState = modelData.name
                                    }
                                }
                            }
                        }

                        Item {
                            width: parent.width
                            height: 36

                            Rectangle {
                                visible: calendarPage.editId.length > 0
                                width: 72
                                height: 36
                                anchors.left: parent.left
                                radius: Expressive.shapeFull
                                color: deleteMouse.containsMouse
                                    ? Expressive.withAlpha(Expressive.error, 0.12)
                                    : "transparent"

                                Text {
                                    anchors.centerIn: parent
                                    text: "删除"
                                    color: Expressive.error
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelLarge.size
                                    font.weight: Expressive.type.labelLarge.weight
                                }

                                MouseArea {
                                    id: deleteMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: calendarPage.deleteEditor()
                                }
                            }

                            Row {
                                anchors.right: parent.right
                                spacing: 8

                                Rectangle {
                                    width: 72
                                    height: 36
                                    radius: Expressive.shapeFull
                                    color: cancelMouse.containsMouse
                                        ? Expressive.withAlpha(Expressive.contentLight, 0.08)
                                        : "transparent"

                                    Text {
                                        anchors.centerIn: parent
                                        text: "取消"
                                        color: Expressive.primaryLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.labelLarge.size
                                        font.weight: Expressive.type.labelLarge.weight
                                    }

                                    MouseArea {
                                        id: cancelMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onClicked: calendarPage.closeEditor()
                                    }
                                }

                                Rectangle {
                                    width: 80
                                    height: 36
                                    radius: Expressive.shapeFull
                                    color: saveMouse.pressed
                                        ? Qt.darker(App.accentColor, 1.12) : App.accentColor

                                    Text {
                                        anchors.centerIn: parent
                                        text: "保存"
                                        color: App.onAccentColor
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.labelLarge.size
                                        font.weight: Expressive.type.labelLarge.weight
                                    }

                                    MouseArea {
                                        id: saveMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onClicked: calendarPage.saveEditor()
                                    }
                                }
                            }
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
