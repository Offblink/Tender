import QtQuick
import QtQuick.Window
import Tender

// Idle lock screen: a full virtual-desktop topmost window shown after the idle
// threshold (or tray "锁定屏幕" / --lock-screen-preview). Visuals are distinct
// from the compact #141218 app-lock card: blurred desktop snapshot + scrim,
// big clock/date on the primary screen. It opens on a quiet cover page
// (clock + avatar + name, no card / PIN dots / icons) and only reveals the
// unlock panel (avatar + glass card with PIN / face / fingerprint) after the
// user clicks, swipes up, scrolls (any wheel direction) or presses any key.
// Revealing starts every usable biometric factor at once (like the app-lock
// overlay); Esc or swiping down goes back to the cover page. PIN input is
// captured natively by LockService::eventFilter while in the "pin" stage,
// exactly like the app lock overlay.
Window {
    id: win
    objectName: "lockScreenWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "#00000000"
    visibility: Window.Hidden
    title: "Tender 锁屏"

    readonly property color ink: "#F5F2FA"
    readonly property color inkVariant: "#D6D0DC"
    readonly property color accent: "#D0BCFF"
    readonly property color accentInk: "#381E72"
    readonly property color danger: "#FFB4AB"
    readonly property color cardBg: "#401F1D26"
    readonly property color cardBorder: "#33FFFFFF"
    readonly property int edge: 72

    property string clockText: Qt.formatTime(new Date(), "HH:mm")
    property string dateText: ""
    property int seenShake: 0
    property string seenFaceState: ""
    property string seenFingerprintState: ""
    // The idle lock opens on a quiet cover page (clock + avatar, no card / PIN
    // dots / icons). Click, swipe up, wheel (any direction) or any key
    // (Space, Enter, arrows, digits, ...) reveals the unlock panel and starts
    // recognition; Esc / swipe down collapses back to the cover.
    readonly property bool revealed: Lock.lockScreenRevealed || Lock.overlayStage !== "pin"

    function refreshClock() {
        var now = new Date()
        clockText = Qt.formatTime(now, "HH:mm")
        var weekdays = ["星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"]
        dateText = now.getFullYear() + "年" + (now.getMonth() + 1) + "月" + now.getDate() + "日 "
            + weekdays[now.getDay()]
    }

    onVisibleChanged: {
        if (visible) {
            refreshClock()
            seenShake = Lock.shakeTick
            seenFaceState = Lock.faceState
            seenFingerprintState = Lock.fingerprintState
        } else {
            answerField.clear()
            recoveryField.clear()
            newPinField.clear()
            newPinConfirmField.clear()
            bioIndicator.pinned = false
            bioIndicator.pinnedMode = ""
            bioPinTimer.stop()
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: win.visible
        onTriggered: win.refreshClock()
    }

    // ---------------- Backdrop (never pure black) ----------------
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#3F3858" }
            GradientStop { position: 0.55; color: "#2A2640" }
            GradientStop { position: 1.0; color: "#4A4168" }
        }
    }

    Image {
        id: bgImage
        anchors.fill: parent
        source: (Lock.idleLockVisible && Lock.lockScreenBackgroundToken > 0)
            ? ("image://lockbackground/bg?" + Lock.lockScreenBackgroundToken)
            : ""
        fillMode: Image.PreserveAspectCrop
        smooth: true
        asynchronous: false
        // Ask for a tiny bitmap and let bilinear upscaling soften it: a cheap
        // blur that needs no effects module.
        sourceSize.width: Math.max(1, Math.round(width / 16))
        sourceSize.height: Math.max(1, Math.round(height / 16))
        visible: status === Image.Ready
        opacity: 0.86
    }

    // Violet tint over the snapshot: keeps the backdrop visibly non-black even
    // when the captured screen was mostly dark (e.g. a dark terminal).
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#66463E66" }
            GradientStop { position: 0.5; color: "#333B3450" }
            GradientStop { position: 1.0; color: "#774A4166" }
        }
    }

    // Vignette / scrim so the clock and glass card stay legible.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#99141218" }
            GradientStop { position: 0.42; color: "#33141218" }
            GradientStop { position: 0.72; color: "#4D141218" }
            GradientStop { position: 1.0; color: "#B3141218" }
        }
    }

    // A soft accent glow behind the card area keeps the composite off-black.
    Rectangle {
        x: card.x - 160
        y: card.y - 120
        width: card.width + 320
        height: card.height + 240
        radius: width / 2
        color: "#1FD0BCFF"
        opacity: 0.55
    }

    MouseArea {
        id: coverArea
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        hoverEnabled: true
        cursorShape: win.revealed ? Qt.ArrowCursor : Qt.PointingHandCursor
        property real pressY: 0
        property bool swiped: false
        onPressed: function(mouse) {
            pressY = mouse.y
            swiped = false
            if (Lock.overlayStage === "pin")
                Lock.reassertOverlayFocus()
        }
        onReleased: function(mouse) {
            // Swipe up on the cover reveals the unlock panel (mouse drag or
            // touch); swiping down on the revealed panel is the reverse action
            // and goes back to the quiet cover page. MouseArea still emits
            // clicked after a drag, so remember the swipe and let onClicked
            // ignore the release (otherwise a swipe-down collapse would be
            // immediately undone by onClicked revealing the panel again).
            var dy = mouse.y - pressY
            if (Math.abs(dy) > 48) {
                swiped = true
                if (!win.revealed && dy < 0)
                    Lock.revealLockScreen()
                else if (win.revealed && dy > 0)
                    Lock.collapseLockScreen()
            }
        }
        onClicked: {
            if (swiped)
                return
            if (!win.revealed)
                Lock.revealLockScreen()
        }
        onWheel: function(wheel) {
            // Any wheel direction on the cover brings up the unlock panel.
            if (!win.revealed && (wheel.angleDelta.x !== 0 || wheel.angleDelta.y !== 0))
                Lock.revealLockScreen()
        }
    }

    // ---------------- Clock / date (primary screen, top-left) ----------------
    Column {
        x: Lock.lockScreenOriginX + win.edge
        y: Lock.lockScreenOriginY + 56
        spacing: 4

        Text {
            text: win.clockText
            color: win.ink
            style: Text.Raised
            styleColor: "#66000000"
            font.family: Expressive.fontFamily
            font.pixelSize: 112
            font.weight: 200
        }
        Text {
            text: win.dateText
            color: win.inkVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 26
            font.weight: 400
        }
    }

    // ---------------- Quiet cover ----------------
    // Shown until the user asks to unlock (click / swipe up / wheel up / any
    // key): a calm page with clock, avatar and name, no card, PIN or icons.
    Item {
        id: coverLayer
        x: Lock.lockScreenOriginX
        y: Lock.lockScreenOriginY
        width: Lock.lockScreenPrimaryWidth
        height: Lock.lockScreenPrimaryHeight
        opacity: win.revealed ? 0 : 1
        visible: opacity > 0
        enabled: !win.revealed

        Behavior on opacity {
            enabled: !App.reducedMotion
            NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
        }

        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.round(parent.height * 0.52)
            width: 360
            spacing: 0

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 104
                height: 104
                radius: 52
                color: "#33D0BCFF"
                border.width: 1
                border.color: "#66FFFFFF"

                Text {
                    anchors.centerIn: parent
                    text: Lock.lockScreenUserInitial
                    color: win.ink
                    font.family: Expressive.fontFamily
                    font.pixelSize: 40
                    font.weight: 600
                }
            }
            Item { width: 1; height: 22 }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Lock.lockScreenUserName
                color: win.ink
                style: Text.Raised
                styleColor: "#66000000"
                font.family: Expressive.fontFamily
                font.pixelSize: 34
                font.weight: 300
            }
            Item { width: 1; height: 8 }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "已锁定"
                color: win.inkVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 15
            }
        }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 96
            text: "点击、上滑或按任意键解锁"
            color: win.inkVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 16
            opacity: 0.86
        }
    }

    // ---------------- Glass card ----------------
    Item {
        id: contentRoot
        anchors.fill: parent
        enabled: win.revealed
        visible: opacity > 0
        opacity: win.revealed ? 1 : 0
        transform: Translate {
            id: contentShift
            y: (win.revealed || App.reducedMotion) ? 0 : 16
            Behavior on y {
                enabled: !App.reducedMotion
                NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
            }
        }
        Behavior on opacity {
            enabled: !App.reducedMotion
            NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
        }

        Rectangle {
            id: card
            width: 440
            height: cardCol.implicitHeight + 56
            x: Lock.lockScreenOriginX + Math.round((Lock.lockScreenPrimaryWidth - width) / 2)
            y: Lock.lockScreenOriginY + Math.round(Lock.lockScreenPrimaryHeight * 0.62 - height / 2)
            radius: Expressive.shapeXl
            color: win.cardBg
            border.width: 1
            border.color: win.cardBorder

            Column {
                id: cardCol
                x: 32
                y: 28
                width: parent.width - 64
                spacing: 16

                // User row: avatar initial + display name
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 14

                    Rectangle {
                        width: 56
                        height: 56
                        radius: 28
                        color: "#33D0BCFF"
                        border.width: 1
                        border.color: "#66FFFFFF"

                        Text {
                            anchors.centerIn: parent
                            text: Lock.lockScreenUserInitial
                            color: win.ink
                            font.family: Expressive.fontFamily
                            font.pixelSize: 24
                            font.weight: 600
                        }
                    }

                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        Text {
                            text: Lock.lockScreenUserName
                            color: win.ink
                            font.family: Expressive.fontFamily
                            font.pixelSize: 20
                            font.weight: 500
                        }
                        Text {
                            text: "已锁定"
                            color: win.inkVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                        }
                    }
                }

                // Unified biometric loader: one loading ring, face/fingerprint
                // glyph distinguishes the current method. The idle lock never
                // auto-starts recognition; a click or Space starts every usable factor.
                Item {
                    id: bioIndicator
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 52
                    height: 52
                    visible: Lock.lockScreenFaceUsable || Lock.lockScreenFingerprintUsable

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
                        return mode === "face" ? Lock.lockScreenFaceUsable
                                               : Lock.lockScreenFingerprintUsable
                    }
                    function resolveMode() {
                        var faceUsable = Lock.lockScreenFaceUsable
                        var fpUsable = Lock.lockScreenFingerprintUsable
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
                        width: 46
                        height: 46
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
                            // Unlike the app-lock overlay, idle lock recognition
                            // starts only here (click) or on Space in LockService.
                            Lock.beginLockScreenVerify()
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

                // ---------------- PIN stage ----------------
                Column {
                    visible: Lock.overlayStage === "pin"
                    width: parent.width
                    spacing: 14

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
                                    color: index < Lock.pinFilled ? win.accent : "#99FFFFFF"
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
                        text: (Lock.lockScreenFaceUsable || Lock.lockScreenFingerprintUsable)
                            ? ("输入 " + Lock.pinLength + " 位 PIN 解锁，或按空格键 / 点击上方图标开始人脸 / 指纹识别 · Esc 返回封面")
                            : ("输入 " + Lock.pinLength + " 位 PIN 解锁 · Esc 返回封面")
                        color: win.inkVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: forgotText.implicitWidth + 36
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
    }

    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 36
        text: "Tender 锁屏只遮挡屏幕，不是 Windows 安全锁屏 · 按 Ctrl+Alt+Del 可打开系统安全界面"
        color: "#66FFFFFF"
        font.family: Expressive.fontFamily
        font.pixelSize: 13
    }

    Connections {
        target: Lock
        function onOverlayChanged() {
            if (Lock.shakeTick !== win.seenShake) {
                win.seenShake = Lock.shakeTick
                if (!App.reducedMotion)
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
            if (failed && Lock.lockScreenFaceUsable) {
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
            if (failed && Lock.lockScreenFingerprintUsable) {
                bioIndicator.lastFailureMode = "fingerprint"
                if (!App.reducedMotion)
                    bioShakeAnim.restart()
            }
        }
    }
}
