import QtQuick
import QtQuick.Window
import Tender

// Full virtual-desktop lock overlay. Input is captured natively on the window
// for the PIN stage (LockService::eventFilter) so typing never depends on QML focus.
Window {
    id: win
    objectName: "lockOverlayWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "#F2141218"
    visibility: Window.Hidden

    readonly property color bg: "#141218"
    readonly property color panel: "#211F26"
    readonly property color panelHigh: "#2B2930"
    readonly property color ink: "#E6E0E9"
    readonly property color inkVariant: "#CAC4D0"
    readonly property color accent: "#D0BCFF"
    readonly property color accentInk: "#381E72"
    readonly property color danger: "#F2B8B5"

    property string clockText: Qt.formatTime(new Date(), "HH:mm")
    property int seenShake: 0

    Timer {
        interval: 1000
        running: win.visible
        repeat: true
        onTriggered: win.clockText = Qt.formatTime(new Date(), "HH:mm")
    }

    Rectangle {
        anchors.fill: parent
        color: bg
        opacity: 0.94
    }

    // Background click keeps keyboard focus on the overlay for PIN typing.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: (mouse) => {
            if (Lock.overlayStage === "pin")
                Lock.reassertOverlayFocus()
        }
    }

    Rectangle {
        id: card
        width: 460
        height: content.implicitHeight + 64
        x: Math.round(Lock.overlayCenterX - width / 2)
        y: Math.round(Lock.overlayCenterY - height / 2)
        radius: Expressive.shapeXlInc
        color: panel
        border.width: 1
        border.color: "#2EFFFFFF"

        Column {
            id: content
            x: 32
            y: 32
            width: parent.width - 64
            spacing: 16

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: win.clockText
                color: win.ink
                opacity: 0.72
                font.family: Expressive.fontFamily
                font.pixelSize: 40
                font.weight: 300
            }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "\uE72E"
                color: win.accent
                font.family: "Segoe MDL2 Assets"
                font.pixelSize: 34
            }

            // ---------------- PIN stage ----------------
            Column {
                visible: Lock.overlayStage === "pin"
                width: parent.width
                spacing: 14

                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: Lock.overlayAppName + " 已被锁定"
                    color: win.ink
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.headline.size
                    font.weight: 500
                }

                // Face unlock (convenience): starts automatically when the overlay appears.
                Row {
                    visible: Lock.overlayFaceUsable
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 14

                    FacePreview {
                        previewWidth: 108
                        previewHeight: 80
                        cornerRadius: 16
                        placeholderColor: win.panelHigh
                        glyphColor: win.inkVariant
                    }

                    Column {
                        width: 214
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 5

                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: Lock.faceStatusText.length > 0
                                ? Lock.faceStatusText
                                : (Lock.faceState === "idle" ? "已切换到 PIN 输入"
                                                             : "正在识别人脸…")
                            color: win.ink
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            font.weight: 500
                        }

                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: Lock.faceState === "scanning" || Lock.faceState === "starting"
                                ? "正对摄像头，识别成功后自动解锁"
                                : "也可以直接输入 PIN 解锁"
                            color: win.inkVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }

                        Rectangle {
                            visible: Lock.faceState === "mismatch" || Lock.faceState === "timeout"
                                || Lock.faceState === "error" || Lock.faceState === "idle"
                            width: retryFaceText.implicitWidth + 26
                            height: 32
                            radius: Expressive.shapeFull
                            color: retryFaceMouse.containsMouse ? "#3AFFFFFF" : "#1FFFFFFF"
                            border.width: 1
                            border.color: "#4DFFFFFF"

                            Text {
                                id: retryFaceText
                                anchors.centerIn: parent
                                text: "重试人脸"
                                color: win.ink
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.labelMedium.size
                            }

                            MouseArea {
                                id: retryFaceMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    Lock.reassertOverlayFocus()
                                    Lock.retryFaceVerify()
                                }
                            }
                        }
                    }
                }

                Item {
                    width: parent.width
                    height: 44

                    Row {
                        id: dotsRow
                        anchors.centerIn: parent
                        spacing: 14
                        transform: Translate { id: dotsShift }

                        Repeater {
                            model: Lock.pinLength
                            delegate: Text {
                                text: index < Lock.pinFilled ? "●" : "○"
                                color: index < Lock.pinFilled ? win.accent : "#938F99"
                                font.family: Expressive.fontFamily
                                font.pixelSize: 24
                            }
                        }
                    }

                    SequentialAnimation {
                        id: shakeAnim
                        NumberAnimation { target: dotsShift; property: "x"; to: 12; duration: 60 }
                        NumberAnimation { target: dotsShift; property: "x"; to: -12; duration: 90 }
                        NumberAnimation { target: dotsShift; property: "x"; to: 9; duration: 70 }
                        NumberAnimation { target: dotsShift; property: "x"; to: -9; duration: 70 }
                        NumberAnimation { target: dotsShift; property: "x"; to: 0; duration: 60 }
                    }
                }

                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    visible: text.length > 0
                    text: Lock.overlayError
                    color: win.danger
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }

                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: "输入 " + Lock.pinLength + " 位 PIN 自动解锁"
                    color: win.inkVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }

                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 10

                    Rectangle {
                        width: forgotText.implicitWidth + 32
                        height: 40
                        radius: Expressive.shapeFull
                        color: forgotMouse.containsMouse ? "#22FFFFFF" : "transparent"
                        border.width: 1
                        border.color: "#4DFFFFFF"

                        Text {
                            id: forgotText
                            anchors.centerIn: parent
                            text: "忘记 PIN"
                            color: win.ink
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                        }

                        MouseArea {
                            id: forgotMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: Lock.forgotPin()
                        }
                    }

                    Rectangle {
                        width: exitText.implicitWidth + 32
                        height: 40
                        radius: Expressive.shapeFull
                        color: exitMouse.containsMouse ? "#22FFFFFF" : "transparent"
                        border.width: 1
                        border.color: "#4DFFFFFF"

                        Text {
                            id: exitText
                            anchors.centerIn: parent
                            text: "退出程序"
                            color: win.ink
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                        }

                        MouseArea {
                            id: exitMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: Lock.exitLockedApp()
                        }
                    }
                }
            }

            // ---------------- Security question stage ----------------
            Column {
                visible: Lock.overlayStage === "question"
                width: parent.width
                spacing: 12

                Text {
                    text: "重置 PIN"
                    color: win.ink
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.subtitle.size
                    font.weight: 500
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: Lock.overlayQuestion
                    color: win.inkVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.body.size
                }
                InputField {
                    id: answerField
                    width: parent.width
                    placeholderText: "密保答案"
                    maxLength: 64
                    onVisibleChanged: if (visible) Qt.callLater(forceFocus)
                    onAccepted: Lock.submitAnswer(text)
                    Component.onCompleted: Qt.callLater(forceFocus)
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    visible: text.length > 0
                    text: Lock.overlayError
                    color: win.danger
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }
                Row {
                    spacing: 10
                    Rectangle {
                        width: 88; height: 40; radius: Expressive.shapeFull
                        color: cancelMouse1.containsMouse ? "#22FFFFFF" : "transparent"
                        border.width: 1; border.color: "#4DFFFFFF"
                        Text { anchors.centerIn: parent; text: "取消"; color: win.ink; font.family: Expressive.fontFamily; font.pixelSize: 14 }
                        MouseArea { id: cancelMouse1; anchors.fill: parent; hoverEnabled: true; onClicked: Lock.cancelReset() }
                    }
                    Rectangle {
                        width: 112; height: 40; radius: Expressive.shapeFull
                        color: accent
                        Text { anchors.centerIn: parent; text: "下一步"; color: win.accentInk; font.family: Expressive.fontFamily; font.pixelSize: 14; font.weight: 500 }
                        MouseArea { anchors.fill: parent; onClicked: Lock.submitAnswer(answerField.text) }
                    }
                    Rectangle {
                        visible: Lock.overlayHasRecovery
                        width: 112; height: 40; radius: Expressive.shapeFull
                        color: recMouse.containsMouse ? "#22FFFFFF" : "transparent"
                        border.width: 1; border.color: "#4DFFFFFF"
                        Text { anchors.centerIn: parent; text: "改用恢复码"; color: win.ink; font.family: Expressive.fontFamily; font.pixelSize: 14 }
                        MouseArea { id: recMouse; anchors.fill: parent; hoverEnabled: true; onClicked: Lock.recoveryRequest() }
                    }
                }
            }

            // ---------------- Recovery code stage ----------------
            Column {
                visible: Lock.overlayStage === "recovery"
                width: parent.width
                spacing: 12

                Text {
                    text: "使用恢复码"
                    color: win.ink
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.subtitle.size
                    font.weight: 500
                }
                InputField {
                    id: recoveryField
                    width: parent.width
                    placeholderText: "8 位恢复码"
                    maxLength: 24
                    onVisibleChanged: if (visible) Qt.callLater(forceFocus)
                    onAccepted: Lock.submitRecovery(text)
                    Component.onCompleted: Qt.callLater(forceFocus)
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    visible: text.length > 0
                    text: Lock.overlayError
                    color: win.danger
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }
                Row {
                    spacing: 10
                    Rectangle {
                        width: 88; height: 40; radius: Expressive.shapeFull
                        color: cancelMouse2.containsMouse ? "#22FFFFFF" : "transparent"
                        border.width: 1; border.color: "#4DFFFFFF"
                        Text { anchors.centerIn: parent; text: "取消"; color: win.ink; font.family: Expressive.fontFamily; font.pixelSize: 14 }
                        MouseArea { id: cancelMouse2; anchors.fill: parent; hoverEnabled: true; onClicked: Lock.cancelReset() }
                    }
                    Rectangle {
                        width: 96; height: 40; radius: Expressive.shapeFull
                        color: accent
                        Text { anchors.centerIn: parent; text: "验证"; color: win.accentInk; font.family: Expressive.fontFamily; font.pixelSize: 14; font.weight: 500 }
                        MouseArea { anchors.fill: parent; onClicked: Lock.submitRecovery(recoveryField.text) }
                    }
                }
            }

            // ---------------- New PIN stage ----------------
            Column {
                visible: Lock.overlayStage === "newpin"
                width: parent.width
                spacing: 12

                Text {
                    text: "设置新 PIN"
                    color: win.ink
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.subtitle.size
                    font.weight: 500
                }
                InputField {
                    id: newPinField
                    width: parent.width
                    placeholderText: "新 PIN（6 位数字或英文字母）"
                    echoMode: TextInput.Password
                    maxLength: 6
                    onVisibleChanged: if (visible) Qt.callLater(forceFocus)
                    Component.onCompleted: Qt.callLater(forceFocus)
                    onAccepted: newPinConfirmField.forceFocus()
                    onTabPressed: newPinConfirmField.forceFocus()
                }
                InputField {
                    id: newPinConfirmField
                    width: parent.width
                    placeholderText: "再输一次"
                    echoMode: TextInput.Password
                    maxLength: 6
                    onAccepted: Lock.submitNewPin(newPinField.text, text)
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    visible: text.length > 0
                    text: Lock.overlayError
                    color: win.danger
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }
                Row {
                    spacing: 10
                    Rectangle {
                        width: 88; height: 40; radius: Expressive.shapeFull
                        color: cancelMouse3.containsMouse ? "#22FFFFFF" : "transparent"
                        border.width: 1; border.color: "#4DFFFFFF"
                        Text { anchors.centerIn: parent; text: "取消"; color: win.ink; font.family: Expressive.fontFamily; font.pixelSize: 14 }
                        MouseArea { id: cancelMouse3; anchors.fill: parent; hoverEnabled: true; onClicked: Lock.cancelReset() }
                    }
                    Rectangle {
                        width: 132; height: 40; radius: Expressive.shapeFull
                        color: accent
                        Text { anchors.centerIn: parent; text: "保存并解锁"; color: win.accentInk; font.family: Expressive.fontFamily; font.pixelSize: 14; font.weight: 500 }
                        MouseArea { anchors.fill: parent; onClicked: Lock.submitNewPin(newPinField.text, newPinConfirmField.text) }
                    }
                }
            }

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: "只遮挡屏幕，不会停止程序运行"
                color: win.inkVariant
                opacity: 0.6
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }
        }
    }

    Connections {
        target: Lock
        function onOverlayChanged() {
            if (Lock.shakeTick !== win.seenShake) {
                win.seenShake = Lock.shakeTick
                shakeAnim.restart()
            }
        }
        function onOverlayVisibleChanged() {
            if (!Lock.overlayVisible) {
                answerField.clear()
                recoveryField.clear()
                newPinField.clear()
                newPinConfirmField.clear()
            }
        }
    }
}
