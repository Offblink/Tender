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
    property string seenFaceState: ""
    property string seenFingerprintState: ""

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

            // Unified biometric loader: one loading ring, face/fingerprint glyph
            // distinguishes the current method. Both recognitions still run.
            Item {
                id: bioIndicator
                anchors.horizontalCenter: parent.horizontalCenter
                width: 48
                height: 48
                visible: Lock.overlayFaceUsable || Lock.overlayFingerprintUsable

                property string pinnedMode: ""
                property bool pinned: false
                property string lastFailureMode: "face"
                property string lastActivityMode: "face"

                readonly property bool faceScanning: Lock.faceState === "starting"
                    || Lock.faceState === "scanning"
                readonly property bool faceFailed: Lock.faceState === "mismatch"
                    || Lock.faceState === "timeout" || Lock.faceState === "error"
                readonly property bool faceMatched: Lock.faceState === "matched"
                readonly property bool fpScanning: Lock.fingerprintState === "starting"
                    || Lock.fingerprintState === "scanning"
                readonly property bool fpFailed: Lock.fingerprintState === "mismatch"
                    || Lock.fingerprintState === "error"
                    || Lock.fingerprintState === "unavailable"
                readonly property bool fpMatched: Lock.fingerprintState === "matched"

                function modeUsable(mode) {
                    return mode === "face" ? Lock.overlayFaceUsable : Lock.overlayFingerprintUsable
                }
                function resolveMode() {
                    var faceUsable = Lock.overlayFaceUsable
                    var fpUsable = Lock.overlayFingerprintUsable
                    if (!faceUsable && !fpUsable)
                        return ""
                    if (!faceUsable)
                        return "fingerprint"
                    if (!fpUsable)
                        return "face"
                    if (faceMatched)
                        return "face"
                    if (fpMatched)
                        return "fingerprint"
                    if (pinned && modeUsable(pinnedMode))
                        return pinnedMode
                    if (faceFailed && !fpFailed && !faceScanning)
                        return "face"
                    if (fpFailed && !faceFailed && !fpScanning)
                        return "fingerprint"
                    if (faceFailed && fpFailed)
                        return lastFailureMode
                    if (faceScanning && !fpScanning)
                        return "face"
                    if (fpScanning && !faceScanning)
                        return "fingerprint"
                    if (faceScanning && fpScanning)
                        return "face"
                    return lastActivityMode === "fingerprint" ? "fingerprint" : "face"
                }

                readonly property string mode: resolveMode()
                readonly property bool matched: mode === "face" ? faceMatched
                    : (mode === "fingerprint" ? fpMatched : false)
                readonly property bool scanning: mode === "face" ? faceScanning
                    : (mode === "fingerprint" ? fpScanning : false)
                readonly property bool failed: mode === "face" ? faceFailed
                    : (mode === "fingerprint" ? fpFailed : false)
                readonly property string glyphKind: matched ? "check"
                    : (mode === "fingerprint" ? "fingerprint" : "face")

                transform: Translate { id: bioShakeShift }

                TenderGlyph {
                    anchors.centerIn: parent
                    width: 42
                    height: 42
                    kind: bioIndicator.glyphKind
                    color: bioIndicator.matched ? win.accent
                        : (bioIndicator.failed ? win.inkVariant : win.accent)
                    accentColor: win.accent
                    active: bioIndicator.scanning && !bioIndicator.matched
                    hovered: bioIndicator.scanning && !bioIndicator.matched
                }

                MouseArea {
                    anchors.fill: parent
                    enabled: !bioIndicator.matched
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        Lock.reassertOverlayFocus()
                        var m = bioIndicator.mode
                        if (m.length === 0)
                            return
                        bioIndicator.pinnedMode = m
                        bioIndicator.pinned = true
                        bioPinTimer.restart()
                        if (m === "face")
                            Lock.retryFaceVerify()
                        else
                            Lock.retryFingerprintVerify()
                    }
                }

                Timer {
                    id: bioPinTimer
                    interval: 3000
                    repeat: false
                    onTriggered: {
                        bioIndicator.pinned = false
                        bioIndicator.pinnedMode = ""
                    }
                }

                SequentialAnimation {
                    id: bioShakeAnim
                    NumberAnimation { target: bioShakeShift; property: "x"; to: 9; duration: 55 }
                    NumberAnimation { target: bioShakeShift; property: "x"; to: -9; duration: 90 }
                    NumberAnimation { target: bioShakeShift; property: "x"; to: 7; duration: 70 }
                    NumberAnimation { target: bioShakeShift; property: "x"; to: -7; duration: 70 }
                    NumberAnimation { target: bioShakeShift; property: "x"; to: 0; duration: 60 }
                }
            }

            Text {
                visible: !Lock.overlayFaceUsable && !Lock.overlayFingerprintUsable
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
                    text: (Lock.overlayFaceUsable || Lock.overlayFingerprintUsable)
                        ? ("输入 " + Lock.pinLength + " 位 PIN，或使用人脸 / 指纹解锁")
                        : ("输入 " + Lock.pinLength + " 位 PIN 自动解锁")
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
        function onFaceChanged() {
            var st = Lock.faceState
            if (st === win.seenFaceState)
                return
            win.seenFaceState = st
            var failed = st === "mismatch" || st === "timeout" || st === "error"
            if (st === "starting" || st === "scanning" || st === "matched" || failed)
                bioIndicator.lastActivityMode = "face"
            if (failed && Lock.overlayFaceUsable) {
                bioIndicator.lastFailureMode = "face"
                if (!App.reducedMotion)
                    bioShakeAnim.restart()
            }
        }
        function onFingerprintChanged() {
            var st = Lock.fingerprintState
            if (st === win.seenFingerprintState)
                return
            win.seenFingerprintState = st
            var failed = st === "mismatch" || st === "error" || st === "unavailable"
            if (st === "starting" || st === "scanning" || st === "matched" || failed)
                bioIndicator.lastActivityMode = "fingerprint"
            if (failed && Lock.overlayFingerprintUsable) {
                bioIndicator.lastFailureMode = "fingerprint"
                if (!App.reducedMotion)
                    bioShakeAnim.restart()
            }
        }
        function onOverlayVisibleChanged() {
            if (!Lock.overlayVisible) {
                answerField.clear()
                recoveryField.clear()
                newPinField.clear()
                newPinConfirmField.clear()
                win.seenFaceState = Lock.faceState
                win.seenFingerprintState = Lock.fingerprintState
                bioIndicator.pinned = false
                bioIndicator.pinnedMode = ""
                bioPinTimer.stop()
            }
        }
    }
}
