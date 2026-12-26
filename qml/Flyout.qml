import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "flyoutWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden
    width: 392
    height: 520

    readonly property string page: App.flyoutPage
    property real reveal: 0
    property real contentOpacity: 0
    property real contentLift: 14
    property real batteryPhase: 0
    readonly property var bellEase: [0.65, 0.0, 0.35, 1.0]

    NumberAnimation {
        target: win
        property: "batteryPhase"
        from: 0
        to: 1
        duration: 1600
        loops: Animation.Infinite
        easing.type: Easing.Linear
        running: (Status.batteryCharging || Status.batteryAcConnected)
            && win.visible && !App.reducedMotion
    }

    function playOpen(reset) {
        if (App.reducedMotion) {
            openGroup.stop()
            closeGroup.stop()
            pageRevealAnim.stop()
            reveal = 1
            contentOpacity = 1
            contentLift = 0
            return
        }
        if (reset) {
            reveal = 0
            contentOpacity = 0
            contentLift = 14
        }
        closeGroup.stop()
        pageRevealAnim.stop()
        openReveal.to = 1
        openContentOpacity.to = 1
        openContentLift.to = 0
        openGroup.restart()
    }

    function playClose() {
        if (App.reducedMotion) {
            openGroup.stop()
            closeGroup.stop()
            pageRevealAnim.stop()
            reveal = 0
            contentOpacity = 0
            contentLift = 14
            App.finishFlyoutClose()
            return
        }
        openGroup.stop()
        pageRevealAnim.stop()
        closeReveal.to = 0
        closeContentOpacity.to = 0
        closeGroup.restart()
    }

    function playPageReveal() {
        if (App.reducedMotion) {
            contentOpacity = 1
            contentLift = 0
            return
        }
        pageRevealAnim.stop()
        contentOpacity = 0
        contentLift = 14
        pageOpacity.to = 1
        pageLift.to = 0
        pageRevealAnim.restart()
    }

    ParallelAnimation {
        id: openGroup
        NumberAnimation {
            id: openReveal
            target: win
            property: "reveal"
            to: 1
            duration: 170
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: openContentOpacity
            target: win
            property: "contentOpacity"
            to: 1
            duration: 140
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: openContentLift
            target: win
            property: "contentLift"
            to: 0
            duration: 170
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
            duration: 140
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: closeContentOpacity
            target: win
            property: "contentOpacity"
            to: 0
            duration: 110
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        onFinished: if (App.flyoutClosing)
            App.finishFlyoutClose()
    }

    ParallelAnimation {
        id: pageRevealAnim
        NumberAnimation {
            id: pageOpacity
            target: win
            property: "contentOpacity"
            to: 1
            duration: 140
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: pageLift
            target: win
            property: "contentLift"
            to: 0
            duration: 160
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
    }

    Connections {
        target: App
        function onFlyoutChanged() {
            if (win.visible && !App.flyoutClosing && win.reveal >= 1 && !openGroup.running)
                win.playPageReveal()
        }
        function onFlyoutClosingChanged() {
            if (App.flyoutClosing)
                win.playClose()
            else if (win.visible)
                win.playOpen(false)
        }
    }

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
            playOpen(true)
        } else {
            openGroup.stop()
            closeGroup.stop()
            pageRevealAnim.stop()
            reveal = 0
            contentOpacity = 0
            contentLift = 14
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
        x: 0
        y: 0
        width: win.width
        height: win.height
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
                ? (btnMouse.pressed ? Qt.darker(App.accentColor, 1.15)
                   : (btnMouse.containsMouse ? Qt.lighter(App.accentColor, 1.08) : App.accentColor))
                : (btnMouse.containsMouse
                   ? Expressive.withAlpha(Expressive.content, btnMouse.pressed ? 0.2 : 0.14)
                   : Expressive.withAlpha(Expressive.content, 0.08))
            scale: btnMouse.pressed ? 0.95 : (btnMouse.containsMouse ? 1.04 : 1.0)

            Behavior on color {
                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
            }
            Behavior on scale {
                enabled: !App.reducedMotion
                NumberAnimation { duration: btnMouse.pressed ? 90 : 170; easing.type: Easing.OutCubic }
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
                scale: levelSliderMouse.pressed ? 1.1
                    : (levelSliderMouse.containsMouse ? 1.28 : 1.0)

                Behavior on scale {
                    enabled: !App.reducedMotion
                    NumberAnimation {
                        duration: levelSliderMouse.pressed ? 90 : 170
                        easing.type: Easing.OutBack
                        easing.overshoot: 1.12
                    }
                }
            }

            MouseArea {
                id: levelSliderMouse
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
                height: Math.max(0, (wifiStatusText.visible ? wifiStatusText.y : wifiButtons.y) - y - 8)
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
                visible: Status.wifiEnabled && Status.wifiNetworks.length === 0
                anchors.centerIn: wifiList
                width: wifiList.width - 24
                horizontalAlignment: Text.AlignHCenter
                text: Status.wifiBusy ? "正在扫描…" : "未找到可用网络"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Text {
                id: wifiStatusText
                visible: text.length > 0
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: wifiButtons.top
                anchors.bottomMargin: 8
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                text: Status.wifiMessage.length > 0
                      ? Status.wifiMessage
                      : ((Status.wifiBusy && Status.wifiNetworks.length > 0) ? "正在扫描…" : "")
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
                    onClicked: App.openSystemSettings("wifi")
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
                    onClicked: App.openSystemSettings("bluetooth")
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

                    TenderGlyph {
                        visible: Status.batteryCharging || Status.batteryAcConnected
                        width: 38
                        height: 44
                        anchors.verticalCenter: parent.verticalCenter
                        kind: "charging"
                        externalPhase: true
                        phaseInput: win.batteryPhase
                        color: Expressive.content
                        accentColor: App.accentColor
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
                        id: flyoutBatFill
                        width: Status.batteryPercent >= 0
                            ? parent.width * Math.min(1, Status.batteryPercent / 100)
                            : 0
                        height: parent.height
                        radius: Expressive.shapeFull
                        color: (Status.batteryCharging || Status.batteryAcConnected)
                            ? App.accentColor : Expressive.content

                        Rectangle {
                            visible: (Status.batteryCharging || Status.batteryAcConnected)
                                && !App.reducedMotion
                                && flyoutBatFill.width > width + 2
                            width: 26
                            height: parent.height - 4
                            y: 2
                            radius: Expressive.shapeFull
                            color: Expressive.withAlpha(Expressive.content, 0.4)
                            x: Math.max(0, flyoutBatFill.width - width) * win.batteryPhase
                        }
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
                    onClicked: App.openSystemSettings("batterysaver")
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
                    onClicked: App.openSystemSettings("sound")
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
                    onClicked: App.openSystemSettings("display")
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
            // Lunar calendar info for years 1901-2100 (base: 1901-02-19 = 正月初一).
            // Bit layout: 0x8000..0x10 = month 1..12 length (30 vs 29 days),
            // low nibble = leap month number (0 = none), bit 0x10000 = leap month 30 days.
            readonly property var lunarInfo: [
                0x04ae0, 0x0a570, 0x054d5, 0x0d260, 0x0d950, 0x16554, 0x056a0, 0x09ad0, 0x055d2, 0x04ae0,
                0x0a5b6, 0x0a4d0, 0x0d250, 0x1d255, 0x0b540, 0x0d6a0, 0x0ada2, 0x095b0, 0x14977, 0x04970,
                0x0a4b0, 0x0b4b5, 0x06a50, 0x06d40, 0x1ab54, 0x02b60, 0x09570, 0x052f2, 0x04970, 0x06566,
                0x0d4a0, 0x0ea50, 0x16a95, 0x05ad0, 0x02b60, 0x186e3, 0x092e0, 0x1c8d7, 0x0c950, 0x0d4a0,
                0x1d8a6, 0x0b550, 0x056a0, 0x1a5b4, 0x025d0, 0x092d0, 0x0d2b2, 0x0a950, 0x0b557, 0x06ca0,
                0x0b550, 0x15355, 0x04da0, 0x0a5b0, 0x14573, 0x052b0, 0x0a9a8, 0x0e950, 0x06aa0, 0x0aea6,
                0x0ab50, 0x04b60, 0x0aae4, 0x0a570, 0x05260, 0x0f263, 0x0d950, 0x05b57, 0x056a0, 0x096d0,
                0x04dd5, 0x04ad0, 0x0a4d0, 0x0d4d4, 0x0d250, 0x0d558, 0x0b540, 0x0b6a0, 0x195a6, 0x095b0,
                0x049b0, 0x0a974, 0x0a4b0, 0x0b27a, 0x06a50, 0x06d40, 0x0af46, 0x0ab60, 0x09570, 0x04af5,
                0x04970, 0x064b0, 0x074a3, 0x0ea50, 0x06b58, 0x05ac0, 0x0ab60, 0x096d5, 0x092e0, 0x0c960,
                0x0d954, 0x0d4a0, 0x0da50, 0x07552, 0x056a0, 0x0abb7, 0x025d0, 0x092d0, 0x0cab5, 0x0a950,
                0x0b4a0, 0x0baa4, 0x0ad50, 0x055d9, 0x04ba0, 0x0a5b0, 0x15176, 0x052b0, 0x0a930, 0x07954,
                0x06aa0, 0x0ad50, 0x05b52, 0x04b60, 0x0a6e6, 0x0a4e0, 0x0d260, 0x0ea65, 0x0d530, 0x05aa0,
                0x076a3, 0x096d0, 0x04afb, 0x04ad0, 0x0a4d0, 0x1d0b6, 0x0d250, 0x0d520, 0x0dd45, 0x0b5a0,
                0x056d0, 0x055b2, 0x049b0, 0x0a577, 0x0a4b0, 0x0aa50, 0x1b255, 0x06d20, 0x0ada0, 0x14b63,
                0x09370, 0x049f8, 0x04970, 0x064b0, 0x168a6, 0x0ea50, 0x06b20, 0x1a6c4, 0x0aae0, 0x092e0,
                0x0d2e3, 0x0c960, 0x0d557, 0x0d4a0, 0x0da50, 0x05d55, 0x056a0, 0x0a6d0, 0x055d4, 0x052d0,
                0x0a9b8, 0x0a950, 0x0b4a0, 0x0b6a6, 0x0ad50, 0x055a0, 0x0aba4, 0x0a5b0, 0x052b0, 0x0b273,
                0x06930, 0x07337, 0x06aa0, 0x0ad50, 0x14b55, 0x04b60, 0x0a570, 0x054e4, 0x0d260, 0x0e968,
                0x0d520, 0x0daa0, 0x16aa6, 0x056d0, 0x04ae0, 0x0a9d4, 0x0a4d0, 0x0d150, 0x0f252, 0x0d520
            ]
            property real gridOpacity: 1
            property var stateMap: buildStateMap(App.stateEntries)
            property var stateMarks: {
                var marks = {}
                for (var key in stateMap) {
                    var arr = []
                    var evs = stateMap[key]
                    for (var i = 0; i < evs.length; ++i)
                        arr.push(evs[i].colorHex || "#0050EF")
                    marks[key] = arr
                }
                return marks
            }
            readonly property string selectedKey: formatDate(selectedDate)
            readonly property var selectedEntries: stateMap[selectedKey] || []

            ListModel { id: dayModel }

            onSelectedEntriesChanged: syncDay()
            Component.onCompleted: syncDay()

            function entryRow(e) {
                return {
                    entryId: e && e.id ? e.id : "",
                    title: e && e.title ? e.title : "",
                    state: e && e.state ? e.state : "",
                    stateLabel: e && e.stateLabel ? e.stateLabel : "",
                    colorHex: e && e.colorHex ? e.colorHex : "",
                    date: e && e.date ? e.date : ""
                }
            }

            function syncDay() {
                var target = selectedEntries || []
                var keys = {}
                for (var i = 0; i < target.length; ++i)
                    keys[entryRow(target[i]).entryId] = true
                // Drop removed rows first so the remaining cards slide up.
                for (var j = dayModel.count - 1; j >= 0; --j) {
                    if (!keys[dayModel.get(j).entryId])
                        dayModel.remove(j)
                }
                // Keep target order: insert new rows, move reordered rows, and
                // update changed fields in place without rebuilding delegates.
                for (var t = 0; t < target.length; ++t) {
                    var row = entryRow(target[t])
                    var found = -1
                    for (var m = t; m < dayModel.count; ++m) {
                        if (dayModel.get(m).entryId === row.entryId) {
                            found = m
                            break
                        }
                    }
                    if (found < 0) {
                        dayModel.insert(t, row)
                        continue
                    }
                    if (found !== t)
                        dayModel.move(found, t, 1)
                    var current = dayModel.get(t)
                    for (var prop in row) {
                        if (current[prop] !== row[prop])
                            dayModel.setProperty(t, prop, row[prop])
                    }
                }
                while (dayModel.count > target.length)
                    dayModel.remove(dayModel.count - 1)
            }
            readonly property string selectedDateLabel: {
                var base = selectedDate.getFullYear() + "年"
                    + (selectedDate.getMonth() + 1) + "月" + selectedDate.getDate() + "日 周"
                    + weekNames[(selectedDate.getDay() + 6) % 7]
                var lunar = lunarDateText(selectedDate)
                return lunar.length > 0 ? base + " · " + lunar : base
            }
            property bool editorOpen: false
            property bool confirmDelete: false
            property string editId: ""
            property string formDate: ""
            property string formTitle: ""
            property string formState: "happy"
            property string formError: ""

            onVisibleChanged: {
                if (visible) {
                    resetToToday()
                } else {
                    editorOpen = false
                    confirmDelete = false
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

            function pad2(n) {
                return n < 10 ? "0" + n : "" + n
            }

            function formatDate(d) {
                return d.getFullYear() + "-" + pad2(d.getMonth() + 1) + "-" + pad2(d.getDate())
            }

            function lunarLeapMonth(idx) {
                return calendarPage.lunarInfo[idx] & 0xf
            }

            function lunarMonthDays(idx, month) {
                return (calendarPage.lunarInfo[idx] & (0x10000 >> month)) ? 30 : 29
            }

            function lunarLeapDays(idx) {
                if (!lunarLeapMonth(idx))
                    return 0
                return (calendarPage.lunarInfo[idx] & 0x10000) ? 30 : 29
            }

            function lunarYearDays(idx) {
                var sum = 348
                for (var bit = 0x8000; bit >= 0x10; bit >>= 1) {
                    if (calendarPage.lunarInfo[idx] & bit)
                        sum += 1
                }
                return sum + lunarLeapDays(idx)
            }

            function lunarDateText(d) {
                var base = Date.UTC(1901, 1, 19)
                var offset = Math.round(
                    (Date.UTC(d.getFullYear(), d.getMonth(), d.getDate()) - base) / 86400000)
                if (offset < 0)
                    return ""
                var idx = 0
                while (idx < calendarPage.lunarInfo.length) {
                    var yd = lunarYearDays(idx)
                    if (offset < yd)
                        break
                    offset -= yd
                    idx++
                }
                if (idx >= calendarPage.lunarInfo.length)
                    return ""
                var lp = lunarLeapMonth(idx)
                var lunarMonth = 0
                var isLeap = false
                for (var m = 1; m <= 12; ++m) {
                    var md = lunarMonthDays(idx, m)
                    if (offset < md) {
                        lunarMonth = m
                        break
                    }
                    offset -= md
                    if (lp > 0 && m === lp) {
                        var ld = lunarLeapDays(idx)
                        if (offset < ld) {
                            lunarMonth = m
                            isLeap = true
                            break
                        }
                        offset -= ld
                    }
                }
                if (!lunarMonth)
                    return ""
                var months = ["正月", "二月", "三月", "四月", "五月", "六月",
                              "七月", "八月", "九月", "十月", "冬月", "腊月"]
                var days = ["初一", "初二", "初三", "初四", "初五", "初六", "初七", "初八", "初九", "初十",
                            "十一", "十二", "十三", "十四", "十五", "十六", "十七", "十八", "十九", "二十",
                            "廿一", "廿二", "廿三", "廿四", "廿五", "廿六", "廿七", "廿八", "廿九", "三十"]
                return "农历" + (isLeap ? "闰" : "") + months[lunarMonth - 1] + days[offset]
            }

            function buildStateMap(list) {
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
                        if (a.order !== b.order)
                            return a.order < b.order ? -1 : 1
                        return String(a.id).localeCompare(String(b.id))
                    })
                }
                return map
            }

            function resetToToday() {
                var t = new Date()
                now = t
                viewYear = t.getFullYear()
                viewMonth = t.getMonth()
                selectedDate = new Date(t.getFullYear(), t.getMonth(), t.getDate())
                editorOpen = false
                confirmDelete = false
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

            function moveSelected(days) {
                var d = new Date(selectedDate.getFullYear(), selectedDate.getMonth(),
                                 selectedDate.getDate() + days)
                selectDate(d)
                fadeMonth()
            }

            function pickDefaultState() {
                var presets = App.statePresets || []
                var used = {}
                for (var i = 0; i < selectedEntries.length; ++i)
                    used[selectedEntries[i].state] = true
                for (var j = 0; j < presets.length; ++j) {
                    if (!used[presets[j].name])
                        return presets[j].name
                }
                return presets.length > 0 ? presets[0].name : "happy"
            }

            function moveEntry(id, delta) {
                App.moveState(id, delta)
            }

            function pinEntry(id) {
                App.pinState(id)
            }

            function openAdd() {
                editId = ""
                formDate = selectedKey
                formTitle = ""
                formState = pickDefaultState()
                formError = ""
                confirmDelete = false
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
                formState = ev.state || "happy"
                formError = ""
                confirmDelete = false
                editorOpen = true
                Qt.callLater(function() {
                    if (calendarPage.editorOpen)
                        titleInput.forceActiveFocus()
                })
            }

            function closeEditor() {
                editorOpen = false
                confirmDelete = false
                formError = ""
                root.forceActiveFocus()
            }

            function saveEditor() {
                var date = formDate.length > 0 ? formDate : selectedKey
                var ok = editId.length > 0
                    ? App.updateState(editId, date, formTitle, formState)
                    : App.addState(date, formTitle, formState)
                if (!ok) {
                    formError = App.stateError.length > 0 ? App.stateError : "保存失败"
                    return
                }
                closeEditor()
            }

            function deleteEditor() {
                if (editId.length > 0 && !App.removeState(editId)) {
                    formError = App.stateError.length > 0 ? App.stateError : "删除失败"
                    return
                }
                closeEditor()
            }

            component EntryActionButton: Item {
                id: actionBtn
                property string glyph: ""
                readonly property bool hovered: actionMouse.containsMouse
                signal clicked()

                width: 26
                height: 28

                Rectangle {
                    anchors.fill: parent
                    radius: Expressive.shapeFull
                    color: actionMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.contentLight, 0.12)
                        : "transparent"
                }

                Text {
                    anchors.centerIn: parent
                    text: actionBtn.glyph
                    color: Expressive.contentLight
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 11
                }

                MouseArea {
                    id: actionMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: actionBtn.clicked()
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

                CalendarMonth {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    today: calendarPage.now
                    selectedDate: calendarPage.selectedDate
                    viewYear: calendarPage.viewYear
                    viewMonth: calendarPage.viewMonth
                    marks: calendarPage.stateMarks
                    cellHeight: 48
                    dayCircleSize: 34
                    showMarks: true
                    onDateSelected: (d) => calendarPage.selectDate(new Date(d.getFullYear(), d.getMonth(), d.getDate()))
                    onWheelFlipped: (delta) => calendarPage.shiftMonth(delta)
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
                    label: "添加状态"
                    primary: true
                    onClicked: calendarPage.openAdd()
                }
            }

            ListView {
                id: dayList
                visible: calendarPage.selectedEntries.length > 0
                x: 20
                anchors.top: agendaHeader.bottom
                anchors.topMargin: 10
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 16
                width: parent.width - 40
                clip: true
                spacing: 4
                model: dayModel
                boundsBehavior: Flickable.StopAtBounds

                populate: Transition {}

                add: Transition {
                    NumberAnimation {
                        property: "opacity"
                        from: 0
                        to: 1
                        duration: App.reducedMotion ? 1 : 160
                        easing.type: Easing.OutCubic
                    }
                }
                remove: Transition {
                    NumberAnimation {
                        property: "opacity"
                        to: 0
                        duration: App.reducedMotion ? 1 : 150
                        easing.type: Easing.OutCubic
                    }
                }
                move: Transition {
                    NumberAnimation {
                        property: "y"
                        duration: App.reducedMotion ? 1 : 180
                        easing.type: Easing.OutBack
                        easing.overshoot: 1.04
                    }
                }
                displaced: Transition {
                    NumberAnimation {
                        property: "y"
                        duration: App.reducedMotion ? 1 : 180
                        easing.type: Easing.OutBack
                        easing.overshoot: 1.04
                    }
                }

                delegate: Rectangle {
                    id: eventRow
                    width: dayList.width
                    height: 48
                    radius: Expressive.shapeMd
                    readonly property bool hovered: eventMouse.containsMouse
                        || pinButton.hovered || upButton.hovered || downButton.hovered
                    color: eventRow.hovered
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
                        color: colorHex || App.accentColor
                    }

                    Column {
                        x: 24
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 24 - 92
                        spacing: 1

                        Text {
                            width: parent.width
                            text: title.length > 0 ? title : "未命名状态"
                            elide: Text.ElideRight
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            font.weight: 500
                        }

                        Text {
                            width: parent.width
                            text: stateLabel || ""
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
                        onClicked: calendarPage.openEdit({
                            id: entryId,
                            date: calendarPage.selectedKey,
                            title: title,
                            state: state
                        })
                    }

                    Row {
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        visible: eventRow.hovered

                        EntryActionButton {
                            id: pinButton
                            glyph: "\uE718"
                            onClicked: calendarPage.pinEntry(entryId)
                        }
                        EntryActionButton {
                            id: upButton
                            glyph: "\uE70E"
                            onClicked: calendarPage.moveEntry(entryId, -1)
                        }
                        EntryActionButton {
                            id: downButton
                            glyph: "\uE70D"
                            onClicked: calendarPage.moveEntry(entryId, 1)
                        }
                    }
                }
            }

            Text {
                visible: calendarPage.selectedEntries.length === 0
                x: 20
                anchors.top: agendaHeader.bottom
                anchors.topMargin: 10
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 16
                width: parent.width - 40
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: "这一天还没有状态"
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
                    onWheel: (wheel) => wheel.accepted = true
                }

                Rectangle {
                    id: editorCard
                    width: 344
                    height: editorColumn.implicitHeight + 40
                    anchors.centerIn: parent
                    radius: Expressive.shapeXl
                    color: Expressive.surfaceContainerHighLight

                    MouseArea {
                        anchors.fill: parent
                        onWheel: (wheel) => wheel.accepted = true
                    }

                    Column {
                        id: editorColumn
                        x: 20
                        y: 20
                        width: parent.width - 40
                        spacing: 10

                        Text {
                            text: calendarPage.editId.length > 0 ? "编辑状态" : "添加状态"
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
                            color: calTitleHover.hovered
                                ? Expressive.surfaceContainerHighLight
                                : Expressive.surfaceContainerLowLight
                            border.width: titleInput.activeFocus || calTitleHover.hovered ? 1.5 : 1
                            border.color: titleInput.activeFocus
                                ? App.accentColor
                                : (calTitleHover.hovered
                                   ? Expressive.withAlpha(App.accentColor, 0.55)
                                   : Expressive.outlineVariantLight)

                            Behavior on color {
                                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                            }
                            Behavior on border.color {
                                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                            }

                            HoverHandler {
                                id: calTitleHover
                                cursorShape: Qt.IBeamCursor
                            }

                            MouseArea {
                                anchors.fill: parent
                                acceptedButtons: Qt.LeftButton
                                cursorShape: Qt.IBeamCursor
                                onClicked: titleInput.forceActiveFocus()
                            }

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
                            text: "状态类型"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                        }

                        Flow {
                            width: parent.width
                            spacing: 6

                            Repeater {
                                model: App.statePresets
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
                                width: calendarPage.confirmDelete ? 104 : 72
                                height: 36
                                anchors.left: parent.left
                                radius: Expressive.shapeFull
                                color: calendarPage.confirmDelete
                                    ? Expressive.error
                                    : (deleteMouse.containsMouse
                                       ? Expressive.withAlpha(Expressive.error, 0.12)
                                       : "transparent")

                                Text {
                                    anchors.centerIn: parent
                                    text: calendarPage.confirmDelete ? "确认删除" : "删除"
                                    color: calendarPage.confirmDelete ? Expressive.contentError : Expressive.error
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelLarge.size
                                    font.weight: Expressive.type.labelLarge.weight
                                }

                                MouseArea {
                                    id: deleteMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: {
                                        if (calendarPage.confirmDelete)
                                            calendarPage.deleteEditor()
                                        else
                                            calendarPage.confirmDelete = true
                                    }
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
                    onClicked: App.openSystemSettings("hotspot")
                }
            }
        }
            }
        }
    }
}
