import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "transferWindow"
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    color: "transparent"
    visibility: Window.Hidden
    width: 620
    // One task card is 92px + 8px spacing; fixed chrome is 168px
    // (title 44 + summary 40 + list margins 16 + bottom gap 14 + footer 54).
    // Grow with the queue, cap at 70% of the desktop so the list scrolls.
    readonly property int taskCount: Transfer.tasks.length
    readonly property int contentHeight: 160 + taskCount * 100
    readonly property int maxWindowHeight: Math.max(240, Math.round(Screen.desktopAvailableHeight * 0.7))
    height: Math.min(maxWindowHeight, Math.max(dialogOpen ? 320 : 220, contentHeight))
    minimumWidth: 520
    minimumHeight: 220
    title: "传输 — Tender"

    property bool closingOut: false
    property var lastConflictInfo: ({})
    property var lastErrorInfo: ({})

    ListModel { id: taskModel }

    component OrderButton: Item {
        id: orderBtn
        property string glyph: ""
        readonly property bool hovered: orderMouse.containsMouse
        signal clicked()

        width: 26
        height: 28
        opacity: orderBtn.enabled ? 1 : 0.32

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeFull
            color: orderBtn.enabled && orderMouse.containsMouse
                ? Expressive.withAlpha(Expressive.content, 0.12)
                : "transparent"
        }

        Text {
            anchors.centerIn: parent
            text: orderBtn.glyph
            color: Expressive.contentVariant
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 11
        }

        MouseArea {
            id: orderMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: orderBtn.enabled
            cursorShape: orderBtn.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: orderBtn.clicked()
        }
    }

    // Keyed incremental sync: progress updates set properties in place and
    // reordering uses ListModel.move so the ListView animates rows smoothly
    // instead of rebuilding delegates on every C++ tasksChanged emission.
    function syncTasks() {
        var target = Transfer.tasks || []
        var targetIds = {}
        for (var i = 0; i < target.length; ++i)
            targetIds[target[i].id] = true

        for (var j = taskModel.count - 1; j >= 0; --j) {
            if (!targetIds[taskModel.get(j).taskId])
                taskModel.remove(j)
        }

        for (var t = 0; t < target.length; ++t) {
            var src = target[t]
            var row = {
                taskId: src.id,
                state: src.state || "",
                kindLabel: src.kindLabel || "",
                nameText: src.nameText || "",
                destText: src.destText || "",
                stateText: src.stateText || "",
                percent: src.percent !== undefined ? src.percent : -1,
                speedText: src.speedText || "",
                etaText: src.etaText || "",
                bytesDoneText: src.bytesDoneText || "",
                bytesTotalText: src.bytesTotalText || "",
                cancelRequested: !!src.cancelRequested,
                light: !!src.light,
                canPin: !!src.canPin,
                canMoveUp: !!src.canMoveUp,
                canMoveDown: !!src.canMoveDown
            }
            var found = -1
            for (var m = t; m < taskModel.count; ++m) {
                if (taskModel.get(m).taskId === row.taskId) {
                    found = m
                    break
                }
            }
            if (found < 0) {
                taskModel.insert(t, row)
                continue
            }
            if (found !== t)
                taskModel.move(found, t, 1)
            var current = taskModel.get(t)
            for (var prop in row) {
                if (current[prop] !== row[prop])
                    taskModel.setProperty(t, prop, row[prop])
            }
        }
        while (taskModel.count > target.length)
            taskModel.remove(taskModel.count - 1)
    }

    Component.onCompleted: win.syncTasks()

    Connections {
        target: Transfer
        function onTasksChanged() {
            win.syncTasks()
        }
    }
    readonly property bool conflictOpen: Transfer.conflictInfo
        && Transfer.conflictInfo.type !== undefined
    readonly property bool errorOpen: Transfer.errorInfo
        && Transfer.errorInfo.message !== undefined
    readonly property bool dialogOpen: conflictOpen || errorOpen
    readonly property bool anyCancelPending: {
        var list = Transfer.tasks
        for (var i = 0; i < list.length; ++i) {
            if (list[i].cancelRequested)
                return true
        }
        return false
    }

    onConflictOpenChanged: {
        if (conflictOpen)
            lastConflictInfo = Transfer.conflictInfo
    }
    onErrorOpenChanged: {
        if (errorOpen)
            lastErrorInfo = Transfer.errorInfo
    }

    function playOpen() {
        openAnim.stop()
        closeAnim.stop()
        win.closingOut = false
        if (App.reducedMotion) {
            surface.opacity = 1
            surface.scale = 1
            return
        }
        surface.opacity = 0
        surface.scale = 0.97
        openAnim.start()
    }

    function fadeOutToHide() {
        openAnim.stop()
        if (App.reducedMotion) {
            surface.opacity = 1
            surface.scale = 1
            App.finishHideTransferWindow()
            return
        }
        if (win.closingOut)
            return
        win.closingOut = true
        closeAnim.start()
    }

    function cancelFadeOut() {
        if (!win.closingOut)
            return
        closeAnim.stop()
        win.closingOut = false
        surface.opacity = 1
        surface.scale = 1
    }

    onVisibleChanged: {
        if (visible)
            win.playOpen()
    }

    onClosing: function(close) {
        close.accepted = false
        App.closeTransferWindow()
    }

    ParallelAnimation {
        id: openAnim
        NumberAnimation {
            target: surface
            property: "opacity"
            to: 1
            duration: 200
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        NumberAnimation {
            target: surface
            property: "scale"
            to: 1
            duration: 200
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
    }

    ParallelAnimation {
        id: closeAnim
        NumberAnimation {
            target: surface
            property: "opacity"
            to: 0
            duration: 140
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        NumberAnimation {
            target: surface
            property: "scale"
            to: 0.97
            duration: 140
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        onStopped: {
            if (win.closingOut) {
                win.closingOut = false
                App.finishHideTransferWindow()
            }
        }
    }

    Rectangle {
        id: surface
        anchors.fill: parent
        radius: Expressive.shapeXl
        color: Expressive.surface
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
        clip: true
        opacity: 0

        // ---------------- title bar ----------------
        Rectangle {
            id: titleBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 44
            color: "transparent"

            WindowSnapDrag {
                anchors.fill: parent
                targetWindow: win
                supportsSnap: false
            }

            Row {
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.right: minimizeButton.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                FileGlyph {
                    width: 20
                    height: 20
                    anchors.verticalCenter: parent.verticalCenter
                    kind: "tender"
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "传输"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                    font.weight: 500
                }
            }

            Rectangle {
                id: minimizeButton
                anchors.right: closeButton.left
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                width: 36
                height: 32
                radius: Expressive.shapeFull
                color: minMouse.containsMouse
                    ? Expressive.withAlpha(Expressive.content, 0.10)
                    : "transparent"
                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Text {
                    anchors.centerIn: parent
                    text: "—"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 14
                }
                MouseArea {
                    id: minMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: App.minimizeTransferWindow()
                }
            }

            Rectangle {
                id: closeButton
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: 36
                height: 32
                radius: Expressive.shapeFull
                color: closeMouse.containsMouse ? Expressive.error : "transparent"
                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }
                Text {
                    anchors.centerIn: parent
                    text: "✕"
                    color: closeMouse.containsMouse ? Expressive.contentError : Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 14
                }
                MouseArea {
                    id: closeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: App.closeTransferWindow()
                }
            }
        }

        // ---------------- summary ----------------
        Item {
            id: summary
            anchors.top: titleBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 40

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 18
                anchors.right: cancelAllButton.left
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: Transfer.summaryText
                elide: Text.ElideRight
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
                font.weight: 500
            }

            Rectangle {
                id: cancelAllButton
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                width: cancelAllText.implicitWidth + 24
                height: 30
                radius: Expressive.shapeFull
                visible: Transfer.busy
                opacity: win.anyCancelPending ? 0.7
                    : (cancelAllMouse.containsMouse ? 0.9 : 1.0)
                color: Expressive.withAlpha(Expressive.error, 0.14)
                Behavior on opacity {
                    NumberAnimation { duration: App.reducedMotion ? 1 : 120 }
                }
                Text {
                    id: cancelAllText
                    anchors.centerIn: parent
                    text: win.anyCancelPending ? "正在取消…" : "全部取消"
                    color: Expressive.error
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.labelMedium.size
                    font.weight: 600
                }
                MouseArea {
                    id: cancelAllMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: !win.anyCancelPending
                    cursorShape: Qt.PointingHandCursor
                    onClicked: Transfer.cancelAll()
                }
            }
        }

        // ---------------- task list ----------------
        Rectangle {
            id: listCard
            anchors.top: summary.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: footer.top
            anchors.margins: 14
            anchors.topMargin: 0
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerLow
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.45)
            clip: true

            ListView {
                id: taskList
                anchors.fill: parent
                anchors.margins: 8
                spacing: 8
                clip: true
                model: taskModel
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
                    id: taskCard
                    readonly property bool reorderEligible: !model.light && model.state === "queued"
                    readonly property bool hovered: cardHoverArea.containsMouse
                        || pinButton.hovered || upButton.hovered || downButton.hovered
                    width: taskList.width
                    height: 92
                    radius: Expressive.shapeMd
                    color: Expressive.surfaceContainerHigh
                    border.width: 1
                    border.color: (model.state === "failed" || model.state === "waitingError")
                        ? Expressive.withAlpha(Expressive.error, 0.5)
                        : Expressive.withAlpha(Expressive.outlineVariant, 0.35)

                    MouseArea {
                        id: cardHoverArea
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.NoButton
                    }

                    Text {
                        id: kindText
                        x: 12
                        y: 10
                        text: model.kindLabel
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                        font.weight: 600
                    }

                    Text {
                        anchors.left: kindText.right
                        anchors.leftMargin: 8
                        anchors.right: stateText.left
                        anchors.rightMargin: 8
                        anchors.verticalCenter: kindText.verticalCenter
                        text: model.nameText
                        elide: Text.ElideMiddle
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                        font.weight: 500
                    }

                    Text {
                        id: stateText
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: kindText.verticalCenter
                        width: Math.min(parent.width * 0.42, implicitWidth)
                        horizontalAlignment: Text.AlignRight
                        text: model.stateText
                        elide: Text.ElideRight
                        color: (model.state === "failed" || model.state === "waitingError")
                            ? Expressive.error
                            : (model.state === "done"
                                ? Expressive.contentVariant
                                : Expressive.content)
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                        font.weight: 600
                    }

                    Text {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        anchors.top: kindText.bottom
                        anchors.topMargin: 3
                        text: model.destText
                        elide: Text.ElideMiddle
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    ProgressBar {
                        id: bar
                        anchors.left: parent.left
                        anchors.right: actionArea.left
                        anchors.leftMargin: 12
                        anchors.rightMargin: 10
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 24
                        height: 6
                        value: model.percent
                        color: model.state === "failed" ? Expressive.error : App.accentColor
                    }

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.right: actionArea.left
                        anchors.rightMargin: 10
                        anchors.top: bar.bottom
                        anchors.topMargin: 5
                        elide: Text.ElideRight
                        text: {
                            var bits = []
                            if (model.state === "running") {
                                if (model.speedText)
                                    bits.push(model.speedText)
                                if (model.etaText)
                                    bits.push("剩余 " + model.etaText)
                            }
                            if (model.percent !== undefined && model.percent >= 0
                                    && model.state !== "done")
                                bits.unshift(Math.round(model.percent * 100) + "%")
                            if (model.bytesTotalText)
                                bits.push(model.bytesDoneText + " / " + model.bytesTotalText)
                            return bits.join(" · ")
                        }
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Item {
                        id: actionArea
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 14
                        // Fixed width keeps the progress bar from shifting when
                        // the hover-only reorder buttons appear or disappear.
                        width: 116
                        height: 28

                        Row {
                            id: reorderRow
                            anchors.right: cancelButton.left
                            anchors.rightMargin: 4
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            visible: taskCard.reorderEligible && taskCard.hovered

                            OrderButton {
                                id: pinButton
                                glyph: "\uE718"
                                enabled: model.canPin
                                onClicked: Transfer.pinTransferTask(model.taskId)
                            }
                            OrderButton {
                                id: upButton
                                glyph: "\uE70E"
                                enabled: model.canMoveUp
                                onClicked: Transfer.moveTransferTask(model.taskId, -1)
                            }
                            OrderButton {
                                id: downButton
                                glyph: "\uE70D"
                                enabled: model.canMoveDown
                                onClicked: Transfer.moveTransferTask(model.taskId, 1)
                            }
                        }

                        Rectangle {
                            id: cancelButton
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            visible: !model.cancelRequested
                                && (model.state === "queued"
                                || model.state === "running"
                                || model.state === "waitingUnlock"
                                || model.state === "waitingConflict"
                                || model.state === "waitingError")
                            width: 28
                            height: 28
                            radius: Expressive.shapeFull
                            color: cancelMouse.containsMouse
                                ? Expressive.withAlpha(Expressive.content, 0.12)
                                : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: "✕"
                                color: Expressive.contentVariant
                                font.family: Expressive.fontFamily
                                font.pixelSize: 12
                            }
                            MouseArea {
                                id: cancelMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: Transfer.cancelTask(model.taskId)
                            }
                        }
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                visible: Transfer.tasks.length === 0
                text: "暂无传输任务"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }
        }

        // ---------------- footer ----------------
        Item {
            id: footer
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 54

            Row {
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Button {
                    text: "关闭"
                    buttonRole: 1
                    onClicked: App.closeTransferWindow()
                }
            }

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 18
                anchors.right: parent.right
                anchors.rightMargin: 110
                anchors.verticalCenter: parent.verticalCenter
                text: "完成后自动关闭 · 最小化到任务栏 · 关闭后任务继续在后台执行"
                elide: Text.ElideRight
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }
        }
    }

    Shortcut {
        sequence: "Esc"
        enabled: !win.dialogOpen
        onActivated: App.closeTransferWindow()
    }

    TransferConflictDialog {
        id: conflictDialog
        open: win.conflictOpen
        info: win.conflictOpen ? Transfer.conflictInfo : win.lastConflictInfo
        onChosen: (policy) => Transfer.resolveConflict(policy)
    }

    TransferErrorDialog {
        id: errorDialog
        open: win.errorOpen
        info: win.errorOpen ? Transfer.errorInfo : win.lastErrorInfo
        onChosen: (choice) => Transfer.resolveError(choice)
    }
}
