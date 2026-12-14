import QtQuick
import QtQuick.Window
import ElevenToEight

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
            }
            root.forceActiveFocus()
        }
    }

    onActiveChanged: {
        if (active)
            root.forceActiveFocus()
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

        // ================= Tray overflow =================
        Item {
            visible: win.page === "tray"
            anchors.fill: parent

            Text {
                id: trayHeader
                x: 20
                y: 20
                text: "系统托盘"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            Flow {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: trayHeader.bottom
                anchors.topMargin: 16
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 8

                Repeater {
                    model: [
                        { kind: "wifi", label: "Wi-Fi", glyph: "\uE701" },
                        { kind: "bluetooth", label: "蓝牙", glyph: "\uE702" },
                        { kind: "battery", label: "电池", glyph: "" }
                    ]
                    delegate: Item {
                        width: 112
                        height: 112

                        Rectangle {
                            anchors.fill: parent
                            radius: Expressive.shapeLgInc
                            color: trayMouse.containsMouse
                                ? Expressive.withAlpha(Expressive.content, 0.12)
                                : Expressive.withAlpha(Expressive.content, 0.06)
                        }

                        Text {
                            visible: modelData.glyph.length > 0
                            anchors.centerIn: parent
                            anchors.verticalCenterOffset: -10
                            text: modelData.glyph
                            color: Expressive.content
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 26
                        }

                        Text {
                            visible: modelData.glyph.length === 0
                            anchors.centerIn: parent
                            anchors.verticalCenterOffset: -10
                            text: Status.batteryPercent >= 0 ? Status.batteryPercent + "%" : "—"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 22
                            font.weight: 500
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 10
                            text: modelData.label
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                        }

                        MouseArea {
                            id: trayMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: (event) => {
                                if (event.button === Qt.RightButton) {
                                    var gp = mapToGlobal(event.x, event.y)
                                    App.showContextMenu(modelData.kind, "", Math.round(gp.x), Math.round(gp.y))
                                } else {
                                    App.showFlyout(modelData.kind)
                                }
                            }
                        }
                    }
                }
            }

            Text {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 22
                horizontalAlignment: Text.AlignHCenter
                text: "左键打开面板 · 右键打开该图标菜单"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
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

                Text {
                    text: Status.batteryPercent >= 0 ? Status.batteryPercent + "%" : "—"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 48
                    font.weight: 500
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
    }
}
