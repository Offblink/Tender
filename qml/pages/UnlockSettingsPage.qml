import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    property string path: ""
    property bool allowSystem: false
    property string modalMode: ""
    property string modalDest: ""
    property string localError: ""
    property string pendingHint: ""
    property string handledContext: ""
    property bool scanPending: false

    function activeError() {
        return localError.length > 0 ? localError : Unlock.error
    }

    function doScan() {
        localError = ""
        if (path.trim().length === 0) {
            localError = "请先选择或输入文件 / 文件夹路径"
            return
        }
        scanPending = false
        Unlock.clearResult()
        Unlock.scan(path.trim())
    }

    function startFromContext() {
        if (Unlock.contextPath.length === 0)
            return
        handledContext = Unlock.contextPath + "|" + Unlock.contextActionHint
        path = Unlock.contextPath
        pendingHint = Unlock.contextActionHint
        localError = ""
        Unlock.clearResult()
        scanPending = true
        Unlock.scan(path.trim())
    }

    function afterScan() {
        if (pendingHint.length === 0)
            return
        var hint = pendingHint
        pendingHint = ""
        if (hint === "delete") {
            modalMode = "delete"
        } else if (hint === "rename") {
            modalDest = ""
            modalMode = "rename"
        } else if (hint === "move") {
            var dir = Unlock.pickFolder()
            if (dir.length > 0) {
                modalDest = dir
                modalMode = "move"
            }
        }
    }

    Component.onCompleted: Qt.callLater(startFromContext)

    Connections {
        target: Unlock
        function onChanged() {
            var key = Unlock.contextPath + "|" + Unlock.contextActionHint
            if (Unlock.contextPath.length > 0 && key !== page.handledContext) {
                page.startFromContext()
                return
            }
            if (page.scanPending && !Unlock.busy) {
                page.scanPending = false
                page.afterScan()
            }
        }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.height + 120
        clip: true

        Column {
            id: col
            x: 48
            y: 32
            width: flick.width - 96
            spacing: 16

            PageHeader {
                width: parent.width
                title: "文件解锁"
                subtitle: "从资源管理器右键 Unlock 打开：强制移动、删除或重命名被占用的对象"
                showBack: true
                onBackClicked: App.openPage("settings")
            }

            Rectangle {
                width: parent.width
                height: pathCol.implicitHeight + 40
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: pathCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 12

                    Text {
                        text: "选择对象"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }

                    Row {
                        width: parent.width
                        spacing: 8
                        InputField {
                            id: pathField
                            width: parent.width - 120
                            placeholderText: "文件或文件夹的完整路径"
                            text: page.path
                            onEdited: {
                                page.path = text
                                page.localError = ""
                            }
                            onAccepted: page.doScan()
                        }
                        Button {
                            text: "扫描占用"
                            buttonRole: 1
                            enabled: !Unlock.busy && page.path.trim().length > 0
                            onClicked: page.doScan()
                        }
                    }

                    Row {
                        spacing: 8
                        Button {
                            text: "取消"
                            buttonRole: 2
                            visible: Unlock.busy
                            onClicked: Unlock.cancel()
                        }
                        Item { width: 1; height: 1 }
                        Toggle {
                            anchors.verticalCenter: parent.verticalCenter
                            checked: page.allowSystem
                            onToggled: (c) => page.allowSystem = c
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "允许操作系统目录"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        visible: page.path.length === 0
                        text: "在资源管理器中右键文件或文件夹，选择 Unlock 菜单即可打开这里并自动扫描占用；也可以在设置页开启或关闭该右键菜单。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Row {
                        visible: Unlock.busy
                        spacing: 10
                        ProgressRing5 {
                            width: 24
                            height: 24
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: Unlock.status
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        visible: !Unlock.busy && Unlock.status.length > 0
                        text: Unlock.status
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        visible: Unlock.note.length > 0 || Unlock.scanTimedOut
                        text: (Unlock.scanTimedOut ? "扫描超时，以下结果为部分结果。 " : "") + Unlock.note
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        visible: page.activeError().length > 0 && !Unlock.busy
                        text: page.activeError()
                        color: Expressive.error
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        visible: Unlock.lastMessage.length > 0 && !Unlock.busy
                        text: Unlock.lastMessage
                        color: Unlock.lastOk ? Expressive.contentLight : Expressive.error
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                }
            }

            // Holders
            Rectangle {
                visible: Unlock.holders.length > 0
                width: parent.width
                height: holdersCol.implicitHeight + 40
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: holdersCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 10

                    Text {
                        text: "占用方（" + Unlock.holders.length + "）"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }

                    Repeater {
                        model: Unlock.holders
                        delegate: Rectangle {
                            width: parent.width
                            height: 58
                            radius: Expressive.shapeMd
                            color: Expressive.surfaceContainerHighLight

                            Row {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 14
                                spacing: 10

                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 120
                                    spacing: 2
                                    Row {
                                        spacing: 8
                                        Text {
                                            text: modelData.name + " (" + modelData.pid + ")"
                                            color: Expressive.contentLight
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: Expressive.type.bodyMedium.size
                                            font.weight: 500
                                        }
                                        Rectangle {
                                            visible: modelData.critical
                                            height: 20
                                            width: critText.implicitWidth + 14
                                            radius: Expressive.shapeFull
                                            color: Expressive.withAlpha(Expressive.error, 0.18)
                                            Text {
                                                id: critText
                                                anchors.centerIn: parent
                                                text: "关键进程"
                                                color: Expressive.error
                                                font.family: Expressive.fontFamily
                                                font.pixelSize: 11
                                            }
                                        }
                                    }
                                    Text {
                                        width: parent.width
                                        elide: Text.ElideMiddle
                                        text: modelData.imagePath.length > 0
                                            ? modelData.imagePath
                                            : (modelData.heldPath.length > 0
                                                ? modelData.heldPath : modelData.source)
                                        color: Expressive.contentVariantLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                    }
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.source === "restart-manager" ? "重启管理器"
                                        : "句柄表"
                                    color: Expressive.contentVariantLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.caption.size
                                }
                            }
                        }
                    }
                }
            }

            // Actions
            Rectangle {
                width: parent.width
                height: actionsCol.implicitHeight + 40
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: actionsCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 12

                    Text {
                        text: "执行"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }

                    Row {
                        spacing: 10
                        Button {
                            text: "强制删除"
                            buttonRole: 2
                            enabled: page.path.trim().length > 0 && !Unlock.busy
                            onClicked: {
                                page.modalMode = "delete"
                                page.localError = ""
                            }
                        }
                        Button {
                            text: "重命名…"
                            buttonRole: 2
                            enabled: page.path.trim().length > 0 && !Unlock.busy
                            onClicked: {
                                page.modalMode = "rename"
                                page.modalDest = ""
                                page.localError = ""
                            }
                        }
                        Button {
                            text: "移动到…"
                            buttonRole: 2
                            enabled: page.path.trim().length > 0 && !Unlock.busy
                            onClicked: {
                                var dir = Unlock.pickFolder()
                                if (dir.length > 0) {
                                    page.modalMode = "move"
                                    page.modalDest = dir
                                    page.localError = ""
                                }
                            }
                        }
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "强制操作会先向占用进程的窗口发送关闭请求（给它 1 秒保存机会），仍然占用则结束该进程；仍无法完成时会请求管理员权限，把操作排入重启队列。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
            }
        }
    }

    ScrollBar {
        target: flick
        anchors.top: flick.top
        anchors.bottom: flick.bottom
        anchors.topMargin: 32
        anchors.bottomMargin: 32
        anchors.right: parent.right
        anchors.rightMargin: 24
    }

    // Confirmation modal
    Item {
        anchors.fill: parent
        visible: page.modalMode.length > 0
        z: 1000

        Rectangle {
            anchors.fill: parent
            color: Expressive.withAlpha("#000000", 0.5)
            MouseArea {
                anchors.fill: parent
                onClicked: page.modalMode = ""
            }
        }

        Rectangle {
            width: 520
            height: modalCol.implicitHeight + 48
            anchors.centerIn: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainerHighLight

            Column {
                id: modalCol
                x: 24
                y: 24
                width: parent.width - 48
                spacing: 12

                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: page.modalMode === "delete" ? "强制删除"
                        : (page.modalMode === "rename" ? "重命名" : "移动到")
                    color: Expressive.contentLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.subtitle.size
                    font.weight: Expressive.type.subtitle.weight
                }

                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: {
                        if (page.modalMode === "delete")
                            return "将结束占用进程并删除：\n" + page.path
                        if (page.modalMode === "rename")
                            return "重命名：\n" + page.path
                        return "将移动到：\n" + page.modalDest + "\n\n源：" + page.path
                    }
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }

                InputField {
                    id: renameField
                    visible: page.modalMode === "rename"
                    width: parent.width
                    placeholderText: "输入新名称"
                    text: page.modalDest
                    maxLength: 255
                    onEdited: page.modalDest = text
                    onAccepted: page.confirmAction()
                }

                Row {
                    anchors.right: parent.right
                    spacing: 8
                    Button {
                        text: "取消"
                        buttonRole: 2
                        onClicked: page.modalMode = ""
                    }
                    Button {
                        text: page.modalMode === "delete" ? "删除" : "确定"
                        buttonRole: 1
                        onClicked: page.confirmAction()
                    }
                }
            }
        }
    }

    function confirmAction() {
        var action = page.modalMode
        var dest = page.modalDest
        page.modalMode = ""
        page.localError = ""
        if (action === "rename" && dest.trim().length === 0) {
            localError = "请输入新名称"
            return
        }
        Unlock.execute(action, page.path.trim(), dest, page.allowSystem)
    }
}
