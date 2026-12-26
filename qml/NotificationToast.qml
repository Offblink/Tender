import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "notificationToastWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    visibility: Window.Hidden
    x: -10000
    y: -10000
    width: 392
    height: 172

    readonly property var items: App.notifications ? App.notifications.slice(0, 4) : []
    readonly property int appIconSize: 56

    ListModel { id: toastModel }

    function keyOf(r) {
        if (!r)
            return ""
        if (r.kind === "routine")
            return "routine:" + (r.routineId || "")
        if (r.kind === "transfer")
            return "transfer:" + (r.transferState || "")
        if (r.kind === "capture")
            return r.captureKey || ("capture:" + (r.body || ""))
        if (r.kind === "battery")
            return r.key || ("battery:" + (r.id !== undefined ? r.id : ""))
        return "sys:" + (r.id !== undefined ? r.id : "")
    }

    function syncItems() {
        var target = win.items
        var targetKeys = {}
        for (var i = 0; i < target.length; ++i)
            targetKeys[keyOf(target[i])] = true

        // Drop stale cards while keeping the arrival order of the survivors.
        for (var j = toastModel.count - 1; j >= 0; --j) {
            var existingKey = toastModel.get(j).key
            if (!targetKeys[existingKey])
                toastModel.remove(j)
        }

        // Update existing cards in place; append brand-new cards at the bottom
        // so the stack fills bottom-up (newest at the bottom).
        for (var t = 0; t < target.length; ++t) {
            var src = target[t]
            var row = {
                key: keyOf(src),
                kind: src.kind || "",
                transferState: src.transferState || "",
                notifId: src.id !== undefined ? src.id : 0,
                routineId: src.routineId || "",
                appId: src.appId || "",
                appName: src.appName || "",
                title: src.title || "",
                body: src.body || "",
                timeText: src.timeText || "",
                iconKey: src.iconKey || "",
                repeat: src.repeat || "",
                captureKey: src.captureKey || "",
                captureFolder: src.captureFolder || "",
                captureFileName: src.captureFileName || "",
                captureError: src.captureError === true,
                batteryPercent: src.batteryPercent !== undefined ? Number(src.batteryPercent) : 0,
                batteryThreshold: src.batteryThreshold !== undefined ? Number(src.batteryThreshold) : 0
            }
            var found = -1
            for (var m = 0; m < toastModel.count; ++m) {
                if (toastModel.get(m).key === row.key) {
                    found = m
                    break
                }
            }
            if (found < 0) {
                toastModel.append(row)
                continue
            }
            var current = toastModel.get(found)
            for (var prop in row) {
                if (current[prop] !== row[prop])
                    toastModel.setProperty(found, prop, row[prop])
            }
        }
    }

    function fadeOutCapture() {
        for (var i = 0; i < toastList.count; ++i) {
            var item = toastList.itemAtIndex(i)
            if (item && item.isCapture) {
                item.fadeOut(function() { App.dismissCaptureToast() })
                return
            }
        }
        App.dismissCaptureToast()
    }

    Component.onCompleted: syncItems()

    Connections {
        target: App
        function onNotificationsChanged() {
            win.syncItems()
        }
        function onCaptureToastDismissRequested() {
            win.fadeOutCapture()
        }
    }

    Item {
        id: root
        anchors.fill: parent

        ListView {
            id: toastList
            x: 12
            y: 12
            width: parent.width - 24
            height: parent.height - 24
            clip: false
            interactive: false
            model: toastModel
            spacing: 10
            boundsBehavior: Flickable.StopAtBounds

            displaced: Transition {
                NumberAnimation {
                    property: "y"
                    duration: App.reducedMotion ? 1 : 180
                    easing.type: Easing.OutBack
                    easing.overshoot: 1.04
                }
            }

            delegate: Rectangle {
                id: card
                readonly property bool isRoutine: kind === "routine"
                readonly property bool isTransfer: kind === "transfer"
                readonly property bool isCapture: kind === "capture"
                readonly property bool isBattery: kind === "battery"
                readonly property real batteryLevel: batteryPercent !== undefined ? Number(batteryPercent) : 0
                readonly property bool transferRunning: isTransfer && transferState === "running"
                property int snoozeMinutes: 10
                property bool dismissing: false
                property var afterFade: null

                property bool appearStarted: false

                function startAppear() {
                    if (card.appearStarted || card.dismissing)
                        return
                    card.appearStarted = true
                    appearAnim.start()
                }

                function fadeOut(action) {
                    if (card.dismissing)
                        return
                    card.dismissing = true
                    autoHideTimer.stop()
                    appearAnim.stop()
                    card.appearStarted = true
                    card.opacity = 1
                    card.afterFade = action
                    fadeOutAnim.restart()
                }

                width: toastList.width
                height: 148
                radius: Expressive.shapeLgInc
                color: Expressive.glassRegularBg
                border.width: 1
                border.color: card.isCapture && captureError
                    ? Expressive.withAlpha(Expressive.error, 0.75)
                    : (cardMouse.containsMouse
                       ? Expressive.withAlpha(App.accentColor, 0.75)
                       : Expressive.glassBorder)

                opacity: 0
                // Mapping a newly shown window can take longer than the 180ms
                // appear animation. Starting on component completion made the
                // card show up already (nearly) opaque; wait for the window's
                // first presented frame instead.
                Component.onCompleted: {
                    if (win.visible)
                        Qt.callLater(card.startAppear)
                }
                Connections {
                    target: win
                    function onFrameSwapped() {
                        if (!card.appearStarted && win.visible)
                            card.startAppear()
                    }
                }
                NumberAnimation {
                    id: appearAnim
                    target: card
                    property: "opacity"
                    from: 0
                    to: 1
                    duration: App.reducedMotion ? 1 : 180
                    easing.type: Easing.OutCubic
                }
                NumberAnimation {
                    id: fadeOutAnim
                    target: card
                    property: "opacity"
                    from: 1
                    to: 0
                    duration: App.reducedMotion ? 1 : 220
                    easing.type: Easing.OutCubic
                    onFinished: {
                        const action = card.afterFade
                        card.afterFade = null
                        if (action)
                            action()
                    }
                }

                // System and transfer cards auto-hide after 5s. Reminder cards
                // stay until the user picks 延后 / 下次别叫我 / Get It.
                // Hiding a transfer toast never removes its pinned notice.
                // Capture cards are timed by CaptureService (2.5s / 4.5s error),
                // which asks fadeOutCapture() to fade the card out first.
                Timer {
                    id: autoHideTimer
                    interval: card.isBattery ? 8000 : 5000
                    running: !card.isRoutine && !card.isCapture
                    onTriggered: card.fadeOut(function() {
                        if (card.isTransfer)
                            App.hideTransferToast()
                        else
                            App.hideNotification(notifId)
                    })
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    anchors.topMargin: 1
                    height: 1
                    color: Expressive.glassHairline
                    opacity: 0.5
                }

                MouseArea {
                    id: cardMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: card.isRoutine ? Qt.ArrowCursor : Qt.PointingHandCursor
                    onClicked: {
                        if (card.isRoutine || card.dismissing)
                            return
                        if (card.isBattery)
                            card.fadeOut(function() {
                                App.dismissNotification(notifId)
                                App.openSystemSettings("batterysaver")
                            })
                        else if (card.isCapture)
                            card.fadeOut(function() { App.activateCaptureNotification() })
                        else if (card.isTransfer)
                            App.openTransferFromNotification()
                        else
                            App.activateNotification(notifId)
                    }
                }

                Rectangle {
                    id: appIconSlot
                    x: 16
                    y: 16
                    width: win.appIconSize
                    height: win.appIconSize
                    radius: Expressive.shapeLg
                    color: Expressive.withAlpha(Expressive.content, 0.08)

                    FileGlyph {
                        anchors.fill: parent
                        anchors.margins: 10
                        visible: card.isTransfer || card.isCapture
                        kind: "tender"
                    }
                    TenderGlyph {
                        anchors.fill: parent
                        anchors.margins: 12
                        visible: card.isBattery
                        kind: "battery"
                        level: card.batteryLevel
                        available: true
                        color: card.batteryLevel <= 10 ? Expressive.error : Expressive.content
                    }
                    Image {
                        anchors.fill: parent
                        anchors.margins: 4
                        visible: !card.isTransfer && !card.isCapture && !card.isBattery && iconKey.length > 0
                        source: iconKey.length > 0 ? "image://icon/" + iconKey : ""
                        sourceSize.width: 96
                        sourceSize.height: 96
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }
                    Text {
                        anchors.centerIn: parent
                        visible: !card.isTransfer && !card.isCapture && !card.isBattery && iconKey.length === 0
                        text: card.isRoutine ? "\uE7E7" : "\uEA8F"
                        color: card.isRoutine ? App.accentColor : Expressive.contentVariant
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 30
                    }
                }

                Column {
                    id: textCol
                    x: 16 + win.appIconSize + 12
                    y: 16
                    width: parent.width - x - 16
                    spacing: 3

                    Text {
                        width: parent.width
                        text: appName
                        elide: Text.ElideRight
                        color: (card.isRoutine || card.isTransfer || card.isCapture || card.isBattery)
                            ? (card.isCapture && captureError ? Expressive.error : App.accentColor)
                            : Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                        font.weight: (card.isRoutine || card.isTransfer || card.isCapture) ? 600 : Expressive.type.caption.weight
                    }
                    Text {
                        width: parent.width
                        visible: title.length > 0
                        text: title
                        elide: Text.ElideRight
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: 600
                    }
                    Text {
                        width: parent.width
                        visible: body.length > 0
                        text: body
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        wrapMode: Text.Wrap
                        color: card.isCapture && captureError
                            ? Expressive.error : Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                }

                Text {
                    id: timeLabel
                    visible: !card.isRoutine
                    anchors.left: parent.left
                    anchors.leftMargin: 16 + win.appIconSize + 12
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 20
                    text: timeText
                    color: Expressive.withAlpha(Expressive.contentVariant, 0.85)
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }

                // Routine reminder controls: left group (snooze stepper + 延后),
                // Get It pinned to the right edge; the middle is intentionally empty.
                Item {
                    visible: card.isRoutine
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: 16
                    anchors.rightMargin: 14
                    anchors.bottomMargin: 14
                    height: 30

                    Row {
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 5

                        Rectangle {
                            width: 26
                            height: 30
                            radius: Expressive.shapeFull
                            color: minusMouse.containsMouse
                                ? Expressive.withAlpha(Expressive.content, 0.14)
                                : Expressive.surfaceContainerLowLight

                            Text {
                                anchors.centerIn: parent
                                text: "−"
                                color: Expressive.content
                                font.family: Expressive.fontFamily
                                font.pixelSize: 16
                                font.weight: 600
                            }

                            MouseArea {
                                id: minusMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: card.snoozeMinutes = Math.max(1, card.snoozeMinutes - 1)
                            }
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 28
                            horizontalAlignment: Text.AlignHCenter
                            text: card.snoozeMinutes
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                            font.weight: 600
                        }

                        Rectangle {
                            width: 26
                            height: 30
                            radius: Expressive.shapeFull
                            color: plusMouse.containsMouse
                                ? Expressive.withAlpha(Expressive.content, 0.14)
                                : Expressive.surfaceContainerLowLight

                            Text {
                                anchors.centerIn: parent
                                text: "+"
                                color: Expressive.content
                                font.family: Expressive.fontFamily
                                font.pixelSize: 15
                                font.weight: 600
                            }

                            MouseArea {
                                id: plusMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: card.snoozeMinutes = Math.min(120, card.snoozeMinutes + 1)
                            }
                        }

                        Rectangle {
                            width: 52
                            height: 30
                            radius: Expressive.shapeFull
                            color: snoozeMouse.containsMouse
                                ? Expressive.withAlpha(Expressive.content, 0.14)
                                : Expressive.surfaceContainerLowLight

                            Text {
                                anchors.centerIn: parent
                                text: "延后"
                                color: Expressive.content
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.labelLarge.size
                                font.weight: Expressive.type.labelLarge.weight
                            }

                            MouseArea {
                                id: snoozeMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: App.snoozeReminder(routineId, card.snoozeMinutes)
                            }
                        }

                    }

                    Rectangle {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: 78
                        height: 30
                        radius: Expressive.shapeFull
                        color: routineGetItMouse.containsMouse
                            ? Qt.darker(App.accentColor, 1.12)
                            : App.accentColor

                        Behavior on color {
                            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                        }

                        Text {
                            anchors.centerIn: parent
                            text: "Get It"
                            color: App.onAccentColor
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                            font.weight: Expressive.type.labelLarge.weight
                        }

                        MouseArea {
                            id: routineGetItMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: card.fadeOut(function() { App.completeReminder(routineId) })
                        }
                    }
                }

                // Low-battery card: secondary action opens Windows power settings.
                Rectangle {
                    id: batterySettingsButton
                    visible: card.isBattery
                    anchors.right: getItButton.left
                    anchors.rightMargin: 8
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 14
                    width: 112
                    height: 32
                    radius: Expressive.shapeFull
                    color: batterySettingsMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.14)
                        : Expressive.surfaceContainerLowLight

                    Text {
                        anchors.centerIn: parent
                        text: "打开电源设置"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelLarge.size
                        font.weight: Expressive.type.labelLarge.weight
                    }

                    MouseArea {
                        id: batterySettingsMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: card.fadeOut(function() {
                            App.dismissNotification(notifId)
                            App.openSystemSettings("batterysaver")
                        })
                    }
                }

                // System, finished-transfer and running-transfer cards all show
                // Get It. For transfers Get It only hides this Toast; the pinned
                // "transfer:running"/"transfer:done" row stays in Win+N history.
                Rectangle {
                    id: getItButton
                    visible: !card.isRoutine
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 14
                    width: card.isCapture ? (captureFolder.length > 0 ? 118 : 72) : 92
                    height: 32
                    radius: Expressive.shapeFull
                    color: getItMouse.containsMouse
                        ? Qt.darker(App.accentColor, 1.12)
                        : App.accentColor

                    Behavior on color {
                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                    }

                    Text {
                        anchors.centerIn: parent
                        text: card.isCapture
                            ? (captureFolder.length > 0 ? "打开所在位置" : "关闭")
                            : (card.isBattery ? "知道了" : "Get It")
                        color: App.onAccentColor
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelLarge.size
                        font.weight: Expressive.type.labelLarge.weight
                    }

                    MouseArea {
                        id: getItMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (card.isCapture) {
                                card.fadeOut(function() { App.activateCaptureNotification() })
                                return
                            }
                            card.fadeOut(function() {
                                if (card.isTransfer)
                                    App.hideTransferToast()
                                else
                                    App.dismissNotification(notifId)
                            })
                        }
                    }
                }
            }
        }
    }
}
