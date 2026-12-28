import QtQuick
import QtQuick.Window
import Tender

// Idle lock screen: a full virtual-desktop topmost window shown after the idle
// threshold (or tray "锁定屏幕" / --lock-screen-preview). Visuals are distinct
// from the compact #141218 app-lock card: bundled pastel glass artwork (sharp
// on the cover, progressively blurred while swiping up, fully blurred behind
// the unlock panel) + big clock/date on the primary screen. It opens on a
// quiet cover page (clock + avatar + name, no card / PIN dots / icons) and
// only reveals the unlock panel (avatar + glass card with PIN / face /
// fingerprint) after the user clicks, swipes up, scrolls (any wheel direction)
// or presses any key. Revealing starts every usable biometric factor at once
// (like the app-lock overlay); Esc or swiping down goes back to the cover
// page. PIN input is captured natively by LockService::eventFilter while in
// the "pin" stage, exactly like the app lock overlay.
Window {
    id: win
    objectName: "lockScreenWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "#00000000"
    visibility: Window.Hidden
    title: "Tender 锁屏"

    // Card (dark glass) palette — stays white-on-dark for legibility.
    readonly property color ink: "#F5F2FA"
    readonly property color inkVariant: "#D6D0DC"
    // Cover / clock palette — the fixed artwork is light, so text outside the
    // card is dark ink instead of white.
    readonly property color coverInk: "#1B1A22"
    readonly property color coverInkVariant: "#3B3747"
    readonly property color accent: "#D0BCFF"
    readonly property color accentInk: "#381E72"
    readonly property color danger: "#FFB4AB"
    readonly property color cardBg: "#D91F1D26"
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

    // Backdrop blur follows the swipe: 0 = sharp cover, 1 = blurred unlock
    // panel. A drag drives it directly; clicks / keys / wheel / Esc animate
    // through the Behavior below.
    readonly property int blurLevelCount: 4
    property bool dragging: false
    property real dragProgress: 0
    property real revealProgress: Math.max(0, Math.min(1, dragging ? dragProgress : (revealed ? 1 : 0)))
    readonly property real blurPosition: revealProgress * (blurLevelCount - 1)
    Behavior on revealProgress {
        enabled: !dragging && !App.reducedMotion
        NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
    }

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
            dragging = false
            dragProgress = 0
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: win.visible
        onTriggered: win.refreshClock()
    }

    // ---------------- Backdrop: fixed artwork + progressive blur ----------------
    // Bundled pastel glass artwork served by LockBackgroundProvider at four
    // blur levels (0 = sharp). The cover stays sharp; adjacent levels
    // crossfade with revealProgress so swiping up blurs the backdrop smoothly
    // using two textures per frame (no shader / effects module). The flat
    // gradient underneath keeps the screen non-black if the image is missing.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#B7DCE5" }
            GradientStop { position: 0.55; color: "#A7A3E0" }
            GradientStop { position: 1.0; color: "#8F86D9" }
        }
    }

    Item {
        id: bgStack
        anchors.fill: parent

        Repeater {
            model: win.blurLevelCount
            delegate: Image {
                anchors.fill: parent
                source: Lock.idleLockVisible ? ("image://lockbackground/" + index) : ""
                fillMode: Image.PreserveAspectCrop
                smooth: true
                asynchronous: true
                cache: true
                mipmap: false
                visible: opacity > 0
                opacity: {
                    var t = win.blurPosition
                    var lo = Math.floor(t)
                    if (index === lo)
                        return 1
                    if (index === lo + 1)
                        return t - lo
                    return 0
                }
            }
        }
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
            // A press takes over revealProgress so the backdrop blurs with
            // the finger; a plain click releases without moving it and
            // reveals through the Behavior in onClicked.
            win.dragging = true
            win.dragProgress = win.revealed ? 1 : 0
            if (Lock.overlayStage === "pin")
                Lock.reassertOverlayFocus()
        }
        onPositionChanged: function(mouse) {
            if (!pressed)
                return
            var dy = mouse.y - pressY
            // Swipe up 140px on the cover ramps the blur 0 -> 1; swiping down
            // on the revealed panel ramps it 1 -> 0.
            win.dragProgress = win.revealed
                ? Math.max(0, Math.min(1, 1 - dy / 140))
                : Math.max(0, Math.min(1, -dy / 140))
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
            // Hand back to the revealProgress binding: past-threshold swipes
            // animate on to 1/0, short or wrong-way drags spring back.
            win.dragging = false
            win.dragProgress = 0
        }
        onCanceled: {
            win.dragging = false
            win.dragProgress = 0
        }
        onClicked: {
            if (swiped)
                return
            if (!win.revealed)
                Lock.revealLockScreen()
        }
        onWheel: function(wheel) {
            // Wheel direction mirrors the swipe direction: scrolling up
            // reveals (like swiping up), scrolling down goes back to the
            // cover (like swiping down). The opposite direction in each state
            // is a no-op; horizontal / neutral wheel motion does nothing.
            if (wheel.angleDelta.y > 0 && !win.revealed)
                Lock.revealLockScreen()
            else if (wheel.angleDelta.y < 0 && win.revealed)
                Lock.collapseLockScreen()
        }
    }

    // ---------------- Clock / date (primary screen, top-left) ----------------
    Column {
        x: Lock.lockScreenOriginX + win.edge
        y: Lock.lockScreenOriginY + 56
        spacing: 4

        Text {
            text: win.clockText
            color: win.coverInk
            font.family: Expressive.fontFamily
            font.pixelSize: 112
            font.weight: 200
        }
        Text {
            text: win.dateText
            color: win.coverInkVariant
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
                color: "#59FFFFFF"
                border.width: 1
                border.color: "#99FFFFFF"

                Text {
                    anchors.centerIn: parent
                    text: Lock.lockScreenUserInitial
                    color: win.coverInk
                    font.family: Expressive.fontFamily
                    font.pixelSize: 40
                    font.weight: 600
                }
            }
            Item { width: 1; height: 22 }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Lock.lockScreenUserName
                color: win.coverInk
                font.family: Expressive.fontFamily
                font.pixelSize: 34
                font.weight: 300
            }
            Item { width: 1; height: 8 }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "已锁定"
                color: win.coverInkVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 15
            }
        }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 96
            text: "点击、上滑或按任意键解锁"
            color: win.coverInkVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 16
            opacity: 0.8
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
        color: "#991B1A22"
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
