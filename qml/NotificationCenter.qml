import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "notificationCenterWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden
    width: 400
    height: 640

    readonly property var bellEase: [0.65, 0.0, 0.35, 1.0]
    property real reveal: 0

    ListModel { id: historyModel }

    function keyOf(r) {
        if (!r)
            return ""
        return r.key || ""
    }

    function rowOf(src) {
        return {
            key: keyOf(src),
            kind: src.kind || "",
            transferState: src.transferState || "",
            routineId: src.routineId || "",
            notifId: src.id !== undefined ? src.id : 0,
            appId: src.appId || "",
            appName: src.appName || "",
            title: src.title || "",
            body: src.body || "",
            timeText: src.timeText || "",
            iconKey: src.iconKey || "",
            timestamp: Number(src.timestamp || 0),
            batteryPercent: src.batteryPercent !== undefined ? Number(src.batteryPercent) : 0,
            batteryThreshold: src.batteryThreshold !== undefined ? Number(src.batteryThreshold) : 0
        }
    }

    function syncHistory() {
        var target = App.notificationHistory || []
        var targetKeys = {}
        for (var i = 0; i < target.length; ++i)
            targetKeys[keyOf(target[i])] = true

        // Drop stale rows first so the remaining cards slide up smoothly.
        for (var j = historyModel.count - 1; j >= 0; --j) {
            if (!targetKeys[historyModel.get(j).key])
                historyModel.remove(j)
        }

        // Keep the target order: insert new rows, move reordered rows, and
        // update changed fields in place without rebuilding delegates.
        for (var t = 0; t < target.length; ++t) {
            var row = rowOf(target[t])
            var found = -1
            for (var m = t; m < historyModel.count; ++m) {
                if (historyModel.get(m).key === row.key) {
                    found = m
                    break
                }
            }
            if (found < 0) {
                historyModel.insert(t, row)
                continue
            }
            if (found !== t)
                historyModel.move(found, t, 1)
            var current = historyModel.get(t)
            for (var prop in row) {
                if (current[prop] !== row[prop])
                    historyModel.setProperty(t, prop, row[prop])
            }
        }
        while (historyModel.count > target.length)
            historyModel.remove(historyModel.count - 1)
    }

    Component.onCompleted: win.syncHistory()

    function playOpen(reset) {
        if (App.reducedMotion) {
            openGroup.stop()
            closeGroup.stop()
            reveal = 1
            return
        }
        if (reset)
            reveal = 0
        closeGroup.stop()
        openReveal.to = 1
        openGroup.restart()
    }

    function playClose() {
        if (App.reducedMotion) {
            openGroup.stop()
            closeGroup.stop()
            reveal = 0
            App.finishNotificationCenterClose()
            return
        }
        openGroup.stop()
        closeReveal.to = 0
        closeGroup.restart()
    }

    function timeLabel(itemKind, itemTimeText, itemTimestamp) {
        if (itemKind === "routine")
            return itemTimeText || ""
        const ts = Number(itemTimestamp || 0)
        if (ts <= 0)
            return itemTimeText || ""
        const d = new Date(ts * 1000)
        const now = new Date()
        const hh = ("0" + d.getHours()).slice(-2)
        const mm = ("0" + d.getMinutes()).slice(-2)
        if (d.toDateString() === now.toDateString())
            return hh + ":" + mm
        return (d.getMonth() + 1) + "/" + d.getDate() + " " + hh + ":" + mm
    }

    ParallelAnimation {
        id: openGroup
        NumberAnimation {
            id: openReveal
            target: win
            property: "reveal"
            to: 1
            duration: 200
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
            duration: 160
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        onFinished: if (App.notificationCenterClosing)
            App.finishNotificationCenterClose()
    }

    Connections {
        target: App
        function onNotificationCenterClosingChanged() {
            if (App.notificationCenterClosing)
                win.playClose()
            else if (win.visible)
                win.playOpen(false)
        }
        function onNotificationsChanged() {
            win.syncHistory()
        }
    }

    onActiveChanged: {
        if (active)
            focusScope.forceActiveFocus()
        else if (visible)
            App.closeNotificationCenter()
    }

    onVisibleChanged: {
        if (visible) {
            focusScope.forceActiveFocus()
            playOpen(true)
        } else {
            openGroup.stop()
            closeGroup.stop()
            reveal = 0
        }
    }

    Item {
        id: focusScope
        x: 0
        y: 0
        width: win.width
        height: win.height
        focus: true
        Keys.onEscapePressed: App.closeNotificationCenter()

        Item {
            id: slideRoot
            width: win.width
            height: win.height
            x: (1 - win.reveal) * win.width

            Rectangle {
                anchors.fill: parent
                radius: Expressive.shapeXl
                color: Expressive.glassRegularBg
                border.width: 1
                border.color: Expressive.glassBorder

                Item {
                    id: header
                    x: 20
                    y: 14
                    width: parent.width - 40
                    height: 40

                    Text {
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        text: "通知"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.subtitle.size
                        font.weight: Expressive.type.subtitle.weight
                    }

                    Rectangle {
                        id: clearButton
                        visible: list.count > 0
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: 84
                        height: 32
                        radius: Expressive.shapeFull
                        color: clearMouse.containsMouse
                            ? Expressive.withAlpha(Expressive.content, 0.14)
                            : Expressive.withAlpha(Expressive.content, 0.07)

                        Behavior on color {
                            ColorAnimation {
                                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                            }
                        }

                        Text {
                            anchors.centerIn: parent
                            text: "全部清除"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                            font.weight: Expressive.type.labelLarge.weight
                        }

                        MouseArea {
                            id: clearMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: App.clearNotificationHistory()
                        }
                    }
                }

                ListView {
                    id: list
                    x: 12
                    y: 64
                    width: parent.width - 24
                    height: parent.height - y - 12
                    clip: true
                    spacing: 8
                    model: historyModel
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
                        readonly property bool isRoutine: (kind || "") === "routine"
                        readonly property bool isTransfer: (kind || "") === "transfer"
                        readonly property bool isBattery: (kind || "") === "battery"
                        readonly property real batteryLevel: batteryPercent !== undefined ? Number(batteryPercent) : 0
                        readonly property bool transferRunning: isTransfer && transferState === "running"
                        readonly property string itemKey: key || ""
                        readonly property string itemIconKey: iconKey || ""
                        width: list.width
                        height: 108
                        radius: Expressive.shapeLgInc
                        color: Expressive.withAlpha(Expressive.content,
                                                    cardMouse.containsMouse ? 0.10 : 0.055)
                        border.width: 1
                        border.color: !isRoutine && cardMouse.containsMouse
                            ? Expressive.withAlpha(App.accentColor, 0.65)
                            : Expressive.glassBorder

                        MouseArea {
                            id: cardMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: card.isRoutine ? Qt.ArrowCursor : Qt.PointingHandCursor
                            onClicked: {
                                if (card.isRoutine)
                                    return
                                if (card.isTransfer)
                                    App.openTransferFromNotification()
                                else
                                    App.activateNotificationHistory(card.itemKey)
                            }
                        }

                        Rectangle {
                            x: 12
                            y: 12
                            width: 44
                            height: 44
                            radius: Expressive.shapeLg
                            color: Expressive.withAlpha(Expressive.content, 0.08)

                            FileGlyph {
                                anchors.fill: parent
                                anchors.margins: 8
                                visible: card.isTransfer
                                kind: "tender"
                            }
                            TenderGlyph {
                                anchors.fill: parent
                                anchors.margins: 10
                                visible: card.isBattery
                                kind: "battery"
                                level: card.batteryLevel
                                available: true
                                color: card.batteryLevel <= 10 ? Expressive.error : Expressive.content
                            }
                            Image {
                                id: appIcon
                                anchors.fill: parent
                                anchors.margins: 4
                                visible: !card.isTransfer && !card.isBattery && status === Image.Ready
                                source: card.itemIconKey.length > 0
                                    ? "image://icon/" + card.itemIconKey
                                    : ""
                                sourceSize.width: 72
                                sourceSize.height: 72
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                            }
                            Text {
                                anchors.centerIn: parent
                                visible: !card.isTransfer && !card.isBattery && !appIcon.visible
                                text: card.isRoutine ? "\uE7E7" : "\uEA8F"
                                color: card.isRoutine ? App.accentColor : Expressive.contentVariant
                                font.family: "Segoe MDL2 Assets"
                                font.pixelSize: 24
                            }
                        }

                        Text {
                            id: appLabel
                            x: 68
                            y: 12
                            width: parent.width - x - (card.isRoutine ? 78 : 44) - 88
                            text: appName || "通知"
                            elide: Text.ElideRight
                            color: (card.isRoutine || card.isTransfer || card.isBattery)
                                ? App.accentColor
                                : Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                            font.weight: (card.isRoutine || card.isTransfer || card.isBattery) ? 600 : Expressive.type.caption.weight
                        }

                        Text {
                            anchors.right: parent.right
                            anchors.rightMargin: card.isRoutine ? 78 : 44
                            y: 12
                            width: 80
                            horizontalAlignment: Text.AlignRight
                            text: win.timeLabel(kind, timeText, timestamp)
                            elide: Text.ElideRight
                            color: Expressive.withAlpha(Expressive.contentVariant, 0.85)
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }

                        Text {
                            x: 68
                            y: 30
                            width: parent.width - x - 14
                            visible: (title || "").length > 0
                            text: title || ""
                            elide: Text.ElideRight
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.titleMedium.size
                            font.weight: 600
                        }

                        Text {
                            x: 68
                            y: 54
                            width: parent.width - x - 14
                            visible: (body || "").length > 0
                            text: body || ""
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            wrapMode: Text.Wrap
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }

                        // System notification: dismiss X. Running transfer notices
                        // are pinned in the center until the queue finishes.
                        Rectangle {
                            visible: !card.isRoutine && !card.transferRunning
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            y: 8
                            width: 28
                            height: 28
                            radius: Expressive.shapeFull
                            color: closeMouse.containsMouse
                                ? Expressive.withAlpha(Expressive.content, 0.14)
                                : "transparent"

                            Text {
                                anchors.centerIn: parent
                                text: "\uE711"
                                color: Expressive.contentVariant
                                font.family: "Segoe MDL2 Assets"
                                font.pixelSize: 12
                            }

                            MouseArea {
                                id: closeMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: App.dismissNotificationHistory(card.itemKey)
                            }
                        }

                        // Active reminder: Get It completes the reminder.
                        Rectangle {
                            visible: card.isRoutine
                            anchors.right: parent.right
                            anchors.rightMargin: 10
                            y: 10
                            width: 58
                            height: 28
                            radius: Expressive.shapeFull
                            color: routineMouse.containsMouse
                                ? Qt.darker(App.accentColor, 1.12)
                                : App.accentColor

                            Behavior on color {
                                ColorAnimation {
                                    duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                                }
                            }

                            Text {
                                anchors.centerIn: parent
                                text: "Get It"
                                color: App.onAccentColor
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.labelMedium.size
                                font.weight: Expressive.type.labelMedium.weight
                            }

                            MouseArea {
                                id: routineMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: App.completeReminder(routineId || "")
                            }
                        }
                    }
                }

                Column {
                    visible: list.count === 0
                    anchors.centerIn: parent
                    spacing: 10

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "\uEA8F"
                        color: Expressive.withAlpha(Expressive.contentVariant, 0.7)
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 40
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "暂无通知历史"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.body.size
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "新通知会保留在这里，直到你清除"
                        color: Expressive.withAlpha(Expressive.contentVariant, 0.75)
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
            }
        }
    }
}
