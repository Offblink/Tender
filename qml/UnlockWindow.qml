import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "unlockWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden
    width: 520
    height: 472

    property string path: ""
    property string hint: ""
    property string dest: ""
    property bool destIsTarget: false
    property string localError: ""
    property bool allowSystem: false
    property bool scanPending: false
    property bool executing: false
    property bool finished: false
    property string resultText: ""
    property bool resultOk: false
    property string handledContext: ""
    property bool pendingRetry: false

    readonly property string fileName: {
        if (path.length === 0)
            return ""
        var p = path.replace(/[\\/]+$/, "")
        var i = Math.max(p.lastIndexOf("\\"), p.lastIndexOf("/"))
        return i >= 0 ? p.substring(i + 1) : p
    }
    readonly property string actionTitle: hint === "move" ? "强制移动"
        : (hint === "rename" ? "强制重命名"
        : (hint === "delete" ? "强制删除" : "文件解锁"))
    readonly property string confirmHint: hint === "move"
        ? (dest.length > 0 ? ("移动到 " + dest) : "点「移动」选择目标文件夹")
        : (hint === "rename" ? "输入新名称，回车确认" : "点「删除」执行，操作不可恢复")
    readonly property string actionLabel: hint === "move" ? "移动"
        : (hint === "rename" ? "确定" : "删除")
    readonly property bool scanning: scanPending || (Unlock.busy && !executing)
    readonly property string stageText: {
        if (finished)
            return resultOk ? "完成" : "未完成"
        if (executing)
            return Unlock.status.length > 0 ? Unlock.status : "正在处理…"
        if (scanning)
            return Unlock.status.length > 0 ? Unlock.status : "正在扫描占用进程…"
        if (localError.length > 0)
            return localError
        if (Unlock.error.length > 0)
            return Unlock.error
        var prefix = Unlock.holders.length > 0
            ? ("占用方 " + Unlock.holders.length + " 个 · ")
            : "未发现占用 · "
        return prefix + confirmHint
    }

    function startFromContext() {
        if (Unlock.contextPath.length === 0)
            return
        handledContext = Unlock.contextPath + "|" + Unlock.contextActionHint
                + "|" + Unlock.contextDest
        path = Unlock.contextPath
        hint = Unlock.contextActionHint
        dest = ""
        destIsTarget = false
        renameField.text = ""
        localError = ""
        allowSystem = false
        executing = false
        finished = false
        resultText = ""
        resultOk = false
        pendingRetry = false
        if (hint === "move" && Unlock.contextDest.length > 0) {
            dest = Unlock.contextDest
            destIsTarget = Unlock.contextDestIsTarget
        }
        Unlock.clearResult()
        scanPending = true
        Unlock.scan(path)
        if (hint === "rename") {
            dest = fileName
            renameField.text = fileName
            Qt.callLater(function() {
                if (win.visible && win.hint === "rename"
                        && !win.finished && !win.executing)
                    renameField.forceFocus()
            })
        } else {
            root.forceActiveFocus()
        }
    }

    function confirmAction() {
        if (finished || executing || Unlock.busy)
            return
        localError = ""
        if (hint !== "delete" && hint !== "move" && hint !== "rename")
            return
        if (hint === "rename") {
            var name = renameField.text.trim()
            if (name.length === 0) {
                localError = "请输入新名称"
                return
            }
            dest = name
        } else if (hint === "move") {
            if (dest.length === 0) {
                Unlock.pickFolder()
                return
            }
        }
        Unlock.clearResult()
        executing = true
        Unlock.execute(hint, path, dest, allowSystem, destIsTarget)
    }

    function closeWindow() {
        if (executing)
            Unlock.cancel()
        App.closeUnlockWindow(false)
    }

    // Retry: rescan the lock holders and re-run the current action (delete /
    // move / rename) without asking for the target again.
    function retryAction() {
        if (executing || Unlock.busy || scanPending)
            return
        localError = ""
        finished = false
        resultText = ""
        resultOk = false
        Unlock.clearResult()
        if (hint === "rename") {
            var name = renameField.text.trim()
            if (name.length === 0) {
                localError = "请输入新名称"
                Qt.callLater(function() {
                    if (win.visible)
                        renameField.forceFocus()
                })
                return
            }
            dest = name
        } else if (hint === "move") {
            if (dest.length === 0) {
                Unlock.pickFolder()
                return
            }
        } else if (hint !== "delete") {
            return
        }
        pendingRetry = true
        scanPending = true
        Unlock.scan(path)
    }

    function handleEscape() {
        if (executing || scanning) {
            if (executing)
                Unlock.cancel()
            else
                closeWindow()
            return
        }
        closeWindow()
    }

    onVisibleChanged: {
        if (visible) {
            root.forceActiveFocus()
            startFromContext()
        } else {
            handledContext = ""
            pendingRetry = false
            scanPending = false
        }
    }

    Connections {
        target: App
        function onPickerResult(requester, accepted, path) {
            if (requester !== "unlock.folder" || !win.visible || win.finished || win.executing)
                return
            if (!accepted || path.length === 0)
                return
            win.dest = path
            win.destIsTarget = false
            Unlock.clearResult()
            win.executing = true
            Unlock.execute(win.hint, win.path, win.dest, win.allowSystem,
                           win.destIsTarget)
        }
    }

    Connections {
        target: Unlock
        function onChanged() {
            if (!win.visible)
                return
            var key = Unlock.contextPath + "|" + Unlock.contextActionHint
                    + "|" + Unlock.contextDest
            if (Unlock.contextPath.length > 0 && key !== win.handledContext
                    && !win.executing && !win.scanPending) {
                win.startFromContext()
                return
            }
            if (win.scanPending && !Unlock.busy) {
                win.scanPending = false
                if (win.pendingRetry) {
                    win.pendingRetry = false
                    if (win.visible && !win.executing) {
                        win.executing = true
                        Unlock.execute(win.hint, win.path, win.dest, win.allowSystem,
                                       win.destIsTarget)
                    }
                } else if (win.hint === "rename" && !win.finished && !win.executing) {
                    renameField.forceFocus()
                }
            }
            if (win.executing && !Unlock.busy) {
                win.executing = false
                win.finished = true
                win.resultText = Unlock.lastMessage.length > 0
                    ? Unlock.lastMessage
                    : (Unlock.lastOk ? "完成" : "未完成")
                win.resultOk = Unlock.lastOk
                if (Unlock.lastOk) {
                    // Confirm succeeded: close this window right away and
                    // refresh the file window so the change is visible.
                    App.closeUnlockWindow(true)
                    if (File.path.length > 0)
                        File.refresh()
                }
            }
        }
    }

    Item {
        id: root
        anchors.fill: parent
        focus: true

        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Escape) {
                win.handleEscape()
                event.accepted = true
                return
            }
            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                    && !renameField.inputFocus && !win.executing && !win.finished
                    && !Unlock.busy) {
                win.confirmAction()
                event.accepted = true
            }
        }

        PopupSurface {
            anchors.fill: parent
            hairline: false
            color: Expressive.surface
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
        }

        Item {
            id: header
            x: 24
            y: 20
            width: parent.width - 48
            height: 54

            TenderText {
                role: "titleMedium"
                id: titleText
                width: parent.width
                text: win.actionTitle
                    + (win.fileName.length > 0 ? " — " + win.fileName : "")
                elide: Text.ElideRight
                color: Expressive.content
            }

            TenderText {
                role: "bodyMedium"
                id: pathText
                anchors.top: titleText.bottom
                anchors.topMargin: 4
                width: parent.width
                text: win.path
                elide: Text.ElideMiddle
                color: Expressive.contentVariant
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                onPressed: (mouse) => {
                    if (mouse.button === Qt.LeftButton)
                        win.startSystemMove()
                }
            }
        }

        Rectangle {
            id: holdersCard
            x: 24
            y: header.y + header.height + 10
            width: parent.width - 48
            height: 176
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerLow
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)

            TenderText {
                role: "labelLarge"
                id: holdersTitle
                x: 16
                y: 12
                text: "占用方"
                color: Expressive.content
            }

            TenderText {
                role: "caption"
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: holdersTitle.verticalCenter
                visible: Unlock.holders.length > 0
                text: Unlock.holders.length + " 个"
                color: Expressive.contentVariant
            }

            ListView {
                id: holderList
                visible: Unlock.holders.length > 0
                x: 12
                anchors.top: holdersTitle.bottom
                anchors.topMargin: 8
                width: parent.width - 24
                height: parent.height - 52
                spacing: 4
                clip: true
                model: Unlock.holders

                delegate: Rectangle {
                    width: holderList.width
                    height: 40
                    radius: Expressive.shapeSm
                    color: Expressive.surfaceContainerHigh

                    Column {
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 86
                        spacing: 0

                        TenderText {
                            role: "bodyMedium"
                            width: parent.width
                            elide: Text.ElideRight
                            text: modelData.self
                                ? "Tender 自身（稍后重试）"
                                : (modelData.name || "?") + " (" + modelData.pid + ")"
                            color: modelData.critical
                                ? Expressive.error : Expressive.content
                            font.weight: 500
                        }

                        TenderText {
                            role: "caption"
                            width: parent.width
                            elide: Text.ElideMiddle
                            text: modelData.heldPath && modelData.heldPath.length > 0
                                ? modelData.heldPath
                                : (modelData.imagePath || "")
                            color: Expressive.contentVariant
                        }
                    }

                    TenderText {
                        role: "caption"
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.source === "restart-manager" ? "重启管理器"
                            : (modelData.source === "working-directory" ? "工作目录" : "句柄表")
                        color: Expressive.contentVariant
                    }
                }
            }

            TenderText {
                role: "bodyMedium"
                anchors.centerIn: parent
                anchors.verticalCenterOffset: 10
                visible: Unlock.holders.length === 0
                text: win.scanning ? "正在扫描占用进程…"
                    : (win.finished ? "—" : "未发现占用进程")
                color: Expressive.contentVariant
            }
        }

        TenderText {
            role: "bodyMedium"
            id: statusText
            x: 24
            y: holdersCard.y + holdersCard.height + 10
            width: parent.width - 48
            height: 40
            verticalAlignment: Text.AlignTop
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            maximumLineCount: 2
            text: win.finished ? win.resultText : win.stageText
            color: {
                if (win.finished)
                    return win.resultOk ? Expressive.content : Expressive.error
                if (win.localError.length > 0
                        || (Unlock.error.length > 0 && !Unlock.busy))
                    return Expressive.error
                return Expressive.contentVariant
            }
        }

        InputField {
            id: renameField
            x: 24
            y: statusText.y + statusText.height + 6
            width: parent.width - 48
            visible: win.hint === "rename" && !win.finished && !win.executing
            placeholderText: "输入新名称"
            text: win.dest
            maxLength: 255
            onEdited: win.dest = text
            onAccepted: win.confirmAction()
        }

        Row {
            anchors.left: parent.left
            anchors.leftMargin: 24
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 22
            visible: !win.finished && !win.executing
            spacing: 10

            Toggle {
                anchors.verticalCenter: parent.verticalCenter
                checked: win.allowSystem
                enabled: !Unlock.busy
                onToggled: (c) => win.allowSystem = c
            }

            TenderText {
                role: "caption"
                anchors.verticalCenter: parent.verticalCenter
                text: "允许操作系统目录"
                color: Expressive.contentVariant
            }
        }

        Row {
            anchors.right: parent.right
            anchors.rightMargin: 24
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 20
            spacing: 8

            Button {
                visible: !win.executing
                text: win.finished ? "关闭" : "取消"
                buttonRole: 2
                onClicked: win.closeWindow()
            }

            Button {
                visible: !win.executing
                text: "重试"
                buttonRole: 0
                enabled: !Unlock.busy && !win.scanPending
                onClicked: win.retryAction()
            }

            Button {
                visible: !win.finished
                text: win.executing ? "停止" : (win.scanning ? "扫描中…" : win.actionLabel)
                buttonRole: 1
                enabled: win.executing || !Unlock.busy
                onClicked: {
                    if (win.executing)
                        Unlock.cancel()
                    else
                        win.confirmAction()
                }
            }
        }
    }
}
