import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "charmsWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden

    readonly property int widthLogical: 116
    readonly property var bellEase: [0.65, 0.0, 0.35, 1.0]
    property real reveal: 0
    property string powerConfirm: ""

    component CharmsTile: Item {
        id: tile
        property string glyph: ""
        property string label: ""
        property string sub: ""
        property bool active: false
        property bool interactive: true
        signal activated()

        width: 112
        height: sub.length > 0 ? 84 : 70

        scale: mouse.containsMouse ? (mouse.pressed ? 0.96 : 1.05) : 1.0
        opacity: interactive ? 1.0 : 0.45

        Behavior on scale {
            enabled: !App.reducedMotion
            NumberAnimation {
                duration: mouse.pressed ? 90 : 180
                easing.type: Easing.OutBack
                easing.overshoot: 1.12
            }
        }

        Rectangle {
            anchors.fill: parent
            anchors.margins: 3
            radius: Expressive.shapeLg
            color: tile.active
                ? Expressive.withAlpha(TenderTheme.accentColor,
                                       mouse.containsMouse ? 0.30 : 0.22)
                : (mouse.containsMouse
                   ? Expressive.withAlpha(Expressive.content, 0.10)
                   : "transparent")
            border.width: tile.active || mouse.containsMouse ? 1 : 0
            border.color: tile.active
                ? Expressive.withAlpha(TenderTheme.accentColor, 0.70)
                : Expressive.withAlpha(Expressive.content, 0.28)

            Behavior on color {
                ColorAnimation {
                    duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                }
            }
        }

        Column {
            anchors.centerIn: parent
            spacing: 3

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: tile.glyph
                color: tile.active ? TenderTheme.accentColor : Expressive.content
                font.family: "Segoe MDL2 Assets"
                font.pixelSize: tile.sub.length > 0 ? 22 : 24
            }
            TenderText {
                anchors.horizontalCenter: parent.horizontalCenter
                role: "labelLarge"
                text: tile.label
                color: tile.active ? Expressive.content : Expressive.contentVariant
            }
            TenderText {
                visible: tile.sub.length > 0
                anchors.horizontalCenter: parent.horizontalCenter
                role: "labelMedium"
                font.pixelSize: 11
                width: 100
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: tile.sub
                color: Expressive.contentVariant
            }
        }

        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: tile.interactive ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: if (tile.interactive) tile.activated()
        }
    }

    component CharmsCaption: Item {
        id: caption
        property string text: ""
        width: 112
        height: 30

        TenderText {
            anchors.centerIn: parent
            role: "labelMedium"
            font.pixelSize: 11
            text: caption.text
            color: Expressive.contentVariant
        }
    }

    function playOpen(reset) {
        motion.playOpen(reset)
    }

    function playClose() {
        motion.playClose()
    }

    function runAction(action) {
        if (action === "voice") {
            // Restore the previous app first so dictation lands in its input.
            App.dismissCharms()
            Voice.toggle()
        } else {
            App.charmsAction(action)
        }
    }

    function confirmPower() {
        if (win.powerConfirm.length === 0)
            return
        const action = win.powerConfirm
        win.powerConfirm = ""
        App.charmsAction(action)
    }

    RevealMotion {
        id: motion
        host: win
        openRevealDuration: 180
        closeRevealDuration: 150
        openCurve: win.bellEase
        closeCurve: win.bellEase
        onCloseFinished: if (App.charmsClosing) App.finishHideCharms()
    }

    Connections {
        target: App
        function onCharmsClosingChanged() {
            if (App.charmsClosing)
                win.playClose()
            else if (win.visible)
                win.playOpen(false)
        }
    }

    onActiveChanged: {
        if (active)
            focusScope.forceActiveFocus()
    }

    onVisibleChanged: {
        if (visible) {
            win.powerConfirm = ""
            flick.contentY = 0
            focusScope.forceActiveFocus()
            playOpen(true)
        } else {
            win.powerConfirm = ""
            motion.reset()
        }
    }

    Item {
        id: focusScope
        x: 0
        y: 0
        width: win.width
        height: win.height
        focus: true
        Keys.onEscapePressed: {
            if (win.powerConfirm.length > 0) {
                win.powerConfirm = ""
                return
            }
            App.dismissCharms()
        }
        Keys.onReturnPressed: win.confirmPower()
        Keys.onEnterPressed: win.confirmPower()
        Keys.onUpPressed: flick.scrollBy(-72)
        Keys.onDownPressed: flick.scrollBy(72)

        Item {
            id: slideRoot
            width: win.width
            height: win.height
            x: (1 - win.reveal) * win.width

            PopupSurface {
                anchors.fill: parent
                hairline: false
                // The scroll viewport is inset by the corner radius so clipped
                // rows never poke out past the rounded corners.
                radius: Expressive.shapeLg

                Flickable {
                    id: flick
                    anchors.fill: parent
                    anchors.topMargin: Expressive.shapeLg
                    anchors.bottomMargin: Expressive.shapeLg
                    contentWidth: width
                    contentHeight: contentColumn.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    interactive: contentHeight > height
                    flickableDirection: Flickable.VerticalFlick

                    function scrollBy(dy) {
                        const maxY = Math.max(0, contentHeight - height)
                        contentY = Math.max(0, Math.min(maxY, contentY + dy))
                    }

                    WheelHandler {
                        onWheel: (event) => {
                            const maxY = Math.max(0, flick.contentHeight - flick.height)
                            flick.contentY = Math.max(0, Math.min(maxY,
                                flick.contentY - event.angleDelta.y * 0.5))
                        }
                    }

                    Column {
                        id: contentColumn
                        width: flick.width
                        spacing: 4

                        CharmsCaption { text: "开关" }

                        CharmsTile {
                            glyph: "\uE701"
                            label: "Wi-Fi"
                            sub: Status.wifiEnabled
                                ? (Status.wifiSsid.length > 0 ? Status.wifiSsid : "已开启")
                                : "已关闭"
                            active: Status.wifiEnabled
                            interactive: !Status.wifiBusy
                            onActivated: Status.setWifiEnabled(!Status.wifiEnabled)
                        }

                        CharmsTile {
                            glyph: "\uE702"
                            label: "蓝牙"
                            sub: Status.bluetoothEnabled ? "已开启" : "已关闭"
                            active: Status.bluetoothEnabled
                            interactive: !Status.bluetoothBusy
                            onActivated: Status.setBluetoothEnabled(!Status.bluetoothEnabled)
                        }

                        CharmsTile {
                            visible: Status.hotspotAvailable
                            glyph: "\uE772"
                            label: "移动热点"
                            sub: Status.hotspotBusy ? "处理中…"
                                : (Status.hotspotEnabled
                                   ? (Status.hotspotClients > 0
                                      ? Status.hotspotClients + " 台设备"
                                      : "已开启")
                                   : "已关闭")
                            active: Status.hotspotEnabled
                            interactive: !Status.hotspotBusy
                            onActivated: Status.toggleHotspot()
                        }

                        CharmsTile {
                            glyph: Status.volumeMuted ? "\uE74F" : "\uE767"
                            label: "音量"
                            sub: !Status.volumeAvailable ? "不可用"
                                : (Status.volumeMuted ? "已静音" : Status.volume + "%")
                            active: Status.volumeAvailable && Status.volumeMuted
                            interactive: Status.volumeAvailable
                            onActivated: Status.toggleMute()
                        }

                        CharmsTile {
                            visible: Status.brightnessSupported
                            glyph: "\uE706"
                            label: "亮度"
                            sub: Status.brightness + "%"
                            onActivated: win.runAction("brightness")
                        }

                        Divider {
                            width: 76
                            anchors.horizontalCenter: parent.horizontalCenter
                        }

                        CharmsCaption { text: "工具" }

                        CharmsTile {
                            glyph: "\uE7A8"
                            label: "截屏"
                            onActivated: win.runAction("capture-screenshot")
                        }

                        CharmsTile {
                            glyph: "\uE7C8"
                            label: "录屏"
                            onActivated: win.runAction("capture-record")
                        }

                        CharmsTile {
                            glyph: "\uE8D2"
                            label: "OCR"
                            onActivated: win.runAction("capture-ocr")
                        }

                        CharmsTile {
                            glyph: "\uE7C3"
                            label: "滚动截屏"
                            onActivated: win.runAction("capture-scroll")
                        }

                        CharmsTile {
                            glyph: "\uE720"
                            label: "语音输入"
                            sub: "Win+H"
                            active: Voice.active
                            onActivated: win.runAction("voice")
                        }

                        CharmsTile {
                            glyph: "\uE774"
                            label: "附近传输"
                            onActivated: win.runAction("nearby")
                        }

                        CharmsTile {
                            glyph: "\uE724"
                            label: "离开一下"
                            onActivated: win.runAction("away")
                        }

                        Divider {
                            width: 76
                            anchors.horizontalCenter: parent.horizontalCenter
                        }

                        CharmsCaption { text: "会话" }

                        CharmsTile {
                            visible: Lock.configured
                            glyph: "\uE72E"
                            label: "锁定屏幕"
                            sub: "Win+Shift+P"
                            onActivated: win.runAction("lock")
                        }

                        CharmsTile {
                            glyph: "\uE708"
                            label: "待机"
                            sub: "Win+Shift+L"
                            onActivated: win.runAction("standby")
                        }

                        CharmsTile {
                            glyph: "\uE7E8"
                            label: "关机"
                            onActivated: win.powerConfirm = "shutdown"
                        }

                        CharmsTile {
                            glyph: "\uE72C"
                            label: "重启"
                            onActivated: win.powerConfirm = "restart"
                        }

                        CharmsTile {
                            glyph: "\uE713"
                            label: "设置"
                            sub: "Win+S"
                            onActivated: win.runAction("settings")
                        }
                    }
                }
            }

            Rectangle {
                visible: win.powerConfirm.length > 0
                anchors.fill: parent
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerHigh
                border.width: 1
                border.color: Expressive.glassBorder
                z: 5

                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.AllButtons
                    hoverEnabled: true
                    onClicked: (mouse) => mouse.accepted = true
                }

                Column {
                    anchors.centerIn: parent
                    spacing: 12

                    TenderText {
                        anchors.horizontalCenter: parent.horizontalCenter
                        role: "labelLarge"
                        text: win.powerConfirm === "shutdown" ? "关机？" : "重启？"
                        color: Expressive.content
                    }

                    Rectangle {
                        width: 80
                        height: 36
                        radius: Expressive.shapeFull
                        color: confirmMouse.containsMouse
                            ? Expressive.withAlpha(Expressive.content, 0.14)
                            : TenderTheme.accentColor

                        TenderText {
                            anchors.centerIn: parent
                            role: "labelLarge"
                            text: "确认"
                            color: confirmMouse.containsMouse ? Expressive.content : TenderTheme.accentInk
                        }

                        MouseArea {
                            id: confirmMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: win.confirmPower()
                        }
                    }

                    Rectangle {
                        width: 80
                        height: 36
                        radius: Expressive.shapeFull
                        color: cancelMouse.containsMouse
                            ? Expressive.withAlpha(Expressive.content, 0.12)
                            : "transparent"

                        TenderText {
                            anchors.centerIn: parent
                            role: "labelLarge"
                            text: "取消"
                            color: Expressive.contentVariant
                        }

                        MouseArea {
                            id: cancelMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: win.powerConfirm = ""
                        }
                    }
                }
            }
        }
    }
}
